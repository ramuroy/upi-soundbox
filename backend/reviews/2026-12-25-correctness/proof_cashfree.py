"""Findings 12 and 15: the Cashfree adapter, against the recorded sandbox answers.

These tests state what should happen. They fail on the reviewed code.
"""
# ruff: noqa: S101

from __future__ import annotations

from pathlib import Path

import pytest

from conftest import running_backend
from fake_cashfree import FakeCashfree
from soundbox import gateways
from soundbox.clock import ManualClock
from soundbox.gateways.base import GatewayError, QrRequest

FIRST_STATUS_CHECK = 90  # NPCI's earliest moment, as `soundbox.cli` states it


async def test_a_production_qr_without_an_amount_is_refused() -> None:
    """Finding 12. The customer's app would ask for the amount, as with a printed sticker."""
    clock = ManualClock()
    fake = FakeCashfree(clock)
    fake.qr_text = "upi://pay?pa=shop@examplebank&pn=Test%20Kirana&tr=1489761950920808960&cu=INR"
    gateway = fake.gateway("production")
    request = QrRequest(
        sale_id="s_1",
        device_id="0" * 16,
        amount=12550,
        payee_name="Test Kirana",
        expires_at=clock.now() + 300,
    )
    try:
        with pytest.raises(GatewayError):
            await gateway.create_qr(request)
    finally:
        await gateway.aclose()


async def test_the_shortest_allowed_sale_is_not_asked_about_too_early(
    db_path: Path, monkeypatch: pytest.MonkeyPatch
) -> None:
    """Finding 15. `--ttl 90` is accepted, but the countdown is then 60 s."""
    clock = ManualClock()
    fake = FakeCashfree(clock)
    monkeypatch.setitem(gateways.FACTORIES, "cashfree", lambda settings, clock: fake.gateway())
    async with running_backend(db_path, clock=clock, gateways=("cashfree",)) as harness:
        merchant = await harness.add_merchant(gateway="cashfree", sale_ttl=90)
        link, _ = await harness.connect(await harness.add_device(merchant))
        await harness.open_sale(link)
        asked_after = None
        for second in range(1, 200):
            clock.advance(1)
            await harness.backend.reconciler.run_once()
            if any(request.url.path.endswith("/payments") for request in fake.requests):
                asked_after = second
                break
        await link.close()
    print(f"first status check after {asked_after} s")
    assert asked_after is not None and asked_after >= FIRST_STATUS_CHECK
