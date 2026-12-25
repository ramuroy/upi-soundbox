"""Gateway notifications through the real HTTP route (architecture sections 5.3 and 5.5).

Every notification here is a real POST to `/gw/mock/webhook` on the running
app, signed (or deliberately mis-signed) the way the mock gateway signs.
"""

from __future__ import annotations

import asyncio
import hashlib
import json
from typing import Any

import pytest

from conftest import FIRST_MSG, TEST_PAY_TOKEN, Harness, nothing_arrives, read_until
from soundbox.devsim import DeviceLink
from soundbox.gateways import mock as mock_gateway
from soundbox.gateways.base import PaymentEvent
from soundbox.store import queries
from soundbox.store.models import Sale

PAYER = "ramesh.kumar@okaxis"


def _payment(sale: Sale, **changes: Any) -> PaymentEvent:
    fields: dict[str, Any] = {
        "payment_id": "mp_test_0001",
        "reference": sale.gateway_ref,
        "amount": sale.amount,
        "payer": PAYER,
        "device_id": sale.device_id,
    }
    return PaymentEvent(**{**fields, **changes})


async def _device_with_sale(harness: Harness, amount: int = 12550) -> tuple[DeviceLink, Sale]:
    device = await harness.add_device()
    link, _ = await harness.connect(device)
    return link, await harness.open_sale(link, amount=amount)


async def _nothing_stored(harness: Harness) -> None:
    assert await harness.count("webhook_events") == 0
    assert await harness.count("payments") == 0
    assert await harness.count("outbox") == 0


# --- the normal case ---------------------------------------------------------


async def test_signed_notification_marks_the_sale_paid_and_tells_the_device(
    harness: Harness,
) -> None:
    link, sale = await _device_with_sale(harness)
    harness.clock.advance(7)
    body = harness.mock.notification(_payment(sale))
    response = await harness.post_webhook(body)
    assert response.status_code == 200
    paid = await link.recv()
    assert paid == {
        "t": "sale.paid",
        "msg": FIRST_MSG + 7000,
        "sale": sale.id,
        "ref": sale.ref,
        "amount": 12550,
        "late": False,
        "age": 0,
        "payer": "ra***@okaxis",
    }
    stored = await harness.sale(sale.id)
    assert (stored.state, stored.paid_at) == ("PAID", harness.clock.now())
    (payment,) = await harness.db(queries.list_payments)
    assert (payment.kind, payment.amount, payment.sale_id) == ("sale", 12550, sale.id)
    assert payment.source == "webhook"
    await link.close()


async def test_only_the_hash_of_the_body_and_a_masked_payer_are_kept(harness: Harness) -> None:
    """Architecture section 10: no raw notification bodies, no full payer addresses."""
    link, sale = await _device_with_sale(harness)
    body = harness.mock.notification(_payment(sale))
    assert PAYER.encode() in body
    await harness.post_webhook(body)
    await link.recv()
    await link.close()
    dump = await harness.db(lambda conn: "\n".join(conn.iterdump()))
    assert PAYER not in dump
    assert "ramesh" not in dump
    assert "ra***@okaxis" in dump
    assert mock_gateway.sign("x", "1", body) not in dump
    event = await harness.db(
        lambda conn: conn.execute("SELECT body_sha256, outcome FROM webhook_events").fetchone()
    )
    assert event["body_sha256"] == hashlib.sha256(body).hexdigest()
    assert event["outcome"] == "sale"


async def test_answer_comes_after_the_commit(harness: Harness) -> None:
    """When the 200 arrives the payment is on disk, whether or not the device was reached."""
    link, sale = await _device_with_sale(harness)
    await link.close()
    response = await harness.post_webhook(harness.mock.notification(_payment(sale)))
    assert response.status_code == 200
    assert (await harness.sale(sale.id)).state == "PAID"
    assert await harness.count("outbox") == 1


# --- signatures --------------------------------------------------------------


async def test_bad_signature_is_401_and_nothing_is_stored(harness: Harness) -> None:
    link, sale = await _device_with_sale(harness)
    body = harness.mock.notification(_payment(sale))
    headers = harness.mock.signed_headers(body)
    headers[mock_gateway.SIGNATURE_HEADER] = "00" * 32
    response = await harness.post_webhook(body, headers)
    assert response.status_code == 401
    await _nothing_stored(harness)
    assert (await harness.sale(sale.id)).state == "OPEN"
    assert await nothing_arrives(link)
    await link.close()


async def test_signature_made_with_another_secret_is_401(harness: Harness) -> None:
    link, sale = await _device_with_sale(harness)
    body = harness.mock.notification(_payment(sale))
    stamp = str(harness.clock.now())
    headers = {
        mock_gateway.TIMESTAMP_HEADER: stamp,
        mock_gateway.SIGNATURE_HEADER: mock_gateway.sign("guessed-secret", stamp, body),
    }
    assert (await harness.post_webhook(body, headers)).status_code == 401
    await _nothing_stored(harness)
    assert await nothing_arrives(link)
    await link.close()


@pytest.mark.parametrize("missing", [mock_gateway.SIGNATURE_HEADER, mock_gateway.TIMESTAMP_HEADER])
async def test_missing_signature_or_timestamp_is_401(harness: Harness, missing: str) -> None:
    link, sale = await _device_with_sale(harness)
    body = harness.mock.notification(_payment(sale))
    headers = harness.mock.signed_headers(body)
    del headers[missing]
    assert (await harness.post_webhook(body, headers)).status_code == 401
    await _nothing_stored(harness)
    await link.close()


async def test_unsigned_request_is_401(harness: Harness) -> None:
    link, sale = await _device_with_sale(harness)
    body = harness.mock.notification(_payment(sale))
    assert (
        await harness.post_webhook(body, {"content-type": "application/json"})
    ).status_code == 401
    await _nothing_stored(harness)
    assert (await harness.sale(sale.id)).state == "OPEN"
    await link.close()


async def test_signature_covers_the_raw_bytes_not_the_parsed_json(harness: Harness) -> None:
    """The same JSON with different spacing is a different body, so the signature fails."""
    link, sale = await _device_with_sale(harness)
    body = harness.mock.notification(_payment(sale))
    headers = harness.mock.signed_headers(body)
    respaced = json.dumps(json.loads(body), indent=1).encode()
    assert json.loads(respaced) == json.loads(body)
    assert (await harness.post_webhook(respaced, headers)).status_code == 401
    assert (await harness.post_webhook(body + b"\n", headers)).status_code == 401
    await _nothing_stored(harness)
    assert (await harness.post_webhook(body, headers)).status_code == 200
    await link.close()


async def test_changed_amount_in_a_signed_body_is_401(harness: Harness) -> None:
    link, sale = await _device_with_sale(harness, amount=100)
    body = harness.mock.notification(_payment(sale, amount=100))
    headers = harness.mock.signed_headers(body)
    forged = body.replace(b'"amount":100', b'"amount":999')
    assert forged != body
    assert (await harness.post_webhook(forged, headers)).status_code == 401
    await _nothing_stored(harness)
    await link.close()


@pytest.mark.parametrize("skew", [-301, 301, -86_400, 86_400])
async def test_stale_or_future_timestamp_is_401(harness: Harness, skew: int) -> None:
    """A correctly signed notification replayed later is refused by its timestamp."""
    link, sale = await _device_with_sale(harness)
    body = harness.mock.notification(_payment(sale))
    headers = harness.mock.signed_headers(body, timestamp=harness.clock.now() + skew)
    assert (await harness.post_webhook(body, headers)).status_code == 401
    await _nothing_stored(harness)
    assert (await harness.sale(sale.id)).state == "OPEN"
    await link.close()


@pytest.mark.parametrize("skew", [-300, 0, 300])
async def test_timestamp_inside_the_window_is_accepted(harness: Harness, skew: int) -> None:
    link, sale = await _device_with_sale(harness)
    body = harness.mock.notification(_payment(sale))
    headers = harness.mock.signed_headers(body, timestamp=harness.clock.now() + skew)
    assert (await harness.post_webhook(body, headers)).status_code == 200
    await link.close()


async def test_timestamp_is_part_of_what_is_signed(harness: Harness) -> None:
    """An old capture cannot be made fresh by rewriting the timestamp header."""
    link, sale = await _device_with_sale(harness)
    body = harness.mock.notification(_payment(sale))
    headers = harness.mock.signed_headers(body, timestamp=harness.clock.now() - 4000)
    headers[mock_gateway.TIMESTAMP_HEADER] = str(harness.clock.now())
    assert (await harness.post_webhook(body, headers)).status_code == 401
    await _nothing_stored(harness)
    await link.close()


@pytest.mark.parametrize(
    "stamp", ["", "abc", "-5", "1e9", "+1800000000", "1800000000.0", "9" * 40, "१२३"]
)
async def test_malformed_timestamp_is_401(harness: Harness, stamp: str) -> None:
    link, sale = await _device_with_sale(harness)
    body = harness.mock.notification(_payment(sale))
    headers = {
        mock_gateway.TIMESTAMP_HEADER.encode(): stamp.encode(),
        mock_gateway.SIGNATURE_HEADER.encode(): b"00" * 32,
    }
    response = await harness.http.post("/gw/mock/webhook", content=body, headers=headers)
    assert response.status_code == 401
    await _nothing_stored(harness)
    await link.close()


# --- other refusals ----------------------------------------------------------


async def test_unknown_gateway_is_404(harness: Harness) -> None:
    response = await harness.http.post("/gw/razorpay/webhook", content=b"{}")
    assert response.status_code == 404
    await _nothing_stored(harness)


async def test_oversize_body_is_413_before_any_checking(harness: Harness) -> None:
    body = b"x" * (harness.settings.webhook_max_bytes + 1)
    response = await harness.post_webhook(body)
    assert response.status_code == 413
    await _nothing_stored(harness)


@pytest.mark.parametrize(
    "body",
    [
        b"not json",
        b"[]",
        b"{}",
        b'{"id":"","type":"qr.paid"}',
        b'{"id":"e1","type":"qr.paid"}',
        b'{"id":"e1","type":"qr.paid","data":{"payment_id":"p","amount":"100","currency":"INR"}}',
        b'{"id":"e1","type":"qr.paid","data":{"payment_id":"p","amount":100.5,"currency":"INR"}}',
        b'{"id":"e1","type":"qr.paid","data":{"payment_id":"p","amount":-100,"currency":"INR"}}',
        b'{"id":"e1","type":"qr.paid","data":{"payment_id":"p","amount":0,"currency":"INR"}}',
        b'{"id":"e1","type":"qr.paid","data":{"payment_id":"p","amount":true,"currency":"INR"}}',
        b'{"id":"e1","type":"qr.paid","data":{"payment_id":"p","amount":100,"currency":"USD"}}',
        b'{"id":"e1","type":"qr.paid","data":{"payment_id":"","amount":100,"currency":"INR"}}',
        b'{"id":"e1","type":"qr.paid","data":{"amount":100,"currency":"INR"}}',
    ],
)
async def test_signed_but_meaningless_body_is_400_and_nothing_is_stored(
    harness: Harness, body: bytes
) -> None:
    assert (await harness.post_webhook(body)).status_code == 400
    await _nothing_stored(harness)


async def test_other_event_types_are_acknowledged_and_ignored(harness: Harness) -> None:
    body = b'{"id":"evt-other","type":"qr.created","data":{}}'
    assert (await harness.post_webhook(body)).status_code == 200
    assert await harness.count("webhook_events") == 1
    assert await harness.count("payments") == 0
    assert await harness.count("outbox") == 0


async def test_get_on_the_webhook_route_is_not_allowed(harness: Harness) -> None:
    assert (await harness.http.get("/gw/mock/webhook")).status_code == 405


# --- exactly once ------------------------------------------------------------


async def test_duplicate_event_is_processed_once(harness: Harness) -> None:
    link, sale = await _device_with_sale(harness)
    body = harness.mock.notification(_payment(sale), event_id="evt-1")
    for _ in range(3):
        assert (await harness.post_webhook(body)).status_code == 200
    assert (await link.recv())["t"] == "sale.paid"
    assert await nothing_arrives(link)
    assert await harness.count("webhook_events") == 1
    assert await harness.count("payments") == 1
    assert await harness.count("outbox") == 1
    await link.close()


async def test_same_payment_under_two_event_ids_counts_once(harness: Harness) -> None:
    link, sale = await _device_with_sale(harness)
    first = harness.mock.notification(_payment(sale), event_id="evt-1")
    second = harness.mock.notification(_payment(sale), event_id="evt-2")
    assert (await harness.post_webhook(first)).status_code == 200
    assert (await harness.post_webhook(second)).status_code == 200
    assert (await link.recv())["t"] == "sale.paid"
    assert await nothing_arrives(link)
    assert await harness.count("webhook_events") == 2
    assert await harness.count("payments") == 1
    assert await harness.count("outbox") == 1
    outcomes = await harness.db(
        lambda conn: [r[0] for r in conn.execute("SELECT outcome FROM webhook_events ORDER BY id")]
    )
    assert outcomes == ["sale", "already-counted"]
    await link.close()


async def test_identical_notifications_arriving_together_count_once(harness: Harness) -> None:
    link, sale = await _device_with_sale(harness)
    body = harness.mock.notification(_payment(sale), event_id="evt-1")
    responses = await asyncio.gather(*(harness.post_webhook(body) for _ in range(20)))
    assert {response.status_code for response in responses} == {200}
    assert (await link.recv())["t"] == "sale.paid"
    assert await nothing_arrives(link)
    assert await harness.count("webhook_events") == 1
    assert await harness.count("payments") == 1
    assert await harness.count("outbox") == 1
    await link.close()


async def test_same_payment_under_many_event_ids_arriving_together_counts_once(
    harness: Harness,
) -> None:
    link, sale = await _device_with_sale(harness)
    bodies = [harness.mock.notification(_payment(sale), event_id=f"evt-{n}") for n in range(20)]
    responses = await asyncio.gather(*(harness.post_webhook(body) for body in bodies))
    assert {response.status_code for response in responses} == {200}
    assert (await link.recv())["t"] == "sale.paid"
    assert await nothing_arrives(link)
    assert await harness.count("webhook_events") == 20
    assert await harness.count("payments") == 1
    assert await harness.count("outbox") == 1
    await link.close()


async def test_event_ids_of_one_gateway_do_not_collide_with_anothers(harness: Harness) -> None:
    """The unique keys are (gateway, id), so two gateways may use the same IDs."""
    link, sale = await _device_with_sale(harness)
    body = harness.mock.notification(_payment(sale), event_id="evt-1")
    await harness.post_webhook(body)
    await harness.db(
        lambda conn: conn.execute(
            "INSERT INTO webhook_events (gateway, event_id, body_sha256, received_at, outcome) "
            "VALUES ('other', 'evt-1', 'x', 0, '')"
        )
    )
    assert await harness.count("webhook_events") == 2
    await link.close()


# --- payments that do not fit (architecture section 5.5) ---------------------


async def test_amount_mismatch_does_not_pay_the_sale(harness: Harness) -> None:
    link, sale = await _device_with_sale(harness, amount=12550)
    body = harness.mock.notification(_payment(sale, amount=12500))
    assert (await harness.post_webhook(body)).status_code == 200
    assert await link.recv() == {
        "t": "alert",
        "msg": FIRST_MSG,
        "code": "mismatch",
        "amount": 12500,
    }
    assert await nothing_arrives(link)
    assert (await harness.sale(sale.id)).state == "OPEN"
    (payment,) = await harness.db(queries.list_payments)
    assert (payment.kind, payment.amount, payment.sale_id) == ("mismatch", 12500, sale.id)
    await link.close()


@pytest.mark.parametrize("paid", [1, 12549, 12551, 1_255_000])
async def test_any_other_amount_is_a_mismatch_never_a_sale_paid(
    harness: Harness, paid: int
) -> None:
    link, sale = await _device_with_sale(harness, amount=12550)
    await harness.post_webhook(harness.mock.notification(_payment(sale, amount=paid)))
    messages = [await link.recv()]
    assert messages[0]["t"] == "alert"
    assert (await harness.sale(sale.id)).state == "OPEN"
    await link.close()


async def test_right_amount_after_a_mismatch_still_pays_the_sale(harness: Harness) -> None:
    link, sale = await _device_with_sale(harness)
    await harness.post_webhook(harness.mock.notification(_payment(sale, amount=100)))
    await harness.post_webhook(harness.mock.notification(_payment(sale, payment_id="mp_test_0002")))
    first, second = await link.recv(), await link.recv()
    assert (first["t"], first["msg"]) == ("alert", FIRST_MSG)
    assert (second["t"], second["msg"], second["late"]) == ("sale.paid", FIRST_MSG + 1, False)
    assert (await harness.sale(sale.id)).state == "PAID"
    await link.close()


async def test_payment_after_expiry_is_late(harness: Harness) -> None:
    link, sale = await _device_with_sale(harness)
    harness.clock.advance(301)
    await harness.backend.reconciler.run_once()
    assert (await link.recv())["reason"] == "expired"
    assert (
        await harness.post_webhook(harness.mock.notification(_payment(sale)))
    ).status_code == 200
    paid = await link.recv()
    assert (paid["t"], paid["late"], paid["sale"], paid["amount"]) == (
        "sale.paid",
        True,
        sale.id,
        12550,
    )
    assert (await harness.sale(sale.id)).state == "PAID_LATE"
    (payment,) = await harness.db(queries.list_payments)
    assert payment.kind == "late"
    await link.close()


async def test_payment_after_cancel_is_late(harness: Harness) -> None:
    link, sale = await _device_with_sale(harness)
    await link.send({"t": "sale.cancel", "sale": sale.id})
    assert (await link.recv())["reason"] == "cancelled"
    await harness.post_webhook(harness.mock.notification(_payment(sale)))
    paid = await link.recv()
    assert (paid["t"], paid["late"]) == ("sale.paid", True)
    assert (await harness.sale(sale.id)).state == "PAID_LATE"
    await link.close()


async def test_payment_for_a_sale_replaced_by_a_new_one_is_late_and_the_new_sale_stays_open(
    harness: Harness,
) -> None:
    link, old = await _device_with_sale(harness)
    await link.send({"t": "sale.create", "ref": "00000000000000b2", "amount": 20000})
    new_qr = (await read_until(link, "sale.qr"))[-1]
    await harness.post_webhook(harness.mock.notification(_payment(old)))
    paid = await link.recv()
    assert (paid["sale"], paid["late"], paid["amount"]) == (old.id, True, 12550)
    assert (await harness.sale(old.id)).state == "PAID_LATE"
    assert (await harness.sale(new_qr["sale"])).state == "OPEN"
    await link.close()


async def test_late_payment_with_the_wrong_amount_is_a_mismatch(harness: Harness) -> None:
    link, sale = await _device_with_sale(harness)
    harness.clock.advance(301)
    await harness.backend.reconciler.run_once()
    await link.recv()
    await harness.post_webhook(harness.mock.notification(_payment(sale, amount=5000)))
    assert (await link.recv())["t"] == "alert"
    assert (await harness.sale(sale.id)).state == "EXPIRED"
    await link.close()


async def test_second_payment_for_a_paid_sale_is_flagged_not_announced_as_a_sale(
    harness: Harness,
) -> None:
    """The customer paid twice: a different payment ID for the same QR."""
    link, sale = await _device_with_sale(harness)
    await harness.post_webhook(harness.mock.notification(_payment(sale)))
    await harness.post_webhook(harness.mock.notification(_payment(sale, payment_id="mp_test_0002")))
    first, second = await link.recv(), await link.recv()
    assert (first["late"], first["msg"]) == (False, FIRST_MSG)
    assert (second["t"], second["late"], second["msg"]) == ("sale.paid", True, FIRST_MSG + 1)
    assert (await harness.sale(sale.id)).state == "PAID"
    kinds = sorted(p.kind for p in await harness.db(queries.list_payments))
    assert kinds == ["extra", "sale"]
    await link.close()


async def test_orphan_payment_that_names_a_device_alerts_that_device(harness: Harness) -> None:
    device = await harness.add_device()
    link, _ = await harness.connect(device)
    orphan = PaymentEvent("mp_orphan", "MQ-NOT-OURS", 7700, PAYER, device.id)
    assert (await harness.post_webhook(harness.mock.notification(orphan))).status_code == 200
    assert await link.recv() == {
        "t": "alert",
        "msg": FIRST_MSG,
        "code": "orphan",
        "amount": 7700,
    }
    (payment,) = await harness.db(queries.list_payments)
    assert (payment.kind, payment.sale_id, payment.device_id) == ("orphan", None, device.id)
    await link.close()


@pytest.mark.parametrize("named_device", [None, "ffffffffffffffff", "not-a-device-id"])
async def test_orphan_payment_that_names_no_known_device_is_only_stored(
    harness: Harness, named_device: str | None, caplog: pytest.LogCaptureFixture
) -> None:
    device = await harness.add_device()
    link, _ = await harness.connect(device)
    orphan = PaymentEvent("mp_orphan", "MQ-NOT-OURS", 7700, PAYER, named_device)
    assert (await harness.post_webhook(harness.mock.notification(orphan))).status_code == 200
    assert await nothing_arrives(link)
    (payment,) = await harness.db(queries.list_payments)
    assert (payment.kind, payment.sale_id, payment.device_id) == ("orphan", None, None)
    assert await harness.count("outbox") == 0
    assert any(record.message == "payment.orphan" for record in caplog.records)
    await link.close()


async def test_payment_without_a_reference_is_an_orphan(harness: Harness) -> None:
    link, sale = await _device_with_sale(harness)
    await harness.post_webhook(
        harness.mock.notification(_payment(sale, reference=None, device_id=None))
    )
    assert await nothing_arrives(link)
    assert (await harness.sale(sale.id)).state == "OPEN"
    (payment,) = await harness.db(queries.list_payments)
    assert payment.kind == "orphan"
    await link.close()


async def test_a_devices_name_in_the_notification_cannot_redirect_a_sales_payment(
    harness: Harness,
) -> None:
    """The sale decides which device hears about it, not a field in the notification."""
    link, sale = await _device_with_sale(harness)
    other = await harness.add_device()
    other_link, _ = await harness.connect(other)
    await harness.post_webhook(harness.mock.notification(_payment(sale, device_id=other.id)))
    assert (await link.recv())["t"] == "sale.paid"
    assert await nothing_arrives(other_link)
    await link.close()
    await other_link.close()


# --- the mock's own pay route ------------------------------------------------


async def test_mock_pay_needs_the_token(harness: Harness) -> None:
    link, sale = await _device_with_sale(harness)
    body = {"reference": sale.gateway_ref}
    assert (await harness.http.post("/mock/pay", json=body)).status_code == 401
    wrong = {"authorization": "Bearer wrong-token"}
    assert (await harness.http.post("/mock/pay", json=body, headers=wrong)).status_code == 401
    assert (await harness.sale(sale.id)).state == "OPEN"
    assert await nothing_arrives(link)
    await link.close()


async def test_mock_pay_goes_through_the_signed_webhook(harness: Harness) -> None:
    link, sale = await _device_with_sale(harness)
    assert sale.gateway_ref is not None
    assert (await harness.mock_pay(sale.gateway_ref)).status_code == 200
    assert (await link.recv())["t"] == "sale.paid"
    assert await harness.count("webhook_events") == 1
    # Single use: the QR cannot be paid again.
    assert (await harness.mock_pay(sale.gateway_ref)).status_code == 409
    await link.close()


@pytest.mark.parametrize(
    "body",
    [{}, {"reference": 5}, {"reference": "x", "amount": "100"}, {"reference": "x", "amount": -1}],
)
async def test_mock_pay_refuses_bad_requests(harness: Harness, body: dict[str, Any]) -> None:
    headers = {"authorization": f"Bearer {TEST_PAY_TOKEN}"}
    response = await harness.http.post("/mock/pay", json=body, headers=headers)
    assert response.status_code == 400
