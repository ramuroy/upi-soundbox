"""Background work: the status check before expiry, the rare re-checks, closing QRs."""

from __future__ import annotations

from pathlib import Path

import pytest

from conftest import Harness, nothing_arrives, running_backend
from soundbox.devsim import DeviceLink
from soundbox.gateways.base import GatewayError, QrState, QrStatus
from soundbox.store import queries
from soundbox.store.models import Sale


class CountingStatus:
    """Counts the status calls the backend makes to the mock gateway."""

    def __init__(self, harness: Harness, monkeypatch: pytest.MonkeyPatch) -> None:
        self.calls: list[str] = []
        original = harness.mock.fetch_status

        async def counted(reference: str) -> QrStatus:
            self.calls.append(reference)
            return await original(reference)

        monkeypatch.setattr(harness.mock, "fetch_status", counted)


async def _sale_with_lost_webhook(harness: Harness) -> tuple[DeviceLink, Sale]:
    """A sale the customer paid, whose notification never reached the backend."""
    device = await harness.add_device()
    link, _ = await harness.connect(device)
    sale = await harness.open_sale(link)
    assert sale.gateway_ref is not None
    harness.mock.deliver_webhooks = False
    await harness.mock.simulate_payment(sale.gateway_ref)
    return link, sale


async def test_status_is_asked_once_before_expiry_and_finds_the_payment(
    harness: Harness, monkeypatch: pytest.MonkeyPatch
) -> None:
    status = CountingStatus(harness, monkeypatch)
    link, sale = await _sale_with_lost_webhook(harness)
    harness.clock.advance(200)
    await harness.backend.reconciler.run_once()
    assert status.calls == []  # not before the sale would expire
    harness.clock.advance(100)
    await harness.backend.reconciler.run_once()
    assert status.calls == [sale.gateway_ref]
    paid = await link.recv()
    assert (paid["t"], paid["sale"], paid["late"], paid["amount"]) == (
        "sale.paid",
        sale.id,
        False,
        12550,
    )
    assert await nothing_arrives(link)  # no "expired" for a sale that was paid
    assert (await harness.sale(sale.id)).state == "PAID"
    (payment,) = await harness.db(queries.list_payments)
    assert (payment.kind, payment.source) == ("sale", "status")
    await link.close()


async def test_payment_found_by_status_is_not_counted_again_when_the_webhook_comes(
    harness: Harness,
) -> None:
    link, sale = await _sale_with_lost_webhook(harness)
    harness.clock.advance(300)
    await harness.backend.reconciler.run_once()
    assert (await link.recv())["t"] == "sale.paid"
    # The gateway's delayed notification for the same payment arrives at last.
    (payment,) = (await harness.mock.fetch_status(sale.gateway_ref or "")).payments
    response = await harness.post_webhook(harness.mock.notification(payment))
    assert response.status_code == 200
    assert await nothing_arrives(link)
    assert await harness.count("payments") == 1
    assert await harness.count("outbox") == 1
    await link.close()


async def test_unpaid_sale_is_checked_once_then_expired(
    harness: Harness, monkeypatch: pytest.MonkeyPatch
) -> None:
    status = CountingStatus(harness, monkeypatch)
    device = await harness.add_device()
    link, _ = await harness.connect(device)
    sale = await harness.open_sale(link)
    harness.clock.advance(300)
    await harness.backend.reconciler.run_once()
    await harness.backend.reconciler.run_once()
    assert status.calls == [sale.gateway_ref]
    assert (await link.recv())["reason"] == "expired"
    assert (await harness.sale(sale.id)).state == "EXPIRED"
    await link.close()


async def test_status_failure_does_not_block_closing_and_never_marks_paid(
    harness: Harness, monkeypatch: pytest.MonkeyPatch
) -> None:
    """No answer is neither a payment nor "not paid": one more try, then it closes as unknown."""
    status = CountingStatus(harness, monkeypatch)
    link, sale = await _sale_with_lost_webhook(harness)
    harness.mock.fail_status = True
    harness.clock.advance(300)
    await harness.backend.reconciler.run_once()
    assert (await harness.sale(sale.id)).state == "OPEN"
    harness.clock.advance(4)
    await harness.backend.reconciler.run_once()
    assert len(status.calls) == 1  # the second try waits a few seconds
    harness.clock.advance(1)
    await harness.backend.reconciler.run_once()
    assert await link.recv() == {"t": "sale.closed", "sale": sale.id, "reason": "unknown"}
    assert (await harness.sale(sale.id)).state == "EXPIRED"
    assert await harness.count("payments") == 0
    await link.close()


async def test_later_status_checks_find_a_late_payment_and_stop(
    harness: Harness, monkeypatch: pytest.MonkeyPatch
) -> None:
    """A sale closed as unpaid; the payment, which was under way, shows up ten minutes later."""
    status = CountingStatus(harness, monkeypatch)
    link, _ = await harness.connect(await harness.add_device())
    sale = await harness.open_sale(link)
    harness.clock.advance(300)
    await harness.backend.reconciler.run_once()
    assert (await link.recv())["reason"] == "expired"
    harness.mock.deliver_webhooks = False
    await harness.mock.simulate_payment(sale.gateway_ref or "", after_close=True)

    harness.clock.advance(599)
    await harness.backend.reconciler.run_once()
    assert len(status.calls) == 1  # too early for the first re-check
    harness.clock.advance(1)
    await harness.backend.reconciler.run_once()
    assert len(status.calls) == 2
    paid = await link.recv()
    assert (paid["t"], paid["late"], paid["sale"]) == ("sale.paid", True, sale.id)
    assert (await harness.sale(sale.id)).state == "PAID_LATE"

    harness.clock.advance(100_000)
    await harness.backend.reconciler.run_once()
    assert len(status.calls) == 2  # a paid sale is not asked about again
    await link.close()


async def test_status_checks_per_sale_are_limited(
    harness: Harness, monkeypatch: pytest.MonkeyPatch
) -> None:
    """One check at expiry and one per configured delay: three in all, however long we run."""
    status = CountingStatus(harness, monkeypatch)
    device = await harness.add_device()
    link, _ = await harness.connect(device)
    await harness.open_sale(link)
    assert harness.settings.status_recheck_delays == (600, 3600)
    for _ in range(200):
        harness.clock.advance(120)
        await harness.backend.reconciler.run_once()
    assert len(status.calls) == 3
    await link.close()


async def test_cancelled_sale_is_rechecked_later_but_not_at_once(
    harness: Harness, monkeypatch: pytest.MonkeyPatch
) -> None:
    status = CountingStatus(harness, monkeypatch)
    device = await harness.add_device()
    link, _ = await harness.connect(device)
    sale = await harness.open_sale(link)
    await link.send({"t": "sale.cancel", "sale": sale.id})
    await link.recv()
    await harness.backend.reconciler.run_once()
    assert status.calls == []
    for _ in range(100):
        harness.clock.advance(120)
        await harness.backend.reconciler.run_once()
    assert len(status.calls) == 2
    await link.close()


async def test_no_rechecks_when_none_are_configured(
    db_path: Path, monkeypatch: pytest.MonkeyPatch
) -> None:
    async with running_backend(db_path, status_recheck_delays=()) as harness:
        status = CountingStatus(harness, monkeypatch)
        device = await harness.add_device()
        link, _ = await harness.connect(device)
        await harness.open_sale(link)
        for _ in range(50):
            harness.clock.advance(500)
            await harness.backend.reconciler.run_once()
        assert len(status.calls) == 1
        await link.close()


async def test_close_qr_is_retried_a_few_times_then_given_up(
    harness: Harness, monkeypatch: pytest.MonkeyPatch
) -> None:
    attempts: list[str] = []

    async def failing_close(reference: str) -> None:
        attempts.append(reference)
        raise GatewayError("gateway down")

    monkeypatch.setattr(harness.mock, "close_qr", failing_close)
    device = await harness.add_device()
    link, _ = await harness.connect(device)
    sale = await harness.open_sale(link)
    await link.send({"t": "sale.cancel", "sale": sale.id})
    await link.recv()
    for _ in range(20):
        await harness.backend.reconciler.run_once()
        harness.clock.advance(61)
    assert attempts == [sale.gateway_ref] * harness.settings.close_qr_attempts
    assert (await harness.sale(sale.id)).state == "CANCELLED"
    await link.close()


async def test_close_qr_succeeds_on_a_retry(harness: Harness) -> None:
    device = await harness.add_device()
    link, _ = await harness.connect(device)
    sale = await harness.open_sale(link)
    assert sale.gateway_ref is not None
    harness.mock.fail_close = True
    await link.send({"t": "sale.cancel", "sale": sale.id})
    await link.recv()
    await harness.backend.reconciler.run_once()
    assert harness.mock.state_of(sale.gateway_ref) is QrState.PENDING
    harness.mock.fail_close = False
    await harness.backend.reconciler.run_once()
    assert harness.mock.state_of(sale.gateway_ref) is QrState.PENDING  # not before the delay
    harness.clock.advance(60)
    await harness.backend.reconciler.run_once()
    assert harness.mock.state_of(sale.gateway_ref) is QrState.CLOSED
    await link.close()


async def test_paid_sale_is_never_closed_at_the_gateway(
    harness: Harness, monkeypatch: pytest.MonkeyPatch
) -> None:
    closed: list[str] = []

    async def record_close(reference: str) -> None:
        closed.append(reference)

    monkeypatch.setattr(harness.mock, "close_qr", record_close)
    device = await harness.add_device()
    link, _ = await harness.connect(device)
    sale = await harness.open_sale(link)
    assert sale.gateway_ref is not None
    await harness.mock.simulate_payment(sale.gateway_ref)
    await link.recv()
    harness.clock.advance(1000)
    await harness.backend.reconciler.run_once()
    assert closed == []
    await link.close()


async def test_one_broken_sale_does_not_stop_the_others_from_expiring(
    db_path: Path, monkeypatch: pytest.MonkeyPatch
) -> None:
    async with running_backend(db_path, reconcile_retry_delay=0.0) as harness:
        await _one_broken_sale(harness, monkeypatch)


async def _one_broken_sale(harness: Harness, monkeypatch: pytest.MonkeyPatch) -> None:
    one, two = await harness.add_device(), await harness.add_device()
    link_one, _ = await harness.connect(one)
    link_two, _ = await harness.connect(two)
    sale_one = await harness.open_sale(link_one)
    sale_two = await harness.open_sale(link_two)
    original = harness.backend.sales.record_check

    async def explode_for_one(sale: Sale, answer: QrStatus | None) -> None:
        if sale.id == sale_one.id:
            raise RuntimeError("unexpected bug")
        await original(sale, answer)

    monkeypatch.setattr(harness.backend.sales, "record_check", explode_for_one)
    harness.clock.advance(300)
    await harness.backend.reconciler.run_once()
    assert (await harness.sale(sale_two.id)).state == "EXPIRED"
    assert (await harness.sale(sale_one.id)).state == "OPEN"
    monkeypatch.undo()
    await harness.backend.reconciler.run_once()
    assert (await harness.sale(sale_one.id)).state == "EXPIRED"
    await link_one.close()
    await link_two.close()
