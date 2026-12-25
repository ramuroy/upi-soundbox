"""The device end of the link (docs/protocol.md), over a real WebSocket.

This is what the firmware's `link` component does, in Python. It follows the
device rules: it checks the server's proof before trusting anything, checks
every frame's tag against its own count, and closes with the specified code
when the server breaks a rule.

The counters and the session key are plain attributes so that tests can play a
hostile or broken device (`send_frame` sends any bytes).
"""

from __future__ import annotations

import asyncio
import contextlib
import os
from typing import Any

from websockets.asyncio.client import ClientConnection, connect
from websockets.exceptions import ConnectionClosed, InvalidHandshake
from websockets.typing import Subprotocol

from soundbox import crypto
from soundbox.link import wire
from soundbox.link.wire import Close, ProtocolError

DEFAULT_FW = "devsim-0.1.0"
OPEN_TIMEOUT = 10.0
HANDSHAKE_TIMEOUT = 10.0  # the same 10 s the server allows (protocol section 3)
MAX_MESSAGE_BYTES = 65536


class LinkClosed(Exception):
    """The connection ended. `code` is the WebSocket close code, 1006 if there was none."""

    def __init__(self, code: int, detail: str = "") -> None:
        super().__init__(f"link closed with {code} {detail}".strip())
        self.code = code


class ServerNotVerified(LinkClosed):
    """The server's proof was wrong. The device shows "Server not verified"."""


def ws_url(base_url: str) -> str:
    """`http://host:port` or `https://host` to the device-link WebSocket URL."""
    scheme, _, rest = base_url.rstrip("/").partition("://")
    return f"{'wss' if scheme in ('https', 'wss') else 'ws'}://{rest}{wire.PATH}"


class DeviceLink:
    def __init__(
        self,
        url: str,
        device_id: str,
        k_dev: bytes,
        *,
        fw: str = DEFAULT_FW,
        last: int = 0,
        handshake_timeout: float = HANDSHAKE_TIMEOUT,
    ) -> None:
        self.url = url
        self.device_id = device_id
        self.fw = fw
        self.last = last  # the highest reliable message handled so far
        self.handshake_timeout = handshake_timeout
        self.k_s = b""
        self.send_seq = 0
        self.recv_seq = 0
        self.ws: ClientConnection | None = None
        self._k_dev = k_dev

    # --- connecting ----------------------------------------------------------

    async def open(self) -> None:
        """Open the WebSocket only. `handshake` is the next step."""
        try:
            self.ws = await connect(
                self.url,
                subprotocols=[Subprotocol(wire.SUBPROTOCOL)],
                compression=None,
                # Larger than a legal frame, so an oversize one is seen and refused with 4400.
                max_size=MAX_MESSAGE_BYTES,
                ping_interval=20,
                ping_timeout=10,
                open_timeout=OPEN_TIMEOUT,
            )
        except (OSError, InvalidHandshake, TimeoutError) as exc:
            raise LinkClosed(1006, type(exc).__name__) from exc
        if self.ws.subprotocol != wire.SUBPROTOCOL:
            await self.close(Close.MALFORMED)
            raise LinkClosed(Close.MALFORMED, "server did not select upisb.v1")

    async def handshake(self, *, proof: bytes | None = None, nd: bytes | None = None) -> None:
        """Answer the challenge and check the server's proof.

        `proof` and `nd` override the honest values, for tests of the server.
        """
        ns = wire.parse_challenge(await self._recv_text())
        nd = os.urandom(crypto.NONCE_BYTES) if nd is None else nd
        ctx = crypto.handshake_context(self.device_id, ns, nd)
        honest = crypto.device_proof(self._k_dev, ctx)
        given_proof = honest if proof is None else proof
        await self.send_text(
            wire.hello_text(self.device_id, nd, given_proof, self.fw, last=self.last)
        )
        given = wire.parse_welcome(await self._recv_text())
        if not crypto.constant_time_equal(given, crypto.server_proof(self._k_dev, ctx)):
            await self.close(Close.NORMAL)
            raise ServerNotVerified(Close.NORMAL, "wrong server proof")
        self.k_s = crypto.session_key(self._k_dev, ctx)
        self.send_seq = self.recv_seq = 0

    async def connect(self) -> None:
        await self.open()
        try:
            # A server that opens the socket and then says nothing must not hold the device.
            async with asyncio.timeout(self.handshake_timeout):
                await self.handshake()
        except TimeoutError:
            await self.close(Close.HANDSHAKE_TIMEOUT)
            raise LinkClosed(Close.HANDSHAKE_TIMEOUT, "no handshake from the server") from None
        except ProtocolError as exc:
            await self.close(exc.code)
            raise LinkClosed(exc.code, str(exc)) from exc

    # --- authenticated frames ------------------------------------------------

    async def send(self, message: dict[str, Any]) -> None:
        frame = wire.seal(self.k_s, crypto.DIR_DEVICE, self.send_seq, wire.encode(message))
        self.send_seq += 1
        await self.send_frame(frame)

    async def recv(self) -> dict[str, Any]:
        """The next message from the server, checked as a device must check it."""
        frame = await self._recv_any()
        try:
            if isinstance(frame, str):
                raise ProtocolError(Close.MALFORMED, "text frame after the handshake")
            payload = wire.open_frame(self.k_s, crypto.DIR_SERVER, self.recv_seq, frame)
            self.recv_seq += 1
            message = wire.decode(payload)
            wire.check_server_message(message)
        except ProtocolError as exc:
            await self.close(exc.code)
            raise LinkClosed(exc.code, str(exc)) from exc
        return message

    # --- raw access ----------------------------------------------------------

    async def send_frame(self, frame: bytes) -> None:
        await self._send(frame)

    async def send_text(self, text: str) -> None:
        await self._send(text)

    async def wait_closed(self, within: float = 10.0) -> int:
        """Read until the server closes, and return its close code.

        Raises TimeoutError if the connection is still open after `within` seconds.
        """
        async with asyncio.timeout(within):
            while True:
                try:
                    await self._recv_any()
                except LinkClosed as exc:
                    return exc.code

    async def close(self, code: int = Close.NORMAL) -> None:
        if self.ws is not None:
            with contextlib.suppress(ConnectionClosed, OSError):
                await self.ws.close(code=int(code))

    @property
    def is_open(self) -> bool:
        return self.ws is not None and self.ws.close_code is None

    # --- internals -----------------------------------------------------------

    def _socket(self) -> ClientConnection:
        if self.ws is None:
            raise LinkClosed(1006, "not connected")
        return self.ws

    async def _send(self, data: bytes | str) -> None:
        try:
            await self._socket().send(data)
        except ConnectionClosed as exc:
            raise LinkClosed(_code(exc)) from exc

    async def _recv_any(self) -> bytes | str:
        try:
            return await self._socket().recv()
        except ConnectionClosed as exc:
            raise LinkClosed(_code(exc)) from exc

    async def _recv_text(self) -> str:
        data = await self._recv_any()
        if not isinstance(data, str):
            raise ProtocolError(Close.MALFORMED, "binary frame during the handshake")
        return data


def _code(exc: ConnectionClosed) -> int:
    return exc.rcvd.code if exc.rcvd is not None else 1006
