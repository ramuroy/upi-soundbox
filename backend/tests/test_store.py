"""The database: migrations, pragmas and the unique keys that enforce the rules."""

from __future__ import annotations

import sqlite3
import stat
import threading
from collections.abc import Callable, Iterator
from pathlib import Path

import pytest

from soundbox.gateways.base import PaymentEvent
from soundbox.sales import ledger
from soundbox.store import SchemaError, connect, migrate, queries, write_txn
from soundbox.store.db import schema_version

OpenDb = Callable[[], sqlite3.Connection]


@pytest.fixture
def open_db(db_path: Path) -> Iterator[OpenDb]:
    """Opens migrated connections to the test's database file and closes them afterwards."""
    opened: list[sqlite3.Connection] = []

    def _open() -> sqlite3.Connection:
        conn = connect(db_path)
        migrate(conn)
        opened.append(conn)
        return conn

    yield _open
    for conn in opened:
        conn.close()


def test_database_files_are_private_to_their_owner(open_db: OpenDb, db_path: Path) -> None:
    """The file holds payment records and wrapped device keys; the WAL holds the same."""
    conn = open_db()
    _device(conn)
    for path in (db_path, Path(f"{db_path}-wal"), Path(f"{db_path}-shm")):
        assert stat.S_IMODE(path.stat().st_mode) == 0o600, path.name


def test_opening_an_existing_database_does_not_change_its_permissions(
    open_db: OpenDb, db_path: Path
) -> None:
    open_db().close()
    db_path.chmod(0o640)  # the operator's choice, for example a backup group
    open_db()
    assert stat.S_IMODE(db_path.stat().st_mode) == 0o640


def _device(conn: sqlite3.Connection, device_id: str = "00000000000000aa") -> str:
    merchant_id = queries.insert_merchant(
        conn,
        name="Test Kirana",
        gateway="mock",
        min_amount=100,
        max_amount=10_000_000,
        sale_ttl=300,
        lang="en",
        now=1000,
    )
    queries.insert_device(
        conn, device_id=device_id, merchant_id=merchant_id, key_enc=b"not-a-real-key", now=1000
    )
    return device_id


def _open_sale(
    conn: sqlite3.Connection, device_id: str, sale_id: str, ref: str, *, with_qr: bool = True
) -> None:
    outcome = ledger.begin_sale(
        conn,
        device_id=device_id,
        ref=ref,
        amount=12550,
        sale_id=sale_id,
        now=1000,
        rate_limit=100,
        rate_window=60,
        rules=ledger.CheckRules(3, 30, 5, (600, 3600)),
    )
    assert isinstance(outcome, ledger.Created)
    if with_qr:
        ledger.attach_qr(
            conn, sale_id=sale_id, gateway_ref=f"Q{sale_id}", upi="upi://pay?x=1", expires_at=1300
        )


def test_migrate_creates_the_schema_and_records_its_version(open_db: OpenDb) -> None:
    conn = open_db()
    assert schema_version(conn) == 2
    tables = {row[0] for row in conn.execute("SELECT name FROM sqlite_master WHERE type='table'")}
    expected = {"merchants", "devices", "sales", "payments", "webhook_events", "outbox"}
    assert expected <= tables


def test_migrate_twice_changes_nothing(open_db: OpenDb) -> None:
    conn = open_db()
    _device(conn)
    assert migrate(conn) == 2
    assert conn.execute("SELECT COUNT(*) FROM schema_version").fetchone()[0] == 2
    assert queries.count_rows(conn, "devices") == 1


def test_a_database_from_newer_code_is_refused(open_db: OpenDb) -> None:
    conn = open_db()
    conn.execute("INSERT INTO schema_version (version, applied_at) VALUES (999, 0)")
    with pytest.raises(SchemaError):
        migrate(conn)


def test_wal_mode_foreign_keys_and_full_sync(open_db: OpenDb) -> None:
    conn = open_db()
    assert conn.execute("PRAGMA journal_mode").fetchone()[0] == "wal"
    assert conn.execute("PRAGMA foreign_keys").fetchone()[0] == 1
    assert conn.execute("PRAGMA synchronous").fetchone()[0] == 2  # FULL


def test_write_txn_rolls_back_everything_on_error(open_db: OpenDb) -> None:
    conn = open_db()
    device_id = _device(conn)

    def explode() -> None:
        with write_txn(conn):
            conn.execute("UPDATE devices SET next_msg = 50 WHERE id = ?", (device_id,))
            raise RuntimeError("crash before commit")

    with pytest.raises(RuntimeError, match="crash before commit"):
        explode()
    device = queries.get_device(conn, device_id)
    assert device is not None
    assert device.next_msg == 1
    assert not conn.in_transaction


def test_write_txn_takes_the_write_lock_at_once(open_db: OpenDb) -> None:
    """BEGIN IMMEDIATE: a second writer is kept out from the first statement on."""
    first, second = open_db(), open_db()
    second.execute("PRAGMA busy_timeout = 0")
    with write_txn(first), pytest.raises(sqlite3.OperationalError, match="locked"):
        second.execute("BEGIN IMMEDIATE")
    second.execute("BEGIN IMMEDIATE")
    second.execute("ROLLBACK")


def test_database_refuses_a_second_open_sale_for_a_device(open_db: OpenDb) -> None:
    conn = open_db()
    device_id = _device(conn)
    _open_sale(conn, device_id, "s_1", "00000000000000a1")
    with pytest.raises(sqlite3.IntegrityError):
        conn.execute(
            "INSERT INTO sales (id, device_id, ref, amount, state, gateway, created_at, "
            "expires_at) VALUES ('s_2', ?, '00000000000000a2', 100, 'OPEN', 'mock', 1, 2)",
            (device_id,),
        )


def test_database_refuses_a_second_sale_with_the_same_ref(open_db: OpenDb) -> None:
    conn = open_db()
    device_id = _device(conn)
    _open_sale(conn, device_id, "s_1", "00000000000000a1")
    with pytest.raises(sqlite3.IntegrityError):
        conn.execute(
            "INSERT INTO sales (id, device_id, ref, amount, state, gateway, created_at, "
            "expires_at) VALUES ('s_2', ?, '00000000000000a1', 100, 'EXPIRED', 'mock', 1, 2)",
            (device_id,),
        )


def test_database_refuses_an_unknown_sale_state(open_db: OpenDb) -> None:
    conn = open_db()
    device_id = _device(conn)
    with pytest.raises(sqlite3.IntegrityError):
        conn.execute(
            "INSERT INTO sales (id, device_id, ref, amount, state, gateway, created_at, "
            "expires_at) VALUES ('s_9', ?, '00000000000000a9', 100, 'REFUNDED', 'mock', 1, 2)",
            (device_id,),
        )


def test_message_numbers_only_grow_and_are_never_reused(open_db: OpenDb) -> None:
    conn = open_db()
    device_id = _device(conn)
    for n in range(1, 4):
        payment = PaymentEvent(payment_id=f"p{n}", reference=None, amount=100, device_id=device_id)
        ledger.record_notification(
            conn, gateway="mock", event_id=f"e{n}", body_sha256="0" * 64, payments=[payment], now=n
        )
    assert [item.msg for item in queries.unacked_outbox(conn, device_id)] == [1000, 2000, 3000]
    assert queries.ack_outbox(conn, device_id, 2000, now=10) is True
    assert queries.ack_outbox(conn, device_id, 2000, now=11) is False
    payment = PaymentEvent(payment_id="p4", reference=None, amount=100, device_id=device_id)
    ledger.record_notification(
        conn, gateway="mock", event_id="e4", body_sha256="0" * 64, payments=[payment], now=2
    )
    # The clock was set back in between, and still the number is a new one.
    assert [item.msg for item in queries.unacked_outbox(conn, device_id)] == [1000, 3000, 3001]


def test_two_connections_racing_one_notification_count_it_once(
    open_db: OpenDb, db_path: Path
) -> None:
    """True concurrency through SQLite's own locking: two threads, two connections, one event."""
    setup = open_db()
    device_id = _device(setup)
    _open_sale(setup, device_id, "s_1", "00000000000000a1")
    payment = PaymentEvent(payment_id="pay-1", reference="Qs_1", amount=12550)
    barrier = threading.Barrier(8)
    results: list[ledger.NotificationResult] = []
    errors: list[BaseException] = []

    def deliver() -> None:
        conn = connect(db_path)
        try:
            barrier.wait()
            results.append(
                ledger.record_notification(
                    conn,
                    gateway="mock",
                    event_id="evt-1",
                    body_sha256="0" * 64,
                    payments=[payment],
                    now=1100,
                )
            )
        except BaseException as exc:
            errors.append(exc)
        finally:
            conn.close()

    threads = [threading.Thread(target=deliver) for _ in range(8)]
    for thread in threads:
        thread.start()
    for thread in threads:
        thread.join()
    assert not errors
    assert sorted(result.duplicate for result in results) == [False] + [True] * 7
    assert queries.count_rows(setup, "payments") == 1
    assert queries.count_rows(setup, "webhook_events") == 1
    assert queries.count_rows(setup, "outbox") == 1
    sale = queries.get_sale(setup, "s_1")
    assert sale is not None
    assert sale.state == "PAID"


def test_a_notification_that_fails_half_way_leaves_nothing(open_db: OpenDb) -> None:
    """One transaction: if the second payment in an event cannot be stored, the first is undone."""
    conn = open_db()
    device_id = _device(conn)
    _open_sale(conn, device_id, "s_1", "00000000000000a1")
    good = PaymentEvent(payment_id="pay-1", reference="Qs_1", amount=12550)
    bad = PaymentEvent(payment_id=None, reference=None, amount=100)  # type: ignore[arg-type]
    with pytest.raises(sqlite3.IntegrityError):
        ledger.record_notification(
            conn,
            gateway="mock",
            event_id="evt-1",
            body_sha256="0" * 64,
            payments=[good, bad],
            now=5,
        )
    assert queries.count_rows(conn, "webhook_events") == 0
    assert queries.count_rows(conn, "payments") == 0
    assert queries.count_rows(conn, "outbox") == 0
    sale = queries.get_sale(conn, "s_1")
    assert sale is not None
    assert sale.state == "OPEN"


def test_count_rows_refuses_unknown_tables(open_db: OpenDb) -> None:
    with pytest.raises(ValueError, match="unknown table"):
        queries.count_rows(open_db(), "sqlite_master; DROP TABLE sales")
