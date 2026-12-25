"""The server end of the device link: handshake, tagged frames, one session per device.

This follows docs/protocol.md section by section. Two things are delegated to
the WebSocket layer (uvicorn), because ASGI does not show them to the
application: answering the device's pings, and closing a connection that has
gone silent (protocol section 7), which uvicorn does with its own keepalive
pings. `soundbox.server` sets those timers.
"""

from __future__ import annotations

import asyncio
import contextlib
import json
import logging
import os
import time
from collections.abc import Callable
from typing import Any, Protocol

from starlette.websockets import WebSocket, WebSocketDisconnect

from soundbox import crypto, log
from soundbox.clock import Clock
from soundbox.config import Settings
from soundbox.link import wire
from soundbox.link.limiter import FailureLimiter
from soundbox.link.wire import Close, ProtocolError
from soundbox.store import Database, queries
from soundbox.store.models import OutboxMessage

logger = logging.getLogger(__name__)

_SEND_ERRORS = (WebSocketDisconnect, RuntimeError, OSError)
_STATUS_FIELDS = ("up", "rssi", "heap", "power", "reset", "voice")
_INTERNAL_ERROR = 1011


class DeviceRequests(Protocol):
    """What the link asks of the sales service."""

    async def create_sale(self, device_id: str, ref: str, amount: int) -> None: ...

    async def cancel_sale(self, device_id: str, sale_id: str) -> None: ...

    async def ready_message(self, device_id: str) -> dict[str, Any]: ...


class Session:
    """One authenticated connection. Dropped, with its session key, when it closes."""

    def __init__(self, ws: WebSocket, device_id: str, k_s: bytes, fw: str) -> None:
        self.device_id = device_id
        self.fw = fw
        self.closed = False
        self.recv_seq = 0
        self.highest_sent_msg = 0
        # Held for every send, so frames leave in counter order, and held from
        # registration until `ready` is out, so nothing overtakes `ready`.
        self.gate = asyncio.Lock()
        self._ws = ws
        self._k_s = k_s
        self._send_seq = 0

    async def receive(self) -> dict[str, Any]:
        return await self._ws.receive()

    def open_frame(self, frame: bytes) -> bytes:
        """Check a received frame against our own count, then count it."""
        payload = wire.open_frame(self._k_s, crypto.DIR_DEVICE, self.recv_seq, frame)
        self.recv_seq += 1
        return payload

    async def send(self, message: dict[str, Any]) -> bool:
        """Tag and send one message. The caller holds `gate`. False if the link is gone."""
        if self.closed:
            return False
        frame = wire.seal(self._k_s, crypto.DIR_SERVER, self._send_seq, wire.encode(message))
        self._send_seq += 1
        try:
            await self._ws.send_bytes(frame)
        except _SEND_ERRORS:
            self.closed = True
            return False
        return True

    async def close(self, code: int) -> None:
        if self.closed:
            return
        self.closed = True
        await _close(self._ws, code)


async def _close(ws: WebSocket, code: int) -> None:
    with contextlib.suppress(*_SEND_ERRORS):
        await ws.close(code=int(code))


class DeviceHub:
    """Owns the WebSocket endpoint and every live session."""

    def __init__(
        self,
        *,
        db: Database,
        vault: crypto.KeyVault,
        clock: Clock,
        settings: Settings,
        monotonic: Callable[[], float] = time.monotonic,
    ) -> None:
        self._db = db
        self._vault = vault
        self._clock = clock
        self._settings = settings
        self._monotonic = monotonic
        self._requests: DeviceRequests | None = None
        self._sessions: dict[str, Session] = {}
        # Unknown devices are checked against this key, so they cost the same work.
        self._decoy_key = os.urandom(crypto.KEY_BYTES)
        self._address_failures = FailureLimiter(
            limit=settings.address_fail_limit, window=settings.fail_window, monotonic=monotonic
        )
        self._device_failures = FailureLimiter(
            limit=settings.device_fail_limit, window=settings.fail_window, monotonic=monotonic
        )

    def attach(self, requests: DeviceRequests) -> None:
        self._requests = requests

    def is_connected(self, device_id: str) -> bool:
        return device_id in self._sessions

    # --- sending to devices --------------------------------------------------

    async def send(self, device_id: str, message: dict[str, Any]) -> bool:
        """Send an ordinary (not reliable) message to the device's current session."""
        for _ in range(2):  # a second try if the session was replaced while we waited
            session = self._sessions.get(device_id)
            if session is None:
                return False
            async with session.gate:
                if await session.send(message):
                    return True
        return False

    async def flush(self, device_id: str) -> None:
        """Send the device every reliable message it has not been sent on this connection."""
        session = self._sessions.get(device_id)
        if session is None:
            return
        async with session.gate:
            await self._flush_locked(session)

    async def resend(self, device_id: str, item: OutboxMessage) -> bool:
        """Send one reliable message again, under its old number."""
        session = self._sessions.get(device_id)
        if session is None:
            return False
        async with session.gate:
            already_sent = item.msg <= session.highest_sent_msg
            # Older unsent messages go first, so numbers reach the device in order.
            await self._flush_locked(session)
            if already_sent:
                return await session.send(self._reliable_message(item))
            return item.msg <= session.highest_sent_msg

    async def close_all(self, code: int) -> None:
        for session in list(self._sessions.values()):
            await session.close(code)

    async def _flush_locked(self, session: Session) -> None:
        pending = await self._db.run(
            queries.unacked_outbox, session.device_id, session.highest_sent_msg
        )
        for item in pending:
            if not await session.send(self._reliable_message(item)):
                return
            session.highest_sent_msg = item.msg

    def _reliable_message(self, item: OutboxMessage) -> dict[str, Any]:
        """The stored message plus what is only known when it is sent: `msg` and `age`."""
        body: dict[str, Any] = json.loads(item.payload)
        message = {"t": body.pop("t"), "msg": item.msg}
        payer = body.pop("payer", None)
        message.update(body)
        if message["t"] == "sale.paid":
            message["age"] = max(0, self._clock.now() - item.created_at)
            if payer is not None:
                message["payer"] = payer
        return message

    # --- the endpoint --------------------------------------------------------

    async def endpoint(self, ws: WebSocket) -> None:
        if wire.SUBPROTOCOL not in ws.scope.get("subprotocols", []):
            # Closing before accepting refuses the upgrade (HTTP 403).
            await _close(ws, Close.MALFORMED)
            return
        await ws.accept(subprotocol=wire.SUBPROTOCOL)
        opened = self._monotonic()
        address = ws.client.host if ws.client else "unknown"
        session = await self._handshake(ws, address, opened)
        if session is None:
            return
        try:
            await self._start(session)
            await self._read_loop(session)
        except Exception:
            logger.exception("link.session_error", extra={"soundbox_fields": {}})
            await session.close(_INTERNAL_ERROR)
        finally:
            session.closed = True
            self._forget(session)

    # --- handshake (protocol section 3) --------------------------------------

    async def _handshake(self, ws: WebSocket, address: str, opened: float) -> Session | None:
        if self._address_failures.blocked(address):
            log.warning(logger, "link.rate_limited", addr=address)
            await _close(ws, Close.RATE_LIMITED)
            return None
        ns = os.urandom(crypto.NONCE_BYTES)
        try:
            hello = await self._read_hello(ws, ns, opened)
        except ProtocolError as exc:
            self._address_failures.record(address)
            log.warning(logger, "link.handshake_failed", addr=address, code=int(exc.code))
            await _close(ws, exc.code)
            return None
        if hello is None:
            return None
        hello_at = self._monotonic()
        ctx = crypto.handshake_context(hello.device_id, ns, hello.nd)
        k_dev = await self._check_proof(hello, ctx)
        if k_dev is None:
            await self._refuse_device(ws, address, hello.device_id, hello_at)
            return None
        try:
            await ws.send_text(wire.welcome_text(crypto.server_proof(k_dev, ctx)))
        except _SEND_ERRORS:
            return None
        log.info(logger, "link.connected", device=hello.device_id, addr=address, fw=hello.fw)
        return Session(ws, hello.device_id, crypto.session_key(k_dev, ctx), hello.fw)

    async def _read_hello(self, ws: WebSocket, ns: bytes, opened: float) -> wire.Hello | None:
        """Send `challenge` and read `hello`. None if the peer went away first."""
        try:
            await ws.send_text(wire.challenge_text(ns))
            remaining = opened + self._settings.handshake_timeout - self._monotonic()
            async with asyncio.timeout(max(0.0, remaining)):
                message = await ws.receive()
        except TimeoutError:
            raise ProtocolError(Close.HANDSHAKE_TIMEOUT, "handshake timeout") from None
        except _SEND_ERRORS:
            return None
        if message["type"] == "websocket.disconnect":
            return None
        text = message.get("text")
        if text is None:
            raise ProtocolError(Close.MALFORMED, "binary frame before the handshake")
        return wire.parse_hello(text)

    async def _check_proof(self, hello: wire.Hello, ctx: bytes) -> bytes | None:
        """The device key if the device is known, enabled and proved it holds the key."""
        device = await self._db.run(queries.get_device, hello.device_id)
        k_dev, reason = self._decoy_key, "unknown device"
        if device is not None:
            try:
                k_dev, reason = self._vault.unwrap(device.id, device.key_enc), ""
            except crypto.KeyVaultError:
                reason = "stored key does not decrypt"
        proof_ok = crypto.constant_time_equal(crypto.device_proof(k_dev, ctx), hello.proof)
        if not reason and not proof_ok:
            reason = "wrong proof"
        if not reason and device is not None and not device.enabled:
            reason = "device disabled"
        if reason:
            # The reason is for the operator only; the device sees one answer for all.
            log.warning(logger, "link.refused", device=hello.device_id, reason=reason)
            return None
        return k_dev

    async def _refuse_device(
        self, ws: WebSocket, address: str, device_id: str, hello_at: float
    ) -> None:
        """Unknown, disabled and wrong proof: one delay and one close code for all three.

        The device ID is only known once `hello` is read, so the per-device limit
        applies here: past it, failed attempts are told to back off (4429). A
        correct proof is never refused for it, or anyone who can read the ID on
        a case label could lock that device out.
        """
        over_limit = self._device_failures.blocked(device_id)
        self._address_failures.record(address)
        self._device_failures.record(device_id)
        delay = hello_at + self._settings.handshake_fail_delay - self._monotonic()
        await asyncio.sleep(max(0.0, delay))
        await _close(ws, Close.RATE_LIMITED if over_limit else Close.REFUSED)

    # --- an established session ----------------------------------------------

    async def _start(self, session: Session) -> None:
        """Replace any older session, re-send unacknowledged messages, then say `ready`."""
        requests = self._require_requests()
        now = self._clock.now()
        await self._db.run(queries.mark_device_seen, session.device_id, session.fw, now)
        async with session.gate:
            await self._register(session)
            await self._flush_locked(session)
            await session.send(await requests.ready_message(session.device_id))
            offer = await self._db.run(queries.get_firmware_offer)
            if offer is not None and offer.version != session.fw:
                await session.send(
                    {
                        "t": "ota.offer",
                        "version": offer.version,
                        "url": offer.url,
                        "sha256": offer.sha256,
                        "size": offer.size,
                    }
                )

    async def _register(self, session: Session) -> None:
        older = self._sessions.get(session.device_id)
        self._sessions[session.device_id] = session
        if older is not None:
            log.info(logger, "link.replaced", device=session.device_id)
            await older.close(Close.REPLACED)

    def _forget(self, session: Session) -> None:
        if self._sessions.get(session.device_id) is session:
            del self._sessions[session.device_id]
            log.info(logger, "link.disconnected", device=session.device_id)

    async def _read_loop(self, session: Session) -> None:
        while True:
            message = await session.receive()
            if session.closed or message["type"] == "websocket.disconnect":
                return
            try:
                request = _open_request(session, message)
            except ProtocolError as exc:
                log.warning(
                    logger,
                    "link.protocol_error",
                    device=session.device_id,
                    code=int(exc.code),
                    detail=str(exc),
                )
                await session.close(exc.code)
                return
            await self._dispatch(session, request)

    async def _dispatch(self, session: Session, request: dict[str, Any]) -> None:
        requests = self._require_requests()
        device_id, kind, now = session.device_id, request["t"], self._clock.now()
        if kind == "sale.create":
            await requests.create_sale(device_id, request["ref"], request["amount"])
        elif kind == "sale.cancel":
            await requests.cancel_sale(device_id, request["sale"])
        elif kind == "ack" and request["msg"] <= session.highest_sent_msg:
            # An ack for a number this connection was never sent is ignored.
            await self._db.run(queries.ack_outbox, device_id, request["msg"], now)
        elif kind == "status":
            status = json.dumps({name: request[name] for name in _STATUS_FIELDS})
            await self._db.run(queries.save_device_status, device_id, status, now)
        elif kind == "ota.result":
            await self._record_ota_result(device_id, request, now)

    async def _record_ota_result(self, device_id: str, request: dict[str, Any], now: int) -> None:
        await self._db.run(
            queries.insert_ota_result,
            device_id=device_id,
            version=request["version"][: wire.FW_MAX_CHARS],
            ok=request["ok"],
            detail=request["detail"],
            now=now,
        )
        log.info(logger, "ota.result", device=device_id, ok=request["ok"])

    def _require_requests(self) -> DeviceRequests:
        if self._requests is None:
            raise RuntimeError("DeviceHub.attach was not called")
        return self._requests


def _open_request(session: Session, message: dict[str, Any]) -> dict[str, Any]:
    frame = message.get("bytes")
    if frame is None:
        raise ProtocolError(Close.MALFORMED, "text frame after the handshake")
    request = wire.decode(session.open_frame(frame))
    wire.check_device_message(request)
    return request
