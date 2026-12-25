"""Finding 14: a second server on the same database is not refused, and hides payments.

This test states what should happen. It fails on the reviewed code.
"""
# ruff: noqa: S101

from __future__ import annotations

from pathlib import Path

from conftest import nothing_arrives, running_backend
from soundbox.clock import ManualClock
from soundbox.gateways.base import PaymentEvent


async def test_a_connected_device_hears_a_payment_stored_by_another_process(db_path: Path) -> None:
    """A deployment that starts the new server before it stops the old one."""
    clock = ManualClock()
    async with (
        running_backend(db_path, clock=clock) as old,
        running_backend(db_path, clock=clock) as new,  # refusing to start would be right too
    ):
        link, _ = await old.connect(await old.add_device())
        sale = await old.open_sale(link)
        event = PaymentEvent("mp_1", sale.gateway_ref, sale.amount)
        answer = await new.post_webhook(new.mock.notification(event))
        for _ in range(10):
            clock.advance(60)
            await old.backend.reconciler.run_once()
            await new.backend.reconciler.run_once()
        silent = await nothing_arrives(link, 1.0)
        state = (await old.sale(sale.id)).state
        await link.close()
    print(f"notification answered {answer.status_code}, sale {state}, device told: {not silent}")
    assert not silent
