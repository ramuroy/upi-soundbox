"""Shared test set-up: the real ASGI app on a local port, with a clock the test controls.

Nothing here talks to an outside service. The only network traffic is to
127.0.0.1: device links over real WebSockets and the mock gateway's webhooks
over real HTTP.
"""

from __future__ import annotations

import asyncio
import contextlib
import dataclasses
import json
import socket
import sqlite3
from collections.abc import AsyncIterator, Callable, Iterator
from dataclasses import dataclass
from pathlib import Path
from typing import Any, Concatenate

import httpx
import pytest
import uvicorn
from websockets.asyncio.client import ClientConnection
from websockets.asyncio.client import connect as ws_connect
from websockets.exceptions import ConnectionClosed
from websockets.typing import Subprotocol

from soundbox import crypto
from soundbox.app import Backend, build_backend, create_app
from soundbox.clock import ManualClock
from soundbox.config import Settings
from soundbox.devsim import DeviceLink, SimDevice, ws_url
from soundbox.gateways.mock import MockGateway
from soundbox.link import wire
from soundbox.server import uvicorn_config
from soundbox.store import queries
from soundbox.store.models import Sale

# Test values only. None of these protects anything.
TEST_MASTER_KEY = b"test-master-key-test-master-key!"
TEST_WEBHOOK_SECRET = "test-webhook-secret-not-a-real-one"
TEST_PAY_TOKEN = "test-pay-token-not-a-real-one"

# Message numbers follow the clock, and `ManualClock` starts here.
FIRST_MSG = ManualClock().now() * 1000

VECTORS_PATH = Path(__file__).resolve().parents[2] / "docs" / "protocol-vectors.json"


@pytest.fixture(scope="session")
def vectors() -> dict[str, Any]:
    return json.loads(VECTORS_PATH.read_text(encoding="utf-8"))


@dataclass(frozen=True)
class Registered:
    """A device as the bench set-up leaves it: an ID and a key."""

    id: str
    key: bytes
    merchant_id: int


class _Server(uvicorn.Server):
    @contextlib.contextmanager
    def capture_signals(self) -> Iterator[None]:
        """Leave the test runner's signal handlers alone."""
        yield


@dataclass
class Harness:
    backend: Backend
    base_url: str
    clock: ManualClock
    http: httpx.AsyncClient

    @property
    def mock(self) -> MockGateway:
        gateway = self.backend.gateways["mock"]
        assert isinstance(gateway, MockGateway)
        return gateway

    @property
    def settings(self) -> Settings:
        return self.backend.settings

    @property
    def link_url(self) -> str:
        return ws_url(self.base_url)

    async def db[**P, T](
        self,
        fn: Callable[Concatenate[sqlite3.Connection, P], T],
        *args: P.args,
        **kwargs: P.kwargs,
    ) -> T:
        return await self.backend.db.run(fn, *args, **kwargs)

    async def count(self, table: str) -> int:
        return await self.db(queries.count_rows, table)

    # --- set-up --------------------------------------------------------------

    async def add_merchant(
        self,
        *,
        name: str = "Test Kirana",
        min_amount: int = 100,
        max_amount: int = 10_000_000,
        sale_ttl: int = 300,
        gateway: str = "mock",
    ) -> int:
        return await self.db(
            queries.insert_merchant,
            name=name,
            gateway=gateway,
            min_amount=min_amount,
            max_amount=max_amount,
            sale_ttl=sale_ttl,
            lang="en",
            now=self.clock.now(),
        )

    async def add_device(self, merchant_id: int | None = None) -> Registered:
        if merchant_id is None:
            merchant_id = await self.add_merchant()
        device_id, key = crypto.new_device_id(), crypto.new_device_key()
        vault = crypto.KeyVault(self.settings.master_key)
        await self.db(
            queries.insert_device,
            device_id=device_id,
            merchant_id=merchant_id,
            key_enc=vault.wrap(device_id, key),
            now=self.clock.now(),
        )
        return Registered(id=device_id, key=key, merchant_id=merchant_id)

    # --- devices -------------------------------------------------------------

    def link(self, device: Registered, **kwargs: Any) -> DeviceLink:
        return DeviceLink(self.link_url, device.id, device.key, **kwargs)

    async def connect(self, device: Registered) -> tuple[DeviceLink, list[dict[str, Any]]]:
        """A bare protocol client, connected. Also returns everything up to and with `ready`."""
        link = self.link(device)
        await link.connect()
        return link, await read_until(link, "ready")

    def sim(self, device: Registered, **kwargs: Any) -> SimDevice:
        return SimDevice(url=self.link_url, device_id=device.id, k_dev=device.key, **kwargs)

    async def sim_ready(self, device: Registered, **kwargs: Any) -> SimDevice:
        sim = self.sim(device, **kwargs)
        await sim.connect()
        await sim.wait_ready()
        return sim

    # --- sales and payments --------------------------------------------------

    async def open_sale(
        self, link: DeviceLink, amount: int = 12550, ref: str | None = None
    ) -> Sale:
        """Create a sale over the link and return its database row."""
        ref = ref or crypto.new_device_id()
        await link.send({"t": "sale.create", "ref": ref, "amount": amount})
        answer = await read_until(link, "sale.qr")
        sale = await self.db(queries.get_sale, answer[-1]["sale"])
        assert sale is not None
        return sale

    async def sale(self, sale_id: str) -> Sale:
        sale = await self.db(queries.get_sale, sale_id)
        assert sale is not None
        return sale

    async def post_webhook(
        self, body: bytes, headers: dict[str, str] | None = None
    ) -> httpx.Response:
        """POST a notification to the real webhook route, signed correctly unless told otherwise."""
        return await self.http.post(
            "/gw/mock/webhook",
            content=body,
            headers=self.mock.signed_headers(body) if headers is None else headers,
        )

    async def mock_pay(self, reference: str, **body: Any) -> httpx.Response:
        """Play the customer through the HTTP route, as the demo does."""
        return await self.http.post(
            "/mock/pay",
            json={"reference": reference, **body},
            headers={"authorization": f"Bearer {TEST_PAY_TOKEN}"},
        )


def raw_socket(harness: Harness, subprotocol: str = wire.SUBPROTOCOL, **kwargs: Any) -> ws_connect:
    """A plain WebSocket to the device endpoint, for clients that do not follow the protocol."""
    return ws_connect(
        harness.link_url, subprotocols=[Subprotocol(subprotocol)], compression=None, **kwargs
    )


async def drain(socket_: ClientConnection, within: float = 5.0) -> tuple[list[str | bytes], int]:
    """Read until the server closes. Returns what arrived and the close code."""
    received: list[str | bytes] = []
    async with asyncio.timeout(within):
        try:
            while True:
                received.append(await socket_.recv())
        except ConnectionClosed:
            pass
    return received, socket_.close_code or 1006


async def read_until(link: DeviceLink, kind: str, within: float = 5.0) -> list[dict[str, Any]]:
    """Read messages until one of type `kind` arrives. Returns all of them, in order."""
    messages: list[dict[str, Any]] = []
    async with asyncio.timeout(within):
        while not messages or messages[-1]["t"] != kind:
            messages.append(await link.recv())
    return messages


async def nothing_arrives(link: DeviceLink, within: float = 0.3) -> bool:
    """True if the server sends nothing for `within` seconds."""
    try:
        async with asyncio.timeout(within):
            await link.recv()
    except TimeoutError:
        return True
    return False


async def eventually(check: Callable[[], Any], within: float = 5.0) -> None:
    """Wait until an async check returns something true."""
    async with asyncio.timeout(within):
        while not await check():
            await asyncio.sleep(0.01)


def test_settings(db_path: Path, **overrides: Any) -> Settings:
    settings = Settings(
        env="test",
        master_key=TEST_MASTER_KEY,
        db_path=db_path,
        gateway_env={
            "SOUNDBOX_MOCK_WEBHOOK_SECRET": TEST_WEBHOOK_SECRET,
            "SOUNDBOX_MOCK_PAY_TOKEN": TEST_PAY_TOKEN,
        },
        # High enough that only the tests about rate limits reach them.
        address_fail_limit=1000,
        device_fail_limit=1000,
        sale_rate_limit=1000,
        frame_burst=100_000,
        repeat_answer_gap=0.0,
    )
    return dataclasses.replace(settings, **overrides)


test_settings.__test__ = False  # type: ignore[attr-defined]  # a helper, not a test


@contextlib.asynccontextmanager
async def running_backend(
    db_path: Path,
    *,
    clock: ManualClock | None = None,
    run_reconciler: bool = False,
    send_buffer: int | None = None,
    **overrides: Any,
) -> AsyncIterator[Harness]:
    """Serve the real app on a free local port for the length of the block."""
    listener = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    listener.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    if send_buffer is not None:  # every connection gets this one; the kernel's own is megabytes
        listener.setsockopt(socket.SOL_SOCKET, socket.SO_SNDBUF, send_buffer)
    listener.bind(("127.0.0.1", 0))
    port = listener.getsockname()[1]
    base_url = f"http://127.0.0.1:{port}"
    clock = clock or ManualClock()
    settings = test_settings(db_path, port=port, public_url=base_url, **overrides)
    backend = build_backend(settings, clock=clock)
    app = create_app(backend, run_reconciler=run_reconciler)
    config = uvicorn_config(app, settings)
    config.timeout_graceful_shutdown = 2
    server = _Server(config)
    serving = asyncio.create_task(server.serve(sockets=[listener]))
    try:
        async with asyncio.timeout(10):
            while not server.started:
                if serving.done():
                    serving.result()
                await asyncio.sleep(0.005)
        async with httpx.AsyncClient(base_url=base_url, timeout=10.0) as http:
            yield Harness(backend=backend, base_url=base_url, clock=clock, http=http)
    finally:
        server.should_exit = True
        await serving
        listener.close()


@pytest.fixture
def db_path(tmp_path: Path) -> Path:
    return tmp_path / "soundbox.db"


@pytest.fixture
async def harness(db_path: Path) -> AsyncIterator[Harness]:
    async with running_backend(db_path) as running:
        yield running
