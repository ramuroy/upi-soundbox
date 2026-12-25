"""Backup, restore, a new master key, and one server per database."""

from __future__ import annotations

import os
import shutil
import signal
import sqlite3
import stat
import subprocess
import sys
import threading
from contextlib import closing
from pathlib import Path

import pytest

from conftest import TEST_MASTER_KEY, running_backend, test_settings
from soundbox import cli, crypto
from soundbox.app import build_backend
from soundbox.gateways.base import PaymentEvent
from soundbox.sales import ledger
from soundbox.store import DatabaseInUse, connect, migrate, queries

NOW = 1_800_000_000
DEVICE = "0" * 16
NEW_KEY = b"another-test-master-key-32-bytes"


@pytest.fixture
def database(db_path: Path, tmp_path: Path, monkeypatch: pytest.MonkeyPatch) -> Path:
    """A database with one shop and one device, and an operator's environment for it."""
    monkeypatch.chdir(tmp_path)  # so that no local settings file is read
    monkeypatch.setenv("SOUNDBOX_DB_PATH", str(db_path))
    monkeypatch.setenv("SOUNDBOX_ENV", "production")
    monkeypatch.setenv("SOUNDBOX_MASTER_KEY", TEST_MASTER_KEY.hex())
    with closing(connect(db_path)) as conn:
        # SQLite moves the -wal into the database after 1,000 pages. 50 keeps the test small.
        conn.execute("PRAGMA wal_autocheckpoint = 50")
        migrate(conn)
        queries.insert_merchant(
            conn, name="Test Kirana", gateway="mock", min_amount=100, max_amount=10_000_000,
            sale_ttl=300, lang="en", now=NOW,
        )  # fmt: skip
        _add_device(conn, DEVICE)
    return db_path


def _add_device(conn: sqlite3.Connection, device_id: str) -> None:
    vault = crypto.KeyVault(TEST_MASTER_KEY)
    key_enc = vault.wrap(device_id, _key_of(device_id))
    queries.insert_device(conn, device_id=device_id, merchant_id=1, key_enc=key_enc, now=NOW)


def _key_of(device_id: str) -> bytes:
    return device_id.encode() * 2


def _pay(conn: sqlite3.Connection, number: int) -> None:
    ledger.record_notification(
        conn,
        gateway="mock",
        event_id=f"event-{number}",
        body_sha256="0" * 64,
        payments=(PaymentEvent(f"payment-{number}", None, 500, device_id=DEVICE),),
        now=NOW + number,
    )


# --- backup ------------------------------------------------------------------


def test_a_backup_made_while_payments_go_on_is_whole(database: Path, tmp_path: Path) -> None:
    """Correctness finding 5. Copying the two files one after the other gave a damaged copy."""
    copy = tmp_path / "copy.db"
    stop = threading.Event()

    def keep_selling() -> None:
        with closing(connect(database)) as conn:
            conn.execute("PRAGMA wal_autocheckpoint = 50")
            number = 300
            while not stop.is_set():
                _pay(conn, number)
                number += 1

    with closing(connect(database)) as conn:
        for number in range(300):
            _pay(conn, number)
    shop = threading.Thread(target=keep_selling)
    shop.start()
    try:
        assert cli.main(["backup", str(copy)]) == 0
    finally:
        stop.set()
        shop.join()
    assert stat.S_IMODE(copy.stat().st_mode) == 0o600
    assert not Path(f"{copy}-wal").exists()  # one file is all there is to copy
    with closing(sqlite3.connect(copy)) as conn:
        assert conn.execute("PRAGMA integrity_check").fetchone()[0] == "ok"
        assert conn.execute("SELECT COUNT(*) FROM payments").fetchone()[0] >= 300


def test_backup_never_overwrites_and_never_copies_nothing(
    database: Path, tmp_path: Path, monkeypatch: pytest.MonkeyPatch
) -> None:
    kept = tmp_path / "kept.db"
    kept.write_text("an older backup")
    assert cli.main(["backup", str(kept)]) == 1
    assert kept.read_text() == "an older backup"
    # A wrong path must not give a new, empty database and an empty backup of it.
    missing = tmp_path / "typing-mistake.db"
    monkeypatch.setenv("SOUNDBOX_DB_PATH", str(missing))
    assert cli.main(["backup", str(tmp_path / "new.db")]) == 1
    assert not missing.exists()
    assert not (tmp_path / "new.db").exists()


# --- one server per database -------------------------------------------------


async def test_a_second_server_on_the_same_database_refuses_to_start(db_path: Path) -> None:
    """Finding 14: it would store payments that the first server's devices never hear of."""
    second = build_backend(test_settings(db_path))
    async with running_backend(db_path) as first:
        with pytest.raises(DatabaseInUse):
            await second.start()
        await first.add_device()  # the first one goes on
    # The lock went with the first server.
    third = build_backend(test_settings(db_path))
    await third.start()
    await third.stop()


# --- a new master key --------------------------------------------------------


def _keys(database: Path, master_key: bytes) -> dict[str, bytes]:
    vault = crypto.KeyVault(master_key)
    with closing(connect(database)) as conn:
        return {d.id: vault.unwrap(d.id, d.key_enc) for d in queries.list_devices(conn)}


def test_master_key_rotate_changes_every_device(database: Path, tmp_path: Path) -> None:
    with closing(connect(database)) as conn:
        _add_device(conn, "1" * 16)
    expected = {DEVICE: _key_of(DEVICE), "1" * 16: _key_of("1" * 16)}
    new_key = tmp_path / "new.key"
    new_key.write_text(NEW_KEY.hex() + "\n")
    assert cli.main(["master-key", "rotate", "--new-key-file", str(new_key)]) == 0
    assert _keys(database, NEW_KEY) == expected
    with pytest.raises(crypto.KeyVaultError):
        _keys(database, TEST_MASTER_KEY)


def test_master_key_rotate_changes_nothing_if_one_key_does_not_decrypt(
    database: Path, tmp_path: Path, capsys: pytest.CaptureFixture[str]
) -> None:
    """The second device fails after the first was written, in the same transaction."""
    with closing(connect(database)) as conn:
        queries.insert_device(
            conn, device_id="f" * 16, merchant_id=1, key_enc=b"\x01" * 61, now=NOW + 1
        )
    new_key = tmp_path / "new.key"
    new_key.write_text(NEW_KEY.hex())
    assert cli.main(["master-key", "rotate", "--new-key-file", str(new_key)]) == 1
    assert "nothing was changed" in capsys.readouterr().err
    with closing(connect(database)) as conn:
        conn.execute("DELETE FROM devices WHERE id = ?", ("f" * 16,))
    assert _keys(database, TEST_MASTER_KEY) == {DEVICE: _key_of(DEVICE)}


def test_a_kill_in_the_middle_of_rotate_leaves_the_old_keys(database: Path) -> None:
    program = (
        "import sys, time\n"
        "from soundbox.store import connect, queries\n"
        "def rewrap(device_id, enc):\n"
        "    if device_id[0] == '1':\n"
        "        print('half-way', flush=True)\n"
        "        time.sleep(60)\n"
        "    return b'changed'\n"
        "queries.replace_device_keys(connect(sys.argv[1]), rewrap)\n"
    )
    with closing(connect(database)) as conn:
        _add_device(conn, "1" * 16)
    process = subprocess.Popen(  # noqa: S603 - our own code, fixed arguments
        [sys.executable, "-c", program, str(database)], stdout=subprocess.PIPE, text=True
    )
    assert process.stdout is not None
    assert process.stdout.readline() == "half-way\n"
    process.send_signal(signal.SIGKILL)
    process.wait(timeout=10)
    process.stdout.close()
    assert len(_keys(database, TEST_MASTER_KEY)) == 2


def test_master_key_rotate_refuses_the_same_key_and_a_running_server(
    database: Path, tmp_path: Path, capsys: pytest.CaptureFixture[str]
) -> None:
    key_file = tmp_path / "new.key"
    command = ["master-key", "rotate", "--new-key-file", str(key_file)]
    assert cli.main(command) == 1  # no such file
    key_file.write_text(TEST_MASTER_KEY.hex())
    assert cli.main(command) == 1
    assert "present one" in capsys.readouterr().err
    key_file.write_text(NEW_KEY.hex())
    lock = cli.lock_database(database)
    try:
        assert cli.main(command) == 1
    finally:
        os.close(lock)
    assert "stop the server first" in capsys.readouterr().err
    assert _keys(database, TEST_MASTER_KEY) == {DEVICE: _key_of(DEVICE)}


# --- old databases -----------------------------------------------------------


def test_a_version_1_database_is_brought_up_to_date(tmp_path: Path) -> None:
    path = tmp_path / "old.db"
    first = Path(cli.__file__).parent / "store" / "migrations" / "0001_initial.sql"
    with closing(connect(path)) as conn:
        conn.execute(
            "CREATE TABLE schema_version (version INTEGER PRIMARY KEY, applied_at INTEGER NOT NULL)"
        )
        conn.executescript(first.read_text())
        conn.execute("INSERT INTO schema_version VALUES (1, 0)")
        conn.execute(
            "INSERT INTO merchants (id, name, gateway, min_amount, max_amount, sale_ttl, lang, "
            "enabled, created_at) VALUES (1, 'x', 'mock', 100, 200, 300, 'en', 1, 0)"
        )
        conn.execute(
            "INSERT INTO devices (id, merchant_id, key_enc, enabled, next_msg, created_at) "
            "VALUES (?, 1, x'00', 1, 7, 0)",
            (DEVICE,),
        )
        conn.execute(
            "INSERT INTO outbox (device_id, msg, payload, created_at) VALUES (?, 6, '{}', 1234)",
            (DEVICE,),
        )
        assert migrate(conn) == 2
        (message,) = queries.unacked_outbox(conn, DEVICE)
        assert (message.msg, message.paid_at) == (6, 1234)
        _pay(conn, 0)
        assert queries.unacked_outbox(conn, DEVICE)[-1].msg == NOW * 1000


def test_a_restored_file_works_after_the_old_wal_is_gone(database: Path, tmp_path: Path) -> None:
    """The restore steps in the README: stop, move the old files away, copy, start."""
    copy = tmp_path / "copy.db"
    assert cli.main(["backup", str(copy)]) == 0
    with closing(connect(database)) as conn:
        _pay(conn, 1)
        aside = tmp_path / "aside"
        aside.mkdir()
        for name in ("", "-wal", "-shm"):
            Path(f"{database}{name}").rename(aside / f"old.db{name}")
    shutil.copy(copy, database)
    with closing(connect(database)) as conn:
        migrate(conn)
        assert queries.count_rows(conn, "payments") == 0
        assert len(queries.list_devices(conn)) == 1
