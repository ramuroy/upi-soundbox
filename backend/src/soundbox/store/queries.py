"""Queries. Every function takes the connection first and runs synchronously.

Reads live here, with the writes that do not touch a sale (merchants, devices,
acknowledgements, firmware offers). Everything that changes a sale, a payment
or the outbox is a transaction in `soundbox.sales.ledger`.
"""

from __future__ import annotations

import sqlite3

from soundbox.store.db import write_txn
from soundbox.store.models import (
    Device,
    FirmwareOffer,
    Merchant,
    OutboxMessage,
    Payment,
    Sale,
    SaleState,
    device_from_row,
    merchant_from_row,
    outbox_from_row,
    payment_from_row,
    sale_from_row,
)

# --- merchants ---------------------------------------------------------------


def insert_merchant(
    conn: sqlite3.Connection,
    *,
    name: str,
    gateway: str,
    min_amount: int,
    max_amount: int,
    sale_ttl: int,
    lang: str,
    now: int,
) -> int:
    with write_txn(conn):
        cursor = conn.execute(
            "INSERT INTO merchants (name, gateway, min_amount, max_amount, sale_ttl, lang, "
            "created_at) VALUES (?, ?, ?, ?, ?, ?, ?)",
            (name, gateway, min_amount, max_amount, sale_ttl, lang, now),
        )
    return int(cursor.lastrowid or 0)


def get_merchant(conn: sqlite3.Connection, merchant_id: int) -> Merchant | None:
    row = conn.execute("SELECT * FROM merchants WHERE id = ?", (merchant_id,)).fetchone()
    return merchant_from_row(row) if row else None


def list_merchants(conn: sqlite3.Connection) -> list[Merchant]:
    rows = conn.execute("SELECT * FROM merchants ORDER BY id").fetchall()
    return [merchant_from_row(row) for row in rows]


def set_merchant_enabled(conn: sqlite3.Connection, merchant_id: int, enabled: bool) -> bool:
    with write_txn(conn):
        cursor = conn.execute(
            "UPDATE merchants SET enabled = ? WHERE id = ?", (int(enabled), merchant_id)
        )
    return cursor.rowcount == 1


# --- devices -----------------------------------------------------------------


def insert_device(
    conn: sqlite3.Connection, *, device_id: str, merchant_id: int, key_enc: bytes, now: int
) -> None:
    with write_txn(conn):
        conn.execute(
            "INSERT INTO devices (id, merchant_id, key_enc, created_at) VALUES (?, ?, ?, ?)",
            (device_id, merchant_id, key_enc, now),
        )


def get_device(conn: sqlite3.Connection, device_id: str) -> Device | None:
    row = conn.execute("SELECT * FROM devices WHERE id = ?", (device_id,)).fetchone()
    return device_from_row(row) if row else None


def list_devices(conn: sqlite3.Connection) -> list[Device]:
    rows = conn.execute("SELECT * FROM devices ORDER BY created_at, id").fetchall()
    return [device_from_row(row) for row in rows]


def set_device_enabled(conn: sqlite3.Connection, device_id: str, enabled: bool) -> bool:
    with write_txn(conn):
        cursor = conn.execute(
            "UPDATE devices SET enabled = ? WHERE id = ?", (int(enabled), device_id)
        )
    return cursor.rowcount == 1


def mark_device_seen(conn: sqlite3.Connection, device_id: str, fw: str, now: int) -> None:
    with write_txn(conn):
        conn.execute("UPDATE devices SET last_seen = ?, fw = ? WHERE id = ?", (now, fw, device_id))


def save_device_status(conn: sqlite3.Connection, device_id: str, status: str, now: int) -> None:
    with write_txn(conn):
        conn.execute(
            "UPDATE devices SET last_seen = ?, last_status = ? WHERE id = ?",
            (now, status, device_id),
        )


def device_with_merchant(
    conn: sqlite3.Connection, device_id: str
) -> tuple[Device, Merchant] | None:
    device = get_device(conn, device_id)
    if device is None:
        return None
    merchant = get_merchant(conn, device.merchant_id)
    if merchant is None:
        return None
    return device, merchant


# --- sales (read only) -------------------------------------------------------


def get_sale(conn: sqlite3.Connection, sale_id: str) -> Sale | None:
    row = conn.execute("SELECT * FROM sales WHERE id = ?", (sale_id,)).fetchone()
    return sale_from_row(row) if row else None


def get_sale_by_ref(conn: sqlite3.Connection, device_id: str, ref: str) -> Sale | None:
    row = conn.execute(
        "SELECT * FROM sales WHERE device_id = ? AND ref = ?", (device_id, ref)
    ).fetchone()
    return sale_from_row(row) if row else None


def get_open_sale(conn: sqlite3.Connection, device_id: str) -> Sale | None:
    row = conn.execute(
        "SELECT * FROM sales WHERE device_id = ? AND state = ?", (device_id, SaleState.OPEN)
    ).fetchone()
    return sale_from_row(row) if row else None


def get_sale_by_gateway_ref(conn: sqlite3.Connection, gateway: str, reference: str) -> Sale | None:
    row = conn.execute(
        "SELECT * FROM sales WHERE gateway = ? AND gateway_ref = ?", (gateway, reference)
    ).fetchone()
    return sale_from_row(row) if row else None


def list_sales(
    conn: sqlite3.Connection, *, device_id: str | None = None, limit: int = 50
) -> list[Sale]:
    if device_id is None:
        rows = conn.execute(
            "SELECT * FROM sales ORDER BY created_at DESC, id DESC LIMIT ?", (limit,)
        ).fetchall()
    else:
        rows = conn.execute(
            "SELECT * FROM sales WHERE device_id = ? ORDER BY created_at DESC, id DESC LIMIT ?",
            (device_id, limit),
        ).fetchall()
    return [sale_from_row(row) for row in rows]


def sales_due_to_expire(conn: sqlite3.Connection, now: int) -> list[Sale]:
    rows = conn.execute(
        "SELECT * FROM sales WHERE state = ? AND upi IS NOT NULL AND expires_at <= ? "
        "ORDER BY expires_at",
        (SaleState.OPEN, now),
    ).fetchall()
    return [sale_from_row(row) for row in rows]


def sales_stuck_creating(conn: sqlite3.Connection, created_before: int) -> list[Sale]:
    rows = conn.execute(
        "SELECT * FROM sales WHERE state = ? AND upi IS NULL AND created_at < ?",
        (SaleState.OPEN, created_before),
    ).fetchall()
    return [sale_from_row(row) for row in rows]


def sales_with_qr_to_close(conn: sqlite3.Connection, now: int) -> list[Sale]:
    rows = conn.execute(
        "SELECT * FROM sales WHERE next_close_at IS NOT NULL AND next_close_at <= ? "
        "ORDER BY next_close_at",
        (now,),
    ).fetchall()
    return [sale_from_row(row) for row in rows]


def sales_due_for_status_check(conn: sqlite3.Connection, now: int) -> list[Sale]:
    rows = conn.execute(
        "SELECT * FROM sales WHERE next_status_at IS NOT NULL AND next_status_at <= ? "
        "ORDER BY next_status_at",
        (now,),
    ).fetchall()
    return [sale_from_row(row) for row in rows]


# --- payments and events (read only) -----------------------------------------


def list_payments(
    conn: sqlite3.Connection, *, kind: str | None = None, limit: int = 50
) -> list[Payment]:
    if kind is None:
        rows = conn.execute("SELECT * FROM payments ORDER BY id DESC LIMIT ?", (limit,)).fetchall()
    else:
        rows = conn.execute(
            "SELECT * FROM payments WHERE kind = ? ORDER BY id DESC LIMIT ?", (kind, limit)
        ).fetchall()
    return [payment_from_row(row) for row in rows]


def count_rows(conn: sqlite3.Connection, table: str) -> int:
    if table not in {"sales", "payments", "webhook_events", "outbox", "devices", "merchants"}:
        raise ValueError("unknown table")
    return int(conn.execute(f"SELECT COUNT(*) FROM {table}").fetchone()[0])  # noqa: S608


# --- outbox ------------------------------------------------------------------


def unacked_outbox(
    conn: sqlite3.Connection, device_id: str, after_msg: int = 0
) -> list[OutboxMessage]:
    rows = conn.execute(
        "SELECT * FROM outbox WHERE device_id = ? AND acked_at IS NULL AND msg > ? ORDER BY msg",
        (device_id, after_msg),
    ).fetchall()
    return [outbox_from_row(row) for row in rows]


def outbox_for_sale(conn: sqlite3.Connection, device_id: str, sale_id: str) -> list[OutboxMessage]:
    rows = conn.execute(
        "SELECT * FROM outbox WHERE device_id = ? AND sale_id = ? ORDER BY msg",
        (device_id, sale_id),
    ).fetchall()
    return [outbox_from_row(row) for row in rows]


def ack_outbox(conn: sqlite3.Connection, device_id: str, msg: int, now: int) -> bool:
    """Record the device's acknowledgement. True if this was the first one."""
    with write_txn(conn):
        cursor = conn.execute(
            "UPDATE outbox SET acked_at = ? WHERE device_id = ? AND msg = ? AND acked_at IS NULL",
            (now, device_id, msg),
        )
    return cursor.rowcount == 1


# --- firmware ----------------------------------------------------------------


def set_firmware_offer(conn: sqlite3.Connection, offer: FirmwareOffer, now: int) -> None:
    with write_txn(conn):
        conn.execute(
            "INSERT INTO firmware_offer (id, version, url, sha256, size, created_at) "
            "VALUES (1, ?, ?, ?, ?, ?) ON CONFLICT (id) DO UPDATE SET version = excluded.version, "
            "url = excluded.url, sha256 = excluded.sha256, size = excluded.size, "
            "created_at = excluded.created_at",
            (offer.version, offer.url, offer.sha256, offer.size, now),
        )


def clear_firmware_offer(conn: sqlite3.Connection) -> None:
    with write_txn(conn):
        conn.execute("DELETE FROM firmware_offer")


def get_firmware_offer(conn: sqlite3.Connection) -> FirmwareOffer | None:
    row = conn.execute("SELECT * FROM firmware_offer WHERE id = 1").fetchone()
    if row is None:
        return None
    return FirmwareOffer(
        version=row["version"], url=row["url"], sha256=row["sha256"], size=row["size"]
    )


def insert_ota_result(
    conn: sqlite3.Connection, *, device_id: str, version: str, ok: bool, detail: str, now: int
) -> None:
    with write_txn(conn):
        conn.execute(
            "INSERT INTO ota_results (device_id, version, ok, detail, received_at) "
            "VALUES (?, ?, ?, ?, ?)",
            (device_id, version, int(ok), detail, now),
        )
