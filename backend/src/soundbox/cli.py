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
from pathlib import Path
from typing import Any

from soundbox import crypto
from soundbox.config import ConfigError, Settings, load_env_file
from soundbox.gateways import FACTORIES
from soundbox.link import wire
from soundbox.store import connect, migrate, queries
from soundbox.store.models import FirmwareOffer, PaymentKind

# NPCI allows a first status check 90 s after a transaction starts, and the
# backend asks once when a sale expires. A shorter sale would ask too early.
MIN_SALE_TTL = 90
MAX_SALE_TTL = 3600

Handler = Callable[[sqlite3.Connection, argparse.Namespace], None]


class CliError(Exception):
    """A mistake in the command or its input. Printed without a traceback."""


def _when(unix: int | None) -> str:
    return "-" if unix is None else time.strftime("%Y-%m-%d %H:%M:%S", time.localtime(unix))


def _rupees(paise: int) -> str:
    return f"{paise // 100}.{paise % 100:02d}"


def _table(header: Sequence[str], rows: Sequence[Sequence[object]]) -> None:
    cells = [list(header)] + [[str(value) for value in row] for row in rows]
    widths = [max(len(row[i]) for row in cells) for i in range(len(header))]
    for row in cells:
        padded = (value.ljust(width) for value, width in zip(row, widths, strict=True))
        print("  ".join(padded).rstrip())


# --- merchants ---------------------------------------------------------------


def merchant_add(conn: sqlite3.Connection, args: argparse.Namespace) -> None:
    name = args.name.strip()
    if not 1 <= len(name) <= wire.PAYEE_MAX_CHARS:
        raise CliError("the shop name must be 1 to 32 characters")
    if args.gateway not in FACTORIES:
        raise CliError(f"unknown gateway {args.gateway!r} (known: {', '.join(sorted(FACTORIES))})")
    if not wire.AMOUNT_MIN <= args.min <= args.max <= wire.AMOUNT_MAX:
        raise CliError("limits must satisfy 100 <= min <= max <= 10000000 (paise)")
    if not MIN_SALE_TTL <= args.ttl <= MAX_SALE_TTL:
        raise CliError(f"ttl must be between {MIN_SALE_TTL} and {MAX_SALE_TTL} seconds")
    merchant_id = queries.insert_merchant(
        conn,
        name=name,
        gateway=args.gateway,
        min_amount=args.min,
        max_amount=args.max,
        sale_ttl=args.ttl,
        lang=args.lang,
        now=int(time.time()),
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
    try:
        vault = crypto.KeyVault(Settings.from_env().master_key)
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
        now=int(time.time()),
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
    _table(("id", "merchant", "enabled", "fw", "last seen", "messages"), rows)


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
    queries.set_firmware_offer(conn, offer, int(time.time()))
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


# --- parser ------------------------------------------------------------------


def _add(group: Any, name: str, handler: Handler, help_: str) -> argparse.ArgumentParser:
    parser: argparse.ArgumentParser = group.add_parser(name, help=help_, description=help_)
    parser.set_defaults(handler=handler)
    return parser


def _merchant_commands(commands: Any) -> None:
    group = commands.add_parser("merchant", help="shops").add_subparsers(required=True)
    add = _add(group, "add", merchant_add, "create a merchant")
    add.add_argument("--name", required=True, help="shop name shown on the device, max 32 chars")
    add.add_argument("--gateway", default="mock")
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
    add.add_argument("--key-out", help="write the new key to this file instead of the screen")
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
    key = commands.add_parser("master-key", help="print a new random master key and exit")
    key.set_defaults(handler=None)
    _merchant_commands(commands)
    _device_commands(commands)
    _other_commands(commands)
    return parser


def main(argv: Sequence[str] | None = None) -> int:
    load_env_file(Path(".env"))
    args = build_parser().parse_args(argv)
    if args.handler is None:
        print(os.urandom(crypto.KEY_BYTES).hex())
        return 0
    conn = connect(os.environ.get("SOUNDBOX_DB_PATH", "data/soundbox.db"))
    try:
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
