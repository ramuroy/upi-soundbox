"""The SQLite database: connection set-up, migrations and transactions.

SQLite allows one writer at a time. The server keeps one connection and uses it
from one worker thread, so database work never runs on the event loop and never
competes with itself. `soundboxctl` opens its own connection from its own
process; `BEGIN IMMEDIATE` and the busy timeout make the two take turns.

Only one server may run on a database: device sessions live in its memory, so a
payment stored by a second server would not reach the device. A lock on a file
beside the database enforces that.
"""

from __future__ import annotations

import asyncio
import fcntl
import os
import sqlite3
import time
from collections.abc import Callable, Iterator
from concurrent.futures import ThreadPoolExecutor
from contextlib import contextmanager, suppress
from importlib import resources
from pathlib import Path
from typing import Concatenate

BUSY_TIMEOUT_MS = 5000


class SchemaError(Exception):
    """The database file was written by a newer version of this code."""


class DatabaseInUse(Exception):
    """A server is already running on this database."""


def lock_database(path: Path | str) -> int:
    """Take `<database>.lock` for this process. Raises `DatabaseInUse`.

    Returns the open file; closing it gives the lock back. The kernel does the
    same when the process ends, however it ends, so the file that stays behind
    never blocks a restart.
    """
    path = Path(path)
    path.parent.mkdir(parents=True, exist_ok=True)
    lock = os.open(f"{path}.lock", os.O_CREAT | os.O_RDWR, 0o600)
    try:
        fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
    except BlockingIOError as exc:
        os.close(lock)
        raise DatabaseInUse(f"a server is already running on {path}") from exc
    return lock


def connect(path: Path | str) -> sqlite3.Connection:
    """Open the database in WAL mode with foreign keys on and no implicit transactions."""
    if str(path) != ":memory:":
        _create_private(Path(path))
    conn = sqlite3.connect(str(path), isolation_level=None, check_same_thread=False)
    conn.row_factory = sqlite3.Row
    conn.execute(f"PRAGMA busy_timeout = {BUSY_TIMEOUT_MS}")
    conn.execute("PRAGMA journal_mode = WAL")
    # FULL: a committed payment survives power loss, not only a process crash.
    conn.execute("PRAGMA synchronous = FULL")
    conn.execute("PRAGMA foreign_keys = ON")
    return conn


def _create_private(path: Path) -> None:
    """Create the database file readable by its owner only, if it is not there yet.

    It holds payment records and the (encrypted) device keys. SQLite gives the
    -wal and -shm files the same permissions as the main file.
    """
    path.parent.mkdir(parents=True, exist_ok=True)
    with suppress(FileExistsError):
        os.close(os.open(path, os.O_CREAT | os.O_EXCL | os.O_WRONLY, 0o600))


@contextmanager
def read_txn(conn: sqlite3.Connection) -> Iterator[sqlite3.Connection]:
    """Several reads that all see the database at the same moment."""
    conn.execute("BEGIN")
    try:
        yield conn
    finally:
        conn.execute("COMMIT")


@contextmanager
def write_txn(conn: sqlite3.Connection) -> Iterator[sqlite3.Connection]:
    """One transaction that takes the write lock at once, then commits or rolls back whole."""
    conn.execute("BEGIN IMMEDIATE")
    try:
        yield conn
    except BaseException:
        conn.execute("ROLLBACK")
        raise
    conn.execute("COMMIT")


def _migrations() -> list[tuple[int, str]]:
    folder = resources.files("soundbox.store").joinpath("migrations")
    found = []
    for entry in folder.iterdir():
        if entry.name.endswith(".sql"):
            found.append((int(entry.name.split("_", 1)[0]), entry.read_text(encoding="utf-8")))
    return sorted(found)


def _statements(script: str) -> Iterator[str]:
    """Split a migration into statements, so each runs inside our own transaction."""
    buffer = ""
    for line in script.splitlines(keepends=True):
        buffer += line
        if sqlite3.complete_statement(buffer):
            yield buffer
            buffer = ""
    if buffer.strip():
        raise SchemaError("a migration ends in an unfinished statement")


def schema_version(conn: sqlite3.Connection) -> int:
    row = conn.execute("SELECT COALESCE(MAX(version), 0) FROM schema_version").fetchone()
    return int(row[0])


def migrate(conn: sqlite3.Connection) -> int:
    """Apply every migration the file has not seen yet, in order. Returns the version."""
    conn.execute(
        "CREATE TABLE IF NOT EXISTS schema_version ("
        "version INTEGER PRIMARY KEY, applied_at INTEGER NOT NULL) STRICT"
    )
    migrations = _migrations()
    latest = migrations[-1][0] if migrations else 0
    if schema_version(conn) > latest:
        raise SchemaError("the database is newer than this code")
    for version, script in migrations:
        with write_txn(conn):
            # Checked inside the write lock: another process may have just applied it.
            if version <= schema_version(conn):
                continue
            for statement in _statements(script):
                conn.execute(statement)
            conn.execute(
                "INSERT INTO schema_version (version, applied_at) VALUES (?, ?)",
                (version, int(time.time())),
            )
    return schema_version(conn)


class Database:
    """The server's handle: one connection on one worker thread."""

    def __init__(self, path: Path | str) -> None:
        self._path = path
        self._executor = ThreadPoolExecutor(max_workers=1, thread_name_prefix="soundbox-db")
        self._conn: sqlite3.Connection | None = None
        self._lock = -1

    async def open(self) -> None:
        """Open the database for this process alone. Raises `DatabaseInUse`."""

        def _open() -> sqlite3.Connection:
            lock = lock_database(self._path)
            try:
                conn = connect(self._path)
                migrate(conn)
            except BaseException:
                os.close(lock)
                raise
            self._lock = lock
            return conn

        self._conn = await self._submit(_open)

    async def run[**P, T](
        self,
        fn: Callable[Concatenate[sqlite3.Connection, P], T],
        *args: P.args,
        **kwargs: P.kwargs,
    ) -> T:
        """Run `fn(conn, ...)` on the database thread and return its result."""
        conn = self._conn
        if conn is None:
            raise RuntimeError("the database is not open")
        return await self._submit(lambda: fn(conn, *args, **kwargs))

    async def close(self) -> None:
        conn, self._conn = self._conn, None
        if conn is not None:
            await self._submit(conn.close)
            os.close(self._lock)
        self._executor.shutdown(wait=True)

    async def _submit[T](self, call: Callable[[], T]) -> T:
        return await asyncio.get_running_loop().run_in_executor(self._executor, call)
