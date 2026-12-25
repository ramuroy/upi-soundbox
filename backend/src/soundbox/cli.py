"""`soundboxctl`: the operator's command-line tool.

It works on the database file directly, from its own process. The backend has
no admin web interface (architecture section 9), so this is the only way to
create merchants and register devices.
"""

from __future__ import annotations

import argparse
import os
import sqlite3
import sys
import time
from collections.abc import Callable, Sequence
from contextlib import closing
from datetime import UTC, datetime, timedelta, timezone
from pathlib import Path
from typing import Any

from soundbox import crypto
from soundbox.config import ConfigError, load_env_file, mock_allowed, read_master_key
from soundbox.gateways import FACTORIES, MIN_SALE_TTL
from soundbox.link import wire
from soundbox.sales import ledger
from soundbox.store import DatabaseInUse, connect, lock_database, migrate, queries
from soundbox.store.models import PAID_STATES, FirmwareOffer, PaymentKind, SaleState

MAX_SALE_TTL = 3600
IST = timezone(timedelta(hours=5, minutes=30), "IST")
CHECK_PATIENCE = 20.0  # seconds that `sale check` waits for the running server

Handler = Callable[[sqlite3.Connection, argparse.Namespace], None]


class CliError(Exception):
    """A mistake in the command or its input. Printed without a traceback."""


def _now() -> int:
    return int(time.time())


def _mode() -> str:
    return os.environ.get("SOUNDBOX_ENV", "production").strip().lower()


def _when(unix: int | None) -> str:
    """Indian time, whatever zone the server's computer is set to: the shops' own clocks."""
    if unix is None:
        return "-"
    return datetime.fromtimestamp(unix, UTC).astimezone(IST).strftime("%Y-%m-%d %H:%M:%S IST")


def _rupees(paise: int) -> str:
    return f"{paise // 100}.{paise % 100:02d}"


def _printable(value: object) -> str:
    """Text from outside, with every character a terminal might act on written as `\\x1b`."""
    return "".join(c if c.isprintable() else ascii(c)[1:-1] for c in str(value))


def _table(header: Sequence[str], rows: Sequence[Sequence[object]]) -> None:
    cells = [list(header)] + [[_printable(value) for value in row] for row in rows]
    widths = [max(len(row[i]) for row in cells) for i in range(len(header))]
    for row in cells:
        padded = (value.ljust(width) for value, width in zip(row, widths, strict=True))
        print("  ".join(padded).rstrip())


def _print_count(shown: int, total: int) -> None:
    print(f"{shown} of {total} shown" + ("; --limit shows more" if shown < total else ""))


# --- merchants ---------------------------------------------------------------


def merchant_add(conn: sqlite3.Connection, args: argparse.Namespace) -> None:
    name = args.name.strip()
    if not 1 <= len(name) <= wire.PAYEE_MAX_CHARS:
        raise CliError("the shop name must be 1 to 32 characters")
    mode = _mode()
    gateway = args.gateway or ("mock" if mode != "production" else None)
    if gateway not in FACTORIES:
        what = "--gateway is missing" if gateway is None else f"unknown gateway {gateway!r}"
        raise CliError(f"{what} (known: {', '.join(sorted(FACTORIES))})")
    if gateway == "mock" and not mock_allowed(os.environ, mode):
        raise CliError(
            "payments of the mock gateway are not money. "
            "Set SOUNDBOX_ALLOW_MOCK=1 as well if this production server is a demo."
        )
    if not wire.AMOUNT_MIN <= args.min <= args.max <= wire.AMOUNT_MAX:
        raise CliError("limits must satisfy 100 <= min <= max <= 10000000 (paise)")
    if not MIN_SALE_TTL[gateway] <= args.ttl <= MAX_SALE_TTL:
        raise CliError(
            f"with {gateway}, ttl must be between {MIN_SALE_TTL[gateway]} and {MAX_SALE_TTL} s"
        )
    merchant_id = queries.insert_merchant(
        conn,
        name=name,
        gateway=gateway,
        min_amount=args.min,
        max_amount=args.max,
        sale_ttl=args.ttl,
        lang=args.lang,
        now=_now(),
    )
    print(f"merchant {merchant_id} created")


def merchant_list(conn: sqlite3.Connection, _: argparse.Namespace) -> None:
    rows = [
        (m.id, m.name, m.gateway, m.min_amount, m.max_amount, m.sale_ttl, m.lang, m.enabled)
        for m in queries.list_merchants(conn)
    ]
    _table(("id", "name", "gateway", "min", "max", "ttl", "lang", "enabled"), rows)


def merchant_enable(conn: sqlite3.Connection, args: argparse.Namespace) -> None:
    if not queries.set_merchant_enabled(conn, args.id, args.enabled):
        raise CliError("no such merchant")
    print(f"merchant {args.id} {'enabled' if args.enabled else 'disabled'}")


# --- devices -----------------------------------------------------------------


def _read_key_file(path: str) -> bytes:
    try:
        key = bytes.fromhex(Path(path).read_text(encoding="ascii").strip())
    except (OSError, ValueError) as exc:
        raise CliError(f"cannot read a hex key from {path}") from exc
    if len(key) != crypto.KEY_BYTES:
        raise CliError("a device key is 64 hex characters")
    return key


def _write_key_file(path: str, key: bytes) -> None:
    """Create the file readable by its owner only; never overwrite one that exists."""
    try:
        fd = os.open(path, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
    except FileExistsError as exc:
        raise CliError(f"{path} already exists") from exc
    with os.fdopen(fd, "w", encoding="ascii") as handle:
        handle.write(key.hex() + "\n")


def device_add(conn: sqlite3.Connection, args: argparse.Namespace) -> None:
    """Register a device: store its key encrypted, and hand the key over once."""
    if args.key_file is None and args.key_out is None and not args.show_key:
        raise CliError(
            "say where the new key goes: --key-out FILE (or --show-key, which leaves it in "
            "the terminal's history)"
        )
    try:
        vault = crypto.KeyVault(read_master_key(os.environ, _mode()))
    except ConfigError as exc:
        raise CliError(str(exc)) from exc
    device_id = args.id or crypto.new_device_id()
    if not wire.is_hex(device_id, 16):
        raise CliError("a device ID is 16 lowercase hex characters")
    if queries.get_merchant(conn, args.merchant) is None:
        raise CliError("no such merchant")
    if queries.get_device(conn, device_id) is not None:
        raise CliError("a device with this ID exists already")
    generated = args.key_file is None
    key = crypto.new_device_key() if generated else _read_key_file(args.key_file)
    if generated and args.key_out is not None:
        _write_key_file(args.key_out, key)
    queries.insert_device(
        conn,
        device_id=device_id,
        merchant_id=args.merchant,
        key_enc=vault.wrap(device_id, key),
        now=_now(),
    )
    print(f"device {device_id} registered for merchant {args.merchant}")
    if generated and args.key_out is not None:
        print(f"device key written to {args.key_out} (keep it out of git; delete it after burning)")
    elif generated:
        print("device key (shown once, the backend keeps only an encrypted copy):")
        print(key.hex())


def device_list(conn: sqlite3.Connection, _: argparse.Namespace) -> None:
    rows = [
        (d.id, d.merchant_id, d.enabled, d.fw or "-", _when(d.last_seen), d.next_msg - 1)
        for d in queries.list_devices(conn)
    ]
    _table(("id", "merchant", "enabled", "fw", "last seen", "last number"), rows)


def device_enable(conn: sqlite3.Connection, args: argparse.Namespace) -> None:
    if not queries.set_device_enabled(conn, args.id, args.enabled):
        raise CliError("no such device")
    print(f"device {args.id} {'enabled' if args.enabled else 'disabled'}")


# --- sales and payments ------------------------------------------------------


def sale_list(conn: sqlite3.Connection, args: argparse.Namespace) -> None:
    sales = queries.list_sales(conn, device_id=args.device, limit=args.limit)
    rows = [
        (s.id, s.device_id, _rupees(s.amount), s.state, _when(s.created_at), _when(s.paid_at))
        for s in sales
    ]
    _table(("sale", "device", "rupees", "state", "created", "paid"), rows)
    _print_count(len(rows), queries.count_sales(conn, args.device))


def sale_check(conn: sqlite3.Connection, args: argparse.Namespace) -> None:
    """Book a status check and wait for the running server to make it.

    The server does the asking, so there is one place that counts payments and
    tells devices.
    """
    sale = queries.get_sale(conn, args.id)
    if sale is None:
        raise CliError("no such sale")
    if sale.state in PAID_STATES:
        print(f"sale {sale.id} is {sale.state}")
        return
    if sale.state is SaleState.OPEN:
        raise CliError("this sale is still open; the server asks when its time is up")
    if not ledger.ask_again_now(conn, sale_id=sale.id, now=_now()):
        raise CliError("this sale never had a QR, so it cannot have been paid")
    waited_until = time.monotonic() + CHECK_PATIENCE
    while time.monotonic() < waited_until:
        time.sleep(0.2)
        now = queries.get_sale(conn, sale.id)
        if now is None or now.state in PAID_STATES or now.status_checks > sale.status_checks:
            state = "gone" if now is None else now.state
            answer = "" if now is None else f"; the gateway's answer: {now.status_answer}"
            print(f"sale {sale.id} is {state}{answer}")
            return
        if now.status_misses:
            raise CliError("the gateway did not answer; the server will try again for 3 days")
    raise CliError("no server has asked yet; it will when it runs again")


def payment_list(conn: sqlite3.Connection, args: argparse.Namespace) -> None:
    payments = queries.list_payments(conn, kind=args.kind, limit=args.limit)
    rows = [
        (
            p.gateway,
            p.gateway_payment_id,
            _rupees(p.amount),
            p.kind,
            p.sale_id or "-",
            p.payer_masked or "-",
            _when(p.received_at),
        )
        for p in payments
    ]
    _table(("gateway", "payment", "rupees", "kind", "sale", "payer", "received"), rows)
    _print_count(len(rows), queries.count_payments(conn, args.kind))


# --- firmware ----------------------------------------------------------------


def firmware_offer(conn: sqlite3.Connection, args: argparse.Namespace) -> None:
    if not 1 <= len(args.version) <= wire.FW_MAX_CHARS:
        raise CliError("the version must be 1 to 32 characters")
    if not args.url.startswith("https://"):
        raise CliError("the URL must start with https://")
    if not wire.is_hex(args.sha256, 64):
        raise CliError("sha256 must be 64 lowercase hex characters")
    if args.size <= 0:
        raise CliError("size must be a positive number of bytes")
    offer = FirmwareOffer(version=args.version, url=args.url, sha256=args.sha256, size=args.size)
    queries.set_firmware_offer(conn, offer, _now())
    print(f"firmware {args.version} is offered to devices that report another version")


def firmware_show(conn: sqlite3.Connection, _: argparse.Namespace) -> None:
    offer = queries.get_firmware_offer(conn)
    if offer is None:
        print("no firmware is offered")
    else:
        print(f"{offer.version}  {offer.size} bytes  sha256 {offer.sha256}  {offer.url}")


def firmware_clear(conn: sqlite3.Connection, _: argparse.Namespace) -> None:
    queries.clear_firmware_offer(conn)
    print("no firmware is offered")


# --- database ----------------------------------------------------------------


def backup(conn: sqlite3.Connection, args: argparse.Namespace) -> None:
    """Copy the database, also while the server runs. The file is complete or it is not there."""
    target = Path(args.file)
    try:
        os.close(os.open(target, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600))
    except FileExistsError as exc:
        raise CliError(f"{target} already exists") from exc
    except OSError as exc:
        raise CliError(f"cannot create {target}: {exc.strerror}") from exc
    try:
        with closing(sqlite3.connect(target)) as copy:
            conn.backup(copy)
            copy.execute("PRAGMA journal_mode = DELETE")  # one file, nothing beside it
            verdict = copy.execute("PRAGMA integrity_check").fetchone()[0]
        if verdict != "ok":
            raise CliError(f"the copy is damaged: {verdict}")
        with target.open("rb") as handle:
            os.fsync(handle.fileno())
    except BaseException:
        target.unlink()
        raise
    print(f"backup written to {target} ({target.stat().st_size} bytes)")
    print("It holds device keys, but only encrypted. Keep the master key somewhere else.")


def master_key(_: sqlite3.Connection, __: argparse.Namespace) -> None:
    print(os.urandom(crypto.KEY_BYTES).hex())


def master_key_rotate(conn: sqlite3.Connection, args: argparse.Namespace) -> None:
    """Encrypt every device key under a new master key: all of them, or none."""
    try:
        old = read_master_key(os.environ, "production")
        raw = Path(args.new_key_file).read_text(encoding="ascii")
        new = read_master_key({"SOUNDBOX_MASTER_KEY": raw}, "production")
    except (ConfigError, OSError, ValueError) as exc:
        raise CliError(f"no usable key: {exc}") from exc
    if new == old:
        raise CliError("the new key is the present one")
    old_vault, new_vault = crypto.KeyVault(old), crypto.KeyVault(new)
    try:
        lock = lock_database(_db_path())
    except DatabaseInUse as exc:
        raise CliError("stop the server first: it would go on with the old key") from exc
    try:
        done = queries.replace_device_keys(
            conn, lambda device_id, enc: new_vault.wrap(device_id, old_vault.unwrap(device_id, enc))
        )
    except crypto.KeyVaultError as exc:
        raise CliError(f"nothing was changed: {exc}") from exc
    finally:
        os.close(lock)
    print(f"{done} device keys are now under the new master key")
    print("Put it in SOUNDBOX_MASTER_KEY before you start the server. Backups made before")
    print("now need the old key, so keep that until the last of them is deleted.")


# --- parser ------------------------------------------------------------------


def _add(group: Any, name: str, handler: Handler, help_: str) -> argparse.ArgumentParser:
    parser: argparse.ArgumentParser = group.add_parser(name, help=help_, description=help_)
    parser.set_defaults(handler=handler, needs_database=True, as_it_is=False)
    return parser


def _merchant_commands(commands: Any) -> None:
    group = commands.add_parser("merchant", help="shops").add_subparsers(required=True)
    add = _add(group, "add", merchant_add, "create a merchant")
    add.add_argument("--name", required=True, help="shop name shown on the device, max 32 chars")
    add.add_argument("--gateway", help="such as cashfree; only outside production: default mock")
    add.add_argument("--min", type=int, default=100, help="smallest sale in paise (default 100)")
    add.add_argument("--max", type=int, default=10_000_000, help="largest sale in paise")
    add.add_argument("--ttl", type=int, default=300, help="seconds a sale stays open (default 300)")
    add.add_argument("--lang", choices=wire.LANGUAGES, default="en")
    _add(group, "list", merchant_list, "list merchants")
    for name, enabled in (("enable", True), ("disable", False)):
        parser = _add(group, name, merchant_enable, f"{name} a merchant's sales")
        parser.add_argument("id", type=int)
        parser.set_defaults(enabled=enabled)


def _device_commands(commands: Any) -> None:
    group = commands.add_parser("device", help="soundboxes").add_subparsers(required=True)
    add = _add(group, "add", device_add, "register a device and create or import its key")
    add.add_argument("--merchant", type=int, required=True)
    add.add_argument("--id", help="16 hex characters; made at random if left out")
    add.add_argument("--key-file", help="import a key made elsewhere (64 hex characters)")
    add.add_argument("--key-out", help="write the new key to this file, readable by you only")
    add.add_argument("--show-key", action="store_true", help="print the new key on the screen")
    _add(group, "list", device_list, "list devices")
    for name, enabled in (("enable", True), ("disable", False)):
        parser = _add(group, name, device_enable, f"{name} a device")
        parser.add_argument("id")
        parser.set_defaults(enabled=enabled)


def _other_commands(commands: Any) -> None:
    sale = commands.add_parser("sale", help="sales").add_subparsers(required=True)
    listing = _add(sale, "list", sale_list, "list recent sales, newest first")
    listing.add_argument("--device")
    listing.add_argument("--limit", type=int, default=50)
    check = _add(sale, "check", sale_check, "have the server ask the gateway about a closed sale")
    check.add_argument("id")
    payment = commands.add_parser("payment", help="payments").add_subparsers(required=True)
    listing = _add(payment, "list", payment_list, "list recent payments, newest first")
    listing.add_argument("--kind", choices=[kind.value for kind in PaymentKind])
    listing.add_argument("--limit", type=int, default=50)
    firmware = commands.add_parser("firmware", help="firmware offer").add_subparsers(required=True)
    offer = _add(firmware, "offer", firmware_offer, "offer a firmware image to devices")
    offer.add_argument("--version", required=True)
    offer.add_argument("--url", required=True)
    offer.add_argument("--sha256", required=True)
    offer.add_argument("--size", type=int, required=True)
    _add(firmware, "show", firmware_show, "show the current offer")
    _add(firmware, "clear", firmware_clear, "stop offering firmware")


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(prog="soundboxctl", description=__doc__.split("\n")[0])
    commands = parser.add_subparsers(required=True)
    key = _add(commands, "master-key", master_key, "print a new random master key, or rotate it")
    key.set_defaults(needs_database=False)
    rotate = _add(key.add_subparsers(), "rotate", master_key_rotate, "encrypt all device keys anew")
    rotate.add_argument("--new-key-file", required=True, help="a file with 64 hex characters")
    rotate.set_defaults(needs_database=True)
    copy = _add(commands, "backup", backup, "copy the database safely, also while the server runs")
    copy.add_argument("file")
    copy.set_defaults(as_it_is=True)
    _merchant_commands(commands)
    _device_commands(commands)
    _other_commands(commands)
    return parser


def _db_path() -> Path:
    return Path(os.environ.get("SOUNDBOX_DB_PATH", "data/soundbox.db"))


def main(argv: Sequence[str] | None = None) -> int:
    load_env_file(Path(".env"))
    args = build_parser().parse_args(argv)
    if args.as_it_is and not _db_path().is_file():
        # A new empty database would give a new empty backup, and a false sense of safety.
        print(f"soundboxctl: there is no database at {_db_path()}", file=sys.stderr)
        return 1
    conn = connect(_db_path() if args.needs_database else ":memory:")
    try:
        if not args.as_it_is:
            migrate(conn)
        args.handler(conn, args)
    except CliError as exc:
        print(f"soundboxctl: {exc}", file=sys.stderr)
        return 1
    finally:
        conn.close()
    return 0


if __name__ == "__main__":
    sys.exit(main())
