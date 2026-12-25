"""Puts the parts together into one ASGI application."""

from __future__ import annotations

import asyncio
import contextlib
import logging
from collections.abc import AsyncIterator, Mapping
from dataclasses import dataclass, field

from fastapi import FastAPI
from fastapi.responses import JSONResponse

from soundbox import log, mockpay, webhooks
from soundbox.clock import Clock, SystemClock
from soundbox.config import Settings
from soundbox.crypto import KeyVault
from soundbox.gateways import build_adapters
from soundbox.gateways.base import GatewayAdapter
from soundbox.gateways.mock import MockGateway
from soundbox.link import DeviceHub
from soundbox.link.wire import PATH, Close
from soundbox.reconcile import Reconciler
from soundbox.sales import SalesService
from soundbox.store import Database, DatabaseInUse

logger = logging.getLogger(__name__)


@dataclass(slots=True)
class Backend:
    """Every long-lived object of the process, built once at start-up."""

    settings: Settings
    clock: Clock
    db: Database
    gateways: Mapping[str, GatewayAdapter]
    hub: DeviceHub
    sales: SalesService
    reconciler: Reconciler
    _loop_task: asyncio.Task[None] | None = field(default=None, repr=False)

    async def start(self, *, run_reconciler: bool = True) -> None:
        try:
            await self.db.open()
        except DatabaseInUse as exc:
            log.error(logger, "backend.database_in_use", error=str(exc))
            raise
        await self.reconciler.recover_after_restart()
        if run_reconciler:
            self._loop_task = asyncio.create_task(self.reconciler.run(), name="reconcile")
        log.info(logger, "backend.started", env=self.settings.env, gateways=list(self.gateways))

    async def stop(self) -> None:
        if self._loop_task is not None:
            self._loop_task.cancel()
            with contextlib.suppress(asyncio.CancelledError):
                await self._loop_task
        await self.reconciler.stop()
        await self.hub.close_all(Close.RESTARTING)
        for adapter in self.gateways.values():
            await adapter.aclose()
        await self.db.close()


def build_backend(
    settings: Settings,
    *,
    clock: Clock | None = None,
    gateways: Mapping[str, GatewayAdapter] | None = None,
) -> Backend:
    clock = clock or SystemClock()
    adapters = build_adapters(settings, clock) if gateways is None else gateways
    db = Database(settings.db_path)
    hub = DeviceHub(db=db, vault=KeyVault(settings.master_key), clock=clock, settings=settings)
    sales = SalesService(db=db, gateways=adapters, notifier=hub, clock=clock, settings=settings)
    reconciler = Reconciler(
        db=db, sales=sales, hub=hub, gateways=adapters, clock=clock, settings=settings
    )
    sales.on_work_for_reconcile(reconciler.wake)
    hub.attach(sales)
    return Backend(
        settings=settings,
        clock=clock,
        db=db,
        gateways=adapters,
        hub=hub,
        sales=sales,
        reconciler=reconciler,
    )


def create_app(backend: Backend, *, run_reconciler: bool = True) -> FastAPI:
    """The ASGI app. No interactive docs and no admin routes: the surface stays small."""

    @contextlib.asynccontextmanager
    async def lifespan(_: FastAPI) -> AsyncIterator[None]:
        await backend.start(run_reconciler=run_reconciler)
        try:
            yield
        finally:
            await backend.stop()

    app = FastAPI(
        title="soundbox", lifespan=lifespan, docs_url=None, redoc_url=None, openapi_url=None
    )
    app.state.backend = backend
    app.add_api_websocket_route(PATH, backend.hub.endpoint)
    app.include_router(
        webhooks.build_router(
            gateways=backend.gateways,
            sales=backend.sales,
            max_bytes=backend.settings.webhook_max_bytes,
            body_timeout=backend.settings.body_timeout,
        )
    )
    _add_mock_pay(app, backend)

    @app.get("/healthz")
    async def healthz() -> JSONResponse:
        await backend.db.run(lambda conn: conn.execute("SELECT 1").fetchone())
        if not backend.reconciler.healthy:
            # Sales would no longer expire. Whatever watches this should restart the server.
            return JSONResponse({"status": "background work has stopped"}, status_code=503)
        return JSONResponse({"status": "ok"})

    return app


def _add_mock_pay(app: FastAPI, backend: Backend) -> None:
    gateway = backend.gateways.get("mock")
    token = mockpay.pay_token(backend.settings)
    if isinstance(gateway, MockGateway) and token is not None:
        app.include_router(
            mockpay.build_router(
                gateway=gateway, token=token, body_timeout=backend.settings.body_timeout
            )
        )
