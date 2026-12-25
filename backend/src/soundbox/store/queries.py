"""Queries. Every function takes the connection first and runs synchronously.

Reads live here, with the writes that do not touch a sale (merchants, devices,
acknowledgements, firmware offers). Everything that changes a sale, a payment
or the outbox is a transaction in `soundbox.sales.ledger`.
"""

from __future__ import annotations

import sqlite3
from collections.abc import Callable
from dataclasses import dataclass

from soundbox.store.db import read_txn, write_txn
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

OTA_RESULTS_KEPT = 20  # per device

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


def disabled_device_ids(conn: sqlite3.Connection) -> list[str]:
    return [row[0] for row in conn.execute("SELECT id FROM devices WHERE enabled = 0")]


def replace_device_keys(conn: sqlite3.Connection, rewrap: Callable[[str, bytes], bytes]) -> int:
    """Store every device key as `rewrap(device_id, key_enc)` gives it: all of them or none."""
    with write_txn(conn):
        devices = list_devices(conn)
        for device in devices:
            conn.execute(
                "UPDATE devices SET key_enc = ? WHERE id = ?",
                (rewrap(device.id, device.key_enc), device.id),
            )
    return len(devices)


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


def last_unpaid_sale(conn: sqlite3.Connection, device_id: str) -> Sale | None:
    """The sale that this device showed last of those that closed without a payment.

    A device has one open sale at a time, so the newest one is also the one that
    closed last. A sale without a QR was never on the screen.
    """
    row = conn.execute(
        "SELECT * FROM sales WHERE device_id = ? AND state IN ('EXPIRED', 'CANCELLED', 'FAILED') "
        "AND upi IS NOT NULL ORDER BY created_at DESC, closed_at DESC LIMIT 1",
        (device_id,),
    ).fetchone()
    return sale_from_row(row) if row else None


@dataclass(frozen=True, slots=True)
class DeviceSnapshot:
    """What a device that has just connected must be told."""

    merchant: Merchant
    waiting: list[OutboxMessage]  # reliable messages it has not acknowledged
    open_sale: Sale | None
    last_unpaid: Sale | None


def device_snapshot(conn: sqlite3.Connection, device_id: str) -> DeviceSnapshot | None:
    """All of it as of one moment.

    A payment stored between two of these reads would give a sale that is no
    longer open and no message that says why.
    """
    with read_txn(conn):
        owner = device_with_merchant(conn, device_id)
        if owner is None:
            return None
        return DeviceSnapshot(
            merchant=owner[1],
            waiting=unacked_outbox(conn, device_id),
            open_sale=get_open_sale(conn, device_id),
            last_unpaid=last_unpaid_sale(conn, device_id),
        )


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


def count_sales(conn: sqlite3.Connection, device_id: str | None = None) -> int:
    if device_id is None:
        return count_rows(conn, "sales")
    row = conn.execute("SELECT COUNT(*) FROM sales WHERE device_id = ?", (device_id,)).fetchone()
    return int(row[0])


def sales_due_to_expire(conn: sqlite3.Connection, now: int) -> list[Sale]:
    """Open sales whose time is up, without those that wait for their next status check."""
    rows = conn.execute(
        "SELECT * FROM sales WHERE state = ? AND upi IS NOT NULL AND expires_at <= ? "
        "AND (next_status_at IS NULL OR next_status_at <= ?) ORDER BY expires_at",
        (SaleState.OPEN, now, now),
    ).fetchall()
    return [sale_from_row(row) for row in rows]


def sales_stuck_creating(conn: sqlite3.Connection, created_before: int | None) -> list[Sale]:
    """Sales without a QR that were made before a moment. None: all of them."""
    rows = conn.execute(
        "SELECT * FROM sales WHERE state = ? AND upi IS NULL AND (? IS NULL OR created_at < ?)",
        (SaleState.OPEN, created_before, created_before),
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
    """Sales that have closed. Open ones are in `sales_due_to_expire`."""
    rows = conn.execute(
        "SELECT * FROM sales WHERE next_status_at IS NOT NULL AND next_status_at <= ? "
        "AND state != ? ORDER BY next_status_at",
        (now, SaleState.OPEN),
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


def count_payments(conn: sqlite3.Connection, kind: str | None = None) -> int:
    if kind is None:
        return count_rows(conn, "payments")
    return int(conn.execute("SELECT COUNT(*) FROM payments WHERE kind = ?", (kind,)).fetchone()[0])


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
) -> bool:
    """Keep a device's report on the version on offer. False, and nothing kept, for any other.

    Only the last few of each device stay, so one device cannot fill the disk.
    """
    with write_txn(conn):
        offer = get_firmware_offer(conn)
        if offer is None or offer.version != version:
            return False
        conn.execute(
            "INSERT INTO ota_results (device_id, version, ok, detail, received_at) "
            "VALUES (?, ?, ?, ?, ?)",
            (device_id, version, int(ok), detail, now),
        )
        conn.execute(
            "DELETE FROM ota_results WHERE device_id = ? AND id NOT IN "
            "(SELECT id FROM ota_results WHERE device_id = ? ORDER BY id DESC LIMIT ?)",
            (device_id, device_id, OTA_RESULTS_KEPT),
        )
        return True
