"""End to end: the real ASGI app on a local port, the device simulator on a real WebSocket,
and the mock gateway's payment arriving through the real HTTP webhook route.

These cover the whole path of architecture section 3 and the failure cases of
sections 5.5 and 6.3, with the background reconcile loop running as it does in
production.
"""

from __future__ import annotations

import asyncio
from collections.abc import AsyncIterator
from pathlib import Path
from urllib.parse import parse_qs

import pytest

from conftest import (
    TEST_MASTER_KEY,
    TEST_WEBHOOK_SECRET,
    Harness,
    Registered,
    eventually,
    running_backend,
)
from soundbox.devsim import LinkClosed, Screen, SimDevice
from soundbox.devsim.terminal import gateway_reference
from soundbox.store import queries


@pytest.fixture
async def live(db_path: Path) -> AsyncIterator[Harness]:
    """The backend as it runs in production: with the reconcile loop on."""
    async with running_backend(db_path, run_reconciler=True, reconcile_interval=0.05) as running:
        yield running


async def _showing(harness: Harness, amount: int = 12550) -> SimDevice:
    device = await harness.add_device()
    sim = await harness.sim_ready(device)
    await sim.request_sale(amount)
    await sim.wait_state(Screen.SHOWING)
    return sim


def _reference(sim: SimDevice) -> str:
    assert sim.sale is not None
    reference = gateway_reference(sim.sale.upi)
    assert reference is not None
    return reference


async def test_a_full_sale(live: Harness) -> None:
    """Amount in, QR out, customer pays, signed webhook, speaker announces. Once."""
    device = await live.add_device(await live.add_merchant(name="Sharma General Store"))
    sim = await live.sim_ready(device)
    assert sim.cfg["payee"] == "Sharma General Store"
    assert sim.state is Screen.IDLE

    ref = await sim.request_sale(12550)
    await sim.wait_state(Screen.SHOWING)
    assert sim.sale is not None
    assert (sim.sale.ref, sim.sale.amount, sim.sale.ttl) == (ref, 12550, 300)
    query = parse_qs(sim.sale.upi.partition("?")[2])
    assert query["am"] == ["125.50"]
    assert query["pn"] == ["Sharma General Store"]
    assert sim.announcements == []

    # The customer scans and pays: the mock gateway POSTs its signed notification.
    assert (await live.mock_pay(_reference(sim))).status_code == 200

    await sim.wait_state(Screen.PAID)
    assert sim.text == "Paid ₹125.50"
    (announcement,) = sim.announcements
    assert announcement.kind == "paid"
    assert announcement.amount == 12550
    assert announcement.text == "Received one hundred twenty five rupees and fifty paise"

    sale = await live.sale(sim.sale.sale)
    assert sale.state == "PAID"
    await eventually(lambda: _all_acked(live))
    await asyncio.sleep(0.2)
    assert len(sim.announcements) == 1
    await sim.disconnect()


async def _all_acked(harness: Harness) -> bool:
    row = await harness.db(
        lambda conn: conn.execute(
            "SELECT COUNT(*), SUM(acked_at IS NOT NULL) FROM outbox"
        ).fetchone()
    )
    return row[0] > 0 and row[0] == row[1]


async def test_several_sales_in_a_row_on_one_connection(live: Harness) -> None:
    device = await live.add_device()
    sim = await live.sim_ready(device)
    for amount in (100, 99_900, 10_000_000):
        await sim.request_sale(amount)
        await sim.wait_state(Screen.SHOWING)
        await live.mock_pay(_reference(sim))
        await sim.wait_state(Screen.PAID)
        sim.dismiss()
    assert [a.amount for a in sim.announcements] == [100, 99_900, 10_000_000]
    assert sim.announcements[2].text == "Received one lakh rupees"
    await sim.disconnect()


async def test_two_shops_do_not_hear_each_others_payments(live: Harness) -> None:
    one = await _showing(live, 5000)
    two = await _showing(live, 7000)
    await live.mock_pay(_reference(two))
    await two.wait_state(Screen.PAID)
    await asyncio.sleep(0.2)
    assert one.state is Screen.SHOWING
    assert one.announcements == []
    assert [a.amount for a in two.announcements] == [7000]
    await one.disconnect()
    await two.disconnect()


async def test_unpaid_sale_expires_and_the_device_says_not_paid_only_then(live: Harness) -> None:
    sim = await _showing(live)
    sim.countdown_finished()  # the device's own countdown is only for display
    assert sim.state is Screen.CHECKING
    assert sim.text == "Checking payment…"
    await asyncio.sleep(0.2)
    assert sim.state is Screen.CHECKING  # still no verdict: the server has not spoken
    live.clock.advance(300)
    await sim.wait_state(Screen.CLOSED)
    assert sim.text == "Not paid: expired"
    assert sim.announcements == []
    await sim.disconnect()


async def test_payment_while_checking_is_announced(live: Harness) -> None:
    """The device's countdown ran out but the server's had not: the payment still counts."""
    sim = await _showing(live)
    sim.countdown_finished()
    await live.mock_pay(_reference(sim))
    await sim.wait_state(Screen.PAID)
    assert sim.announcements[0].kind == "paid"
    await sim.disconnect()


async def test_cancel_key(live: Harness) -> None:
    sim = await _showing(live)
    await sim.cancel()
    await sim.wait_state(Screen.CLOSED)
    assert sim.text == "Cancelled"
    assert sim.announcements == []
    # The closed QR cannot be paid at the gateway any more.
    reference = _reference(sim)
    await eventually(lambda: _is_closed(live, reference))
    assert (await live.mock_pay(reference)).status_code == 409
    await sim.disconnect()


async def _is_closed(harness: Harness, reference: str) -> bool:
    return harness.mock.state_of(reference) == "closed"


async def test_late_payment_is_announced_as_late(live: Harness) -> None:
    sim = await _showing(live)
    reference = _reference(sim)
    live.clock.advance(300)
    await sim.wait_state(Screen.CLOSED)
    sim.dismiss()
    assert (await live.mock_pay(reference, after_close=True)).status_code == 200
    await sim.wait_until(lambda d: bool(d.announcements))
    (announcement,) = sim.announcements
    assert announcement.kind == "late"
    assert announcement.text.startswith("Late payment received")
    assert sim.text == "Late payment received ₹125.50"
    await sim.disconnect()


async def test_amount_mismatch_is_shown_and_never_announced(live: Harness) -> None:
    sim = await _showing(live, 12550)
    assert (await live.mock_pay(_reference(sim), amount=12500)).status_code == 200
    await sim.wait_until(lambda d: bool(d.alerts))
    assert sim.notice == "Amount mismatch, check with customer"
    assert sim.announcements == []
    assert sim.state is Screen.SHOWING
    await asyncio.sleep(0.2)
    assert sim.announcements == []
    await sim.disconnect()


async def test_gateway_down_gives_an_error_screen(live: Harness) -> None:
    device = await live.add_device()
    sim = await live.sim_ready(device)
    live.mock.fail_create = True
    await sim.request_sale(12550)
    await sim.wait_state(Screen.ERROR)
    assert sim.text == "Payment service not reachable"
    assert sim.announcements == []
    live.mock.fail_create = False
    await sim.request_sale(12550)  # any key, then a new sale
    await sim.wait_state(Screen.SHOWING)
    await sim.disconnect()


async def test_amount_outside_the_shops_limits_gives_an_error_screen(live: Harness) -> None:
    device = await live.add_device(await live.add_merchant(max_amount=50_000))
    sim = await live.sim_ready(device)
    await sim.request_sale(50_001)
    await sim.wait_state(Screen.ERROR)
    assert sim.text == "Amount not allowed"
    await sim.disconnect()


async def test_link_drop_while_showing_keeps_the_qr_and_says_nothing(live: Harness) -> None:
    """G6: with the link down the device shows "Reconnecting", never "paid" or "not paid"."""
    sim = await _showing(live)
    await sim.disconnect()
    assert sim.state is Screen.SHOWING
    assert sim.notice == "Reconnecting…"
    assert sim.sale is not None
    sim.countdown_finished()
    assert sim.state is Screen.CHECKING  # and it stays there while offline
    assert sim.announcements == []
    await sim.connect()
    await sim.wait_ready()
    assert sim.state is Screen.SHOWING  # the server says the sale is still open
    await sim.disconnect()


async def test_paid_while_the_link_was_down_is_announced_after_reconnect(live: Harness) -> None:
    """G3: the shopkeeper hears about a payment that arrived while the device was offline."""
    sim = await _showing(live)
    reference = _reference(sim)
    await sim.disconnect()
    await eventually(lambda: _offline(live, sim.device_id))
    assert (await live.mock_pay(reference)).status_code == 200
    assert sim.announcements == []
    await sim.connect()
    await sim.wait_state(Screen.PAID)
    assert [a.kind for a in sim.announcements] == ["paid"]
    assert [m["t"] for m in sim.received[-2:]] == ["sale.paid", "ready"]
    await sim.disconnect()


async def _offline(harness: Harness, device_id: str) -> bool:
    return not harness.backend.hub.is_connected(device_id)


async def test_expired_while_the_link_was_down_is_learned_from_ready(live: Harness) -> None:
    sim = await _showing(live)
    await sim.disconnect()
    live.clock.advance(300)
    await eventually(lambda: _no_open_sale(live, sim.device_id))
    assert sim.state is Screen.SHOWING  # offline: still no verdict
    await sim.connect()
    await sim.wait_state(Screen.CLOSED)
    assert sim.announcements == []
    await sim.disconnect()


async def _no_open_sale(harness: Harness, device_id: str) -> bool:
    return await harness.db(queries.get_open_sale, device_id) is None


async def test_device_restart_during_a_sale_shows_it_again(live: Harness) -> None:
    sim = await _showing(live, 45000)
    assert sim.sale is not None
    shown = sim.sale
    await sim.disconnect()
    # A new device object: everything the old one held in RAM is gone.
    reborn = await live.sim_ready(Registered(id=sim.device_id, key=sim.k_dev, merchant_id=0))
    assert reborn.state is Screen.SHOWING
    assert reborn.sale is not None
    assert (reborn.sale.sale, reborn.sale.amount, reborn.sale.upi) == (shown.sale, 45000, shown.upi)
    await live.mock_pay(_reference(reborn))
    await reborn.wait_state(Screen.PAID)
    await reborn.disconnect()


async def test_request_lost_with_the_connection_is_retried_with_the_same_ref(
    live: Harness,
) -> None:
    device = await live.add_device()
    sim = await live.sim_ready(device)
    await sim.disconnect()
    await eventually(lambda: _offline(live, device.id))
    ref = await sim.request_sale(12550)  # sent into a dead link: lost
    assert sim.state is Screen.REQUESTING
    await sim.connect()
    await sim.wait_state(Screen.SHOWING)
    assert sim.sale is not None
    assert sim.sale.ref == ref
    assert await live.count("sales") == 1
    await sim.disconnect()


async def test_no_answer_from_the_server_gives_server_not_reachable(live: Harness) -> None:
    device = await live.add_device()
    sim = await live.sim_ready(device, request_timeout=0.3)
    await sim.disconnect()
    await sim.request_sale(12550)
    await sim.wait_state(Screen.ERROR)
    assert sim.text == "Server not reachable"
    assert sim.announcements == []


async def test_disabled_device_is_told_it_is_not_registered(live: Harness) -> None:
    device = await live.add_device()
    await live.db(queries.set_device_enabled, device.id, False)
    sim = live.sim(device)
    with pytest.raises(LinkClosed, match="4401"):
        await sim.connect()
    assert sim.notice == "Device not registered"
    assert sim.close_code == 4401


async def test_status_report_is_stored_after_ready(live: Harness) -> None:
    device = await live.add_device()
    sim = await live.sim_ready(device)
    await eventually(lambda: _has_status(live, device.id))
    stored = await live.db(queries.get_device, device.id)
    assert stored is not None
    assert '"power": "3000"' in (stored.last_status or "")
    await sim.disconnect()


async def _has_status(harness: Harness, device_id: str) -> bool:
    device = await harness.db(queries.get_device, device_id)
    return device is not None and device.last_status is not None


async def test_gateway_secrets_never_reach_the_device(live: Harness) -> None:
    """G4: nothing the device receives contains a backend secret."""
    sim = await _showing(live)
    await live.mock_pay(_reference(sim))
    await sim.wait_state(Screen.PAID)
    everything = repr(sim.received)
    for secret in (TEST_WEBHOOK_SECRET, TEST_MASTER_KEY.hex(), TEST_MASTER_KEY.decode()):
        assert secret not in everything
    assert "demo.customer" not in everything  # the payer arrives masked
    assert "de***@mockbank" in everything
    await sim.disconnect()


async def test_healthz(live: Harness) -> None:
    response = await live.http.get("/healthz")
    assert response.status_code == 200
    assert response.json() == {"status": "ok"}


async def test_no_docs_or_admin_routes_are_exposed(live: Harness) -> None:
    for path in ("/docs", "/redoc", "/openapi.json", "/admin", "/devices", "/sales", "/"):
        assert (await live.http.get(path)).status_code == 404
