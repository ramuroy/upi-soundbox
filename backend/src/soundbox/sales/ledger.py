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

from soundbox.gateways.base import PaymentEvent, QrState, QrStatus
from soundbox.store import queries
from soundbox.store.db import write_txn
from soundbox.store.models import (
    PAID_STATES,
    UNPAID_CLOSED,
    PaymentKind,
    Sale,
    SaleState,
)

PAYER_MAX_CHARS = 32

# JSON numbers are exact below 2^53 (protocol section 6). A device that reports a
# number this close to it is not followed: too few numbers would be left.
HIGHEST_MSG_TO_FOLLOW = 2**53 - 2**20

# While the gateway does not answer: 1, 2, 4 ... 256 minutes, then every 6 hours.
# The 21st try in a row comes after a little more than 3 days, and is the last.
RETRY_FIRST = 60
RETRY_LONGEST = 6 * 3600
RETRIES = 21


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
    rules: CheckRules,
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
        if _sales_between(conn, device_id, now - rate_window, now) >= rate_limit:
            return Rejected("rate")
        open_sale = queries.get_open_sale(conn, device_id)
        if open_sale is not None and not open_sale.has_qr:
            return Rejected("busy")
        if open_sale is not None:
            _close_unpaid(conn, open_sale, SaleState.CANCELLED, now, rules)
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


def fail_stuck_creating(
    conn: sqlite3.Connection, *, created_before: int | None, now: int
) -> list[Sale]:
    """Fail sales whose gateway call never finished (the process died, or a bug).

    `created_before=None` fails every sale without a QR, also one that a wrong
    clock dated in the future.
    """
    with write_txn(conn):
        stuck = queries.sales_stuck_creating(conn, created_before)
        for sale in stuck:
            conn.execute(
                "UPDATE sales SET state = ?, closed_at = ? WHERE id = ? AND state = ?",
                (SaleState.FAILED, now, sale.id, SaleState.OPEN),
            )
        return stuck


# --- asking the gateway about a sale -----------------------------------------


@dataclass(frozen=True, slots=True)
class CheckRules:
    """How often the gateway may be asked about one sale (`Settings` holds the numbers)."""

    answers_max: int  # answered checks in a sale's whole life
    pending_delay: int  # seconds to the next check while the gateway says "pending"
    silent_delay: int  # seconds to the second try when it did not answer
    late_delays: tuple[int, ...]  # seconds after the sale closed


@dataclass(frozen=True, slots=True)
class Checked:
    applied: tuple[Applied, ...]
    sale: Sale  # as this check left it
    closed: bool  # True if this check closed the sale without a payment
    gave_up: bool  # True if the gateway has not answered for days and is not asked again


def record_check(
    conn: sqlite3.Connection, *, sale_id: str, answer: QrStatus | None, rules: CheckRules, now: int
) -> Checked:
    """Book one status check with everything it found. `answer` is None if none came.

    The payments and the booking are one transaction: a check whose result was
    not stored has not taken place, and is made again.
    """
    with write_txn(conn):
        gateway = _require_sale(conn, sale_id).gateway
        if answer is None:
            applied: tuple[Applied, ...] = ()
            conn.execute(
                "UPDATE sales SET status_misses = status_misses + 1 WHERE id = ?", (sale_id,)
            )
        else:
            applied = _apply_all(conn, gateway, answer.payments, "status", now)
            conn.execute(
                "UPDATE sales SET status_checks = status_checks + 1, status_misses = 0, "
                "status_answer = ? WHERE id = ?",
                (answer.state, sale_id),
            )
        sale = _require_sale(conn, sale_id)
        closed = False
        if sale.state is SaleState.OPEN:
            delay = _delay_before_closing(sale, rules)
            if delay is None:
                closed = _close_unpaid(conn, sale, SaleState.EXPIRED, now, rules)
            else:
                _set_next_check(conn, sale_id, now + delay)
        elif sale.state not in PAID_STATES:
            _set_next_check(
                conn, sale_id, _next_late_check(sale, sale.closed_at or now, now, rules)
            )
        sale = _require_sale(conn, sale_id)
        gave_up = answer is None and sale.next_status_at is None and sale.state in UNPAID_CLOSED
        return Checked(applied=applied, sale=sale, closed=closed, gave_up=gave_up)


def _delay_before_closing(sale: Sale, rules: CheckRules) -> int | None:
    """Seconds to wait before asking about a sale again whose time is up. None: close it now.

    One answer is always kept back for after the sale has closed, or a payment
    that was pending all the time would never be looked for again.
    """
    if sale.status_misses:
        return rules.silent_delay if sale.status_misses == 1 else None
    if sale.status_answer in (QrState.CLOSED, QrState.PAID):
        return None  # PAID and still open: paid with another amount, and that was recorded
    return rules.pending_delay if sale.status_checks < rules.answers_max - 1 else None


def _next_late_check(sale: Sale, closed_at: int, now: int, rules: CheckRules) -> int | None:
    """When to ask about a sale that closed unpaid. None: not again.

    Only answers use up the few checks NPCI allows. A try without an answer is
    repeated with growing gaps, because the payment may be there.
    """
    if sale.status_misses:
        gap = min(RETRY_FIRST * 2 ** (sale.status_misses - 1), RETRY_LONGEST)
        return now + gap if sale.status_misses < RETRIES else None
    if sale.status_checks >= rules.answers_max:
        return None
    return next((closed_at + d for d in rules.late_delays if closed_at + d > now), None)


def _set_next_check(conn: sqlite3.Connection, sale_id: str, at: int | None) -> None:
    conn.execute("UPDATE sales SET next_status_at = ? WHERE id = ?", (at, sale_id))


def ask_again_now(conn: sqlite3.Connection, *, sale_id: str, now: int) -> bool:
    """For the operator: have the server ask the gateway about a sale that closed unpaid."""
    with write_txn(conn):
        cursor = conn.execute(
            "UPDATE sales SET next_status_at = ?, status_misses = 0 WHERE id = ? "
            "AND state IN ('EXPIRED', 'CANCELLED') AND gateway_ref IS NOT NULL",
            (now, sale_id),
        )
        return cursor.rowcount == 1


# --- closing a sale without payment ------------------------------------------


@dataclass(frozen=True, slots=True)
class CancelOutcome:
    cancelled: bool  # True if this call closed the sale
    sale: Sale | None  # the device's sale as it is now; None if it has no such sale


def cancel_sale(
    conn: sqlite3.Connection, *, device_id: str, sale_id: str, rules: CheckRules, now: int
) -> CancelOutcome:
    with write_txn(conn):
        sale = queries.get_sale(conn, sale_id)
        if sale is None or sale.device_id != device_id:
            return CancelOutcome(cancelled=False, sale=None)
        if sale.state is not SaleState.OPEN or not sale.has_qr:
            return CancelOutcome(cancelled=False, sale=sale)
        _close_unpaid(conn, sale, SaleState.CANCELLED, now, rules)
        return CancelOutcome(cancelled=True, sale=_require_sale(conn, sale_id))


def _close_unpaid(
    conn: sqlite3.Connection, sale: Sale, state: SaleState, now: int, rules: CheckRules
) -> bool:
    """Leave OPEN without payment, and book the follow-up work for `reconcile`."""
    next_check = _next_late_check(sale, now, now, rules)
    cursor = conn.execute(
        "UPDATE sales SET state = ?, closed_at = ?, "
        "next_close_at = CASE WHEN gateway_ref IS NULL THEN NULL ELSE ? END, "
        "next_status_at = CASE WHEN gateway_ref IS NULL THEN NULL ELSE ? END "
        "WHERE id = ? AND state = ?",
        (state, now, now, next_check, sale.id, SaleState.OPEN),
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
        "sale_id, device_id, kind, source, received_at, paid_at) "
        "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?) "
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
            payment.paid_at,
        ),
    )
    if cursor.rowcount == 0:
        return None
    if sale is not None and kind in (PaymentKind.SALE, PaymentKind.LATE):
        _mark_paid(conn, sale, kind, now)
    if device_id is not None:
        message = _device_message(kind, sale, payment.amount, payer)
        paid_at = now if payment.paid_at is None else payment.paid_at
        sale_id = sale.id if sale else None
        _enqueue(conn, device_id, message, sale_id=sale_id, paid_at=paid_at, now=now)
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
    *,
    sale_id: str | None,
    paid_at: int,
    now: int,
) -> int:
    """Put a reliable message in the device's outbox under its next number.

    A device never forgets the highest number it has handled, and it
    acknowledges a lower one without a word (protocol section 6). So numbers must
    not start again when a backup is restored or a device is registered in a new
    database. That is why they follow the clock: at least the present time in
    milliseconds, which is above every number given before.

    Messages that were already waiting when the backup was made come back with
    their old numbers, and that is right. If the device's number is above them,
    it handled them before the failure, because messages reach a device in the
    order of their numbers; it acknowledges them again and stays silent. If not,
    it has never heard them, and announces them now.
    """
    row = conn.execute("SELECT next_msg FROM devices WHERE id = ?", (device_id,)).fetchone()
    msg = max(int(row["next_msg"]), now * 1000)
    conn.execute(
        "INSERT INTO outbox (device_id, msg, payload, sale_id, created_at, paid_at) "
        "VALUES (?, ?, ?, ?, ?, ?)",
        (device_id, msg, json.dumps(message, ensure_ascii=False), sale_id, now, paid_at),
    )
    conn.execute("UPDATE devices SET next_msg = ? WHERE id = ?", (msg + 1, device_id))
    return msg


@dataclass(frozen=True, slots=True)
class NumberClash:
    """The device has handled a higher number than this database ever gave."""

    next_msg: int  # what the next number was
    waiting: int  # messages in the outbox that the device will take for old ones
    followed: bool  # True if the next number is now above the device's


def continue_above(conn: sqlite3.Connection, *, device_id: str, last: int) -> NumberClash | None:
    """Make sure that the device's next message has a higher number than its `last`.

    With numbers from the clock this only matters if the clock has gone back as
    well. Messages made in between cannot be told from old ones that the device
    has handled, so they keep their numbers and are counted for the operator.
    """
    with write_txn(conn):
        row = conn.execute("SELECT next_msg FROM devices WHERE id = ?", (device_id,)).fetchone()
        if last < row["next_msg"]:
            return None
        followed = last <= HIGHEST_MSG_TO_FOLLOW
        if followed:
            conn.execute("UPDATE devices SET next_msg = ? WHERE id = ?", (last + 1, device_id))
        waiting = conn.execute(
            "SELECT COUNT(*) FROM outbox WHERE device_id = ? AND acked_at IS NULL AND msg <= ?",
            (device_id, last),
        ).fetchone()[0]
        return NumberClash(next_msg=row["next_msg"], waiting=waiting, followed=followed)


# --- deleting old data -------------------------------------------------------


def forget_old(conn: sqlite3.Connection, *, before: int, limit: int) -> int:
    """Delete what is no longer needed from before a moment, at most `limit` rows of each kind.

    Payers' masked names go, wherever they are kept, with acknowledged messages
    and handled notifications. Sales and payments stay. Returns the rows changed.

    A notification that comes again after its event was deleted still counts
    once: the unique key of `payments` is what decides (architecture section 5.3).
    """
    statements = (
        "UPDATE payments SET payer_masked = NULL WHERE id IN (SELECT id FROM payments "
        "WHERE payer_masked IS NOT NULL AND received_at < ? LIMIT ?)",
        "DELETE FROM webhook_events WHERE id IN "
        "(SELECT id FROM webhook_events WHERE received_at < ? LIMIT ?)",
        "DELETE FROM outbox WHERE (device_id, msg) IN "
        "(SELECT device_id, msg FROM outbox WHERE created_at < ? AND acked_at IS NOT NULL LIMIT ?)",
        # Never acknowledged: the device is gone, but its message holds a payer too.
        "UPDATE outbox SET payload = json_remove(payload, '$.payer') WHERE (device_id, msg) IN "
        "(SELECT device_id, msg FROM outbox WHERE created_at < ? "
        "AND json_extract(payload, '$.payer') IS NOT NULL LIMIT ?)",
    )
    with write_txn(conn):
        return sum(conn.execute(sql, (before, limit)).rowcount for sql in statements)


# --- helpers -----------------------------------------------------------------


def _known_device(conn: sqlite3.Connection, device_id: str | None) -> str | None:
    if device_id is None or queries.get_device(conn, device_id) is None:
        return None
    return device_id


def _sales_between(conn: sqlite3.Connection, device_id: str, after: int, until: int) -> int:
    """Sales made in a period. Its end matters: a clock set back leaves sales in the future."""
    row = conn.execute(
        "SELECT COUNT(*) FROM sales WHERE device_id = ? AND created_at > ? AND created_at <= ?",
        (device_id, after, until),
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
