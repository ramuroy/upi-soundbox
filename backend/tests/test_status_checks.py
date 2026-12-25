"""Status checks: which count, when the next one comes, and when the backend gives up.

A check counts when the gateway answered, and is booked together with what it
found (correctness findings 2 and 6). `test_reconcile.py` has the plain cases.
"""

from __future__ import annotations

import logging
import sqlite3
from pathlib import Path
from typing import Any

import pytest

from conftest import Harness, read_until, running_backend
from soundbox.clock import ManualClock
from soundbox.gateways.base import QrState, QrStatus
from soundbox.sales import ledger
from soundbox.store.models import Sale

HOUR = 3600


async def _paid_but_notification_lost(harness: Harness) -> Sale:
    link, _ = await harness.connect(await harness.add_device())
    sale = await harness.open_sale(link)
    assert sale.gateway_ref is not None
    harness.mock.deliver_webhooks = False
    await harness.mock.simulate_payment(sale.gateway_ref)
    await link.close()
    return sale


def _after(calls: int, then: Any) -> Any:
    """`ledger._require_sale`, which goes on to `then` after some calls."""
    original, count = ledger._require_sale, 0

    def counted(*args: Any) -> Any:
        nonlocal count
        count += 1
        return then(*args) if count >= calls else original(*args)

    return counted


async def _a_week_passes(harness: Harness) -> None:
    for _ in range(7 * 24):
        harness.clock.advance(HOUR)
        await harness.backend.reconciler.run_once()


async def test_payment_is_found_after_the_gateway_was_out_of_reach_for_80_minutes(
    harness: Harness,
) -> None:
    """Finding 2. Notifications cannot get in either, and Cashfree stops repeating after 42 min."""
    await _paid_but_notification_lost(harness)
    harness.mock.fail_status = True
    for _ in range(80):
        harness.clock.advance(60)
        await harness.backend.reconciler.run_once()
    harness.mock.fail_status = False
    await _a_week_passes(harness)
    assert await harness.count("payments") == 1


async def test_payment_is_found_although_the_first_answer_after_a_long_downtime_is_an_error(
    db_path: Path,
) -> None:
    """Finding 2. Both re-check times passed while the server was down: one call is left."""
    clock = ManualClock()
    async with running_backend(db_path, clock=clock) as harness:
        link, _ = await harness.connect(await harness.add_device())
        sale = await harness.open_sale(link)
        harness.mock.deliver_webhooks = False
        await harness.mock.simulate_payment(sale.gateway_ref or "")
        await link.send({"t": "sale.cancel", "sale": sale.id})
        await read_until(link, "sale.closed")
        at_the_gateway = harness.mock._qrs
        await link.close()
    clock.advance(2 * HOUR)
    async with running_backend(db_path, clock=clock) as harness:
        harness.mock._qrs = at_the_gateway
        harness.mock.fail_status = True
        await harness.backend.reconciler.run_once()
        harness.mock.fail_status = False
        await _a_week_passes(harness)
        assert await harness.count("payments") == 1


async def test_payment_found_by_the_last_check_survives_a_stop_before_it_is_stored(
    db_path: Path, monkeypatch: pytest.MonkeyPatch
) -> None:
    """Finding 6. The payments and the booking of the check are one transaction."""
    async with running_backend(db_path, reconcile_retry_delay=0.0) as harness:
        await _stop_in_the_last_check(harness, monkeypatch)


async def _stop_in_the_last_check(harness: Harness, monkeypatch: pytest.MonkeyPatch) -> None:
    await _paid_but_notification_lost(harness)
    harness.mock.fail_status = True
    for wait in (300, 600):
        harness.clock.advance(wait)
        await harness.backend.reconciler.run_once()
    harness.mock.fail_status = False

    def stopped_here(*_: Any) -> None:
        raise sqlite3.OperationalError("the process stops half-way through the check")

    with monkeypatch.context() as patch:
        # The payment has been written by then, in the same transaction.
        patch.setattr(ledger, "_require_sale", _after(2, stopped_here))
        harness.clock.advance(HOUR - 600)
        await harness.backend.reconciler.run_once()
    assert await harness.count("payments") == 0
    await _a_week_passes(harness)
    assert await harness.count("payments") == 1


class Gateway:
    """The mock's status call, answering what the test says. None: it does not answer."""

    def __init__(self, harness: Harness, monkeypatch: pytest.MonkeyPatch) -> None:
        self.state: QrState | None = QrState.PENDING
        self.asked_at: list[int] = []
        self._clock = harness.clock
        monkeypatch.setattr(harness.mock, "fetch_status", self._fetch_status)

    async def _fetch_status(self, _: str) -> QrStatus:
        self.asked_at.append(self._clock.now())
        if self.state is None:
            raise ConnectionError("no answer")
        return QrStatus(self.state)


async def _run_seconds(harness: Harness, seconds: int) -> None:
    for _ in range(seconds):
        harness.clock.advance(1)
        await harness.backend.reconciler.run_once()


async def test_a_pending_payment_keeps_the_sale_open_and_is_asked_about_three_times_at_most(
    harness: Harness, monkeypatch: pytest.MonkeyPatch
) -> None:
    gateway = Gateway(harness, monkeypatch)
    link, _ = await harness.connect(await harness.add_device())
    sale = await harness.open_sale(link)
    start = harness.clock.now()
    await _run_seconds(harness, 329)
    assert (await harness.sale(sale.id)).state == "OPEN"
    await _run_seconds(harness, 1)
    closed = (await read_until(link, "sale.closed"))[-1]
    assert closed["reason"] == "unknown"
    await _run_seconds(harness, 700)
    for _ in range(100):
        harness.clock.advance(HOUR)
        await harness.backend.reconciler.run_once()
    assert [at - start for at in gateway.asked_at] == [300, 330, 930]
    await link.close()


async def test_a_pending_payment_that_ends_unpaid_closes_as_expired(
    harness: Harness, monkeypatch: pytest.MonkeyPatch
) -> None:
    gateway = Gateway(harness, monkeypatch)
    link, _ = await harness.connect(await harness.add_device())
    await harness.open_sale(link)
    await _run_seconds(harness, 301)
    gateway.state = QrState.CLOSED
    await _run_seconds(harness, 30)
    assert (await read_until(link, "sale.closed"))[-1]["reason"] == "expired"
    await link.close()


async def test_the_shopkeeper_can_cancel_while_the_payment_is_checked(
    harness: Harness, monkeypatch: pytest.MonkeyPatch
) -> None:
    Gateway(harness, monkeypatch)
    link, _ = await harness.connect(await harness.add_device())
    sale = await harness.open_sale(link)
    await _run_seconds(harness, 305)
    await link.send({"t": "sale.cancel", "sale": sale.id})
    assert (await read_until(link, "sale.closed"))[-1]["reason"] == "cancelled"
    await link.close()


async def test_a_silent_gateway_is_asked_for_three_days_then_the_operator_is_told(
    harness: Harness, monkeypatch: pytest.MonkeyPatch, caplog: pytest.LogCaptureFixture
) -> None:
    gateway = Gateway(harness, monkeypatch)
    gateway.state = None
    link, _ = await harness.connect(await harness.add_device())
    sale = await harness.open_sale(link)
    await link.close()
    start = harness.clock.now()
    harness.clock.advance(300)
    await harness.backend.reconciler.run_once()
    for _ in range(7 * 24 * 60):
        harness.clock.advance(60)
        await harness.backend.reconciler.run_once()
    gaps = [b - a for a, b in zip(gateway.asked_at, gateway.asked_at[1:], strict=False)]
    assert len(gateway.asked_at) == ledger.RETRIES
    assert gaps[1:] == sorted(gaps[1:])
    assert max(gaps) <= 6 * HOUR + 60
    assert 3 * 24 * HOUR < gateway.asked_at[-1] - start < 4 * 24 * HOUR
    (given_up,) = [r for r in caplog.records if r.getMessage() == "sale.never_checked"]
    assert given_up.levelno == logging.ERROR
    assert given_up.soundbox_fields["sale"] == sale.id
    # The operator asks for one more, and the server makes it.
    gateway.state = QrState.CLOSED
    assert await harness.db(ledger.ask_again_now, sale_id=sale.id, now=harness.clock.now())
    await harness.backend.reconciler.run_once()
    assert len(gateway.asked_at) == ledger.RETRIES + 1
    assert (await harness.sale(sale.id)).status_answer == "closed"
