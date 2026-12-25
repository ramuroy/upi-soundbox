"""Break the code on purpose, one place at a time, and check that the tests notice.

Each fault is applied to one source file of a temporary copy, the named test
files are run there, and the file is restored. The project tree is never
touched. A fault that the tests do not notice is "SURVIVED".

    uv run python tools/fault_injection.py               all faults
    uv run python tools/fault_injection.py "early ack"   only names containing this
"""

from __future__ import annotations

import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

PROJECT = Path(__file__).resolve().parents[2]
COPY = Path(tempfile.mkdtemp(prefix="sb-faults-"))
BACKEND = COPY / "backend"
SRC = BACKEND / "src" / "soundbox"

M = [
    # (name, file, old, new, tests)
    (
        "frame tag not checked",
        "link/wire.py",
        "    if not constant_time_equal(tag, frame_tag(k_s, direction, seq, payload)):\n        raise ProtocolError(Close.BAD_TAG",
        "    if False:\n        raise ProtocolError(Close.BAD_TAG",
        "test_frames.py",
    ),
    (
        "device proof not checked",
        "link/server.py",
        "        if not reason and not proof_ok:",
        "        if False:",
        "test_handshake.py",
    ),
    (
        "disabled device accepted",
        "link/server.py",
        "        if not reason and device is not None and not device.enabled:",
        "        if False:",
        "test_handshake.py",
    ),
    (
        "no delay on refusal",
        "link/server.py",
        "        await asyncio.sleep(max(0.0, delay))\n",
        "",
        "test_handshake.py",
    ),
    (
        "unacked not re-sent on connect",
        "link/server.py",
        "            await self._register(session)\n            await self._flush_locked(session)\n",
        "            await self._register(session)\n",
        "test_reliable.py",
    ),
    (
        "ready before the re-sent messages",
        "link/server.py",
        "            await self._flush_locked(session)\n            await session.send(await requests.ready_message(session.device_id))\n",
        "            await session.send(await requests.ready_message(session.device_id))\n            await self._flush_locked(session)\n",
        "test_reliable.py",
    ),
    (
        "ack for unsent message accepted",
        "link/server.py",
        'elif kind == "ack" and request["msg"] <= session.highest_sent_msg:',
        'elif kind == "ack":',
        "test_reliable.py",
    ),
    (
        "older session not closed",
        "link/server.py",
        "            await older.close(Close.REPLACED)\n",
        "            pass\n",
        "test_handshake.py",
    ),
    (
        "subprotocol not required",
        "link/server.py",
        '        if wire.SUBPROTOCOL not in ws.scope.get("subprotocols", []):',
        "        if False:",
        "test_handshake.py",
    ),
    (
        "address rate limit off",
        "link/server.py",
        "        if self._address_failures.blocked(address):",
        "        if False:",
        "test_handshake.py",
    ),
    (
        "device rate limit off",
        "link/server.py",
        "Close.RATE_LIMITED if over_limit else Close.REFUSED",
        "Close.REFUSED",
        "test_handshake.py",
    ),
    (
        "text frame accepted after handshake",
        "link/server.py",
        '    if frame is None:\n        raise ProtocolError(Close.MALFORMED, "text frame after the handshake")\n',
        '    if frame is None:\n        frame = message["text"].encode()\n',
        "test_frames.py",
    ),
    (
        "handshake never times out",
        "link/server.py",
        "            async with asyncio.timeout(max(0.0, remaining)):",
        "            async with asyncio.timeout(None):",
        "test_handshake.py",
    ),
    (
        "wrong amount accepted as paid",
        "sales/ledger.py",
        "    if payment.amount != sale.amount:\n        return PaymentKind.MISMATCH\n",
        "",
        "test_webhooks.py",
    ),
    (
        "late payment announced as normal",
        "sales/ledger.py",
        '"late": kind is not PaymentKind.SALE,',
        '"late": False,',
        "test_webhooks.py",
    ),
    (
        "late payment for closed sale marks nothing",
        "sales/ledger.py",
        "    if sale is not None and kind in (PaymentKind.SALE, PaymentKind.LATE):",
        "    if sale is not None and kind is PaymentKind.SALE:",
        "test_webhooks.py",
    ),
    (
        "amount limits not checked",
        "sales/ledger.py",
        "        if not merchant.min_amount <= amount <= merchant.max_amount:",
        "        if False:",
        "test_sales.py",
    ),
    (
        "cancel ignores the owner",
        "sales/ledger.py",
        "        if sale is None or sale.device_id != device_id:",
        "        if sale is None:",
        "test_sales.py",
    ),
    (
        "disabled merchant can sell",
        "sales/ledger.py",
        "        if owner is None or not owner[0].enabled or not owner[1].enabled:",
        "        if owner is None:",
        "test_sales.py",
    ),
    (
        "sale rate limit off",
        "sales/ledger.py",
        "        if _sales_since(conn, device_id, now - rate_window) >= rate_limit:",
        "        if False:",
        "test_sales.py",
    ),
    (
        "payer stored unmasked",
        "sales/ledger.py",
        "    payer = mask_payer(payment.payer)\n",
        "    payer = payment.payer\n",
        "test_webhooks.py",
    ),
    (
        "orphan redirects by device name",
        "sales/ledger.py",
        "    device_id = sale.device_id if sale else _known_device(conn, payment.device_id)",
        "    device_id = _known_device(conn, payment.device_id) or (sale.device_id if sale else None)",
        "test_webhooks.py",
    ),
    (
        "signature over parsed json",
        "gateways/mock.py",
        "        self._check_signature(headers, raw_body)\n",
        '        self._check_signature(headers, json.dumps(json.loads(raw_body), separators=(",", ":")).encode())\n',
        "test_webhooks.py",
    ),
    (
        "timestamp window not checked",
        "gateways/mock.py",
        "        if abs(self._clock.now() - int(stamp)) > TIMESTAMP_TOLERANCE:",
        "        if False:",
        "test_webhooks.py",
    ),
    (
        "signature not checked",
        "gateways/mock.py",
        "        if not constant_time_equal(expected.encode(), given.strip().lower().encode()):",
        "        if False:",
        "test_webhooks.py",
    ),
    (
        "webhook size limit off",
        "webhooks.py",
        "        if len(body) > limit:\n            return None\n",
        "",
        "test_webhooks.py",
    ),
    (
        "device told before... not told at all",
        "sales/service.py",
        "            await self._notifier.flush(device_id)\n",
        "            pass\n",
        "test_webhooks.py",
    ),
    (
        "expiry without the status check",
        "reconcile.py",
        "        if sale.status_checks == 0:",
        "        if False:",
        "test_reconcile.py",
    ),
    (
        "status failure blocks expiry",
        "reconcile.py",
        '        except Exception as exc:\n            log.warning(logger, "reconcile.status_failed"',
        '        except ZeroDivisionError as exc:\n            log.warning(logger, "reconcile.status_failed"',
        "test_reconcile.py",
    ),
    (
        "paid QR closed at gateway",
        "reconcile.py",
        "        if not closable or sale.state in PAID_STATES:",
        "        if not closable:",
        "test_reconcile.py",
    ),
    (
        "device handles a message twice",
        "devsim/device.py",
        "        if msg > self.memory.last_msg:",
        "        if True:",
        "test_reliable.py test_devsim.py",
    ),
    (
        "device announces a wrong amount",
        "devsim/device.py",
        "        if is_current and current is not None and amount != current.amount:",
        "        if False:",
        "test_devsim.py test_e2e.py",
    ),
    (
        "device accepts a wrong qr amount",
        "devsim/device.py",
        '        if message["amount"] != pending.amount:',
        "        if False:",
        "test_devsim.py",
    ),
    (
        "device does not check the server proof",
        "devsim/link.py",
        "        if not crypto.constant_time_equal(given, crypto.server_proof(self._k_dev, ctx)):",
        "        if False:",
        "test_devsim.py",
    ),
    (
        "device acks before storing",
        "devsim/device.py",
        '            self.memory.store(msg)\n        if self.send_acks:\n            await self._send({"t": "ack", "msg": msg})\n',
        '        if self.send_acks:\n            await self._send({"t": "ack", "msg": msg})\n        if msg > self.memory.last_msg:\n            self.memory.store(msg)\n',
        "test_devsim.py test_reliable.py",
    ),
    (
        "old confirmation still spoken",
        "devsim/device.py",
        '        if message["age"] > VOICE_MAX_AGE:',
        "        if False:",
        "test_reliable.py",
    ),
    (
        "limiter never blocks",
        "link/limiter.py",
        "        return len(times) >= self._limit",
        "        return False",
        "test_security.py test_handshake.py",
    ),
    (
        "pay route needs no token",
        "mockpay.py",
        '    return constant_time_equal(given.encode(), f"Bearer {token}".encode())',
        "    return True",
        "test_webhooks.py",
    ),
    (
        "production starts without a key",
        "config.py",
        '        if mode == "production":\n            raise ConfigError(\n                "SOUNDBOX_MASTER_KEY is not set.',
        '        if False:\n            raise ConfigError(\n                "SOUNDBOX_MASTER_KEY is not set.',
        "test_config.py",
    ),
    (
        "log fields not scrubbed",
        "log.py",
        "    return {k: (REDACTED if _is_sensitive(k) else v) for k, v in fields.items()}",
        "    return dict(fields)",
        "test_logging.py",
    ),
    (
        "wire loggers left at debug",
        "log.py",
        "        logging.getLogger(name).setLevel(logging.INFO)\n",
        "        pass\n",
        "test_logging.py",
    ),
    (
        "write lock taken late",
        "store/db.py",
        '    conn.execute("BEGIN IMMEDIATE")',
        '    conn.execute("BEGIN")',
        "test_store.py",
    ),
    (
        "sync not full",
        "store/db.py",
        'conn.execute("PRAGMA synchronous = FULL")',
        'conn.execute("PRAGMA synchronous = NORMAL")',
        "test_store.py",
    ),
    (
        "key not bound to the device id",
        "crypto.py",
        '    return _WRAP_AAD_LABEL + device_id.encode("ascii")',
        "    return _WRAP_AAD_LABEL",
        "test_crypto.py",
    ),
    (
        "ready hides the open sale",
        "sales/service.py",
        '            "sale": _sale_fields(sale, now) if sale is not None and sale.has_qr else None,',
        '            "sale": None,',
        "test_sales.py",
    ),
    (
        "same ref makes a second sale",
        "sales/ledger.py",
        "        existing = queries.get_sale_by_ref(conn, device_id, ref)\n",
        "        existing = None\n",
        "test_sales.py",
    ),
    (
        "mock pays outside a sandbox",
        "gateways/mock.py",
        "        if not self.sandbox:",
        "        if False:",
        "test_gateways.py",
    ),
    (
        "cashfree: signature not checked",
        "gateways/cashfree.py",
        "        if not constant_time_equal(expected.encode(), given.strip().encode()):",
        "        if False:",
        "test_cashfree.py",
    ),
    (
        "cashfree: signature over parsed json",
        "gateways/cashfree.py",
        "        expected = sign(self._secret, stamp, raw_body)\n",
        "        raw_body = json.dumps(json.loads(raw_body), separators=(',', ':')).encode()\n"
        "        expected = sign(self._secret, stamp, raw_body)\n",
        "test_cashfree.py",
    ),
    (
        "cashfree: timestamp window not checked",
        "gateways/cashfree.py",
        "        if not -WEBHOOK_MAX_AHEAD <= age <= WEBHOOK_MAX_AGE:",
        "        if False:",
        "test_cashfree.py",
    ),
    (
        "cashfree: simulates outside a sandbox",
        "gateways/cashfree.py",
        "        if not self.sandbox:",
        "        if False:",
        "test_cashfree.py",
    ),
    (
        "cashfree: live gateway allowed in dev mode",
        "gateways/cashfree.py",
        "        if not settings.is_production:",
        "        if False:",
        "test_cashfree.py",
    ),
    (
        "cashfree: web link accepted as a live QR",
        "gateways/cashfree.py",
        '        if not text.startswith("upi://"):',
        "        if False:",
        "test_cashfree.py",
    ),
    (
        "cashfree: sandbox text passed to the device",
        "gateways/cashfree.py",
        "        if self.sandbox:",
        "        if False:",
        "test_cashfree.py",
    ),
    (
        "cashfree: each notification is its own payment",
        "gateways/cashfree.py",
        '            event = _payment_event(payment, _dig(body, "data", "order", "order_id"))',
        '            payment["cf_payment_id"] = headers["x-webhook-version"]\n'
        '            event = _payment_event(payment, _dig(body, "data", "order", "order_id"))',
        "test_cashfree.py",
    ),
    (
        "cashfree: failed payment counted",
        "gateways/cashfree.py",
        '        if body["type"] != EVENT_PAID or _dig(payment, "payment_status") != PAID:',
        "        if False:",
        "test_cashfree.py",
    ),
    (
        "cashfree: countdown as long as the shop asked",
        "gateways/cashfree.py",
        "            expires_at=ends_at - ATTEMPT_ENDS_EARLY_SECONDS,",
        "            expires_at=request.expires_at,",
        "test_cashfree.py",
    ),
    (
        "cashfree: error text passed on",
        "gateways/cashfree.py",
        "            code = _error_code(reply)\n",
        "            code = reply\n",
        "test_cashfree.py",
    ),
]


def run(tests: str) -> bool:
    """True if the tests pass."""
    args = ["uv", "run", "pytest", "-q", "-x", "-p", "no:cacheprovider"]
    args += [f"tests/{name}" for name in tests.split()]
    try:
        done = subprocess.run(args, cwd=BACKEND, capture_output=True, text=True, timeout=400)
    except subprocess.TimeoutExpired:
        return False
    return done.returncode == 0


def main() -> None:
    skip = shutil.ignore_patterns(".venv", "__pycache__", "data", ".env", "*.key", "*.db*")
    shutil.copytree(PROJECT / "backend", BACKEND, ignore=skip)
    (COPY / "docs").mkdir()
    shutil.copy(PROJECT / "docs" / "protocol-vectors.json", COPY / "docs")
    only = sys.argv[1:]
    survived = []
    for name, file, old, new, tests in M:
        if only and not any(word in name for word in only):
            continue
        path = SRC / file
        original = path.read_text()
        if original.count(old) != 1:
            print(
                f"SKIPPED   {name}: pattern found {original.count(old)} times in {file}", flush=True
            )
            continue
        try:
            path.write_text(original.replace(old, new))
            passed = run(tests)
        finally:
            path.write_text(original)
        print(f"{'SURVIVED' if passed else 'killed  '}  {name}  [{tests}]", flush=True)
        if passed:
            survived.append(name)
    print(f"\n{len(survived)} survived: {survived}")


if __name__ == "__main__":
    main()
