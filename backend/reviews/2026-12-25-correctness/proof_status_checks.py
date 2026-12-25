"""Findings 2 and 6: a status check is used up although it brought no answer, or lost it.

These tests state what should happen. They fail on the reviewed code.
"""
# ruff: noqa: S101

from __future__ import annotations

import contextlib
import sqlite3
from pathlib import Path
from typing import Any

import pytest

from conftest import Harness, read_until, running_backend
from soundbox.clock import ManualClock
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
    harness: Harness, monkeypatch: pytest.MonkeyPatch
) -> None:
    """Finding 6. The check is booked as done in one transaction, its result stored in the next."""
    await _paid_but_notification_lost(harness)
    harness.mock.fail_status = True
    for wait in (300, 600):
        harness.clock.advance(wait)
        await harness.backend.reconciler.run_once()
    harness.mock.fail_status = False

    async def stopped_here(*_: Any) -> None:
        raise sqlite3.OperationalError("the process stops between the two transactions")

    with monkeypatch.context() as patch:
        patch.setattr(harness.backend.sales, "record_status_payments", stopped_here)
        harness.clock.advance(HOUR - 600)
        with contextlib.suppress(sqlite3.OperationalError):
            await harness.backend.reconciler.run_once()
    await _a_week_passes(harness)
    assert await harness.count("payments") == 1
