"""Findings 3, 4 and 9: the device is told something about a payment that is not so.

These tests state what should happen. They fail on the reviewed code.
"""
# ruff: noqa: S101

from __future__ import annotations

import contextlib
from collections.abc import AsyncIterator
from pathlib import Path
from typing import Any

import pytest

from conftest import Harness, running_backend
from fake_cashfree import FakeCashfree
from soundbox import gateways
from soundbox.clock import ManualClock
from soundbox.devsim import SimDevice
from soundbox.gateways.base import PaymentEvent

HOUR = 3600


async def _show_a_qr(harness: Harness, gateway: str = "mock") -> tuple[SimDevice, str]:
    merchant = await harness.add_merchant(gateway=gateway)
    sim = await harness.sim_ready(await harness.add_device(merchant))
    await sim.request_sale(12550)
    await sim.wait_until(lambda d: d.state == "SHOWING")
    assert sim.sale is not None
    return sim, sim.sale.sale


async def _until_the_screen_changes(sim: SimDevice) -> None:
    """Wait for the server's word. Going on with "Checking payment…" is fine too."""
    with contextlib.suppress(TimeoutError):
        await sim.wait_until(lambda d: d.state != "CHECKING", within=1)


async def test_a_payment_of_three_hours_ago_is_not_spoken_as_one_of_now(db_path: Path) -> None:
    """Finding 3. The customer paid, the server went down, and came back three hours later."""
    clock = ManualClock()
    async with running_backend(db_path, clock=clock) as harness:
        device = await harness.add_device()
        sim = await harness.sim_ready(device)
        await sim.request_sale(12550)
        await sim.wait_until(lambda d: d.state == "SHOWING")
        assert sim.sale is not None
        sale = await harness.sale(sim.sale.sale)
        harness.mock.deliver_webhooks = False
        await harness.mock.simulate_payment(sale.gateway_ref or "")
        at_the_gateway = harness.mock._qrs
        await sim.disconnect()
    clock.advance(3 * HOUR)
    async with running_backend(db_path, clock=clock) as harness:
        harness.mock._qrs = at_the_gateway
        sim = await harness.sim_ready(device)
        await harness.backend.reconciler.run_once()
        await sim.wait_until(lambda d: bool(d.announcements))
        message = next(m for m in sim.received if m["t"] == "sale.paid")
        print(f"message: late={message['late']} age={message['age']}")
        print(f"speaker: {sim.announcements[0].text}")
        await sim.disconnect()
        assert sim.announcements[0].kind != "paid"


@pytest.fixture
async def shop(
    db_path: Path, monkeypatch: pytest.MonkeyPatch
) -> AsyncIterator[tuple[Harness, FakeCashfree]]:
    clock = ManualClock()
    fake = FakeCashfree(clock)
    monkeypatch.setitem(gateways.FACTORIES, "cashfree", lambda settings, clock: fake.gateway())
    async with running_backend(db_path, clock=clock, gateways=("mock", "cashfree")) as harness:
        yield harness, fake


async def test_a_payment_the_gateway_calls_pending_is_not_called_unpaid(
    shop: tuple[Harness, FakeCashfree],
) -> None:
    """Finding 4. The attempt lives 30 s longer than the countdown; the customer types the PIN."""
    harness, fake = shop
    sim, sale_id = await _show_a_qr(harness, "cashfree")
    harness.clock.advance(140)
    fake.orders[sale_id].payment_status = "PENDING"
    sim.countdown_finished()
    await harness.backend.reconciler.run_once()
    await _until_the_screen_changes(sim)
    screen = sim.text
    await harness.backend.gateways["cashfree"].simulate_payment(sale_id)
    for headers, body in fake.webhooks(sale_id):
        await harness.http.post("/gw/cashfree/webhook", content=body, headers=headers)
    await sim.wait_until(lambda d: bool(d.announcements))
    print(f"screen while the payment is pending: {screen}")
    print(f"speaker a moment later: {sim.announcements[0].text}")
    await sim.disconnect()
    assert "Not paid" not in screen


async def test_a_sale_is_not_called_unpaid_when_the_gateway_does_not_answer(
    harness: Harness,
) -> None:
    """Finding 4. The customer has paid. Neither the notification nor the status call works."""
    sim, sale_id = await _show_a_qr(harness)
    sale = await harness.sale(sale_id)
    harness.mock.deliver_webhooks = False
    await harness.mock.simulate_payment(sale.gateway_ref or "")
    harness.mock.fail_status = True
    harness.clock.advance(300)
    sim.countdown_finished()
    await harness.backend.reconciler.run_once()
    await _until_the_screen_changes(sim)
    print(f"screen: {sim.text}")
    await sim.disconnect()
    assert "Not paid" not in sim.text


async def test_ready_does_not_call_a_sale_unpaid_that_was_paid_a_moment_before(
    harness: Harness, monkeypatch: pytest.MonkeyPatch
) -> None:
    """Finding 9. The payment is stored after the outbox was read and before the sale is."""
    sim, sale_id = await _show_a_qr(harness)
    sale = await harness.sale(sale_id)
    await sim.disconnect()
    ready_message = harness.backend.sales.ready_message

    async def payment_first(device_id: str) -> dict[str, Any]:
        event = PaymentEvent("mp_1", sale.gateway_ref, sale.amount)
        await harness.post_webhook(harness.mock.notification(event))
        return await ready_message(device_id)

    monkeypatch.setattr(harness.backend.sales, "ready_message", payment_first)
    screens: list[str] = []
    sim.on_change = lambda d: screens.append(d.text)
    await sim.connect()
    await sim.wait_until(lambda d: bool(d.announcements))
    print("screens:", " -> ".join(dict.fromkeys(screens)))
    await sim.disconnect()
    assert "Not paid" not in screens
