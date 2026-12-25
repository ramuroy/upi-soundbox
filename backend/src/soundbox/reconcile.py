"""The background loop: expiring sales, closing QRs, status checks, deleting old data.

A pass reads what is due and starts one job for each piece of work. It never
waits for a gateway or a device, so one that hangs holds up nothing but itself.

Status checks are deliberately rare (architecture section 5.4; NPCI limits
them). The gateway's signed notification remains the main path.
"""

from __future__ import annotations

import asyncio
import logging
import time
from collections.abc import Awaitable, Callable, Mapping
from functools import partial
from typing import Protocol

from soundbox import log
from soundbox.clock import Clock
from soundbox.config import Settings
from soundbox.gateways.base import GatewayAdapter, QrStatus
from soundbox.sales import SalesService, ledger
from soundbox.store import Database, queries
from soundbox.store.models import PAID_STATES, Sale

logger = logging.getLogger(__name__)

STUCK_MARGIN_SECONDS = 30
DAY = 86_400
FORGET_BATCH = 500


class SessionCloser(Protocol):
    def drop(self, device_id: str) -> None: ...


class Reconciler:
    def __init__(
        self,
        *,
        db: Database,
        sales: SalesService,
        hub: SessionCloser,
        gateways: Mapping[str, GatewayAdapter],
        clock: Clock,
        settings: Settings,
        monotonic: Callable[[], float] = time.monotonic,
    ) -> None:
        self._db = db
        self._sales = sales
        self._hub = hub
        self._gateways = gateways
        self._clock = clock
        self._settings = settings
        self._monotonic = monotonic
        self._wake = asyncio.Event()
        # Apart, so that a gateway too slow to close QRs does not delay expiry.
        self._expiries = asyncio.Semaphore(settings.expiries_at_once)
        self._follow_ups = asyncio.Semaphore(settings.follow_ups_at_once)
        self._jobs: dict[str, asyncio.Task[None]] = {}
        # Jobs whose result could not be stored, and when to try again. Without this
        # a full disk would have the gateway asked about the same sale every second.
        self._failed: dict[str, float] = {}
        self._last_good_pass: float | None = None
        self._forgot_on_day: int | None = None

    def wake(self) -> None:
        """Ask for a pass now instead of at the next tick."""
        self._wake.set()

    @property
    def healthy(self) -> bool:
        """False if the loop runs but has not done all of its work for a while."""
        if self._last_good_pass is None:
            return True
        return self._monotonic() - self._last_good_pass < self._settings.reconcile_stale_after

    async def run(self) -> None:
        """Run passes until cancelled. One failing pass never stops the loop."""
        self._last_good_pass = self._monotonic()
        while True:
            self._wake.clear()
            try:
                await self._pass()
                if not self._failed:
                    self._last_good_pass = self._monotonic()
            except Exception:
                logger.exception("reconcile.pass_failed", extra={"soundbox_fields": {}})
            try:
                async with asyncio.timeout(self._settings.reconcile_interval):
                    await self._wake.wait()
            except TimeoutError:
                pass

    async def run_once(self) -> None:
        """Do everything that is due now, to the end. For tests; the server uses `run`."""
        while True:
            self._wake.clear()
            await self._pass()
            while self._jobs:
                await asyncio.gather(*self._jobs.values())
            if not self._wake.is_set():
                return

    async def stop(self) -> None:
        """Drop the jobs under way. What they had not stored is still due after a restart."""
        jobs = list(self._jobs.values())
        for job in jobs:
            job.cancel()
        await asyncio.gather(*jobs, return_exceptions=True)

    async def recover_after_restart(self) -> None:
        """At start-up no gateway call is in flight, so every sale still waiting for one failed."""
        await self._sales.fail_stuck_sales(created_before=None)

    async def _pass(self) -> None:
        now = self._clock.now()
        patience = int(self._settings.gateway_timeout) + STUCK_MARGIN_SECONDS
        await self._sales.fail_stuck_sales(created_before=now - patience)
        for device_id in await self._db.run(queries.disabled_device_ids):
            self._hub.drop(device_id)
        due: dict[str, tuple[Callable[[], Awaitable[None]], asyncio.Semaphore]] = {}
        for sale in await self._db.run(queries.sales_due_to_expire, now):
            due[f"check {sale.id}"] = partial(self._check, sale), self._expiries
        for sale in await self._db.run(queries.sales_with_qr_to_close, now):
            due[f"close {sale.id}"] = partial(self._close_qr, sale), self._follow_ups
        for sale in await self._db.run(queries.sales_due_for_status_check, now):
            due[f"check {sale.id}"] = partial(self._check, sale), self._follow_ups
        if now // DAY != self._forgot_on_day:
            due["forget"] = self._forget_old, self._follow_ups
        # What is no longer due has been done another way, such as by a notification.
        self._failed = {name: at for name, at in self._failed.items() if name in due}
        for name, (work, slots) in due.items():
            if name not in self._jobs and self._monotonic() >= self._failed.get(name, 0.0):
                self._jobs[name] = asyncio.create_task(self._run_job(name, work, slots))

    async def _run_job(
        self, name: str, work: Callable[[], Awaitable[None]], slots: asyncio.Semaphore
    ) -> None:
        """Gateway trouble is handled by the job itself, so what fails here is the database."""
        try:
            async with slots:
                await work()
            self._failed.pop(name, None)
        except Exception as exc:
            log.error(logger, "reconcile.job_failed", job=name, error=repr(exc))
            self._failed[name] = self._monotonic() + self._settings.reconcile_retry_delay
        finally:
            del self._jobs[name]

    # --- status checks -------------------------------------------------------

    async def _check(self, sale: Sale) -> None:
        await self._sales.record_check(sale, await self._fetch_status(sale))

    async def _fetch_status(self, sale: Sale) -> QrStatus | None:
        """One status call. None if the gateway cannot be asked or does not answer."""
        adapter = self._gateways.get(sale.gateway)
        if adapter is None or not sale.gateway_ref:
            return None
        try:
            async with asyncio.timeout(self._settings.gateway_timeout):
                return await adapter.fetch_status(sale.gateway_ref)
        except Exception as exc:
            log.warning(logger, "reconcile.status_failed", sale=sale.id, why=type(exc).__name__)
            return None

    # --- closing QRs ---------------------------------------------------------

    async def _close_qr(self, sale: Sale) -> None:
        adapter = self._gateways.get(sale.gateway)
        closable = adapter is not None and adapter.can_close_qr and sale.gateway_ref
        if not closable or sale.state in PAID_STATES:
            await self._db.run(ledger.qr_close_not_needed, sale_id=sale.id)
            return
        try:
            async with asyncio.timeout(self._settings.gateway_timeout):
                await adapter.close_qr(sale.gateway_ref)
        except Exception as exc:
            await self._close_failed(sale, type(exc).__name__)
            return
        await self._db.run(ledger.qr_close_done, sale_id=sale.id, now=self._clock.now())

    async def _close_failed(self, sale: Sale, why: str) -> None:
        attempts_left = sale.close_attempts + 1 < self._settings.close_qr_attempts
        retry_at = self._clock.now() + self._settings.close_qr_retry_delay
        log.warning(logger, "reconcile.close_failed", sale=sale.id, why=why, retry=attempts_left)
        await self._db.run(
            ledger.qr_close_failed, sale_id=sale.id, retry_at=retry_at if attempts_left else None
        )

    # --- deleting old data ---------------------------------------------------

    async def _forget_old(self) -> None:
        """Once a day, and at start-up. In small batches, so that payments get their turn."""
        now = self._clock.now()
        before = now - self._settings.retention_days * DAY
        total = 0
        while changed := await self._db.run(ledger.forget_old, before=before, limit=FORGET_BATCH):
            total += changed
        self._forgot_on_day = now // DAY
        if total:
            log.info(logger, "reconcile.forgot_old", rows=total)
