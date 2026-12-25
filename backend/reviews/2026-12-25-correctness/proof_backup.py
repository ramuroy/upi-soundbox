"""Finding 5: copying the database file and then its -wal file can give a damaged copy.

This test states what should happen. It fails with the method the README names.
"""
# ruff: noqa: S101

from __future__ import annotations

import shutil
import sqlite3
from contextlib import closing
from pathlib import Path

from soundbox.gateways.base import PaymentEvent
from soundbox.sales import ledger
from soundbox.store import connect, migrate, queries

NOW = 1_800_000_000
DEVICE = "0" * 16
BEFORE, DURING = 300, 60


def test_a_copy_of_the_two_files_holds_every_payment_made_before_it(tmp_path: Path) -> None:
    source, copy = tmp_path / "soundbox.db", tmp_path / "copy.db"
    with closing(connect(source)) as conn:
        # SQLite moves the -wal into the database after 1,000 pages. 50 only keeps the test small.
        conn.execute("PRAGMA wal_autocheckpoint = 50")
        migrate(conn)
        merchant = queries.insert_merchant(
            conn,
            name="Test Kirana",
            gateway="mock",
            min_amount=100,
            max_amount=10_000_000,
            sale_ttl=300,
            lang="en",
            now=NOW,
        )
        queries.insert_device(
            conn, device_id=DEVICE, merchant_id=merchant, key_enc=b"x" * 60, now=NOW
        )

        def pay(number: int) -> None:
            ledger.record_notification(
                conn,
                gateway="mock",
                event_id=f"event-{number}",
                body_sha256="0" * 64,
                payments=(PaymentEvent(f"payment-{number}", None, 500, device_id=DEVICE),),
                now=NOW + number,
            )

        for number in range(BEFORE):
            pay(number)
        shutil.copy(source, copy)
        for number in range(BEFORE, BEFORE + DURING):  # the shops keep selling
            pay(number)
        shutil.copy(f"{source}-wal", f"{copy}-wal")
    with closing(sqlite3.connect(copy)) as conn:
        try:
            verdict = conn.execute("PRAGMA integrity_check").fetchone()[0]
            kept = conn.execute("SELECT COUNT(*) FROM payments").fetchone()[0]
        except sqlite3.DatabaseError as exc:
            verdict, kept = str(exc), None
    print(f"integrity check of the copy: {verdict}; payments in it: {kept}, at least {BEFORE} due")
    assert verdict == "ok"
    assert kept is not None and kept >= BEFORE
