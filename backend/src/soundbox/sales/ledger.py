"""Every database transaction that changes a sale, a payment or the outbox.

Each public function is one complete transaction that takes the write lock at
once (`BEGIN IMMEDIATE`). State changes are conditional on the state they
expect, so two events racing for the same sale (a cancel and a payment, two
copies of one notification) are settled by whichever commits first, and the
loser sees the new state.

The rules for payments are those of docs/architecture.md sections 5.3 to 5.5.
"""

from __future__ import annotations

import json
import sqlite3
from collections.abc import Sequence
from dataclasses import dataclass
from typing import Any

from soundbox.gateways.base import PaymentEvent
from soundbox.store import queries
from soundbox.store.db import write_txn
from soundbox.store.models import (
    UNPAID_CLOSED,
    PaymentKind,
    Sale,
    SaleState,
)

PAYER_MAX_CHARS = 32


# --- creating a sale ---------------------------------------------------------


@dataclass(frozen=True, slots=True)
class Created:
    """A new sale was stored. The gateway must now be asked for its QR."""

    sale: Sale
    payee_name: str
    replaced: Sale | None  # the device's previous open sale, now cancelled


@dataclass(frozen=True, slots=True)
class Existing:
    """The device already made a sale with this `ref`."""

    sale: Sale


@dataclass(frozen=True, slots=True)
class InFlight:
    """The same request is still waiting for the gateway. Its answer will follow."""


@dataclass(frozen=True, slots=True)
class Rejected:
    code: str  # "amount", "busy", "disabled" or "rate"


BeginOutcome = Created | Existing | InFlight | Rejected


def begin_sale(
    conn: sqlite3.Connection,
    *,
    device_id: str,
    ref: str,
    amount: int,
    sale_id: str,
    now: int,
    rate_limit: int,
    rate_window: int,
    recheck_delay: int | None,
) -> BeginOutcome:
    """Store a new open sale, or find the one this `ref` already made."""
    with write_txn(conn):
        existing = queries.get_sale_by_ref(conn, device_id, ref)
        if existing is not None:
            creating = existing.state is SaleState.OPEN and not existing.has_qr
            return InFlight() if creating else Existing(existing)
        owner = queries.device_with_merchant(conn, device_id)
        if owner is None or not owner[0].enabled or not owner[1].enabled:
            return Rejected("disabled")
        merchant = owner[1]
        if not merchant.min_amount <= amount <= merchant.max_amount:
            return Rejected("amount")
        if _sales_since(conn, device_id, now - rate_window) >= rate_limit:
            return Rejected("rate")
        open_sale = queries.get_open_sale(conn, device_id)
        if open_sale is not None and not open_sale.has_qr:
            return Rejected("busy")
        if open_sale is not None:
            next_status_at = None if recheck_delay is None else now + recheck_delay
            _close_unpaid(conn, open_sale.id, SaleState.CANCELLED, now, next_status_at)
        conn.execute(
            "INSERT INTO sales (id, device_id, ref, amount, state, gateway, created_at, "
            "expires_at) VALUES (?, ?, ?, ?, ?, ?, ?, ?)",
            (
                sale_id,
                device_id,
                ref,
                amount,
                SaleState.OPEN,
                merchant.gateway,
                now,
                now + merchant.sale_ttl,
            ),
        )
        return Created(
            sale=_require_sale(conn, sale_id), payee_name=merchant.name, replaced=open_sale
        )


def attach_qr(
    conn: sqlite3.Connection, *, sale_id: str, gateway_ref: str, upi: str, expires_at: int
) -> Sale | None:
    """Store the gateway's answer. None if the sale is no longer waiting for it."""
    with write_txn(conn):
        cursor = conn.execute(
            "UPDATE sales SET gateway_ref = ?, upi = ?, upi_bytes = ?, expires_at = ? "
            "WHERE id = ? AND state = ? AND upi IS NULL",
            (gateway_ref, upi, len(upi.encode()), expires_at, sale_id, SaleState.OPEN),
        )
        return _require_sale(conn, sale_id) if cursor.rowcount == 1 else None


def fail_sale(
    conn: sqlite3.Connection, *, sale_id: str, now: int, gateway_ref: str | None = None
) -> bool:
    """The gateway call failed: OPEN becomes FAILED.

    If the gateway did create a QR that cannot be used, its reference is kept
    so that `reconcile` closes it.
    """
    with write_txn(conn):
        cursor = conn.execute(
            "UPDATE sales SET state = ?, closed_at = ?, gateway_ref = COALESCE(?, gateway_ref), "
            "next_close_at = CASE WHEN ? IS NULL THEN NULL ELSE ? END "
            "WHERE id = ? AND state = ?",
            (SaleState.FAILED, now, gateway_ref, gateway_ref, now, sale_id, SaleState.OPEN),
        )
        return cursor.rowcount == 1


def keep_unused_qr(conn: sqlite3.Connection, *, sale_id: str, gateway_ref: str, now: int) -> None:
    """The gateway answered after the sale had already closed: remember the QR so it gets closed."""
    with write_txn(conn):
        conn.execute(
            "UPDATE sales SET gateway_ref = ?, next_close_at = ? "
            "WHERE id = ? AND gateway_ref IS NULL AND state != ?",
            (gateway_ref, now, sale_id, SaleState.OPEN),
        )


def fail_stuck_creating(conn: sqlite3.Connection, *, created_before: int, now: int) -> list[Sale]:
    """Fail sales whose gateway call never finished (the process died, or a bug)."""
    with write_txn(conn):
        stuck = queries.sales_stuck_creating(conn, created_before)
        for sale in stuck:
            conn.execute(
                "UPDATE sales SET state = ?, closed_at = ? WHERE id = ? AND state = ?",
                (SaleState.FAILED, now, sale.id, SaleState.OPEN),
            )
        return stuck


# --- closing a sale without payment ------------------------------------------


@dataclass(frozen=True, slots=True)
class CancelOutcome:
    cancelled: bool  # True if this call closed the sale
    sale: Sale | None  # the device's sale as it is now; None if it has no such sale


def cancel_sale(
    conn: sqlite3.Connection,
    *,
    device_id: str,
    sale_id: str,
    now: int,
    next_status_at: int | None,
) -> CancelOutcome:
    with write_txn(conn):
        sale = queries.get_sale(conn, sale_id)
        if sale is None or sale.device_id != device_id:
            return CancelOutcome(cancelled=False, sale=None)
        if sale.state is not SaleState.OPEN or not sale.has_qr:
            return CancelOutcome(cancelled=False, sale=sale)
        _close_unpaid(conn, sale_id, SaleState.CANCELLED, now, next_status_at)
        return CancelOutcome(cancelled=True, sale=_require_sale(conn, sale_id))


def expire_sale(
    conn: sqlite3.Connection, *, sale_id: str, now: int, next_status_at: int | None
) -> Sale | None:
    """OPEN becomes EXPIRED. None if the sale had already left OPEN."""
    with write_txn(conn):
        changed = _close_unpaid(conn, sale_id, SaleState.EXPIRED, now, next_status_at)
        return _require_sale(conn, sale_id) if changed else None


def _close_unpaid(
    conn: sqlite3.Connection,
    sale_id: str,
    state: SaleState,
    now: int,
    next_status_at: int | None,
) -> bool:
    """Leave OPEN without payment, and book the follow-up work for `reconcile`."""
    cursor = conn.execute(
        "UPDATE sales SET state = ?, closed_at = ?, "
        "next_close_at = CASE WHEN gateway_ref IS NULL THEN NULL ELSE ? END, "
        "next_status_at = CASE WHEN gateway_ref IS NULL THEN NULL ELSE ? END "
        "WHERE id = ? AND state = ?",
        (state, now, now, next_status_at, sale_id, SaleState.OPEN),
    )
    return cursor.rowcount == 1


# --- follow-up work bookkeeping (used by reconcile) --------------------------


def qr_close_done(conn: sqlite3.Connection, *, sale_id: str, now: int) -> None:
    with write_txn(conn):
        conn.execute(
            "UPDATE sales SET qr_closed_at = ?, next_close_at = NULL WHERE id = ?", (now, sale_id)
        )


def qr_close_not_needed(conn: sqlite3.Connection, *, sale_id: str) -> None:
    with write_txn(conn):
        conn.execute("UPDATE sales SET next_close_at = NULL WHERE id = ?", (sale_id,))


def qr_close_failed(conn: sqlite3.Connection, *, sale_id: str, retry_at: int | None) -> None:
    with write_txn(conn):
        conn.execute(
            "UPDATE sales SET close_attempts = close_attempts + 1, next_close_at = ? WHERE id = ?",
            (retry_at, sale_id),
        )


def status_checked(conn: sqlite3.Connection, *, sale_id: str, next_status_at: int | None) -> None:
    with write_txn(conn):
        conn.execute(
            "UPDATE sales SET status_checks = status_checks + 1, next_status_at = ? WHERE id = ?",
            (next_status_at, sale_id),
        )


# --- payments ----------------------------------------------------------------


@dataclass(frozen=True, slots=True)
class Applied:
    """What one newly counted payment turned out to be."""

    kind: PaymentKind
    payment_id: str
    amount: int
    sale_id: str | None
    device_id: str | None  # the device that now has a message waiting, if any


@dataclass(frozen=True, slots=True)
class NotificationResult:
    duplicate: bool  # the event ID had been handled before; nothing was done
    applied: tuple[Applied, ...] = ()


def record_notification(
    conn: sqlite3.Connection,
    *,
    gateway: str,
    event_id: str,
    body_sha256: str,
    payments: Sequence[PaymentEvent],
    now: int,
) -> NotificationResult:
    """Handle one verified gateway notification, exactly once (architecture section 5.3)."""
    with write_txn(conn):
        cursor = conn.execute(
            "INSERT INTO webhook_events (gateway, event_id, body_sha256, received_at, outcome) "
            "VALUES (?, ?, ?, ?, '') ON CONFLICT (gateway, event_id) DO NOTHING",
            (gateway, event_id, body_sha256, now),
        )
        if cursor.rowcount == 0:
            return NotificationResult(duplicate=True)
        applied = _apply_all(conn, gateway, payments, "webhook", now)
        conn.execute(
            "UPDATE webhook_events SET outcome = ? WHERE gateway = ? AND event_id = ?",
            (_outcome(payments, applied), gateway, event_id),
        )
        return NotificationResult(duplicate=False, applied=applied)


def record_status_payments(
    conn: sqlite3.Connection, *, gateway: str, payments: Sequence[PaymentEvent], now: int
) -> tuple[Applied, ...]:
    """Count payments learned from the gateway's status API, under the same rules."""
    with write_txn(conn):
        return _apply_all(conn, gateway, payments, "status", now)


def _apply_all(
    conn: sqlite3.Connection,
    gateway: str,
    payments: Sequence[PaymentEvent],
    source: str,
    now: int,
) -> tuple[Applied, ...]:
    results = (_apply_payment(conn, gateway, payment, source, now) for payment in payments)
    return tuple(result for result in results if result is not None)


def _outcome(payments: Sequence[PaymentEvent], applied: Sequence[Applied]) -> str:
    if not payments:
        return "ignored"
    if not applied:
        return "already-counted"
    return ",".join(item.kind for item in applied)


def _apply_payment(
    conn: sqlite3.Connection, gateway: str, payment: PaymentEvent, source: str, now: int
) -> Applied | None:
    """Count one payment. None if it had been counted before."""
    sale = None
    if payment.reference is not None:
        sale = queries.get_sale_by_gateway_ref(conn, gateway, payment.reference)
    kind = _classify(sale, payment)
    device_id = sale.device_id if sale else _known_device(conn, payment.device_id)
    payer = mask_payer(payment.payer)
    cursor = conn.execute(
        "INSERT INTO payments (gateway, gateway_payment_id, gateway_ref, amount, payer_masked, "
        "sale_id, device_id, kind, source, received_at) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?) "
        "ON CONFLICT (gateway, gateway_payment_id) DO NOTHING",
        (
            gateway,
            payment.payment_id,
            payment.reference,
            payment.amount,
            payer,
            sale.id if sale else None,
            device_id,
            kind,
            source,
            now,
        ),
    )
    if cursor.rowcount == 0:
        return None
    if sale is not None and kind in (PaymentKind.SALE, PaymentKind.LATE):
        _mark_paid(conn, sale, kind, now)
    if device_id is not None:
        message = _device_message(kind, sale, payment.amount, payer)
        _enqueue(conn, device_id, message, sale.id if sale else None, now)
    return Applied(
        kind=kind,
        payment_id=payment.payment_id,
        amount=payment.amount,
        sale_id=sale.id if sale else None,
        device_id=device_id,
    )


def _classify(sale: Sale | None, payment: PaymentEvent) -> PaymentKind:
    if sale is None:
        return PaymentKind.ORPHAN
    if payment.amount != sale.amount:
        return PaymentKind.MISMATCH
    if sale.state is SaleState.OPEN:
        return PaymentKind.SALE
    if sale.state in UNPAID_CLOSED:
        return PaymentKind.LATE
    return PaymentKind.EXTRA


_MARK_PAID = (
    "UPDATE sales SET state = 'PAID', paid_at = ?, closed_at = COALESCE(closed_at, ?), "
    "next_close_at = NULL, next_status_at = NULL WHERE id = ? AND state = 'OPEN'"
)
_MARK_PAID_LATE = (
    "UPDATE sales SET state = 'PAID_LATE', paid_at = ?, closed_at = COALESCE(closed_at, ?), "
    "next_close_at = NULL, next_status_at = NULL "
    "WHERE id = ? AND state IN ('EXPIRED', 'CANCELLED', 'FAILED')"
)


def _mark_paid(conn: sqlite3.Connection, sale: Sale, kind: PaymentKind, now: int) -> None:
    """OPEN becomes PAID; a sale that closed unpaid becomes PAID_LATE."""
    statement = _MARK_PAID if kind is PaymentKind.SALE else _MARK_PAID_LATE
    cursor = conn.execute(statement, (now, now, sale.id))
    if cursor.rowcount != 1:
        raise RuntimeError("sale changed state inside a write transaction")


def _device_message(
    kind: PaymentKind, sale: Sale | None, amount: int, payer: str | None
) -> dict[str, Any]:
    if kind is PaymentKind.MISMATCH or sale is None:
        code = "mismatch" if kind is PaymentKind.MISMATCH else "orphan"
        return {"t": "alert", "code": code, "amount": amount}
    message: dict[str, Any] = {
        "t": "sale.paid",
        "sale": sale.id,
        "ref": sale.ref,
        "amount": sale.amount,
        "late": kind is not PaymentKind.SALE,
    }
    if payer:
        message["payer"] = payer
    return message


def _enqueue(
    conn: sqlite3.Connection,
    device_id: str,
    message: dict[str, Any],
    sale_id: str | None,
    now: int,
) -> int:
    """Put a reliable message in the device's outbox under its next number."""
    row = conn.execute("SELECT next_msg FROM devices WHERE id = ?", (device_id,)).fetchone()
    msg = int(row["next_msg"])
    conn.execute(
        "INSERT INTO outbox (device_id, msg, payload, sale_id, created_at) VALUES (?, ?, ?, ?, ?)",
        (device_id, msg, json.dumps(message, ensure_ascii=False), sale_id, now),
    )
    conn.execute("UPDATE devices SET next_msg = ? WHERE id = ?", (msg + 1, device_id))
    return msg


def _known_device(conn: sqlite3.Connection, device_id: str | None) -> str | None:
    if device_id is None or queries.get_device(conn, device_id) is None:
        return None
    return device_id


def _sales_since(conn: sqlite3.Connection, device_id: str, since: int) -> int:
    row = conn.execute(
        "SELECT COUNT(*) FROM sales WHERE device_id = ? AND created_at > ?", (device_id, since)
    ).fetchone()
    return int(row[0])


def _require_sale(conn: sqlite3.Connection, sale_id: str) -> Sale:
    sale = queries.get_sale(conn, sale_id)
    if sale is None:
        raise RuntimeError("sale vanished inside a write transaction")
    return sale


def mask_payer(raw: str | None) -> str | None:
    """Reduce a payer name or UPI address to something that identifies nobody.

    `ramesh.kumar@okaxis` becomes `ra***@okaxis`; `Ramesh Kumar` becomes `Ra***`.
    At most two characters of the name survive, and never the whole of it.
    Only the masked form is ever stored or sent to a device.
    """
    if raw is None:
        return None
    text = "".join(ch for ch in raw if ch.isprintable()).strip()
    if not text:
        return None
    local, at, handle = text.partition("@")
    shown = local[: max(0, min(2, len(local) - 2))]
    masked = shown + "***" + (at + handle if at else "")
    return masked[:PAYER_MAX_CHARS]
