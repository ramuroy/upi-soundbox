"""Background work: expiring sales, closing QRs at the gateway, slow status checks.

Status checks are deliberately rare (architecture section 5.4; NPCI limits
them). A sale is asked about once, when it is about to expire, and then once
after each delay in `Settings.status_recheck_delays`. The gateway's signed
notification remains the main path.
"""

from __future__ import annotations

import asyncio
import logging
from collections.abc import Mapping

from soundbox import log
from soundbox.clock import Clock
from soundbox.config import Settings
from soundbox.gateways.base import GatewayAdapter, QrStatus
from soundbox.sales import SalesService, ledger
from soundbox.store import Database, queries
from soundbox.store.models import PAID_STATES, Sale

logger = logging.getLogger(__name__)

STUCK_MARGIN_SECONDS = 30


class Reconciler:
    def __init__(
        self,
        *,
        db: Database,
        sales: SalesService,
        gateways: Mapping[str, GatewayAdapter],
        clock: Clock,
        settings: Settings,
    ) -> None:
        self._db = db
        self._sales = sales
        self._gateways = gateways
        self._clock = clock
        self._settings = settings
        self._wake = asyncio.Event()

    def wake(self) -> None:
        """Ask for a pass now instead of at the next tick."""
        self._wake.set()

    async def run(self) -> None:
        """Run passes until cancelled. One failing pass never stops the loop."""
        while True:
            self._wake.clear()
            try:
                await self.run_once()
            except Exception:
                logger.exception("reconcile.pass_failed", extra={"soundbox_fields": {}})
            try:
                async with asyncio.timeout(self._settings.reconcile_interval):
                    await self._wake.wait()
            except TimeoutError:
                pass

    async def run_once(self) -> None:
        patience = int(self._settings.gateway_timeout) + STUCK_MARGIN_SECONDS
        await self._sales.fail_stuck_sales(created_before=self._clock.now() - patience)
        await self._expire_due_sales()
        await self._close_qrs()
        await self._late_status_checks()

    async def recover_after_restart(self) -> None:
        """At start-up no gateway call is in flight, so every sale still waiting for one failed."""
        await self._sales.fail_stuck_sales(created_before=self._clock.now() + 1)

    # --- expiry --------------------------------------------------------------

    async def _expire_due_sales(self) -> None:
        due = await self._db.run(queries.sales_due_to_expire, self._clock.now())
        # Side by side: one slow gateway answer must not hold up the other shops' sales.
        results = await asyncio.gather(
            *(self._expire(sale) for sale in due), return_exceptions=True
        )
        for sale, result in zip(due, results, strict=True):
            if isinstance(result, Exception):
                log.error(logger, "reconcile.expire_failed", sale=sale.id, error=repr(result))

    async def _expire(self, sale: Sale) -> None:
        """Ask the gateway once whether the sale was paid after all, then expire it."""
        if sale.status_checks == 0:
            status = await self._fetch_status(sale)
            await self._db.run(ledger.status_checked, sale_id=sale.id, next_status_at=None)
            if status is not None:
                await self._sales.record_status_payments(sale.gateway, status.payments)
        await self._sales.expire_sale(sale)

    # --- closing QRs ---------------------------------------------------------

    async def _close_qrs(self) -> None:
        for sale in await self._db.run(queries.sales_with_qr_to_close, self._clock.now()):
            await self._close_qr(sale)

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

    # --- late status checks --------------------------------------------------

    async def _late_status_checks(self) -> None:
        for sale in await self._db.run(queries.sales_due_for_status_check, self._clock.now()):
            status = await self._fetch_status(sale)
            await self._db.run(
                ledger.status_checked, sale_id=sale.id, next_status_at=self._next_check(sale)
            )
            if status is not None:
                await self._sales.record_status_payments(sale.gateway, status.payments)

    def _next_check(self, sale: Sale) -> int | None:
        now = self._clock.now()
        closed_at = sale.closed_at if sale.closed_at is not None else now
        later = (closed_at + delay for delay in self._settings.status_recheck_delays)
        return next((at for at in later if at > now), None)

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
