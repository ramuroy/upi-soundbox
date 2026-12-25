"""The sale state machine as the rest of the backend sees it.

`ledger` holds the transactions. This module puts them in order with the two
slow things around them: the gateway call and the messages to the device. The
order is always the same: commit first, then tell the device. If the device
cannot be told, the database already holds what it needs to learn on its next
connection (`ready` for an open sale, the outbox for a payment).
"""

from __future__ import annotations

import asyncio
import json
import logging
from collections.abc import Callable, Mapping
from typing import Any, Protocol

from soundbox import log
from soundbox.clock import Clock
from soundbox.config import Settings
from soundbox.gateways.base import (
    UPI_PROTOCOL_MAX_BYTES,
    UPI_RECOMMENDED_MAX_BYTES,
    GatewayAdapter,
    GatewayError,
    PaymentEvent,
    QrCode,
    QrRequest,
    VerifiedWebhook,
)
from soundbox.ids import new_sale_id
from soundbox.sales import ledger
from soundbox.sales.ledger import Applied, Created, Existing, InFlight, NotificationResult, Rejected
from soundbox.store import Database, queries
from soundbox.store.models import PAID_STATES, OutboxMessage, PaymentKind, Sale, SaleState

logger = logging.getLogger(__name__)

_CLOSE_REASON = {
    SaleState.EXPIRED: "expired",
    SaleState.CANCELLED: "cancelled",
    SaleState.FAILED: "failed",
}


class DeviceNotifier(Protocol):
    """What the sales service asks of the device link."""

    async def send(self, device_id: str, message: dict[str, Any]) -> bool: ...

    async def flush(self, device_id: str) -> None: ...

    async def resend(self, device_id: str, item: OutboxMessage) -> bool: ...


class SalesService:
    def __init__(
        self,
        *,
        db: Database,
        gateways: Mapping[str, GatewayAdapter],
        notifier: DeviceNotifier,
        clock: Clock,
        settings: Settings,
    ) -> None:
        self._db = db
        self._gateways = gateways
        self._notifier = notifier
        self._clock = clock
        self._settings = settings
        self._wake_reconcile: Callable[[], None] = lambda: None

    def on_work_for_reconcile(self, wake: Callable[[], None]) -> None:
        """Register the call that tells `reconcile` there is a QR to close or a sale to time."""
        self._wake_reconcile = wake

    # --- requests from a device ----------------------------------------------

    async def create_sale(self, device_id: str, ref: str, amount: int) -> None:
        """Handle `sale.create`: answer `sale.qr`, `sale.rejected` or the sale's old outcome."""
        outcome = await self._db.run(
            ledger.begin_sale,
            device_id=device_id,
            ref=ref,
            amount=amount,
            sale_id=new_sale_id(),
            now=self._clock.now(),
            rate_limit=self._settings.sale_rate_limit,
            rate_window=int(self._settings.sale_rate_window),
            recheck_delay=self._first_recheck_delay(),
        )
        if isinstance(outcome, InFlight):
            return
        if isinstance(outcome, Rejected):
            log.info(logger, "sale.rejected", device=device_id, ref=ref, code=outcome.code)
            await self._notifier.send(device_id, _rejected(ref, outcome.code))
        elif isinstance(outcome, Existing):
            await self._answer_existing(outcome.sale)
        else:
            await self._open_new_sale(outcome)

    async def cancel_sale(self, device_id: str, sale_id: str) -> None:
        """Handle `sale.cancel`. A sale that was paid first stays paid."""
        now = self._clock.now()
        outcome = await self._db.run(
            ledger.cancel_sale,
            device_id=device_id,
            sale_id=sale_id,
            now=now,
            next_status_at=self._recheck_at(now),
        )
        sale = outcome.sale
        if sale is None:
            log.warning(logger, "sale.cancel_unknown", device=device_id)
            return
        if outcome.cancelled:
            log.info(logger, "sale.cancelled", device=device_id, sale=sale.id)
            self._wake_reconcile()
        if sale.state in _CLOSE_REASON:
            await self._notifier.send(device_id, _closed(sale))

    async def ready_message(self, device_id: str) -> dict[str, Any]:
        """The `ready` message: time, the shop's settings and the open sale, if any."""
        owner = await self._db.run(queries.device_with_merchant, device_id)
        if owner is None:
            raise RuntimeError("a connected device has no database row")
        merchant = owner[1]
        sale = await self._db.run(queries.get_open_sale, device_id)
        now = self._clock.now()
        return {
            "t": "ready",
            "time": now,
            "cfg": {
                "payee": merchant.name,
                "min": merchant.min_amount,
                "max": merchant.max_amount,
                "ttl": merchant.sale_ttl,
                "lang": merchant.lang,
            },
            "sale": _sale_fields(sale, now) if sale is not None and sale.has_qr else None,
        }

    # --- payments ------------------------------------------------------------

    async def record_notification(
        self, gateway: str, webhook: VerifiedWebhook, body_sha256: str
    ) -> NotificationResult:
        """Store one verified notification. Returns after the commit; nothing is sent yet."""
        result = await self._db.run(
            ledger.record_notification,
            gateway=gateway,
            # A gateway without event IDs is de-duplicated on the body itself.
            event_id=webhook.event_id or f"sha256:{body_sha256}",
            body_sha256=body_sha256,
            payments=webhook.payments,
            now=self._clock.now(),
        )
        if result.duplicate:
            log.info(logger, "webhook.duplicate", gateway=gateway)
        self._log_applied(gateway, result.applied, "webhook")
        return result

    async def record_status_payments(
        self, gateway: str, payments: tuple[PaymentEvent, ...]
    ) -> tuple[Applied, ...]:
        """Count payments found by a status check, then tell the devices."""
        if not payments:
            return ()
        applied = await self._db.run(
            ledger.record_status_payments,
            gateway=gateway,
            payments=payments,
            now=self._clock.now(),
        )
        self._log_applied(gateway, applied, "status")
        await self.deliver(applied)
        return applied

    async def deliver(self, applied: tuple[Applied, ...]) -> None:
        """Try to send the outbox of every device that just got a message."""
        for device_id in {item.device_id for item in applied if item.device_id}:
            await self._notifier.flush(device_id)

    # --- expiry (called by reconcile) ----------------------------------------

    async def expire_sale(self, sale: Sale) -> bool:
        """OPEN becomes EXPIRED, and the device is told. False if it was no longer open."""
        now = self._clock.now()
        expired = await self._db.run(
            ledger.expire_sale, sale_id=sale.id, now=now, next_status_at=self._recheck_at(now)
        )
        if expired is None:
            return False
        log.info(logger, "sale.expired", device=sale.device_id, sale=sale.id)
        await self._notifier.send(sale.device_id, _closed(expired))
        return True

    async def fail_stuck_sales(self, created_before: int) -> None:
        """Fail sales whose gateway call never returned, and tell their devices."""
        stuck = await self._db.run(
            ledger.fail_stuck_creating, created_before=created_before, now=self._clock.now()
        )
        for sale in stuck:
            log.warning(logger, "sale.failed", device=sale.device_id, sale=sale.id, why="stuck")
            await self._notifier.send(sale.device_id, _rejected(sale.ref, "gateway"))

    # --- internals -----------------------------------------------------------

    async def _open_new_sale(self, created: Created) -> None:
        sale = created.sale
        if created.replaced is not None:
            log.info(logger, "sale.replaced", device=sale.device_id, sale=created.replaced.id)
            closed = {"t": "sale.closed", "sale": created.replaced.id, "reason": "cancelled"}
            await self._notifier.send(sale.device_id, closed)
            self._wake_reconcile()
        try:
            qr = await self._ask_gateway(created)
        except Exception as exc:  # any adapter failure must end as FAILED, never as a stuck sale
            await self._fail(sale, type(exc).__name__)
            return
        problem = _qr_problem(qr, self._clock.now())
        if problem:
            await self._fail(sale, problem, gateway_ref=qr.reference or None)
            return
        await self._publish_qr(sale, qr)

    async def _ask_gateway(self, created: Created) -> QrCode:
        sale = created.sale
        adapter = self._gateways.get(sale.gateway)
        if adapter is None:
            raise GatewayError(f"gateway {sale.gateway!r} is not configured")
        request = QrRequest(
            sale_id=sale.id,
            device_id=sale.device_id,
            amount=sale.amount,
            payee_name=created.payee_name,
            expires_at=sale.expires_at,
        )
        async with asyncio.timeout(self._settings.gateway_timeout):
            return await adapter.create_qr(request)

    async def _publish_qr(self, sale: Sale, qr: QrCode) -> None:
        stored = await self._db.run(
            ledger.attach_qr,
            sale_id=sale.id,
            gateway_ref=qr.reference,
            upi=qr.upi,
            expires_at=min(sale.expires_at, qr.expires_at),
        )
        now = self._clock.now()
        if stored is None:
            # The sale was closed while the gateway was answering. Close the QR nobody will see.
            await self._db.run(
                ledger.keep_unused_qr, sale_id=sale.id, gateway_ref=qr.reference, now=now
            )
            self._wake_reconcile()
            return
        upi_bytes = len(qr.upi.encode())
        log.info(logger, "sale.open", device=sale.device_id, sale=sale.id, upi_bytes=upi_bytes)
        if upi_bytes > UPI_RECOMMENDED_MAX_BYTES:
            # Still shown, but with smaller QR modules than the display was sized for (UP-014).
            log.warning(logger, "sale.upi_long", sale=sale.id, upi_bytes=upi_bytes)
        await self._notifier.send(sale.device_id, {"t": "sale.qr", **_sale_fields(stored, now)})
        self._wake_reconcile()

    async def _fail(self, sale: Sale, why: str, gateway_ref: str | None = None) -> None:
        failed = await self._db.run(
            ledger.fail_sale, sale_id=sale.id, now=self._clock.now(), gateway_ref=gateway_ref
        )
        log.warning(logger, "sale.failed", device=sale.device_id, sale=sale.id, why=why)
        if failed:
            await self._notifier.send(sale.device_id, _rejected(sale.ref, "gateway"))
        if gateway_ref is not None:
            self._wake_reconcile()

    async def _answer_existing(self, sale: Sale) -> None:
        """A repeated `sale.create`: give the answer that sale already has."""
        if sale.state is SaleState.OPEN:
            message = {"t": "sale.qr", **_sale_fields(sale, self._clock.now())}
            await self._notifier.send(sale.device_id, message)
        elif sale.state is SaleState.FAILED:
            await self._notifier.send(sale.device_id, _rejected(sale.ref, "gateway"))
        elif sale.state in PAID_STATES:
            await self._resend_paid(sale)
        else:
            await self._notifier.send(sale.device_id, _closed(sale))

    async def _resend_paid(self, sale: Sale) -> None:
        """Send the sale's `sale.paid` again under its old number; the device de-duplicates."""
        items = await self._db.run(queries.outbox_for_sale, sale.device_id, sale.id)
        for item in items:
            if json.loads(item.payload).get("t") == "sale.paid":
                await self._notifier.resend(sale.device_id, item)

    def _first_recheck_delay(self) -> int | None:
        delays = self._settings.status_recheck_delays
        return delays[0] if delays else None

    def _recheck_at(self, closed_at: int) -> int | None:
        delay = self._first_recheck_delay()
        return None if delay is None else closed_at + delay

    def _log_applied(self, gateway: str, applied: tuple[Applied, ...], source: str) -> None:
        for item in applied:
            level = logging.INFO if item.kind is PaymentKind.SALE else logging.WARNING
            log.event(
                logger,
                level,
                f"payment.{item.kind}",
                gateway=gateway,
                payment=item.payment_id,
                amount=item.amount,
                sale=item.sale_id,
                device=item.device_id,
                source=source,
            )


def _qr_problem(qr: QrCode, now: int) -> str:
    """Why the gateway's answer cannot be shown, or an empty string."""
    if not qr.reference:
        return "no reference"
    if not qr.upi.startswith("upi://"):
        return "not a upi:// string"
    if len(qr.upi.encode()) > UPI_PROTOCOL_MAX_BYTES:
        return "upi string over 512 bytes"
    if qr.expires_at <= now:
        return "already expired"
    return ""


def _sale_fields(sale: Sale, now: int) -> dict[str, Any]:
    return {
        "ref": sale.ref,
        "sale": sale.id,
        "amount": sale.amount,
        "upi": sale.upi,
        "ttl": max(0, sale.expires_at - now),
    }


def _rejected(ref: str, code: str) -> dict[str, Any]:
    return {"t": "sale.rejected", "ref": ref, "code": code}


def _closed(sale: Sale) -> dict[str, Any]:
    return {"t": "sale.closed", "sale": sale.id, "reason": _CLOSE_REASON[sale.state]}
