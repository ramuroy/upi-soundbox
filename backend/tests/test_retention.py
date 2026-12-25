"""Deleting old data: what goes after 400 days, what stays, and what must not come back."""

from __future__ import annotations

import json
import logging
from pathlib import Path

import pytest

from conftest import Harness, eventually, read_until, running_backend
from soundbox.gateways.base import PaymentEvent
from soundbox.sales import ledger
from soundbox.store import queries

DAY = 86_400


async def _paid_sale(harness: Harness, *, acknowledged: bool) -> tuple[str, bytes]:
    """One sale paid by "ra***@okaxis". Returns the sale's ID and the notification."""
    link, _ = await harness.connect(await harness.add_device())
    sale = await harness.open_sale(link)
    event = PaymentEvent(f"mp_{sale.id}", sale.gateway_ref, sale.amount, payer="ravi@okaxis")
    body = harness.mock.notification(event)
    await harness.post_webhook(body)
    paid = (await read_until(link, "sale.paid"))[-1]
    if acknowledged:
        await link.send({"t": "ack", "msg": paid["msg"]})

        async def acked() -> bool:
            return await harness.db(
                lambda conn: conn.execute(
                    "SELECT acked_at FROM outbox WHERE sale_id = ?", (sale.id,)
                ).fetchone()[0]
            )

        await eventually(acked)
    await link.close()
    return sale.id, body


async def test_old_payer_names_and_handled_rows_go_and_the_accounts_stay(harness: Harness) -> None:
    old_sale, _ = await _paid_sale(harness, acknowledged=True)
    harness.clock.advance(399 * DAY)
    await harness.backend.reconciler.run_once()
    (payment,) = await harness.db(queries.list_payments)
    assert payment.payer_masked == "ra***@okaxis"  # not before its time
    new_sale, _ = await _paid_sale(harness, acknowledged=True)
    harness.clock.advance(2 * DAY)
    await harness.backend.reconciler.run_once()

    payers = {p.sale_id: p.payer_masked for p in await harness.db(queries.list_payments)}
    assert payers == {old_sale: None, new_sale: "ra***@okaxis"}
    assert await harness.count("webhook_events") == 1
    assert await harness.count("outbox") == 1
    assert await harness.count("sales") == 2
    old = await harness.sale(old_sale)
    assert (old.state, old.amount) == ("PAID", 12550)


async def test_an_old_notification_that_comes_again_is_not_counted_twice(harness: Harness) -> None:
    """Its event was deleted, so only the unique key of the payment can catch it."""
    sale_id, body = await _paid_sale(harness, acknowledged=True)
    harness.clock.advance(401 * DAY)
    await harness.backend.reconciler.run_once()
    assert await harness.count("webhook_events") == 0
    assert (await harness.post_webhook(body)).status_code == 200
    assert await harness.count("payments") == 1
    assert await harness.count("outbox") == 0
    assert (await harness.sale(sale_id)).state == "PAID"


async def test_a_message_nobody_acknowledged_stays_without_the_payer(harness: Harness) -> None:
    await _paid_sale(harness, acknowledged=False)
    harness.clock.advance(401 * DAY)
    await harness.backend.reconciler.run_once()
    payload = await harness.db(
        lambda conn: json.loads(conn.execute("SELECT payload FROM outbox").fetchone()[0])
    )
    assert payload["amount"] == 12550
    assert "payer" not in payload


async def test_it_works_in_batches_and_once_a_day(
    db_path: Path, monkeypatch: pytest.MonkeyPatch, caplog: pytest.LogCaptureFixture
) -> None:
    async with running_backend(db_path) as harness:
        batches: list[int] = []
        original = ledger.forget_old

        def counted(*args: object, **kwargs: object) -> int:
            batches.append(original(*args, **kwargs))  # type: ignore[arg-type]
            return batches[-1]

        monkeypatch.setattr(ledger, "forget_old", counted)
        monkeypatch.setattr("soundbox.reconcile.FORGET_BATCH", 10)
        for n in range(25):
            await harness.db(
                ledger.record_notification, gateway="mock", event_id=f"e{n}",
                body_sha256="0" * 64, payments=[], now=harness.clock.now(),
            )  # fmt: skip
        harness.clock.advance(401 * DAY)
        with caplog.at_level(logging.INFO):
            for _ in range(5):
                await harness.backend.reconciler.run_once()
        assert batches == [10, 10, 5, 0]
        assert await harness.count("webhook_events") == 0
