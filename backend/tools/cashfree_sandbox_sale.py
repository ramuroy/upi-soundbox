"""One real sale in Cashfree's sandbox, with your own sandbox keys. Opt-in; no money moves.

    export SOUNDBOX_CASHFREE_ENV=sandbox
    export SOUNDBOX_CASHFREE_APP_ID=...        # your own test App ID
    read -rs SOUNDBOX_CASHFREE_SECRET_KEY && export SOUNDBOX_CASHFREE_SECRET_KEY
    uv run python tools/cashfree_sandbox_sale.py

It creates an order of 1 rupee and its QR, simulates the payment, and waits
until Cashfree's own status call reports it. It then terminates a second order.
Without sandbox keys it does nothing and exits with 1. It never runs against
production. It does not test the webhook: that needs a public https address
(see the README).
"""

from __future__ import annotations

import asyncio
import os
import sys
from collections.abc import Mapping
from datetime import UTC, datetime
from pathlib import Path

from soundbox import log
from soundbox.clock import Clock, SystemClock
from soundbox.config import DEV_MASTER_KEY, ConfigError, Settings, load_env_file
from soundbox.gateways import cashfree
from soundbox.gateways.base import GatewayAdapter, GatewayError, QrRequest, QrState
from soundbox.ids import new_sale_id

AMOUNT = 100  # paise
ATTEMPTS = 15


def gateway_from(environ: Mapping[str, str], clock: Clock) -> GatewayAdapter:
    if environ.get("SOUNDBOX_CASHFREE_ENV", "").strip().lower() != "sandbox":
        sys.exit("SKIPPED: set SOUNDBOX_CASHFREE_ENV=sandbox and your own sandbox keys")
    settings = Settings(
        env="dev",
        master_key=DEV_MASTER_KEY,
        public_url=environ.get("SOUNDBOX_PUBLIC_URL", "").rstrip("/"),
        gateway_env=environ,
    )
    try:
        return cashfree.build(settings, clock)
    except ConfigError as exc:
        sys.exit(f"SKIPPED: {exc}")


async def run_sale(gateway: GatewayAdapter, clock: Clock, *, pause: float = 2.0) -> bool:
    started = datetime.fromtimestamp(clock.now(), UTC)
    print(f"Cashfree sandbox, {started:%Y-%m-%d %H:%M:%S} UTC, API version {cashfree.API_VERSION}")
    try:
        paid = await _paid_sale(gateway, clock, pause)
        await _closed_sale(gateway, clock)
    except GatewayError as exc:
        print(f"FAIL: {exc}")
        return False
    finally:
        await gateway.aclose()
    print("PASS" if paid else "FAIL: the payment did not show up")
    return paid


async def _paid_sale(gateway: GatewayAdapter, clock: Clock, pause: float) -> bool:
    qr = await gateway.create_qr(_request(clock))
    print(f"order {qr.reference}: QR decoded, countdown {qr.expires_at - clock.now()} s")
    print(f"string for the device: {qr.upi}")
    print(f"status before paying: {(await gateway.fetch_status(qr.reference)).state}")
    await gateway.simulate_payment(qr.reference)
    for _ in range(ATTEMPTS):
        status = await gateway.fetch_status(qr.reference)
        if status.state is QrState.PAID:
            (payment,) = status.payments
            print(f"paid: payment {payment.payment_id}, {payment.amount} paise")
            return payment.amount == AMOUNT and payment.reference == qr.reference
        await asyncio.sleep(pause)
    return False


async def _closed_sale(gateway: GatewayAdapter, clock: Clock) -> None:
    qr = await gateway.create_qr(_request(clock))
    await gateway.close_qr(qr.reference)
    await gateway.close_qr(qr.reference)  # a second time must not be an error
    print(f"order {qr.reference}: terminated")


def _request(clock: Clock) -> QrRequest:
    return QrRequest(
        sale_id=new_sale_id(),
        device_id="0" * 16,
        amount=AMOUNT,
        payee_name="Sandbox test",
        expires_at=clock.now() + 300,
    )


def main() -> None:
    load_env_file(Path(".env"))
    log.configure("INFO")
    clock = SystemClock()
    gateway = gateway_from(os.environ, clock)
    sys.exit(0 if asyncio.run(run_sale(gateway, clock)) else 1)


if __name__ == "__main__":
    main()
