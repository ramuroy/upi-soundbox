"""The device never says anything about a payment that is not so.

Not "paid" now for hours ago, and not "not paid" while nobody knows
(correctness findings 3, 4 and 9).
"""

from __future__ import annotations

import contextlib
import sqlite3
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
from soundbox.sales import ledger
from soundbox.store import queries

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
        await sim.disconnect()
        assert message["age"] == 3 * HOUR
        assert sim.announcements[0].kind == "tone"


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
    await sim.disconnect()
    assert screen == "Checking payment…"
    assert sim.announcements[0].kind == "paid"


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
    for _ in range(3):
        await harness.backend.reconciler.run_once()
        harness.clock.advance(5)
    await _until_the_screen_changes(sim)
    await sim.disconnect()
    assert sim.text == "Not confirmed"


def _then_pay(snapshot: Any, event: PaymentEvent) -> Any:
    def both(conn: sqlite3.Connection, device_id: str) -> Any:
        taken = snapshot(conn, device_id)
        ledger.record_notification(
            conn,
            gateway="mock",
            event_id="e_1",
            body_sha256="0" * 64,
            payments=[event],
            now=ManualClock().now(),
        )
        return taken

    return both


@pytest.mark.parametrize("before", [True, False])
async def test_ready_does_not_call_a_sale_unpaid_that_was_paid_a_moment_before(
    harness: Harness, monkeypatch: pytest.MonkeyPatch, before: bool
) -> None:
    """Finding 9. The payment is stored after the device's state was read, before `ready` is out."""
    sim, sale_id = await _show_a_qr(harness)
    sale = await harness.sale(sale_id)
    await sim.disconnect()
    hub = harness.backend.hub
    continue_above, snapshot = hub._continue_above, queries.device_snapshot
    event = PaymentEvent("mp_1", sale.gateway_ref, sale.amount)

    async def payment_first(session: Any) -> None:
        await harness.post_webhook(harness.mock.notification(event))
        await continue_above(session)

    # Before the snapshot, or right after it: both must come out right.
    if before:
        monkeypatch.setattr(hub, "_continue_above", payment_first)
    else:
        monkeypatch.setattr(queries, "device_snapshot", _then_pay(snapshot, event))
    screens: list[str] = []
    sim.on_change = lambda d: screens.append(d.text)
    await sim.connect()
    await sim.wait_ready()
    harness.backend.hub.flush_soon(sim.device_id)  # what the webhook does after its commit
    await sim.wait_until(lambda d: bool(d.announcements))
    await sim.disconnect()
    assert not any("ot paid" in text or "ot confirmed" in text for text in screens)


async def _closed_while_away(harness: Harness, sim: SimDevice, sale_id: str) -> None:
    """The link is down when the sale runs out."""
    await sim.disconnect()
    for wait in (300, 5, 5):
        harness.clock.advance(wait)
        await harness.backend.reconciler.run_once()
    assert (await harness.sale(sale_id)).state == "EXPIRED"
    await sim.connect()
    await sim.wait_ready()
    await sim.disconnect()


async def test_ready_names_the_sale_that_closed_while_the_device_was_away(
    harness: Harness,
) -> None:
    sim, sale_id = await _show_a_qr(harness)
    await _closed_while_away(harness, sim, sale_id)
    ready = next(m for m in reversed(sim.received) if m["t"] == "ready")
    assert ready["closed"] == {"sale": sale_id, "reason": "expired"}
    assert sim.text == "Not paid: expired"


async def test_ready_says_unknown_if_the_gateway_never_answered(harness: Harness) -> None:
    sim, sale_id = await _show_a_qr(harness)
    harness.mock.fail_status = True
    await _closed_while_away(harness, sim, sale_id)
    assert sim.text == "Not confirmed"


async def test_a_sale_the_server_does_not_mention_is_not_called_unpaid(harness: Harness) -> None:
    """After a restore from a backup the server may not know the sale on the screen."""
    sim, sale_id = await _show_a_qr(harness)
    await sim.disconnect()
    await harness.db(lambda conn: conn.execute("DELETE FROM sales WHERE id = ?", (sale_id,)))
    await sim.connect()
    await sim.wait_ready()
    await sim.disconnect()
    assert sim.text == "Not confirmed"
