"""Nothing that is slow, silent or full may stop the backend for everyone else.

A slow gateway, a full disk (correctness findings 8, 11, 13), a device that does
not read (S-M2) and requests that never end (S-M3).
"""

from __future__ import annotations

import asyncio
import contextlib
import socket
import time
from pathlib import Path

import pytest

from conftest import (
    Harness,
    Registered,
    eventually,
    nothing_arrives,
    read_until,
    running_backend,
)
from soundbox import crypto
from soundbox.gateways.base import QrStatus
from soundbox.link import wire
from soundbox.store import queries

GATEWAY_TIMEOUT = 0.4  # 8 s in the real settings
CANCELLED = 10


async def test_slow_closings_do_not_hold_up_another_shops_sale(
    db_path: Path, monkeypatch: pytest.MonkeyPatch
) -> None:
    """Finding 8. Ten shops cancel while the gateway's close call hangs; an eleventh waits."""
    async with running_backend(
        db_path, gateway_timeout=GATEWAY_TIMEOUT, reconcile_interval=0.05
    ) as harness:

        async def hang(_: str) -> None:
            await asyncio.sleep(3600)

        monkeypatch.setattr(harness.mock, "close_qr", hang)
        waiting, _ = await harness.connect(await harness.add_device())
        await harness.open_sale(waiting)
        harness.clock.advance(299)  # one second before it expires
        for _ in range(CANCELLED):
            link, _ = await harness.connect(await harness.add_device())
            other = await harness.open_sale(link)
            await link.send({"t": "sale.cancel", "sale": other.id})
            await read_until(link, "sale.closed")
            await link.close()
        loop = asyncio.create_task(harness.backend.reconciler.run())
        await asyncio.sleep(0.1)  # the loop is closing the ten QRs now
        harness.clock.advance(1)
        started = time.monotonic()
        await read_until(waiting, "sale.closed", within=30)
        took = time.monotonic() - started
        loop.cancel()
        with contextlib.suppress(asyncio.CancelledError):
            await loop
        await waiting.close()
        assert took < 2 * GATEWAY_TIMEOUT


async def test_a_full_disk_does_not_turn_status_checks_into_polling(
    harness: Harness, monkeypatch: pytest.MonkeyPatch
) -> None:
    """Finding 11. A trigger that refuses every change of a sale stands in for the full disk."""
    calls: list[str] = []
    fetch_status = harness.mock.fetch_status

    async def counted(reference: str) -> QrStatus:
        calls.append(reference)
        return await fetch_status(reference)

    monkeypatch.setattr(harness.mock, "fetch_status", counted)
    link, _ = await harness.connect(await harness.add_device())
    await harness.open_sale(link)
    await harness.db(
        lambda conn: conn.execute(
            "CREATE TEMP TRIGGER disk_full BEFORE UPDATE ON main.sales "
            "BEGIN SELECT RAISE(ABORT, 'database or disk is full'); END"
        )
    )
    harness.clock.advance(300)
    for _ in range(60):  # one minute of passes, one a second
        with contextlib.suppress(Exception):
            await harness.backend.reconciler.run_once()
    await link.close()
    assert len(calls) == 1


async def test_healthz_fails_when_the_background_work_cannot_be_stored(db_path: Path) -> None:
    async with running_backend(
        db_path, run_reconciler=True, reconcile_interval=0.02, reconcile_stale_after=0.5
    ) as harness:
        link, _ = await harness.connect(await harness.add_device())
        await harness.open_sale(link)
        await harness.db(
            lambda conn: conn.execute(
                "CREATE TEMP TRIGGER disk_full BEFORE UPDATE ON main.sales "
                "BEGIN SELECT RAISE(ABORT, 'database or disk is full'); END"
            )
        )
        assert (await harness.http.get("/healthz")).status_code == 200
        harness.clock.advance(300)

        async def answers(code: int) -> bool:
            return (await harness.http.get("/healthz")).status_code == code

        await eventually(lambda: answers(503))
        # The disk has room again, and the work is done after the pause.
        await harness.db(lambda conn: conn.execute("DROP TRIGGER disk_full"))
        harness.backend.reconciler._failed.clear()
        await eventually(lambda: answers(200))
        await link.close()


@pytest.mark.parametrize("column", ["next_close_at", "next_status_at"])
async def test_a_pass_does_not_read_every_sale_ever_made(harness: Harness, column: str) -> None:
    """Finding 13. The loop asks these two questions every second, on the only database thread."""
    query = f"SELECT * FROM sales WHERE {column} IS NOT NULL AND {column} <= 0 ORDER BY {column}"  # noqa: S608
    plan = await harness.db(lambda conn: conn.execute(f"EXPLAIN QUERY PLAN {query}").fetchall())
    steps = [row["detail"] for row in plan]
    assert not any(step.startswith("SCAN sales") and "INDEX" not in step for step in steps)


# --- a device that does not read (S-M2) --------------------------------------


class DeafDevice:
    """A device over a bare TCP socket with a tiny receive buffer. It sends, and never reads."""

    def __init__(self, harness: Harness, device: Registered) -> None:
        self._harness, self._device = harness, device
        self.device_id = device.id
        self._socket = socket.socket()
        self._seq = 0
        self._k_s = b""

    def connect(self) -> None:
        self._socket.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 2048)
        self._socket.connect(("127.0.0.1", self._harness.settings.port))
        self._socket.sendall(
            f"GET {wire.PATH} HTTP/1.1\r\nHost: x\r\nConnection: Upgrade\r\nUpgrade: websocket\r\n"
            "Sec-WebSocket-Version: 13\r\nSec-WebSocket-Key: MDEyMzQ1Njc4OWFiY2RlZg==\r\n"
            f"Sec-WebSocket-Protocol: {wire.SUBPROTOCOL}\r\n\r\n".encode()
        )
        received = b""
        while b'"challenge"' not in received or not received.endswith(b"}"):
            received += self._socket.recv(1024)
        ns = wire.parse_challenge(received[received.rindex(b"{") :].decode())
        nd = bytes(16)
        ctx = crypto.handshake_context(self._device.id, ns, nd)
        proof = crypto.device_proof(self._device.key, ctx)
        self._frame(1, wire.hello_text(self._device.id, nd, proof, "deaf").encode())
        self._k_s = crypto.session_key(self._device.key, ctx)

    def send(self, message: dict[str, object]) -> None:
        payload = wire.encode(message)
        self._frame(2, wire.seal(self._k_s, crypto.DIR_DEVICE, self._seq, payload))
        self._seq += 1

    def _frame(self, opcode: int, data: bytes) -> None:
        # Masked with zeros, which leaves the data as it is.
        size = bytes([0x80 | len(data)]) if len(data) < 126 else b"\xfe" + len(data).to_bytes(2)
        self._socket.sendall(bytes([0x80 | opcode]) + size + bytes(4) + data)

    def close(self) -> None:
        self._socket.close()


async def _fill_its_buffers(harness: Harness, deaf: DeafDevice) -> None:
    """Ask for the same QR until the server's send to this device no longer returns."""
    answered = asyncio.create_task(asyncio.to_thread(_ask_many_times, deaf))

    async def stuck() -> bool:
        session = harness.backend.hub._sessions.get(deaf.device_id)
        if session is None or not session.gate.locked():
            return False
        sent = session._send_seq
        await asyncio.sleep(0.2)
        return session.gate.locked() and session._send_seq == sent

    await eventually(stuck, within=30)
    await answered


def _ask_many_times(deaf: DeafDevice) -> None:
    with contextlib.suppress(OSError):
        for _ in range(2_000):
            deaf.send({"t": "sale.create", "ref": "0" * 16, "amount": 12550})


async def test_a_device_that_does_not_read_is_cut_off_and_holds_up_nobody(db_path: Path) -> None:
    async with running_backend(db_path, send_timeout=1.5, send_buffer=4096) as harness:
        device = await harness.add_device()
        other, _ = await harness.connect(await harness.add_device())
        other_sale = await harness.open_sale(other)
        deaf = DeafDevice(harness, device)
        await asyncio.to_thread(deaf.connect)
        await _fill_its_buffers(harness, deaf)

        harness.clock.advance(300)
        started = time.monotonic()
        await harness.backend.reconciler.run_once()
        assert time.monotonic() - started < 1.0  # with the device still hanging
        assert (await read_until(other, "sale.closed"))[-1]["sale"] == other_sale.id

        async def forgotten() -> bool:
            return not harness.backend.hub.is_connected(device.id)

        await eventually(forgotten)
        await other.close()
        # Gone for good, not only closed politely: no socket is left on the server.
        await eventually(lambda: _nobody_connected(harness))
        deaf.close()


async def _nobody_connected(harness: Harness) -> bool:
    loop = asyncio.get_running_loop()
    port = harness.settings.port
    ours = [
        t
        for t in list(loop._transports.values())  # type: ignore[attr-defined]
        if (name := t.get_extra_info("sockname")) and name[1] == port and t.get_write_buffer_size()
    ]
    return not ours


async def test_a_silent_device_is_really_gone_after_the_keepalive(db_path: Path) -> None:
    """uvicorn alone leaves the socket open for ever if data for the peer is still waiting."""
    async with running_backend(
        db_path, send_timeout=60.0, send_buffer=4096, ws_ping_interval=1.5, ws_ping_timeout=1.0
    ) as harness:
        device = await harness.add_device()
        deaf = DeafDevice(harness, device)
        await asyncio.to_thread(deaf.connect)
        await _fill_its_buffers(harness, deaf)

        async def forgotten() -> bool:
            return not harness.backend.hub.is_connected(device.id)

        await eventually(forgotten, within=10)
        assert await _nobody_connected(harness)
        deaf.close()


async def test_the_same_question_gets_one_answer_a_second(db_path: Path) -> None:
    async with running_backend(db_path, repeat_answer_gap=0.4) as harness:
        link, _ = await harness.connect(await harness.add_device())
        create = {"t": "sale.create", "ref": "0" * 16, "amount": 12550}
        for _ in range(5):
            await link.send(create)
        assert (await link.recv())["t"] == "sale.qr"
        assert await nothing_arrives(link, 0.3)
        await asyncio.sleep(0.2)
        await link.send(create)
        assert (await link.recv())["t"] == "sale.qr"
        await link.close()


async def test_too_many_frames_are_read_slowly_and_none_is_lost(db_path: Path) -> None:
    async with running_backend(db_path, frame_burst=5, frame_rate=20.0) as harness:
        link, _ = await harness.connect(await harness.add_device())
        started = time.monotonic()
        for n in range(15):
            await link.send({"t": "sale.create", "ref": f"{n:016x}", "amount": 100})
        for _ in range(15):
            await read_until(link, "sale.qr")
        assert time.monotonic() - started >= 0.4
        await link.close()


async def test_a_disabled_device_is_disconnected_within_a_pass(harness: Harness) -> None:
    """S-m3: a stolen device keeps its open connection otherwise."""
    device = await harness.add_device()
    link, _ = await harness.connect(device)
    other, _ = await harness.connect(await harness.add_device())
    await harness.db(queries.set_device_enabled, device.id, False)
    await harness.backend.reconciler.run_once()
    assert await link.wait_closed(within=2) == 4401
    assert other.is_open
    await other.close()


async def _reports(harness: Harness) -> list[str]:
    return await harness.db(
        lambda conn: [r[0] for r in conn.execute("SELECT detail FROM ota_results ORDER BY id")]
    )


async def test_firmware_reports_cannot_fill_the_disk(harness: Harness) -> None:
    """S-m5: only for the version on offer, and only the last 20."""
    offer = queries.FirmwareOffer(version="2.0", url="https://x.test/f", sha256="0" * 64, size=1)
    link, _ = await harness.connect(await harness.add_device())
    await link.send({"t": "ota.result", "version": "2.0", "ok": True, "detail": "no offer"})
    await harness.open_sale(link)  # answered after it, so it has been handled
    assert await _reports(harness) == []
    await harness.db(queries.set_firmware_offer, offer, harness.clock.now())
    for n in range(30):
        await link.send({"t": "ota.result", "version": "2.0", "ok": False, "detail": str(n)})
        await link.send({"t": "ota.result", "version": "x" * 3000, "ok": False, "detail": ""})
    await harness.open_sale(link)
    assert await _reports(harness) == [str(n) for n in range(10, 30)]
    await link.close()


# --- requests that never end (S-M3) ------------------------------------------

WEBHOOK = b"POST /gw/mock/webhook HTTP/1.1\r\nHost: x\r\nContent-Length: 10\r\n"


async def _send_and_wait(harness: Harness, data: bytes) -> tuple[bytes, float]:
    """Everything the server says to an unfinished request, and how long it kept the socket."""
    reader, writer = await asyncio.open_connection("127.0.0.1", harness.settings.port)
    writer.write(data)
    started = time.monotonic()
    async with asyncio.timeout(10):
        try:
            answer = await reader.read()
        except ConnectionResetError:
            answer = b""
    writer.close()
    with contextlib.suppress(OSError):
        await writer.wait_closed()
    return answer, time.monotonic() - started


async def test_a_body_that_does_not_arrive_is_answered_408(db_path: Path) -> None:
    async with running_backend(db_path, body_timeout=0.3) as harness:
        answer, took = await _send_and_wait(harness, WEBHOOK + b"\r\n1")
        assert answer.startswith(b"HTTP/1.1 408 ")
        assert took < 3
        assert await harness.count("webhook_events") == 0


@pytest.mark.parametrize("data", [b"", b"GET /heal", WEBHOOK, b"GET /healthz HTTP/1.1\r\nA: b"])
async def test_headers_that_do_not_arrive_end_the_connection(db_path: Path, data: bytes) -> None:
    async with running_backend(db_path, request_timeout=0.4) as harness:
        answer, took = await _send_and_wait(harness, data)
        assert answer == b""
        assert 0.3 < took < 3


async def test_a_request_sent_byte_by_byte_gets_no_extra_time(db_path: Path) -> None:
    async with running_backend(db_path, request_timeout=0.5) as harness:
        _, writer = await asyncio.open_connection("127.0.0.1", harness.settings.port)
        started = time.monotonic()
        with pytest.raises(ConnectionError):
            for byte in WEBHOOK * 100:
                writer.write(bytes([byte]))
                await writer.drain()
                await asyncio.sleep(0.02)
        assert time.monotonic() - started < 3
        writer.close()


async def test_unfinished_requests_cannot_use_up_the_server(db_path: Path) -> None:
    """The newest get in: the oldest unfinished one is dropped for each."""
    async with running_backend(db_path, max_waiting_requests=5) as harness:
        port = harness.settings.port
        streams = [await asyncio.open_connection("127.0.0.1", port) for _ in range(20)]
        for _, writer in streams:
            with contextlib.suppress(OSError):
                writer.write(WEBHOOK)
        assert (await harness.http.get("/healthz")).status_code == 200
        dropped = 0
        for reader, _ in streams:
            with contextlib.suppress(TimeoutError, ConnectionResetError):
                async with asyncio.timeout(0.05):
                    await reader.read()
                    dropped += 1
                continue
        for _, writer in streams:
            writer.close()
        assert len([1 for r, _ in streams if r.at_eof() or r.exception()]) >= 15


async def test_one_connection_may_make_many_requests(db_path: Path) -> None:
    """The deadline is for each request, not for the connection."""
    async with running_backend(db_path, request_timeout=0.4) as harness:
        started = time.monotonic()
        while time.monotonic() - started < 1.2:
            assert (await harness.http.get("/healthz")).status_code == 200
            await asyncio.sleep(0.1)


async def test_a_device_link_outlives_the_request_deadline(db_path: Path) -> None:
    async with running_backend(db_path, request_timeout=0.3) as harness:
        link, _ = await harness.connect(await harness.add_device())
        await asyncio.sleep(0.8)
        assert (await harness.open_sale(link)).state == "OPEN"
        await link.close()
