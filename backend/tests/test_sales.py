"""The sale state machine, driven through the real device link (architecture 5.4, protocol 5.3)."""

from __future__ import annotations

import asyncio
from pathlib import Path
from typing import Any

import pytest

from conftest import Harness, nothing_arrives, read_until, running_backend
from soundbox.devsim import DeviceLink
from soundbox.gateways.base import QrCode, QrRequest, QrState
from soundbox.ids import SALE_ID_MAX_CHARS, new_sale_id
from soundbox.store import queries

REF_A = "00000000000000a1"
REF_B = "00000000000000b2"


async def _create(link: DeviceLink, ref: str, amount: int = 12550) -> dict[str, Any]:
    """Send `sale.create` and return the server's answer (skipping a `sale.closed` before it)."""
    await link.send({"t": "sale.create", "ref": ref, "amount": amount})
    async with asyncio.timeout(5):
        while True:
            answer = await link.recv()
            if answer["t"] in ("sale.qr", "sale.rejected"):
                return answer


class SlowGateway:
    """Holds the mock gateway's `create_qr` until the test lets it go."""

    def __init__(self, harness: Harness, monkeypatch: pytest.MonkeyPatch) -> None:
        self.entered = asyncio.Event()
        self.release = asyncio.Event()
        original = harness.mock.create_qr

        async def slow(request: QrRequest) -> QrCode:
            self.entered.set()
            await self.release.wait()
            return await original(request)

        monkeypatch.setattr(harness.mock, "create_qr", slow)


# --- creating ----------------------------------------------------------------


async def test_sale_create_returns_a_qr_for_the_exact_amount(harness: Harness) -> None:
    device = await harness.add_device()
    link, _ = await harness.connect(device)
    answer = await _create(link, REF_A, 12550)
    assert answer["t"] == "sale.qr"
    assert answer["ref"] == REF_A
    assert answer["amount"] == 12550
    assert answer["ttl"] == 300
    assert "am=125.50" in answer["upi"]
    sale = await harness.sale(answer["sale"])
    assert (sale.state, sale.amount, sale.device_id, sale.ref) == ("OPEN", 12550, device.id, REF_A)
    assert sale.upi == answer["upi"]
    assert sale.expires_at == harness.clock.now() + 300
    await link.close()


async def test_sale_ids_are_prefixed_short_sortable_and_unique() -> None:
    earlier, later = new_sale_id(now_ms=1_000_000), new_sale_id(now_ms=1_000_001)
    assert earlier.startswith("s_")
    assert len(earlier) == 28
    assert len(earlier) <= SALE_ID_MAX_CHARS
    assert earlier < later
    assert earlier.isascii()
    assert len({new_sale_id(now_ms=5) for _ in range(1000)}) == 1000


async def test_same_ref_again_returns_the_same_sale(harness: Harness) -> None:
    device = await harness.add_device()
    link, _ = await harness.connect(device)
    first = await _create(link, REF_A)
    harness.clock.advance(20)
    second = await _create(link, REF_A)
    assert second["sale"] == first["sale"]
    assert second["upi"] == first["upi"]
    assert second["ttl"] == 280
    assert await harness.count("sales") == 1
    assert len(harness.mock.references()) == 1  # the gateway was asked once
    await link.close()


async def test_same_ref_after_a_reconnect_returns_the_same_sale(harness: Harness) -> None:
    """The retry after a dropped connection cannot create a second QR."""
    device = await harness.add_device()
    link, _ = await harness.connect(device)
    first = await _create(link, REF_A)
    await link.close()
    link, messages = await harness.connect(device)
    assert messages[-1]["sale"]["sale"] == first["sale"]
    second = await _create(link, REF_A)
    assert second["sale"] == first["sale"]
    assert await harness.count("sales") == 1
    assert len(harness.mock.references()) == 1
    await link.close()


async def test_same_ref_with_another_amount_does_not_change_the_sale(harness: Harness) -> None:
    device = await harness.add_device()
    link, _ = await harness.connect(device)
    first = await _create(link, REF_A, 12550)
    second = await _create(link, REF_A, 99900)
    assert (second["sale"], second["amount"]) == (first["sale"], 12550)
    assert await harness.count("sales") == 1
    await link.close()


async def test_two_devices_may_use_the_same_ref(harness: Harness) -> None:
    one, two = await harness.add_device(), await harness.add_device()
    link_one, _ = await harness.connect(one)
    link_two, _ = await harness.connect(two)
    first, second = await _create(link_one, REF_A), await _create(link_two, REF_A)
    assert first["sale"] != second["sale"]
    assert await harness.count("sales") == 2
    await link_one.close()
    await link_two.close()


async def test_new_ref_closes_the_open_sale_first(harness: Harness) -> None:
    """One open sale per device: the old one is cancelled before the new QR is sent."""
    device = await harness.add_device()
    link, _ = await harness.connect(device)
    old = await _create(link, REF_A)
    await link.send({"t": "sale.create", "ref": REF_B, "amount": 20000})
    messages = await read_until(link, "sale.qr")
    assert [m["t"] for m in messages] == ["sale.closed", "sale.qr"]
    assert messages[0] == {"t": "sale.closed", "sale": old["sale"], "reason": "cancelled"}
    new = messages[1]
    assert (await harness.sale(old["sale"])).state == "CANCELLED"
    assert (await harness.sale(new["sale"])).state == "OPEN"
    open_sale = await harness.db(queries.get_open_sale, device.id)
    assert open_sale is not None
    assert open_sale.id == new["sale"]
    # The replaced QR is closed at the gateway.
    await harness.backend.reconciler.run_once()
    old_ref, new_ref = harness.mock.references()
    assert harness.mock.state_of(old_ref) is QrState.CLOSED
    assert harness.mock.state_of(new_ref) is QrState.PENDING
    await link.close()


@pytest.mark.parametrize(
    ("amount", "accepted"),
    [(4999, False), (5000, True), (5001, True), (99_999, True), (100_000, True), (100_001, False)],
)
async def test_amount_is_checked_against_the_merchants_limits(
    harness: Harness, amount: int, accepted: bool
) -> None:
    merchant = await harness.add_merchant(min_amount=5000, max_amount=100_000)
    device = await harness.add_device(merchant)
    link, _ = await harness.connect(device)
    answer = await _create(link, REF_A, amount)
    if accepted:
        assert answer["t"] == "sale.qr"
    else:
        assert answer == {"t": "sale.rejected", "ref": REF_A, "code": "amount"}
        assert await harness.count("sales") == 0
        assert harness.mock.references() == []
    await link.close()


async def test_rejected_amount_does_not_close_the_open_sale(harness: Harness) -> None:
    merchant = await harness.add_merchant(max_amount=50_000)
    device = await harness.add_device(merchant)
    link, _ = await harness.connect(device)
    open_sale = await _create(link, REF_A, 10_000)
    rejected = await _create(link, REF_B, 60_000)
    assert rejected["code"] == "amount"
    assert (await harness.sale(open_sale["sale"])).state == "OPEN"
    await link.close()


async def test_disabled_merchant_cannot_sell(harness: Harness) -> None:
    merchant = await harness.add_merchant()
    device = await harness.add_device(merchant)
    link, _ = await harness.connect(device)
    await harness.db(queries.set_merchant_enabled, merchant, False)
    assert await _create(link, REF_A) == {"t": "sale.rejected", "ref": REF_A, "code": "disabled"}
    await link.close()


async def test_device_disabled_while_connected_cannot_sell(harness: Harness) -> None:
    """A stolen device that is still online: its sale requests fail (architecture section 9)."""
    device = await harness.add_device()
    link, _ = await harness.connect(device)
    await harness.db(queries.set_device_enabled, device.id, False)
    assert (await _create(link, REF_A))["code"] == "disabled"
    assert await harness.count("sales") == 0
    await link.close()


async def test_too_many_sales_in_a_minute_are_rejected(db_path: Path) -> None:
    async with running_backend(db_path, sale_rate_limit=3) as harness:
        device = await harness.add_device()
        link, _ = await harness.connect(device)
        for n in range(3):
            assert (await _create(link, f"{n:016x}"))["t"] == "sale.qr"
        assert (await _create(link, REF_A))["code"] == "rate"
        assert await harness.count("sales") == 3
        harness.clock.advance(61)
        assert (await _create(link, REF_B))["t"] == "sale.qr"
        await link.close()


# --- gateway trouble ---------------------------------------------------------


async def test_gateway_failure_rejects_the_sale_and_marks_it_failed(harness: Harness) -> None:
    device = await harness.add_device()
    link, _ = await harness.connect(device)
    harness.mock.fail_create = True
    assert await _create(link, REF_A) == {"t": "sale.rejected", "ref": REF_A, "code": "gateway"}
    sale = await harness.db(queries.get_sale_by_ref, device.id, REF_A)
    assert sale is not None
    assert (sale.state, sale.upi) == ("FAILED", None)
    # The same ref stays failed (no second sale); a new ref works once the gateway is back.
    harness.mock.fail_create = False
    assert (await _create(link, REF_A))["code"] == "gateway"
    assert (await _create(link, REF_B))["t"] == "sale.qr"
    assert await harness.count("sales") == 2
    await link.close()


async def test_gateway_that_does_not_answer_in_time_fails_the_sale(
    db_path: Path, monkeypatch: pytest.MonkeyPatch
) -> None:
    async with running_backend(db_path, gateway_timeout=0.2) as harness:
        device = await harness.add_device()
        link, _ = await harness.connect(device)
        slow = SlowGateway(harness, monkeypatch)
        assert (await _create(link, REF_A))["code"] == "gateway"
        assert slow.entered.is_set()
        sale = await harness.db(queries.get_sale_by_ref, device.id, REF_A)
        assert sale is not None
        assert sale.state == "FAILED"
        await link.close()


@pytest.mark.parametrize(
    "upi", ["https://pay.example.test/x", "", "upi://pay?pa=mock@upisb.invalid&tn=" + "x" * 500]
)
async def test_unusable_gateway_answer_fails_the_sale_and_closes_the_qr(
    harness: Harness, monkeypatch: pytest.MonkeyPatch, upi: str
) -> None:
    original = harness.mock.create_qr

    async def bad(request: QrRequest) -> QrCode:
        qr = await original(request)
        return QrCode(reference=qr.reference, upi=upi, expires_at=qr.expires_at)

    monkeypatch.setattr(harness.mock, "create_qr", bad)
    device = await harness.add_device()
    link, _ = await harness.connect(device)
    assert (await _create(link, REF_A))["code"] == "gateway"
    await harness.backend.reconciler.run_once()
    (reference,) = harness.mock.references()
    assert harness.mock.state_of(reference) is QrState.CLOSED
    await link.close()


async def test_long_upi_string_is_sent_but_logged(
    harness: Harness, monkeypatch: pytest.MonkeyPatch, caplog: pytest.LogCaptureFixture
) -> None:
    """Over 192 bytes the QR needs smaller modules (UP-014): allowed, with a warning."""
    original = harness.mock.create_qr

    async def long(request: QrRequest) -> QrCode:
        qr = await original(request)
        return QrCode(qr.reference, qr.upi + "&tn=" + "n" * 100, qr.expires_at)

    monkeypatch.setattr(harness.mock, "create_qr", long)
    device = await harness.add_device()
    link, _ = await harness.connect(device)
    answer = await _create(link, REF_A)
    assert answer["t"] == "sale.qr"
    assert 192 < len(answer["upi"].encode()) <= 512
    assert any(record.message == "sale.upi_long" for record in caplog.records)
    await link.close()


async def test_second_ref_while_the_gateway_is_still_answering_is_busy(
    harness: Harness, monkeypatch: pytest.MonkeyPatch
) -> None:
    device = await harness.add_device()
    first, _ = await harness.connect(device)
    slow = SlowGateway(harness, monkeypatch)
    await first.send({"t": "sale.create", "ref": REF_A, "amount": 12550})
    await slow.entered.wait()
    second, _ = await harness.connect(device)  # the device reconnected meanwhile
    assert await _create(second, REF_B) == {"t": "sale.rejected", "ref": REF_B, "code": "busy"}
    slow.release.set()
    # The first request's answer reaches the device on its current connection.
    answer = await read_until(second, "sale.qr")
    assert answer[-1]["ref"] == REF_A
    assert await harness.count("sales") == 1
    await second.close()


async def test_same_ref_while_the_gateway_is_still_answering_creates_one_sale(
    harness: Harness, monkeypatch: pytest.MonkeyPatch
) -> None:
    device = await harness.add_device()
    first, _ = await harness.connect(device)
    slow = SlowGateway(harness, monkeypatch)
    await first.send({"t": "sale.create", "ref": REF_A, "amount": 12550})
    await slow.entered.wait()
    second, _ = await harness.connect(device)
    await second.send({"t": "sale.create", "ref": REF_A, "amount": 12550})
    assert await nothing_arrives(second)
    slow.release.set()
    answers = await read_until(second, "sale.qr")
    assert [m["t"] for m in answers] == ["sale.qr"]
    assert await nothing_arrives(second)
    assert await harness.count("sales") == 1
    assert len(harness.mock.references()) == 1
    await second.close()


async def test_qr_that_arrives_after_its_sale_was_failed_is_closed(
    harness: Harness, monkeypatch: pytest.MonkeyPatch
) -> None:
    device = await harness.add_device()
    link, _ = await harness.connect(device)
    slow = SlowGateway(harness, monkeypatch)
    await link.send({"t": "sale.create", "ref": REF_A, "amount": 12550})
    await slow.entered.wait()
    await harness.backend.sales.fail_stuck_sales(created_before=harness.clock.now() + 1)
    assert (await read_until(link, "sale.rejected"))[-1]["code"] == "gateway"
    slow.release.set()
    assert await nothing_arrives(link)  # no QR for a sale that already failed
    await harness.backend.reconciler.run_once()
    (reference,) = harness.mock.references()
    assert harness.mock.state_of(reference) is QrState.CLOSED
    await link.close()


async def test_sale_left_without_a_qr_by_a_crash_is_failed_at_start_up(db_path: Path) -> None:
    async with running_backend(db_path) as harness:
        device = await harness.add_device()
        link, _ = await harness.connect(device)
        sale = await harness.open_sale(link)
        await harness.db(
            lambda conn: conn.execute(
                "UPDATE sales SET upi = NULL, gateway_ref = NULL WHERE id = ?", (sale.id,)
            )
        )
        await link.close()
    async with running_backend(db_path) as harness:
        assert (await harness.sale(sale.id)).state == "FAILED"
        link, messages = await harness.connect(device)
        assert messages[-1]["sale"] is None
        assert (await _create(link, REF_A))["t"] == "sale.qr"
        await link.close()


# --- expiry ------------------------------------------------------------------


async def test_server_expires_the_sale_and_tells_the_device(harness: Harness) -> None:
    device = await harness.add_device()
    link, _ = await harness.connect(device)
    sale = await harness.open_sale(link)
    harness.clock.advance(299)
    await harness.backend.reconciler.run_once()
    assert (await harness.sale(sale.id)).state == "OPEN"
    assert await nothing_arrives(link, 0.1)
    harness.clock.advance(1)
    await harness.backend.reconciler.run_once()
    assert await link.recv() == {"t": "sale.closed", "sale": sale.id, "reason": "expired"}
    expired = await harness.sale(sale.id)
    assert (expired.state, expired.closed_at) == ("EXPIRED", harness.clock.now())
    assert sale.gateway_ref is not None
    assert harness.mock.state_of(sale.gateway_ref) is QrState.CLOSED
    await link.close()


async def test_expired_sale_is_closed_once(harness: Harness) -> None:
    device = await harness.add_device()
    link, _ = await harness.connect(device)
    await harness.open_sale(link)
    harness.clock.advance(400)
    await harness.backend.reconciler.run_once()
    await harness.backend.reconciler.run_once()
    assert (await link.recv())["t"] == "sale.closed"
    assert await nothing_arrives(link)
    await link.close()


async def test_sale_expires_while_the_device_is_offline(harness: Harness) -> None:
    """`sale.closed` is not a reliable message; the device learns it from `ready`."""
    device = await harness.add_device()
    link, _ = await harness.connect(device)
    sale = await harness.open_sale(link)
    await link.close()
    harness.clock.advance(301)
    await harness.backend.reconciler.run_once()
    assert (await harness.sale(sale.id)).state == "EXPIRED"
    link, messages = await harness.connect(device)
    assert [m["t"] for m in messages] == ["ready"]
    assert messages[0]["sale"] is None
    await link.close()


async def test_ready_carries_the_open_sale_with_the_time_left(harness: Harness) -> None:
    device = await harness.add_device()
    link, _ = await harness.connect(device)
    sale = await harness.open_sale(link, amount=45000, ref=REF_A)
    await link.close()
    harness.clock.advance(100)
    link, messages = await harness.connect(device)
    assert messages[-1]["sale"] == {
        "sale": sale.id,
        "ref": REF_A,
        "amount": 45000,
        "upi": sale.upi,
        "ttl": 200,
    }
    await link.close()


async def test_background_loop_expires_sales_without_being_asked(db_path: Path) -> None:
    async with running_backend(db_path, run_reconciler=True, reconcile_interval=0.05) as harness:
        device = await harness.add_device()
        link, _ = await harness.connect(device)
        sale = await harness.open_sale(link)
        harness.clock.advance(301)
        # A generous wait: this is about whether it happens, and the PC may be busy.
        assert (await read_until(link, "sale.closed", within=40))[-1]["sale"] == sale.id
        await link.close()


# --- cancel ------------------------------------------------------------------


async def test_cancel_closes_the_sale_and_the_qr(harness: Harness) -> None:
    device = await harness.add_device()
    link, _ = await harness.connect(device)
    sale = await harness.open_sale(link)
    await link.send({"t": "sale.cancel", "sale": sale.id})
    assert await link.recv() == {"t": "sale.closed", "sale": sale.id, "reason": "cancelled"}
    assert (await harness.sale(sale.id)).state == "CANCELLED"
    await harness.backend.reconciler.run_once()
    assert sale.gateway_ref is not None
    assert harness.mock.state_of(sale.gateway_ref) is QrState.CLOSED
    assert await harness.db(queries.get_open_sale, device.id) is None
    await link.close()


async def test_cancel_twice_answers_closed_twice_and_changes_nothing(harness: Harness) -> None:
    device = await harness.add_device()
    link, _ = await harness.connect(device)
    sale = await harness.open_sale(link)
    await link.send({"t": "sale.cancel", "sale": sale.id})
    await link.send({"t": "sale.cancel", "sale": sale.id})
    first, second = await link.recv(), await link.recv()
    assert first == second == {"t": "sale.closed", "sale": sale.id, "reason": "cancelled"}
    await link.close()


async def test_cancel_of_an_unknown_sale_is_ignored(harness: Harness) -> None:
    device = await harness.add_device()
    link, _ = await harness.connect(device)
    sale = await harness.open_sale(link)
    await link.send({"t": "sale.cancel", "sale": "s_DOESNOTEXIST"})
    assert await nothing_arrives(link)
    assert (await harness.sale(sale.id)).state == "OPEN"
    await link.close()


async def test_device_cannot_cancel_another_devices_sale(harness: Harness) -> None:
    owner, other = await harness.add_device(), await harness.add_device()
    owner_link, _ = await harness.connect(owner)
    other_link, _ = await harness.connect(other)
    sale = await harness.open_sale(owner_link)
    await other_link.send({"t": "sale.cancel", "sale": sale.id})
    assert await nothing_arrives(other_link)
    assert (await harness.sale(sale.id)).state == "OPEN"
    await owner_link.close()
    await other_link.close()


async def test_cancel_after_expiry_reports_expired(harness: Harness) -> None:
    device = await harness.add_device()
    link, _ = await harness.connect(device)
    sale = await harness.open_sale(link)
    harness.clock.advance(301)
    await harness.backend.reconciler.run_once()
    assert (await link.recv())["reason"] == "expired"
    await link.send({"t": "sale.cancel", "sale": sale.id})
    assert await link.recv() == {"t": "sale.closed", "sale": sale.id, "reason": "expired"}
    assert (await harness.sale(sale.id)).state == "EXPIRED"
    await link.close()


# --- cancel racing a payment -------------------------------------------------


async def test_payment_first_then_cancel_stays_paid(harness: Harness) -> None:
    device = await harness.add_device()
    link, _ = await harness.connect(device)
    sale = await harness.open_sale(link)
    assert sale.gateway_ref is not None
    await harness.mock.simulate_payment(sale.gateway_ref)
    await link.send({"t": "sale.cancel", "sale": sale.id})
    paid = await link.recv()
    assert (paid["t"], paid["sale"], paid["late"]) == ("sale.paid", sale.id, False)
    # The answer to Cancel is the truth again, and never "cancelled".
    assert await link.recv() == paid
    assert await nothing_arrives(link)
    assert (await harness.sale(sale.id)).state == "PAID"
    await link.close()


async def test_cancel_first_then_payment_is_a_late_payment(harness: Harness) -> None:
    device = await harness.add_device()
    link, _ = await harness.connect(device)
    sale = await harness.open_sale(link)
    assert sale.gateway_ref is not None
    await link.send({"t": "sale.cancel", "sale": sale.id})
    assert (await link.recv())["reason"] == "cancelled"
    # The customer was already entering the PIN when the QR was closed.
    await harness.mock.simulate_payment(sale.gateway_ref, after_close=True)
    paid = await link.recv()
    assert (paid["t"], paid["sale"], paid["late"], paid["amount"]) == (
        "sale.paid",
        sale.id,
        True,
        12550,
    )
    assert (await harness.sale(sale.id)).state == "PAID_LATE"
    await link.close()


@pytest.mark.parametrize("attempt", range(5))
async def test_cancel_and_payment_at_the_same_moment_settle_one_way(
    harness: Harness, attempt: int
) -> None:
    """Whichever commits first wins. The money is never lost and never announced twice."""
    device = await harness.add_device()
    link, _ = await harness.connect(device)
    sale = await harness.open_sale(link)
    assert sale.gateway_ref is not None
    await asyncio.gather(
        link.send({"t": "sale.cancel", "sale": sale.id}),
        harness.mock.simulate_payment(sale.gateway_ref, after_close=True),
    )
    messages = await read_until(link, "sale.paid")
    assert await nothing_arrives(link, 0.2)
    final = await harness.sale(sale.id)
    kinds = [m["t"] for m in messages]
    if final.state == "PAID":
        assert kinds == ["sale.paid"]
        assert messages[-1]["late"] is False
    else:
        assert final.state == "PAID_LATE"
        assert kinds == ["sale.closed", "sale.paid"]
        assert messages[-1]["late"] is True
    assert await harness.count("payments") == 1
    assert await harness.count("outbox") == 1
    await link.close()
