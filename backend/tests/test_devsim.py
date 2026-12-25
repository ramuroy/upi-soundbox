"""The device's side of the rules, tested against a fake backend the test controls.

The fake backend is whatever an attacker in the network path could be: a server
that does not hold the device key, or one that passed the handshake and then
sends forged, replayed or contradictory frames. In every case the device must
announce nothing it was not told by an authenticated `sale.paid` (G1, G6).
"""

from __future__ import annotations

import asyncio
import contextlib
import json
import os
import random
from collections.abc import AsyncIterator
from typing import Any

import pytest
from websockets.asyncio.server import ServerConnection, serve
from websockets.exceptions import ConnectionClosed
from websockets.typing import Subprotocol

from soundbox import crypto
from soundbox.devsim import (
    DeviceLink,
    DeviceMemory,
    LinkClosed,
    Screen,
    ServerNotVerified,
    SimDevice,
)
from soundbox.devsim.device import reconnect_delay
from soundbox.devsim.speech import amount_in_words, number_in_words, rupees
from soundbox.devsim.terminal import gateway_reference, parse_amount, qr_text
from soundbox.link import wire

DEVICE_ID = "0123456789abcdef"
K_DEV = bytes(range(32))  # the key from the protocol's test vectors
SALE = "s_01TESTSALE0000000000000000"
CFG = {"payee": "Test Kirana", "min": 100, "max": 10_000_000, "ttl": 300, "lang": "en"}


class FakeBackend:
    """A WebSocket server that speaks as much of the protocol as a test tells it to."""

    def __init__(self, *, key: bytes | None = K_DEV, ns: str | None = None) -> None:
        self.key = key  # None: this server does not know the device key
        self.ns_text = ns
        self.url = ""
        self.k_s = b""
        self.send_seq = 0
        self.recv_seq = 0
        self.conn: ServerConnection | None = None
        self.connected = asyncio.Event()
        self.closed = asyncio.Event()
        self.close_code: int | None = None
        self.from_device: asyncio.Queue[dict[str, Any]] = asyncio.Queue()

    async def _handler(self, conn: ServerConnection) -> None:
        self.conn = conn
        try:
            await self._handshake(conn)
            self.connected.set()
            async for frame in conn:
                assert isinstance(frame, bytes)
                payload = wire.open_frame(self.k_s, crypto.DIR_DEVICE, self.recv_seq, frame)
                self.recv_seq += 1
                self.from_device.put_nowait(json.loads(payload))
        except ConnectionClosed:
            pass
        finally:
            self.close_code = conn.close_code
            self.closed.set()

    async def _handshake(self, conn: ServerConnection) -> None:
        ns = os.urandom(16)
        ns_text = ns.hex() if self.ns_text is None else self.ns_text
        await conn.send(json.dumps({"t": "challenge", "ns": ns_text}))
        hello = wire.parse_hello(str(await conn.recv()))
        ctx = crypto.handshake_context(hello.device_id, ns, hello.nd)
        key = self.key if self.key is not None else os.urandom(32)
        await conn.send(wire.welcome_text(crypto.server_proof(key, ctx)))
        self.k_s = crypto.session_key(key, ctx)
        self.send_seq = self.recv_seq = 0

    def frame(self, message: dict[str, Any]) -> bytes:
        payload = json.dumps(message, separators=(",", ":")).encode()
        frame = wire.seal(self.k_s, crypto.DIR_SERVER, self.send_seq, payload)
        self.send_seq += 1
        return frame

    async def send(self, message: dict[str, Any]) -> None:
        assert self.conn is not None
        await self.conn.send(self.frame(message))

    async def send_raw(self, data: bytes | str) -> None:
        assert self.conn is not None
        await self.conn.send(data)

    async def ready(self, sale: dict[str, Any] | None = None) -> None:
        await self.send({"t": "ready", "time": 1_800_000_000, "cfg": CFG, "sale": sale})

    async def next_from_device(self, kind: str) -> dict[str, Any]:
        async with asyncio.timeout(5):
            while True:
                message = await self.from_device.get()
                if message["t"] == kind:
                    return message

    async def wait_closed(self) -> int:
        async with asyncio.timeout(5):
            await self.closed.wait()
        return self.close_code or 1006


@contextlib.asynccontextmanager
async def fake_backend(**options: Any) -> AsyncIterator[FakeBackend]:
    backend = FakeBackend(**options)
    server = await serve(
        backend._handler,
        "127.0.0.1",
        0,
        subprotocols=[Subprotocol(wire.SUBPROTOCOL)],
        compression=None,
        max_size=1 << 20,
    )
    port = next(iter(server.sockets)).getsockname()[1]
    backend.url = f"ws://127.0.0.1:{port}{wire.PATH}"
    try:
        yield backend
    finally:
        server.close()
        await server.wait_closed()


def _device(backend: FakeBackend, **options: Any) -> SimDevice:
    return SimDevice(url=backend.url, device_id=DEVICE_ID, k_dev=K_DEV, **options)


async def _showing(backend: FakeBackend, device: SimDevice, amount: int = 12550) -> str:
    """Connect, request a sale and have the fake backend answer with a QR. Returns the ref."""
    await device.connect()
    await backend.connected.wait()
    await backend.ready()
    await device.wait_ready()
    ref = await device.request_sale(amount)
    await backend.next_from_device("sale.create")
    await backend.send(_qr(ref, amount))
    await device.wait_state(Screen.SHOWING)
    return ref


def _qr(ref: str, amount: int) -> dict[str, Any]:
    upi = f"upi://pay?pa=mock@upisb.invalid&tr=MQTEST&am={amount // 100}.{amount % 100:02d}"
    return {"t": "sale.qr", "ref": ref, "sale": SALE, "amount": amount, "upi": upi, "ttl": 300}


def _paid(ref: str, amount: int, msg: int = 1, **changes: Any) -> dict[str, Any]:
    paid = {"t": "sale.paid", "msg": msg, "sale": SALE, "ref": ref, "amount": amount}
    return {**paid, "late": False, "age": 0, **changes}


# --- the server must prove itself --------------------------------------------


async def test_server_without_the_device_key_is_not_trusted() -> None:
    async with fake_backend(key=None) as backend:
        device = _device(backend)
        with pytest.raises(ServerNotVerified):
            await device.connect()
        assert device.notice == "Server not verified"
        assert not device.online
        assert device.announcements == []
        await backend.wait_closed()


async def test_frames_from_an_unverified_server_are_never_read() -> None:
    """Whatever a rogue server sends after its wrong proof, the device has already hung up."""
    async with fake_backend(key=None) as backend:
        device = _device(backend)
        with pytest.raises(ServerNotVerified):
            await device.connect()
        with contextlib.suppress(ConnectionClosed):
            await backend.send(_paid("00112233aabbccdd", 12550))
        await asyncio.sleep(0.1)
        assert device.announcements == []
        assert device.received == []
        assert device.state is Screen.IDLE


@pytest.mark.parametrize("ns", ["a0" * 15, "a0" * 17, "A0" * 16, "zz" * 16, ""])
async def test_challenge_with_a_bad_nonce_is_rejected(ns: str) -> None:
    async with fake_backend(ns=ns) as backend:
        device = _device(backend)
        with pytest.raises(LinkClosed) as caught:
            await device.connect()
        assert caught.value.code == 4400
        assert await backend.wait_closed() == 4400


async def test_device_closes_if_the_server_does_not_select_the_subprotocol() -> None:
    async def handler(conn: ServerConnection) -> None:
        with contextlib.suppress(ConnectionClosed):
            await conn.recv()

    server = await serve(handler, "127.0.0.1", 0)
    port = next(iter(server.sockets)).getsockname()[1]
    device = SimDevice(url=f"ws://127.0.0.1:{port}{wire.PATH}", device_id=DEVICE_ID, k_dev=K_DEV)
    try:
        with pytest.raises(LinkClosed):
            await device.connect()
        assert not device.online
    finally:
        server.close()
        await server.wait_closed()


async def test_device_gives_up_on_a_server_that_never_finishes_the_handshake() -> None:
    """A rogue server that sends a challenge and then nothing cannot hold the device for ever."""

    async def handler(conn: ServerConnection) -> None:
        await conn.send(json.dumps({"t": "challenge", "ns": "a0" * 16}))
        with contextlib.suppress(ConnectionClosed):
            await conn.recv()  # the hello
            await conn.recv()  # ... and then silence, until the device hangs up

    server = await serve(handler, "127.0.0.1", 0, subprotocols=[Subprotocol(wire.SUBPROTOCOL)])
    port = next(iter(server.sockets)).getsockname()[1]
    url = f"ws://127.0.0.1:{port}{wire.PATH}"
    link = DeviceLink(url, DEVICE_ID, K_DEV, handshake_timeout=0.3)
    try:
        with pytest.raises(LinkClosed) as caught:
            await link.connect()
        assert caught.value.code == 4408
        assert link.k_s == b""  # no session key was ever derived
        assert reconnect_delay(0, caught.value.code, 0.0) == 1  # ordinary back-off
    finally:
        server.close()
        await server.wait_closed()


async def test_device_and_real_proof_formulas_agree() -> None:
    """The fake backend derives the same session key, so the two sides can talk."""
    async with fake_backend() as backend:
        device = _device(backend)
        ref = await _showing(backend, device)
        assert device.link is not None
        assert device.link.k_s == backend.k_s
        assert device.sale is not None
        assert device.sale.ref == ref
        await device.disconnect()


# --- frames from the server --------------------------------------------------


async def test_forged_sale_paid_with_a_wrong_tag_announces_nothing() -> None:
    async with fake_backend() as backend:
        device = _device(backend)
        ref = await _showing(backend, device)
        forged = os.urandom(32) + json.dumps(_paid(ref, 12550)).encode()
        await backend.send_raw(forged)
        assert await backend.wait_closed() == 4403
        assert device.announcements == []
        assert device.state is Screen.SHOWING  # no verdict either way
        assert device.close_code == 4403


async def test_sale_paid_as_a_text_frame_announces_nothing() -> None:
    async with fake_backend() as backend:
        device = _device(backend)
        ref = await _showing(backend, device)
        await backend.send_raw(json.dumps(_paid(ref, 12550)))
        assert await backend.wait_closed() == 4400
        assert device.announcements == []
        assert device.state is Screen.SHOWING


async def test_replayed_sale_paid_frame_is_refused() -> None:
    async with fake_backend() as backend:
        device = _device(backend)
        ref = await _showing(backend, device)
        frame = backend.frame(_paid(ref, 12550))
        await backend.send_raw(frame)
        await device.wait_state(Screen.PAID)
        await backend.send_raw(frame)
        assert await backend.wait_closed() == 4403
        assert len(device.announcements) == 1


async def test_frame_tagged_as_device_to_server_is_refused() -> None:
    """A device's own frame reflected back at it has the wrong direction byte."""
    async with fake_backend() as backend:
        device = _device(backend)
        ref = await _showing(backend, device)
        payload = json.dumps(_paid(ref, 12550)).encode()
        reflected = wire.seal(backend.k_s, crypto.DIR_DEVICE, backend.send_seq, payload)
        await backend.send_raw(reflected)
        assert await backend.wait_closed() == 4403
        assert device.announcements == []


async def test_oversize_frame_from_the_server_is_refused() -> None:
    async with fake_backend() as backend:
        device = _device(backend)
        await _showing(backend, device)
        payload = b'{"t":"x","pad":"' + b"a" * 4096 + b'"}'
        await backend.send_raw(wire.seal(backend.k_s, crypto.DIR_SERVER, backend.send_seq, payload))
        assert await backend.wait_closed() == 4400


@pytest.mark.parametrize(
    "change",
    [{"amount": "12550"}, {"amount": 125.5}, {"late": "no"}, {"msg": 0}, {"age": None}],
)
async def test_malformed_sale_paid_closes_the_link_and_announces_nothing(
    change: dict[str, Any],
) -> None:
    async with fake_backend() as backend:
        device = _device(backend)
        ref = await _showing(backend, device)
        await backend.send({**_paid(ref, 12550), **change})
        assert await backend.wait_closed() == 4400
        assert device.announcements == []
        assert device.memory.last_msg == 0


async def test_unknown_message_type_from_the_server_is_ignored() -> None:
    async with fake_backend() as backend:
        device = _device(backend)
        ref = await _showing(backend, device)
        await backend.send({"t": "promo.banner", "text": "hello"})
        await backend.send(_paid(ref, 12550))
        await device.wait_state(Screen.PAID)  # the link survived the unknown message
        await device.disconnect()


# --- the amount must match ---------------------------------------------------


async def test_sale_qr_for_another_amount_is_an_error() -> None:
    async with fake_backend() as backend:
        device = _device(backend)
        await device.connect()
        await backend.ready()
        await device.wait_ready()
        ref = await device.request_sale(12550)
        await backend.send(_qr(ref, 99900))
        await device.wait_state(Screen.ERROR)
        assert device.text == "Amount mismatch"
        assert device.sale is None  # the wrong QR is never drawn
        await device.disconnect()


async def test_sale_paid_for_another_amount_is_an_error_and_is_not_announced() -> None:
    async with fake_backend() as backend:
        device = _device(backend)
        ref = await _showing(backend, device, 12550)
        await backend.send(_paid(ref, 99900))
        await device.wait_state(Screen.ERROR)
        assert device.text == "Amount mismatch"
        assert device.announcements == []
        await device.disconnect()


async def test_sale_qr_for_a_ref_the_device_did_not_ask_for_is_ignored() -> None:
    async with fake_backend() as backend:
        device = _device(backend)
        await device.connect()
        await backend.ready()
        await device.wait_ready()
        await device.request_sale(12550)
        await backend.send(_qr("ffffffffffffffff", 12550))
        await asyncio.sleep(0.1)
        assert device.state is Screen.REQUESTING
        assert device.sale is None
        await device.disconnect()


# --- only sale.paid announces ------------------------------------------------


async def test_nothing_but_sale_paid_produces_an_announcement() -> None:
    async with fake_backend() as backend:
        device = _device(backend)
        ref = await _showing(backend, device)
        await backend.send({"t": "alert", "msg": 1, "code": "mismatch", "amount": 12550})
        await backend.send({"t": "alert", "msg": 2, "code": "orphan", "amount": 12550})
        await backend.send({"t": "sale.rejected", "ref": ref, "code": "busy"})
        await backend.send({"t": "ota.offer", "version": "2", "url": "https://x.test/f",
                            "sha256": "a" * 64, "size": 1})  # fmt: skip
        await backend.send({"t": "sale.closed", "sale": "s_SOMEONE_ELSES", "reason": "expired"})
        await device.wait_until(lambda d: d.offer is not None)
        device.countdown_finished()
        await asyncio.sleep(0.1)
        assert device.announcements == []
        assert device.state is Screen.CHECKING
        assert len(device.alerts) == 2
        assert (await backend.next_from_device("ack"))["msg"] == 1
        await backend.send({"t": "sale.closed", "sale": SALE, "reason": "expired"})
        await device.wait_state(Screen.CLOSED)
        assert device.announcements == []
        await device.disconnect()


async def test_request_timeout_is_an_error_not_a_verdict() -> None:
    async with fake_backend() as backend:
        device = _device(backend, request_timeout=0.2)
        await device.connect()
        await backend.ready()
        await device.wait_ready()
        await device.request_sale(12550)
        await device.wait_state(Screen.ERROR)
        assert device.text == "Server not reachable"
        assert device.announcements == []
        await device.disconnect()


async def test_late_answer_after_the_timeout_is_ignored() -> None:
    async with fake_backend() as backend:
        device = _device(backend, request_timeout=0.2)
        await device.connect()
        await backend.ready()
        await device.wait_ready()
        ref = await device.request_sale(12550)
        await device.wait_state(Screen.ERROR)
        await backend.send(_qr(ref, 12550))
        await asyncio.sleep(0.1)
        assert device.state is Screen.ERROR
        await device.disconnect()


# --- reliable messages on the device -----------------------------------------


async def test_msg_is_stored_before_the_ack_is_sent() -> None:
    async with fake_backend() as backend:
        memory = DeviceMemory()
        device = _device(backend, memory=memory)
        ref = await _showing(backend, device)
        await backend.send(_paid(ref, 12550, msg=7))
        ack = await backend.next_from_device("ack")
        assert ack == {"t": "ack", "msg": 7}
        assert memory.last_msg == 7
        await device.disconnect()


async def test_message_at_or_below_the_stored_number_is_acked_and_ignored() -> None:
    async with fake_backend() as backend:
        device = _device(backend, memory=DeviceMemory(last_msg=7))
        ref = await _showing(backend, device)
        for msg in (7, 3):
            await backend.send(_paid(ref, 12550, msg=msg))
            assert await backend.next_from_device("ack") == {"t": "ack", "msg": msg}
        assert device.announcements == []
        assert device.state is Screen.SHOWING
        assert device.memory.last_msg == 7
        await backend.send(_paid(ref, 12550, msg=8))
        await device.wait_state(Screen.PAID)
        assert len(device.announcements) == 1
        await device.disconnect()


async def test_same_sale_paid_sent_twice_is_announced_once() -> None:
    async with fake_backend() as backend:
        device = _device(backend)
        ref = await _showing(backend, device)
        await backend.send(_paid(ref, 12550, msg=1))
        await backend.send(_paid(ref, 12550, msg=1))
        assert (await backend.next_from_device("ack"))["msg"] == 1
        assert (await backend.next_from_device("ack"))["msg"] == 1
        assert len(device.announcements) == 1
        await device.disconnect()


async def test_alert_is_acknowledged_and_never_a_success() -> None:
    async with fake_backend() as backend:
        device = _device(backend)
        await _showing(backend, device)
        await backend.send({"t": "alert", "msg": 1, "code": "mismatch", "amount": 500})
        assert await backend.next_from_device("ack") == {"t": "ack", "msg": 1}
        assert device.notice == "Amount mismatch, check with customer"
        assert device.state is Screen.SHOWING
        assert device.announcements == []
        await device.disconnect()


async def test_payment_for_a_sale_the_device_forgot_is_still_announced() -> None:
    """After a restart the missed `sale.paid` comes before `ready`, for a sale no longer in RAM."""
    async with fake_backend() as backend:
        device = _device(backend)
        await device.connect()
        await backend.connected.wait()
        await backend.send(_paid("00112233aabbccdd", 12550, msg=1, age=30))
        await backend.ready()
        await device.wait_ready()
        assert device.state is Screen.PAID
        assert [a.kind for a in device.announcements] == ["paid"]
        await device.disconnect()


# --- reconnecting ------------------------------------------------------------


def test_reconnect_delays_follow_the_protocol() -> None:
    plain = [reconnect_delay(attempt, 1006, 0.0) for attempt in range(9)]
    assert plain == [1, 2, 4, 8, 15, 30, 30, 30, 30]
    assert reconnect_delay(2, 1006, 1.0) == pytest.approx(4.8)
    assert reconnect_delay(2, 1006, -1.0) == pytest.approx(3.2)
    rng = random.Random(1)  # noqa: S311 - a fixed seed for a test
    for attempt in range(9):
        base = plain[attempt]
        delay = reconnect_delay(attempt, 4403, rng.uniform(-1, 1))
        assert 0.8 * base <= delay <= 1.2 * base


def test_refused_and_rate_limited_have_fixed_waits() -> None:
    assert reconnect_delay(0, 4401, 0.7) == 30.0
    assert reconnect_delay(5, 4401, -0.7) == 30.0
    assert reconnect_delay(0, 4429, 0.7) == 60.0
    for code in (1000, 1001, 1012, 4400, 4403, 4408, 4409):
        assert reconnect_delay(0, code, 0.0) == 1


async def test_run_forever_reconnects_after_a_drop(monkeypatch: pytest.MonkeyPatch) -> None:
    async with fake_backend() as backend:
        device = _device(backend)
        monkeypatch.setattr("soundbox.devsim.device.BACKOFF_STEPS", (0.05,))
        runner = asyncio.create_task(device.run_forever())
        await backend.connected.wait()
        assert backend.conn is not None
        backend.connected.clear()
        backend.closed.clear()
        await backend.conn.close(code=1012)
        async with asyncio.timeout(5):
            await backend.connected.wait()
        await backend.ready()
        await device.wait_ready()
        runner.cancel()
        with contextlib.suppress(asyncio.CancelledError):
            await runner
        await device.disconnect()


# --- small pieces of the simulator -------------------------------------------


@pytest.mark.parametrize(
    ("text", "paise"),
    [("1", 100), ("125.50", 12550), ("125.5", 12550), ("0.01", 1), ("100000", 10_000_000)],
)
def test_parse_amount(text: str, paise: int) -> None:
    assert parse_amount(text) == paise


@pytest.mark.parametrize("text", ["", "abc", "1.234", "-5", "1,000", "1e3", ".5", "1234567"])
def test_parse_amount_refuses_what_is_not_an_amount(text: str) -> None:
    assert parse_amount(text) is None


@pytest.mark.parametrize(
    ("number", "words"),
    [
        (0, "zero"),
        (7, "seven"),
        (19, "nineteen"),
        (40, "forty"),
        (99, "ninety nine"),
        (100, "one hundred"),
        (125, "one hundred twenty five"),
        (1000, "one thousand"),
        (12_345, "twelve thousand three hundred forty five"),
        (100_000, "one lakh"),
        (2_50_000, "two lakh fifty thousand"),
        (1_00_00_000, "one crore"),
    ],
)
def test_number_in_words(number: int, words: str) -> None:
    assert number_in_words(number) == words


def test_amount_in_words_and_rupees() -> None:
    assert amount_in_words(12550) == "one hundred twenty five rupees and fifty paise"
    assert amount_in_words(100) == "one rupee"
    assert amount_in_words(205) == "two rupees and five paise"
    assert rupees(12550) == "₹125.50"
    assert rupees(5) == "₹0.05"


def test_qr_text_and_reference() -> None:
    upi = "upi://pay?pa=mock@upisb.invalid&pn=Test%20Kirana&tr=MQ01ABC&am=125.50&cu=INR"
    drawing = qr_text(upi)
    assert len(drawing.splitlines()) > 10
    assert gateway_reference(upi) == "MQ01ABC"
    assert gateway_reference("upi://pay?pa=x@y") is None


def test_device_memory_survives_a_restart(tmp_path: Any) -> None:
    path = tmp_path / "nvs.json"
    memory = DeviceMemory.load(path)
    assert memory.last_msg == 0
    memory.store(41)
    assert DeviceMemory.load(path).last_msg == 41
