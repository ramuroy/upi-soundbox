"""Reliable messages (docs/protocol.md section 6; guarantees G2 and G3).

A confirmed payment reaches the shopkeeper exactly once: not lost when the
device is offline or the process dies, and not announced twice when a message
is sent again.
"""

from __future__ import annotations

import asyncio
from pathlib import Path
from typing import Any

import pytest

from conftest import FIRST_MSG, Harness, eventually, nothing_arrives, read_until, running_backend
from soundbox.crypto import sha256_hex
from soundbox.devsim import DeviceMemory, Screen
from soundbox.gateways.base import PaymentEvent
from soundbox.sales import ledger
from soundbox.store import queries
from soundbox.store.models import Sale


async def _acked(harness: Harness, device_id: str) -> list[int]:
    rows = await harness.db(
        lambda conn: conn.execute(
            "SELECT msg FROM outbox WHERE device_id = ? AND acked_at IS NOT NULL ORDER BY msg",
            (device_id,),
        ).fetchall()
    )
    return [row[0] for row in rows]


async def _pay(harness: Harness, sale: Sale) -> None:
    assert sale.gateway_ref is not None
    await harness.mock.simulate_payment(sale.gateway_ref, after_close=True)


async def test_paid_while_offline_is_delivered_after_reconnect_before_ready(
    harness: Harness,
) -> None:
    device = await harness.add_device()
    link, _ = await harness.connect(device)
    sale = await harness.open_sale(link)
    await link.close()
    await eventually(lambda: _not_connected(harness, device.id))
    await _pay(harness, sale)
    assert (await harness.sale(sale.id)).state == "PAID"
    harness.clock.advance(42)

    link, messages = await harness.connect(device)
    assert [m["t"] for m in messages] == ["sale.paid", "ready"]
    paid, ready = messages
    assert (paid["msg"], paid["sale"], paid["amount"], paid["late"]) == (
        FIRST_MSG,
        sale.id,
        12550,
        False,
    )
    assert paid["age"] == 42
    assert ready["sale"] is None  # the sale is no longer open
    await link.close()


async def _not_connected(harness: Harness, device_id: str) -> bool:
    return not harness.backend.hub.is_connected(device_id)


async def test_unacknowledged_message_is_sent_again_on_every_new_connection(
    harness: Harness,
) -> None:
    device = await harness.add_device()
    link, _ = await harness.connect(device)
    sale = await harness.open_sale(link)
    await _pay(harness, sale)
    first = await link.recv()
    assert (first["t"], first["msg"]) == ("sale.paid", FIRST_MSG)
    await link.close()  # the device never acknowledged

    for _ in range(3):
        link, messages = await harness.connect(device)
        assert [m["t"] for m in messages] == ["sale.paid", "ready"]
        assert (messages[0]["msg"], messages[0]["sale"]) == (FIRST_MSG, sale.id)
        await link.close()
    assert await _acked(harness, device.id) == []


async def test_acknowledged_message_is_not_sent_again(harness: Harness) -> None:
    device = await harness.add_device()
    link, _ = await harness.connect(device)
    sale = await harness.open_sale(link)
    await _pay(harness, sale)
    paid = await link.recv()
    await link.send({"t": "ack", "msg": paid["msg"]})
    await eventually(lambda: _acked(harness, device.id))
    await link.close()
    link, messages = await harness.connect(device)
    assert [m["t"] for m in messages] == ["ready"]
    await link.close()


async def test_unacknowledged_messages_come_back_in_msg_order(harness: Harness) -> None:
    device = await harness.add_device()
    link, _ = await harness.connect(device)
    sales = []
    for n in range(3):
        sales.append(await harness.open_sale(link, amount=1000 * (n + 1)))
    await link.close()
    await eventually(lambda: _not_connected(harness, device.id))
    for sale in reversed(sales):  # paid in another order than they were made
        await _pay(harness, sale)
    link, messages = await harness.connect(device)
    assert [m["t"] for m in messages] == ["sale.paid"] * 3 + ["ready"]
    assert [m["msg"] for m in messages[:3]] == [FIRST_MSG, FIRST_MSG + 1, FIRST_MSG + 2]
    assert [m["amount"] for m in messages[:3]] == [3000, 2000, 1000]
    # Acknowledge the middle one only: the other two come again.
    await link.send({"t": "ack", "msg": FIRST_MSG + 1})
    await eventually(lambda: _acked(harness, device.id))
    await link.close()
    link, messages = await harness.connect(device)
    assert [m.get("msg") for m in messages] == [FIRST_MSG, FIRST_MSG + 2, None]
    await link.close()


async def test_crash_between_commit_and_send_loses_nothing(db_path: Path) -> None:
    """The payment is committed, then the process dies before anything is sent.

    `record_notification` is the commit; the send only happens afterwards in
    `deliver`, which this test never calls. A new process on the same database
    file must deliver the message.
    """
    async with running_backend(db_path) as harness:
        device = await harness.add_device()
        link, _ = await harness.connect(device)
        sale = await harness.open_sale(link)
        harness.mock.deliver_webhooks = False
        await _pay(harness, sale)
        (payment,) = (await harness.mock.fetch_status(sale.gateway_ref or "")).payments
        body = harness.mock.notification(payment)
        verified = harness.mock.verify_webhook(harness.mock.signed_headers(body), body)
        result = await harness.backend.sales.record_notification("mock", verified, sha256_hex(body))
        assert [item.kind for item in result.applied] == ["sale"]
        assert await nothing_arrives(link)  # committed, never sent
        clock = harness.clock
    # The process is gone. Start again on the same file.
    clock.advance(30)
    async with running_backend(db_path, clock=clock) as harness:
        assert (await harness.sale(sale.id)).state == "PAID"
        link, messages = await harness.connect(device)
        assert [m["t"] for m in messages] == ["sale.paid", "ready"]
        assert (messages[0]["sale"], messages[0]["msg"]) == (sale.id, FIRST_MSG)
        assert messages[0]["age"] == 30
        await link.close()


async def test_failure_before_the_commit_leaves_nothing_and_the_retry_works(
    harness: Harness, monkeypatch: pytest.MonkeyPatch
) -> None:
    """If the transaction does not commit, nothing happened, and the gateway's retry is handled."""
    device = await harness.add_device()
    link, _ = await harness.connect(device)
    sale = await harness.open_sale(link)
    harness.mock.deliver_webhooks = False
    await _pay(harness, sale)
    (payment,) = (await harness.mock.fetch_status(sale.gateway_ref or "")).payments
    body = harness.mock.notification(payment, event_id="evt-retry")

    def die(*_: object) -> int:
        raise RuntimeError("the process died inside the transaction")

    with monkeypatch.context() as patch:
        # The last write of the transaction fails: event, payment and sale are already written.
        patch.setattr(ledger, "_enqueue", die)
        response = await harness.post_webhook(body)
    assert response.status_code == 500  # not 200: the gateway will retry
    assert await harness.count("webhook_events") == 0
    assert await harness.count("payments") == 0
    assert await harness.count("outbox") == 0
    assert (await harness.sale(sale.id)).state == "OPEN"
    assert await nothing_arrives(link)

    assert (await harness.post_webhook(body)).status_code == 200
    assert (await link.recv())["t"] == "sale.paid"
    assert (await harness.sale(sale.id)).state == "PAID"
    await link.close()


async def test_device_announces_once_when_its_ack_was_lost(harness: Harness) -> None:
    """Exactly once from the device's point of view: the re-sent message is acked, not replayed."""
    device = await harness.add_device()
    memory = DeviceMemory()
    sim = await harness.sim_ready(device, memory=memory, send_acks=False)
    await sim.request_sale(12550)
    await sim.wait_state(Screen.SHOWING)
    assert sim.sale is not None
    sale = await harness.sale(sim.sale.sale)
    await _pay(harness, sale)
    await sim.wait_state(Screen.PAID)
    assert len(sim.announcements) == 1
    assert memory.last_msg == FIRST_MSG
    await sim.disconnect()  # the ack never left the device
    assert await _acked(harness, device.id) == []

    sim.send_acks = True
    await sim.connect()
    await sim.wait_ready()
    paid_messages = [m for m in sim.received if m["t"] == "sale.paid"]
    assert len(paid_messages) == 2  # the server did send it again
    assert len(sim.announcements) == 1  # the device did not announce it again
    await eventually(lambda: _acked(harness, device.id))
    assert await _acked(harness, device.id) == [FIRST_MSG]
    await sim.disconnect()


async def test_device_that_restarted_does_not_announce_an_old_payment_again(
    harness: Harness, tmp_path: Path
) -> None:
    """The highest handled `msg` survives a restart (NVS), so a re-sent message stays silent."""
    device = await harness.add_device()
    state_file = tmp_path / "nvs.json"
    sim = await harness.sim_ready(device, memory=DeviceMemory.load(state_file), send_acks=False)
    await sim.request_sale(5000)
    await sim.wait_state(Screen.SHOWING)
    assert sim.sale is not None
    await _pay(harness, await harness.sale(sim.sale.sale))
    await sim.wait_state(Screen.PAID)
    await sim.disconnect()

    reborn = await harness.sim_ready(device, memory=DeviceMemory.load(state_file))
    assert [m["t"] for m in reborn.received] == ["sale.paid", "ready"]
    assert reborn.announcements == []
    assert reborn.state is Screen.IDLE
    await eventually(lambda: _acked(harness, device.id))
    await reborn.disconnect()


async def test_ack_for_a_message_never_sent_is_ignored(harness: Harness) -> None:
    """A device cannot acknowledge away a payment it has not been sent yet."""
    device = await harness.add_device()
    link, _ = await harness.connect(device)
    sale = await harness.open_sale(link)
    await link.send({"t": "ack", "msg": FIRST_MSG})  # nothing has this number yet
    await link.send({"t": "ack", "msg": FIRST_MSG + 999})
    await _pay(harness, sale)
    paid = await link.recv()
    assert paid["msg"] == FIRST_MSG
    assert await _acked(harness, device.id) == []
    await link.close()
    link, messages = await harness.connect(device)
    assert [m["t"] for m in messages] == ["sale.paid", "ready"]
    await link.close()


async def test_ack_for_a_stored_but_unsent_message_does_not_lose_it(harness: Harness) -> None:
    """An early ack must not remove a payment that is committed but still waiting to be sent."""
    device = await harness.add_device()
    link, _ = await harness.connect(device)
    sale = await harness.open_sale(link)
    assert sale.gateway_ref is not None
    payment = PaymentEvent(payment_id="early-ack", reference=sale.gateway_ref, amount=sale.amount)
    # Committed straight to the store, so the open connection has not been told.
    await harness.db(
        ledger.record_notification,
        gateway="mock",
        event_id="early-ack",
        body_sha256="0" * 64,
        payments=[payment],
        now=harness.clock.now(),
    )
    await link.send({"t": "ack", "msg": FIRST_MSG})
    # The server reads frames in order: once this is answered, the ack has been handled.
    await link.send({"t": "sale.create", "ref": "f" * 16, "amount": 100})
    await read_until(link, "sale.qr")
    assert await _acked(harness, device.id) == []
    await link.close()
    link, messages = await harness.connect(device)
    assert messages[0]["t"] == "sale.paid"
    assert messages[0]["msg"] == FIRST_MSG
    await link.close()


async def test_device_stores_the_message_number_before_it_acks(
    harness: Harness, monkeypatch: pytest.MonkeyPatch
) -> None:
    """Acked but not stored would let a restart announce the same payment twice."""
    device = await harness.add_device()
    memory = DeviceMemory()
    sim = await harness.sim_ready(device, memory=memory)
    stored_when_acking: list[int] = []
    original = sim._send

    async def watched(message: dict[str, Any]) -> Any:
        if message["t"] == "ack":
            stored_when_acking.append(memory.last_msg)
        return await original(message)

    monkeypatch.setattr(sim, "_send", watched)
    await sim.request_sale(12550)
    await sim.wait_state(Screen.SHOWING)
    assert sim.sale is not None
    await _pay(harness, await harness.sale(sim.sale.sale))
    await eventually(lambda: _acked(harness, device.id))
    assert stored_when_acking == [FIRST_MSG]
    await sim.disconnect()


async def test_ack_from_one_device_does_not_touch_anothers_outbox(harness: Harness) -> None:
    one, two = await harness.add_device(), await harness.add_device()
    link_one, _ = await harness.connect(one)
    link_two, _ = await harness.connect(two)
    await _pay(harness, await harness.open_sale(link_one))
    await _pay(harness, await harness.open_sale(link_two))
    assert (await link_one.recv())["msg"] == FIRST_MSG
    assert (await link_two.recv())["msg"] == FIRST_MSG
    await link_two.send({"t": "ack", "msg": FIRST_MSG})
    await eventually(lambda: _acked(harness, two.id))
    assert await _acked(harness, one.id) == []
    await link_one.close()
    await link_two.close()


async def test_message_numbers_are_per_device_and_keep_rising(harness: Harness) -> None:
    device = await harness.add_device()
    link, _ = await harness.connect(device)
    numbers = []
    for _ in range(4):
        sale = await harness.open_sale(link)
        await _pay(harness, sale)
        paid = (await read_until(link, "sale.paid"))[-1]
        numbers.append(paid["msg"])
        await link.send({"t": "ack", "msg": paid["msg"]})
    assert numbers == [FIRST_MSG + n for n in range(4)]
    stored = await harness.db(queries.get_device, device.id)
    assert stored is not None
    assert stored.next_msg == FIRST_MSG + 4
    await link.close()


async def test_old_confirmation_gets_a_tone_not_a_voice(harness: Harness) -> None:
    """Protocol section 6: after 600 s the amount is shown but not spoken."""
    device = await harness.add_device()
    sim = await harness.sim_ready(device)
    await sim.request_sale(12550)
    await sim.wait_state(Screen.SHOWING)
    assert sim.sale is not None
    sale = await harness.sale(sim.sale.sale)
    await sim.disconnect()
    await eventually(lambda: _not_connected(harness, device.id))
    await _pay(harness, sale)
    harness.clock.advance(601)
    await sim.connect()
    await sim.wait_state(Screen.PAID)
    (announcement,) = sim.announcements
    assert announcement.kind == "tone"
    assert "rupees" not in announcement.text
    assert "125.50" in sim.text
    await sim.disconnect()


async def test_confirmation_of_exactly_600_seconds_is_still_spoken(harness: Harness) -> None:
    device = await harness.add_device()
    sim = await harness.sim_ready(device)
    await sim.request_sale(12550)
    await sim.wait_state(Screen.SHOWING)
    assert sim.sale is not None
    sale = await harness.sale(sim.sale.sale)
    await sim.disconnect()
    await eventually(lambda: _not_connected(harness, device.id))
    await _pay(harness, sale)
    harness.clock.advance(600)
    await sim.connect()
    await sim.wait_state(Screen.PAID)
    assert sim.announcements[0].kind == "paid"
    await sim.disconnect()


async def test_payment_during_the_reconnect_is_not_lost_or_doubled(harness: Harness) -> None:
    """The webhook lands while the device is half way through its handshake."""
    device = await harness.add_device()
    link, _ = await harness.connect(device)
    sale = await harness.open_sale(link)
    await link.close()
    await eventually(lambda: _not_connected(harness, device.id))

    new_link = harness.link(device)
    await asyncio.gather(new_link.connect(), _pay(harness, sale))
    messages: list[dict[str, Any]] = []
    while {"ready", "sale.paid"} - {m["t"] for m in messages}:
        messages.append(await asyncio.wait_for(new_link.recv(), 5))
    assert await nothing_arrives(new_link)
    assert sorted(m["t"] for m in messages) == ["ready", "sale.paid"]
    assert await harness.count("outbox") == 1
    await new_link.close()
