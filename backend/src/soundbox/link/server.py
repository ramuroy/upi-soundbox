"""The server end of the device link: handshake, tagged frames, one session per device.

This follows docs/protocol.md section by section. Two things are delegated to
the WebSocket layer (uvicorn), because ASGI does not show them to the
application: answering the device's pings, and closing a connection that has
gone silent (protocol section 7), which uvicorn does with its own keepalive
pings. `soundbox.server` sets those timers, and `soundbox.transport` makes sure
that a closed connection is really gone.

Nothing here waits longer than `Settings.send_timeout` for a device to take a
message. After that its connection is dropped; it learns the rest when it
connects again.
"""

from __future__ import annotations

import asyncio
import json
import logging
import os
import time
from collections.abc import Callable, Coroutine
from typing import Any, Protocol

from starlette.websockets import WebSocket, WebSocketDisconnect

from soundbox import crypto, log
from soundbox.clock import Clock
from soundbox.config import Settings
from soundbox.link import wire
from soundbox.link.address import client_address, limit_key
from soundbox.link.limiter import FailureLimiter, FrameBudget
from soundbox.link.wire import Close, ProtocolError
from soundbox.sales import ledger
from soundbox.store import Database, queries
from soundbox.store.models import OutboxMessage
from soundbox.store.queries import DeviceSnapshot
from soundbox.transport import ABORT

logger = logging.getLogger(__name__)

_SEND_ERRORS = (WebSocketDisconnect, RuntimeError, OSError)
_STATUS_FIELDS = ("up", "rssi", "heap", "power", "reset", "voice")
_INTERNAL_ERROR = 1011
# Proofs checked at the same time. They share the one database thread with the
# payments, so a flood of `hello` can put only this many reads before a payment.
_PROOFS_AT_ONCE = 4


class DeviceRequests(Protocol):
    """What the link asks of the sales service."""

    async def create_sale(self, device_id: str, ref: str, amount: int) -> None: ...

    async def cancel_sale(self, device_id: str, sale_id: str) -> None: ...

    def ready_message(self, snapshot: DeviceSnapshot) -> dict[str, Any]: ...


class Session:
    """One authenticated connection. Dropped, with its session key, when it closes."""

    def __init__(self, ws: WebSocket, hello: wire.Hello, k_s: bytes, settings: Settings) -> None:
        self.device_id = hello.device_id
        self.fw = hello.fw
        self.last = hello.last
        self.closed = False
        self.recv_seq = 0
        self.highest_sent_msg = 0
        # Held for every send, so frames leave in counter order, and held from
        # registration until `ready` is out, so nothing overtakes `ready`.
        self.gate = asyncio.Lock()
        self._ws = ws
        self._k_s = k_s
        self._send_seq = 0
        self._send_timeout = settings.send_timeout
        self._repeat_gap = settings.repeat_answer_gap
        self._asked: dict[str, float] = {}

    def is_repeat(self, question: str, now: float) -> bool:
        """True if the device asked exactly this less than a second ago."""
        self._asked = {q: at for q, at in self._asked.items() if now - at < self._repeat_gap}
        if question in self._asked:
            return True
        self._asked[question] = now
        return False

    async def receive(self) -> dict[str, Any]:
        return await self._ws.receive()

    def open_frame(self, frame: bytes) -> bytes:
        """Check a received frame against our own count, then count it."""
        payload = wire.open_frame(self._k_s, crypto.DIR_DEVICE, self.recv_seq, frame)
        self.recv_seq += 1
        return payload

    async def send(self, message: dict[str, Any]) -> bool:
        """Tag and send one message. The caller holds `gate`. False if the link is gone.

        A device that does not take the message in time is cut off. Its endpoint
        then sees the end of the connection and forgets the session.
        """
        if self.closed:
            return False
        frame = wire.seal(self._k_s, crypto.DIR_SERVER, self._send_seq, wire.encode(message))
        self._send_seq += 1
        try:
            async with asyncio.timeout(self._send_timeout):
                await self._ws.send_bytes(frame)
        except TimeoutError:
            log.warning(logger, "link.not_reading", device=self.device_id)
            self.closed = True
            _abort(self._ws)
            return False
        except _SEND_ERRORS:
            self.closed = True
            return False
        return True

    async def close(self, code: int) -> None:
        if self.closed:
            return
        self.closed = True
        await _close(self._ws, code, self._send_timeout)


def _abort(ws: WebSocket) -> None:
    """End the connection now, without waiting for the peer to take what was sent."""
    ws.scope["extensions"][ABORT]()


async def _close(ws: WebSocket, code: int, within: float) -> None:
    try:
        async with asyncio.timeout(within):
            await ws.close(code=int(code))
    except TimeoutError:
        _abort(ws)
    except _SEND_ERRORS:
        pass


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
        self._waiting: dict[WebSocket, str] = {}  # no `hello` yet, and from where; oldest first
        self._proofs = asyncio.Semaphore(_PROOFS_AT_ONCE)
        self._tasks: set[asyncio.Task[Any]] = set()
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

    def send_soon(self, device_id: str, message: dict[str, Any]) -> None:
        """`send` for a caller that must not wait for a device."""
        self._start_task(self.send(device_id, message))

    def flush_soon(self, device_id: str) -> None:
        """`flush` for a caller that must not wait for a device."""
        self._start_task(self.flush(device_id))

    def drop(self, device_id: str) -> None:
        """End the session of a device that may no longer have one."""
        session = self._sessions.get(device_id)
        if session is not None and not session.closed:
            log.info(logger, "link.dropped", device=device_id)
            self._start_task(session.close(Close.REFUSED))

    async def close_all(self, code: int) -> None:
        """Close every session, all at once, and give up on what was still to be sent."""
        await asyncio.gather(*(s.close(code) for s in list(self._sessions.values())))
        for task in self._tasks:
            task.cancel()
        await asyncio.gather(*self._tasks, return_exceptions=True)

    def _start_task(self, work: Coroutine[Any, Any, Any]) -> None:
        task = asyncio.create_task(work)
        self._tasks.add(task)  # the event loop alone would not keep it alive
        task.add_done_callback(self._task_done)

    def _task_done(self, task: asyncio.Task[Any]) -> None:
        self._tasks.discard(task)
        if not task.cancelled() and task.exception() is not None:
            log.error(logger, "link.task_failed", error=repr(task.exception()))

    async def _flush_locked(self, session: Session) -> None:
        pending = await self._db.run(
            queries.unacked_outbox, session.device_id, session.highest_sent_msg
        )
        await self._send_reliable(session, pending)

    async def _send_reliable(self, session: Session, items: list[OutboxMessage]) -> None:
        for item in items:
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
            message["age"] = max(0, self._clock.now() - item.paid_at)
            if payer is not None:
                message["payer"] = payer
        return message

    # --- the endpoint --------------------------------------------------------

    async def endpoint(self, ws: WebSocket) -> None:
        if wire.SUBPROTOCOL not in ws.scope.get("subprotocols", []):
            # Closing before accepting refuses the upgrade (HTTP 403).
            await self._close(ws, Close.MALFORMED)
            return
        await ws.accept(subprotocol=wire.SUBPROTOCOL)
        opened = self._monotonic()
        peer = ws.client.host if ws.client else "unknown"
        address = client_address(peer, ws.scope["headers"], self._settings.trusted_proxies)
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

    async def _close(self, ws: WebSocket, code: int) -> None:
        await _close(ws, code, self._settings.send_timeout)

    # --- handshake (protocol section 3) --------------------------------------

    async def _handshake(self, ws: WebSocket, address: str, opened: float) -> Session | None:
        """Let a device in that proves it has its key. A correct proof is never refused.

        So the limits on failures only choose the answer to a failure. If they
        could shut out an address or a device ID, anyone behind the same address,
        or able to read the ID on a case label, could shut out a shop.
        """
        ns = os.urandom(crypto.NONCE_BYTES)
        try:
            hello = await self._read_hello(ws, address, ns, opened)
        except ProtocolError as exc:
            await self._fail_handshake(ws, address, None, exc.code)
            return None
        if hello is None:
            return None
        hello_at = self._monotonic()
        ctx = crypto.handshake_context(hello.device_id, ns, hello.nd)
        async with self._proofs:
            k_dev = await self._check_proof(hello, ctx)
        if k_dev is None:
            delay = hello_at + self._settings.handshake_fail_delay - self._monotonic()
            await asyncio.sleep(max(0.0, delay))
            await self._fail_handshake(ws, address, hello.device_id, Close.REFUSED)
            return None
        try:
            async with asyncio.timeout(self._settings.send_timeout):
                await ws.send_text(wire.welcome_text(crypto.server_proof(k_dev, ctx)))
        except TimeoutError:
            _abort(ws)
            return None
        except _SEND_ERRORS:
            return None
        log.info(logger, "link.connected", device=hello.device_id, addr=address, fw=hello.fw)
        return Session(ws, hello, crypto.session_key(k_dev, ctx), self._settings)

    async def _read_hello(
        self, ws: WebSocket, address: str, ns: bytes, opened: float
    ) -> wire.Hello | None:
        """Send `challenge` and read `hello`. None if the peer went away first."""
        self._make_room(address)
        self._waiting[ws] = limit_key(address)
        try:
            remaining = opened + self._settings.handshake_timeout - self._monotonic()
            async with asyncio.timeout(max(0.0, remaining)):
                await ws.send_text(wire.challenge_text(ns))
                message = await ws.receive()
        except TimeoutError:
            raise ProtocolError(Close.HANDSHAKE_TIMEOUT, "handshake timeout") from None
        except _SEND_ERRORS:
            return None
        finally:
            self._waiting.pop(ws, None)
        if message["type"] == "websocket.disconnect":
            return None
        text = message.get("text")
        if text is None:
            raise ProtocolError(Close.MALFORMED, "binary frame before the handshake")
        return wire.parse_hello(text)

    def _make_room(self, address: str) -> None:
        """Before one more connection waits for its `hello`: drop the oldest if there are too many.

        A device answers within a second or two, so the oldest is hardly ever one.
        """
        key = limit_key(address)
        same = [ws for ws, waiting_key in self._waiting.items() if waiting_key == key]
        if len(same) >= self._settings.max_waiting_per_address:
            oldest = same[0]
        elif len(self._waiting) >= self._settings.max_waiting_handshakes:
            oldest = next(iter(self._waiting))
        else:
            return
        log.warning(logger, "link.too_many_waiting", addr=self._waiting.pop(oldest))
        _abort(oldest)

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

    async def _fail_handshake(
        self, ws: WebSocket, address: str, device_id: str | None, code: Close
    ) -> None:
        """Count a failed handshake and close it: with `code`, or with 4429 when over a limit.

        Unknown, disabled and wrong proof all come here after the same delay and
        with the same code, so the answer does not say which it was.
        """
        key = limit_key(address)
        over_limit = self._address_failures.blocked(key)
        self._address_failures.record(key)
        if device_id is not None:
            over_limit = self._device_failures.blocked(device_id) or over_limit
            self._device_failures.record(device_id)
        answer = Close.RATE_LIMITED if over_limit else code
        log.warning(logger, "link.handshake_failed", addr=address, code=int(answer))
        await self._close(ws, answer)

    # --- an established session ----------------------------------------------

    async def _start(self, session: Session) -> None:
        """Replace any older session, re-send unacknowledged messages, then say `ready`."""
        requests = self._require_requests()
        device_id = session.device_id
        await self._db.run(queries.mark_device_seen, device_id, session.fw, self._clock.now())
        async with session.gate:
            self._register(session)
            await self._continue_above(session)
            snapshot = await self._db.run(queries.device_snapshot, device_id)
            if snapshot is None:
                raise RuntimeError("a connected device has no database row")
            await self._send_reliable(session, snapshot.waiting)
            await session.send(requests.ready_message(snapshot))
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

    def _register(self, session: Session) -> None:
        older = self._sessions.get(session.device_id)
        self._sessions[session.device_id] = session
        if older is not None:
            log.info(logger, "link.replaced", device=session.device_id)
            # Not waited for: the older connection is often the one that hangs.
            self._start_task(older.close(Close.REPLACED))

    async def _continue_above(self, session: Session) -> None:
        """See that the next number is above the last one the device has handled.

        `last` is used for nothing else. It is not part of the proof.
        """
        clash = await self._db.run(
            ledger.continue_above, device_id=session.device_id, last=session.last
        )
        if clash is None:
            return
        log.event(
            logger,
            logging.WARNING if clash.followed else logging.ERROR,
            "link.numbers_behind",
            device=session.device_id,
            last=session.last,
            next=clash.next_msg,
            waiting=clash.waiting,
            followed=clash.followed,
            hint="this database is older than the device: was a backup restored, and is the "
            "clock right? The device will not announce the messages that are waiting",
        )

    def _forget(self, session: Session) -> None:
        if self._sessions.get(session.device_id) is session:
            del self._sessions[session.device_id]
            log.info(logger, "link.disconnected", device=session.device_id)

    async def _read_loop(self, session: Session) -> None:
        budget = FrameBudget(
            burst=self._settings.frame_burst,
            rate=self._settings.frame_rate,
            monotonic=self._monotonic,
        )
        while True:
            # Too many frames are not an error: they are read more slowly, and the
            # sender's own connection fills up.
            await asyncio.sleep(budget.take())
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
            if not session.is_repeat(f"create {request['ref']}", self._monotonic()):
                await requests.create_sale(device_id, request["ref"], request["amount"])
        elif kind == "sale.cancel":
            if not session.is_repeat(f"cancel {request['sale']}", self._monotonic()):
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
        stored = await self._db.run(
            queries.insert_ota_result,
            device_id=device_id,
            version=request["version"],
            ok=request["ok"],
            detail=request["detail"],
            now=now,
        )
        log.info(logger, "ota.result", device=device_id, ok=request["ok"], stored=stored)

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
