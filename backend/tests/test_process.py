"""The programs as an operator runs them: real processes, real signals, a real clock.

The server here is `python -m soundbox.server` in production mode (the
default), started with test secrets in its environment. Killing it with
SIGKILL at bad moments is how these tests check that a committed payment
survives a crash and is still announced exactly once (G2, G3, G5).
"""

from __future__ import annotations

import asyncio
import contextlib
import os
import signal
import socket
import subprocess
import sys
from collections.abc import Iterator
from dataclasses import dataclass
from pathlib import Path
from typing import Any
from urllib.parse import parse_qs

import httpx
import pytest

from conftest import (
    TEST_MASTER_KEY,
    TEST_PAY_TOKEN,
    TEST_WEBHOOK_SECRET,
    Registered,
    read_until,
)
from soundbox.clock import SystemClock
from soundbox.devsim import DeviceLink, LinkClosed, ws_url
from soundbox.gateways.base import PaymentEvent
from soundbox.gateways.mock import MockGateway
from soundbox.store import connect

START_TIMEOUT = 20.0


def _free_port() -> int:
    with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as probe:
        probe.bind(("127.0.0.1", 0))
        return int(probe.getsockname()[1])


@dataclass
class Installation:
    """One machine's worth of set-up: a folder, a database path, an environment."""

    folder: Path
    port: int
    env: dict[str, str]
    processes: list[subprocess.Popen[str]]

    @property
    def db_path(self) -> Path:
        return self.folder / "data" / "soundbox.db"

    @property
    def base_url(self) -> str:
        return f"http://127.0.0.1:{self.port}"

    def run(self, module: str, *args: str, env: dict[str, str] | None = None) -> Any:
        return subprocess.run(  # noqa: S603 - our own programs, fixed arguments
            [sys.executable, "-m", module, *args],
            cwd=self.folder,
            env=self.env if env is None else env,
            capture_output=True,
            text=True,
            timeout=60,
            check=False,
        )

    def ctl(self, *args: str) -> str:
        done = self.run("soundbox.cli", *args)
        assert done.returncode == 0, done.stderr
        return str(done.stdout)

    def register_device(self) -> Registered:
        self.ctl("merchant", "add", "--name", "Process Test Shop", "--gateway", "mock")
        key_file = self.folder / "device.key"
        key_file.unlink(missing_ok=True)
        out = self.ctl("device", "add", "--merchant", "1", "--key-out", str(key_file))
        device_id = out.split()[1]
        return Registered(device_id, bytes.fromhex(key_file.read_text().strip()), 1)

    async def start_server(self) -> subprocess.Popen[str]:
        process = subprocess.Popen(  # noqa: ASYNC220 - our own server, started once
            [sys.executable, "-m", "soundbox.server"],
            cwd=self.folder,
            env=self.env,
            stdout=subprocess.DEVNULL,
            stderr=subprocess.PIPE,
            text=True,
        )
        self.processes.append(process)
        async with (
            httpx.AsyncClient(base_url=self.base_url) as http,
            asyncio.timeout(START_TIMEOUT),
        ):
            while True:
                assert process.poll() is None, "the server exited while starting"
                with contextlib.suppress(httpx.TransportError):
                    if (await http.get("/healthz")).status_code == 200:
                        return process
                await asyncio.sleep(0.05)

    def link(self, device: Registered) -> DeviceLink:
        return DeviceLink(ws_url(self.base_url), device.id, device.key)

    def gateway(self) -> MockGateway:
        """The gateway's side, for signing notifications the way the real server expects them."""
        return MockGateway(
            webhook_secret=TEST_WEBHOOK_SECRET,
            webhook_url=f"{self.base_url}/gw/mock/webhook",
            clock=SystemClock(),
        )

    def payments(self) -> set[str]:
        conn = connect(self.db_path)
        try:
            return {row[0] for row in conn.execute("SELECT gateway_payment_id FROM payments")}
        finally:
            conn.close()

    def unacknowledged(self) -> int:
        conn = connect(self.db_path)
        try:
            row = conn.execute("SELECT COUNT(*) FROM outbox WHERE acked_at IS NULL").fetchone()
            return int(row[0])
        finally:
            conn.close()

    async def acknowledge(self, link: DeviceLink, messages: list[dict[str, Any]]) -> None:
        """Send the acks and wait until the server has recorded them.

        Without the wait, a reconnect could replace this connection while its
        last acks were still queued, and those messages would rightly come again.
        """
        for message in messages:
            await link.send({"t": "ack", "msg": message["msg"]})
        async with asyncio.timeout(10):
            while self.unacknowledged():
                await asyncio.sleep(0.02)


def _kill(process: subprocess.Popen[str]) -> None:
    """SIGKILL: no handler runs, nothing is flushed, as in a power cut or an OOM kill."""
    process.send_signal(signal.SIGKILL)
    process.wait(timeout=10)
    if process.stderr is not None:
        process.stderr.close()


@pytest.fixture
def installation(tmp_path: Path) -> Iterator[Installation]:
    port = _free_port()
    env = {
        "PATH": os.environ.get("PATH", ""),
        # No SOUNDBOX_ENV: production, the default.
        "SOUNDBOX_MASTER_KEY": TEST_MASTER_KEY.hex(),
        "SOUNDBOX_GATEWAYS": "mock",
        "SOUNDBOX_ALLOW_MOCK": "1",  # and production refuses it without this
        "SOUNDBOX_MOCK_WEBHOOK_SECRET": TEST_WEBHOOK_SECRET,
        "SOUNDBOX_MOCK_PAY_TOKEN": TEST_PAY_TOKEN,
        "SOUNDBOX_PORT": str(port),
        "SOUNDBOX_LOG_LEVEL": "WARNING",
    }
    made = Installation(folder=tmp_path, port=port, env=env, processes=[])
    yield made
    for process in made.processes:
        if process.poll() is None:
            _kill(process)
        elif process.stderr is not None and not process.stderr.closed:
            process.stderr.close()


async def _open_sale(link: DeviceLink, amount: int = 12550) -> dict[str, Any]:
    await link.send({"t": "sale.create", "ref": os.urandom(8).hex(), "amount": amount})
    return (await read_until(link, "sale.qr"))[-1]


def _reference(upi: str) -> str:
    return parse_qs(upi.partition("?")[2])["tr"][0]


async def _pay(installation: Installation, reference: str) -> httpx.Response:
    async with httpx.AsyncClient(base_url=installation.base_url, timeout=10) as http:
        return await http.post(
            "/mock/pay",
            json={"reference": reference},
            headers={"authorization": f"Bearer {TEST_PAY_TOKEN}"},
        )


# --- starting ----------------------------------------------------------------


def test_server_refuses_to_start_without_the_master_key(installation: Installation) -> None:
    env = {k: v for k, v in installation.env.items() if k != "SOUNDBOX_MASTER_KEY"}
    done = installation.run("soundbox.server", env=env)
    assert done.returncode == 1
    assert "SOUNDBOX_MASTER_KEY is not set" in done.stderr
    assert "Traceback" not in done.stderr
    assert not installation.db_path.exists()  # it gave up before touching anything


def test_server_refuses_the_mock_gateway_without_its_own_secret(installation: Installation) -> None:
    env = {k: v for k, v in installation.env.items() if k != "SOUNDBOX_MOCK_WEBHOOK_SECRET"}
    done = installation.run("soundbox.server", env=env)
    assert done.returncode == 1
    assert "SOUNDBOX_MOCK_WEBHOOK_SECRET" in done.stderr
    assert "Traceback" not in done.stderr


def test_server_refuses_a_gateway_it_does_not_have(installation: Installation) -> None:
    done = installation.run(
        "soundbox.server", env={**installation.env, "SOUNDBOX_GATEWAYS": "mock,razorpay"}
    )
    assert done.returncode == 1
    assert "razorpay" in done.stderr


def test_secrets_are_not_echoed_when_the_configuration_is_wrong(installation: Installation) -> None:
    bad_key = "not-hex-" + "5" * 56
    done = installation.run(
        "soundbox.server", env={**installation.env, "SOUNDBOX_MASTER_KEY": bad_key}
    )
    assert done.returncode == 1
    assert bad_key not in done.stderr
    assert bad_key not in done.stdout


# --- a whole sale, as two programs -------------------------------------------


async def test_simulator_program_runs_a_whole_sale_against_the_server_program(
    installation: Installation,
) -> None:
    device = installation.register_device()
    await installation.start_server()
    done = await asyncio.to_thread(
        installation.run,
        "soundbox.devsim.terminal",
        "--url",
        installation.base_url,
        "--id",
        device.id,
        "--key-file",
        str(installation.folder / "device.key"),
        "--demo",
        "125.50",
    )
    assert done.returncode == 0, done.stdout + done.stderr
    assert "upi://pay?pa=mock@upisb.invalid" in done.stdout
    assert "[screen] TEST  PAID: Paid ₹125.50" in done.stdout
    assert "[speaker] Test. Received one hundred twenty five rupees and fifty paise" in done.stdout
    assert device.key.hex() not in done.stdout + done.stderr
    listing = installation.ctl("sale", "list")
    assert "PAID" in listing
    assert "125.50" in listing


async def test_simulator_with_a_wrong_key_announces_nothing(installation: Installation) -> None:
    device = installation.register_device()
    await installation.start_server()
    wrong_key = installation.folder / "wrong.key"
    wrong_key.write_text("5a" * 32)
    done = await asyncio.to_thread(
        installation.run,
        "soundbox.devsim.terminal",
        "--url",
        installation.base_url,
        "--id",
        device.id,
        "--key-file",
        str(wrong_key),
        "--demo",
        "125.50",
    )
    assert done.returncode != 0
    assert "[speaker]" not in done.stdout
    assert "PAID" not in done.stdout


# --- stopping ----------------------------------------------------------------


async def test_sigterm_closes_devices_with_1012_and_stops_in_order(
    installation: Installation,
) -> None:
    device = installation.register_device()
    server = await installation.start_server()
    link = installation.link(device)
    await link.connect()
    await read_until(link, "ready")
    server.send_signal(signal.SIGTERM)
    assert await link.wait_closed() == 1012
    # uvicorn shuts down in order, then lets the signal end the process: 0 or "killed by TERM".
    assert await asyncio.to_thread(server.wait, 15) in (0, -signal.SIGTERM)
    assert server.stderr is not None
    assert "Traceback" not in server.stderr.read()
    # The database was closed properly: it opens again and holds the device.
    assert device.id in installation.ctl("device", "list")


async def test_an_unfinished_request_does_not_hold_up_a_restart(
    installation: Installation,
) -> None:
    """S-M3: one request with a missing byte kept the old server running for ever."""
    server = await installation.start_server()
    reader, writer = await asyncio.open_connection("127.0.0.1", installation.port)
    writer.write(b"POST /gw/mock/webhook HTTP/1.1\r\nHost: x\r\nContent-Length: 10\r\n\r\n1")
    await writer.drain()
    await asyncio.sleep(0.3)
    server.send_signal(signal.SIGTERM)
    assert await asyncio.to_thread(server.wait, 15) in (0, -signal.SIGTERM)
    writer.close()
    del reader


async def test_a_second_server_on_the_same_database_exits(installation: Installation) -> None:
    await installation.start_server()
    other = {**installation.env, "SOUNDBOX_PORT": str(_free_port())}
    done = await asyncio.to_thread(installation.run, "soundbox.server", env=other)
    assert done.returncode != 0
    assert "a server is already running on" in done.stderr
    async with httpx.AsyncClient(base_url=installation.base_url) as http:
        assert (await http.get("/healthz")).status_code == 200


# --- crashes -----------------------------------------------------------------


async def test_payment_committed_before_a_kill_is_announced_after_the_restart(
    installation: Installation,
) -> None:
    device = installation.register_device()
    server = await installation.start_server()
    link = installation.link(device)
    await link.connect()
    await read_until(link, "ready")
    qr = await _open_sale(link)
    await link.close()  # the shop's Wi-Fi drops

    assert (await _pay(installation, _reference(qr["upi"]))).status_code == 200
    _kill(server)  # the gateway has its 200; the device has heard nothing

    await installation.start_server()
    link = installation.link(device)
    await link.connect()
    messages = await read_until(link, "ready")
    assert [m["t"] for m in messages] == ["sale.paid", "ready"]
    paid = messages[0]
    assert (paid["sale"], paid["amount"], paid["late"]) == (qr["sale"], 12550, False)
    assert messages[1]["sale"] is None
    await installation.acknowledge(link, [paid])
    await link.close()

    # Acknowledged: a third connection is not told again.
    link = installation.link(device)
    await link.connect()
    assert [m["t"] for m in await read_until(link, "ready")] == ["ready"]
    await link.close()
    assert "PAID" in installation.ctl("sale", "list")


async def test_open_sale_survives_a_kill_and_can_still_be_paid(
    installation: Installation,
) -> None:
    device = installation.register_device()
    server = await installation.start_server()
    link = installation.link(device)
    await link.connect()
    await read_until(link, "ready")
    qr = await _open_sale(link)
    _kill(server)
    with pytest.raises(LinkClosed):
        await link.recv()

    await installation.start_server()
    link = installation.link(device)
    await link.connect()
    ready = (await read_until(link, "ready"))[-1]
    shown = ready["sale"]
    assert (shown["sale"], shown["ref"], shown["amount"], shown["upi"]) == (
        qr["sale"],
        qr["ref"],
        qr["amount"],
        qr["upi"],
    )
    assert shown["ttl"] <= qr["ttl"]

    # The customer's bank is slow: the gateway reports the payment to the new process.
    gateway = installation.gateway()
    payment = PaymentEvent("mp_after_restart", _reference(qr["upi"]), 12550, "x@bank", None)
    assert await gateway.deliver(gateway.notification(payment)) == 200
    await gateway.aclose()
    paid = (await read_until(link, "sale.paid"))[-1]
    assert (paid["sale"], paid["amount"], paid["late"]) == (qr["sale"], 12550, False)
    await link.close()


async def test_kill_in_the_middle_of_a_burst_loses_nothing_and_doubles_nothing(
    installation: Installation,
) -> None:
    """Payments arrive side by side until the process is killed in the middle of them.

    Whatever the gateway was told "200" for must be in the database after the
    restart. The gateway then retries everything; each payment must be counted
    once and reach the device once.
    """
    device = installation.register_device()
    server = await installation.start_server()
    link = installation.link(device)
    await link.connect()
    await read_until(link, "ready")
    qr = await _open_sale(link)
    await link.close()

    gateway = installation.gateway()
    reference = _reference(qr["upi"])
    bodies: dict[str, bytes] = {}
    confirmed: set[str] = set()

    async def pay_until_the_server_dies(http: httpx.AsyncClient) -> None:
        while True:
            number = len(bodies)
            payment = PaymentEvent(f"mp_burst_{number}", reference, 12550)
            body = gateway.notification(payment, event_id=f"evt_burst_{number}")
            bodies[payment.payment_id] = body
            try:
                response = await http.post(
                    "/gw/mock/webhook", content=body, headers=gateway.signed_headers(body)
                )
            except httpx.TransportError:
                return
            assert response.status_code == 200
            confirmed.add(payment.payment_id)
            if len(confirmed) == 8:
                server.send_signal(signal.SIGKILL)

    # Nobody stops before the kill, so it always lands among unanswered payments.
    async with httpx.AsyncClient(base_url=installation.base_url, timeout=10) as http:
        await asyncio.gather(*(pay_until_the_server_dies(http) for _ in range(10)))
    server.wait(timeout=10)
    assert 8 <= len(confirmed) < len(bodies)

    # Durable: every payment the gateway got a 200 for is in the file.
    assert confirmed <= installation.payments()

    await installation.start_server()
    async with httpx.AsyncClient(base_url=installation.base_url, timeout=10) as http:
        for body in bodies.values():  # the gateway retries all of them, in order
            response = await http.post(
                "/gw/mock/webhook", content=body, headers=gateway.signed_headers(body)
            )
            assert response.status_code == 200
    await gateway.aclose()
    assert installation.payments() == set(bodies)

    # The device hears of each payment once: one `sale.paid`, the rest flagged as extra.
    link = installation.link(device)
    await link.connect()
    messages = await read_until(link, "ready")
    reliable = messages[:-1]
    numbers = [m["msg"] for m in reliable]
    assert len(numbers) == len(bodies)
    assert numbers == sorted(set(numbers))
    assert all(m["t"] == "sale.paid" and m["amount"] == 12550 for m in reliable)
    assert [m["late"] for m in reliable].count(False) == 1
    await installation.acknowledge(link, reliable)
    await link.close()
    link = installation.link(device)
    await link.connect()
    assert [m["t"] for m in await read_until(link, "ready")] == ["ready"]
    await link.close()
