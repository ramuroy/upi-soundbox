"""The Cashfree adapter against recorded sandbox answers (see `fake_cashfree.py`)."""

from __future__ import annotations

import asyncio
import base64
import importlib.util
import io
import json
import logging
import random
from collections.abc import AsyncIterator
from datetime import datetime
from decimal import Decimal
from pathlib import Path
from typing import Any
from urllib.parse import parse_qs, urlsplit

import httpx
import pytest

from conftest import Harness, nothing_arrives, read_until, running_backend, test_settings
from fake_cashfree import (
    APP_ID,
    NOTIFY_URL,
    RECORDED,
    SECRET_KEY,
    FakeCashfree,
    order_body,
    recorded_webhook,
    webhook_headers,
)
from soundbox import gateways, log
from soundbox.clock import ManualClock
from soundbox.config import ConfigError
from soundbox.devsim import DeviceLink
from soundbox.gateways import cashfree
from soundbox.gateways.base import (
    GatewayError,
    NotSupported,
    PaymentEvent,
    QrRequest,
    QrState,
    WebhookMalformed,
    WebhookRejected,
)
from soundbox.gateways.cashfree import CashfreeGateway, decode_qr
from soundbox.sales import ledger
from soundbox.store.models import Sale

SALE_ID = "s_01JG0000000000000000000000"
LIVE_UPI = (
    "upi://pay?pa=shop@examplebank&pn=Test%20Kirana&tr=1489761950920808960&am=125.50&cu=INR"
    "&mode=15&purpose=00"
)


def _request(clock: ManualClock, amount: int = 12550, ttl: int = 300) -> QrRequest:
    return QrRequest(
        sale_id=SALE_ID,
        device_id="0123456789abcdef",
        amount=amount,
        payee_name="Test Kirana",
        expires_at=clock.now() + ttl,
    )


@pytest.fixture
def clock() -> ManualClock:
    return ManualClock()


@pytest.fixture
def fake(clock: ManualClock) -> FakeCashfree:
    return FakeCashfree(clock)


@pytest.fixture
async def gateway(fake: FakeCashfree) -> AsyncIterator[CashfreeGateway]:
    adapter = fake.gateway()
    yield adapter
    await adapter.aclose()


@pytest.fixture
async def live(fake: FakeCashfree) -> AsyncIterator[CashfreeGateway]:
    """The adapter in production mode. It still talks only to the fake."""
    fake.qr_text = LIVE_UPI
    adapter = fake.gateway("production")
    yield adapter
    await adapter.aclose()


# --- creating a QR -----------------------------------------------------------


async def test_create_qr_makes_one_order_and_one_attempt(
    gateway: CashfreeGateway, fake: FakeCashfree, clock: ManualClock
) -> None:
    qr = await gateway.create_qr(_request(clock))
    assert qr.reference == SALE_ID
    create, pay = fake.requests
    assert str(create.url) == "https://sandbox.cashfree.com/pg/orders"
    assert str(pay.url) == "https://sandbox.cashfree.com/pg/orders/sessions"
    body = json.loads(create.content)
    assert body == {
        "order_id": SALE_ID,
        "order_amount": 125.50,
        "order_currency": "INR",
        "customer_details": {
            "customer_id": "counter_0123456789abcdef",
            "customer_phone": "9999999999",
        },
        "order_expiry_time": "2027-01-15T08:20:00Z",
        "order_meta": {"notify_url": NOTIFY_URL},
    }


@pytest.mark.parametrize("paise", [100, 101, 110, 1999, 12550, 100_000, 9_999_999, 10_000_000])
async def test_amount_is_sent_as_rupees_with_exactly_two_decimals(
    gateway: CashfreeGateway, fake: FakeCashfree, clock: ManualClock, paise: int
) -> None:
    await gateway.create_qr(_request(clock, paise))
    text = fake.requests[0].content.decode()
    assert text.count("order_amount") == 1
    assert order_body(paise) in text
    whole, _, cents = text.split('"order_amount":')[1].split(",")[0].partition(".")
    assert (int(whole) * 100 + int(cents), len(cents)) == (paise, 2)


def test_the_recorded_sandbox_qr_is_a_web_link() -> None:
    """The reason for the stand-in string: transcript cashfree-38, 249 bytes."""
    reply = json.loads(RECORDED["order_pay_qrcode"]["body"])
    text = decode_qr(reply["data"]["payload"]["qrcode"])
    assert len(text) == 249
    assert text.startswith("https://payments-test.cashfree.com/pgbillpayuiapi/simulator/")


async def test_sandbox_gives_the_device_an_unpayable_upi_string(
    gateway: CashfreeGateway, clock: ManualClock
) -> None:
    qr = await gateway.create_qr(_request(clock))
    parts = urlsplit(qr.upi)
    query = parse_qs(parts.query)
    assert (parts.scheme, parts.netloc) == ("upi", "pay")
    assert query["pa"] == ["cashfree-sandbox@upisb.invalid"]
    assert query["tr"] == [SALE_ID]
    assert query["am"] == ["125.50"]
    assert len(qr.upi.encode()) <= 192


async def test_sandbox_never_passes_on_the_gateways_text(
    gateway: CashfreeGateway, fake: FakeCashfree, clock: ManualClock
) -> None:
    """Even a real-looking UPI string: nothing from a sandbox may be payable."""
    fake.qr_text = LIVE_UPI
    qr = await gateway.create_qr(_request(clock))
    assert "examplebank" not in qr.upi
    assert "@upisb.invalid" in qr.upi


async def test_production_passes_the_upi_string_on_unchanged(
    live: CashfreeGateway, fake: FakeCashfree, clock: ManualClock
) -> None:
    qr = await live.create_qr(_request(clock))
    assert qr.upi == LIVE_UPI
    assert {request.url.host for request in fake.requests} == {"api.cashfree.com"}


@pytest.mark.parametrize(
    ("change", "problem"),
    [
        (("&am=125.50", ""), "exactly this amount"),  # S-m2: the customer would type the amount
        (("am=125.50", "AM=125.50"), "exactly this amount"),
        (("&cu=INR", ""), "not in rupees"),
        (("cu=INR", "cu=USD"), "not in rupees"),
        (("cu=INR", "cu=INR&cu=USD"), "not in rupees"),
    ],
)
async def test_production_wants_one_amount_in_rupees(
    live: CashfreeGateway,
    fake: FakeCashfree,
    clock: ManualClock,
    change: tuple[str, str],
    problem: str,
) -> None:
    assert change[0] in LIVE_UPI
    fake.qr_text = LIVE_UPI.replace(*change)
    with pytest.raises(GatewayError, match=problem):
        await live.create_qr(_request(clock))


@pytest.mark.parametrize(
    ("times", "seconds"),
    [
        ({"payment_time": "2026-12-25T04:32:08+05:30"}, 1798153328),
        ({"payment_time": "2026-12-24T23:02:08Z"}, 1798153328),
        (
            {
                "payment_time": "2026-12-25T04:32:08+05:30",
                "payment_completion_time": "2026-12-25T04:32:10+05:30",
            },
            1798153330,
        ),
        ({"payment_time": "2026-12-25T04:32:08"}, None),  # no zone: hours off if guessed
        ({"payment_time": None}, None),
        ({"payment_time": 1798153328}, None),
        ({"payment_time": "yesterday"}, None),
        ({}, None),
    ],
)
def test_the_payment_time_is_read_with_its_zone(times: dict[str, Any], seconds: int | None) -> None:
    assert cashfree._payment_time(times) == seconds


@pytest.mark.parametrize(
    "text",
    [
        "https://payments.cashfree.com/pay/1489761950920808960",
        "HTTPS://evil.example/?upi://pay",
        " upi://pay?pa=shop@examplebank",
        "shop@examplebank",
    ],
)
async def test_production_refuses_a_qr_that_is_not_upi(
    live: CashfreeGateway, fake: FakeCashfree, clock: ManualClock, text: str
) -> None:
    fake.qr_text = text
    with pytest.raises(GatewayError, match="not a upi:// string"):
        await live.create_qr(_request(clock))


@pytest.mark.parametrize(
    "amount",
    [
        "125.51",
        "1",
        "12550",
        "0",
        "NaN",
        "1e3",
        "",
        "125.50&am=1.00",
        "125.50&am=125.50",
        "125.50&AM=1.00",
        "12_5.50",
    ],
)
async def test_production_refuses_a_qr_for_another_amount(
    live: CashfreeGateway, fake: FakeCashfree, clock: ManualClock, amount: str
) -> None:
    fake.qr_text = LIVE_UPI.replace("am=125.50", f"am={amount}")
    with pytest.raises(GatewayError, match="exactly this amount"):
        await live.create_qr(_request(clock))


# --- the image ---------------------------------------------------------------


@pytest.mark.parametrize(
    "image",
    [
        None,
        7,
        "",
        "https://example.com/qr.png",
        "data:image/png;base64,",
        "data:image/png;base64,!!!!",
        "data:image/png;base64,aGVsbG8=",
        "data:image/svg+xml;base64,PHN2Zy8+",
        "data:image/png;base64," + "A" * 200_000,
    ],
)
def test_unusable_qr_images_are_gateway_errors(image: Any) -> None:
    with pytest.raises(GatewayError):
        decode_qr(image)


def test_damaged_qr_images_never_give_other_text_or_another_exception() -> None:
    image = json.loads(RECORDED["order_pay_qrcode"]["body"])["data"]["payload"]["qrcode"]
    good = decode_qr(image)
    png = base64.b64decode(image.partition(",")[2])
    rng = random.Random(20261225)  # noqa: S311 - repeatable damage, not a secret
    refused = 0
    for _ in range(300):
        damaged = bytearray(png)
        for _ in range(rng.randint(1, 4)):
            damaged[rng.randrange(len(damaged))] = rng.randrange(256)
        cut = bytes(damaged[: rng.choice([len(damaged), rng.randrange(len(damaged))])])
        try:
            text = decode_qr("data:image/png;base64," + base64.b64encode(cut).decode())
        except GatewayError:
            refused += 1
        else:
            assert text == good
    assert refused > 100


def test_a_huge_image_is_refused_before_it_is_unpacked() -> None:
    from PIL import Image  # noqa: PLC0415 - only this test draws one

    buffer = io.BytesIO()
    Image.new("1", (6000, 6000)).save(buffer, "PNG")
    with pytest.raises(GatewayError, match="ValueError"):
        decode_qr("data:image/png;base64," + base64.b64encode(buffer.getvalue()).decode())


# --- time --------------------------------------------------------------------


@pytest.mark.parametrize(
    ("ttl", "attempt"), [(90, 90), (120, 120), (170, 170), (300, 170), (3600, 170)]
)
async def test_countdown_ends_before_the_attempt_and_the_attempt_before_the_sale(
    gateway: CashfreeGateway,
    fake: FakeCashfree,
    clock: ManualClock,
    ttl: int,
    attempt: int,
) -> None:
    qr = await gateway.create_qr(_request(clock, ttl=ttl))
    asked = json.loads(fake.requests[1].content)["transaction_expiry_time"]
    assert fake._seconds_left(asked) == attempt
    assert attempt <= ttl
    assert qr.expires_at - clock.now() == attempt - 30


# --- webhooks: signature and time --------------------------------------------


def _at(second: int) -> CashfreeGateway:
    return FakeCashfree(ManualClock(second)).gateway()


async def test_every_recorded_notification_verifies() -> None:
    for name in RECORDED["webhooks"]:
        headers, body, sent_at = recorded_webhook(name)
        event = _at(sent_at).verify_webhook(headers, body)
        assert event.event_id is None
        expected = 1 if "success" in name else 0
        assert len(event.payments) == expected, name


async def test_a_recorded_success_is_read_correctly() -> None:
    headers, body, sent_at = recorded_webhook("success_2025_01_01")
    event = _at(sent_at).verify_webhook(headers, body)
    assert event.payments == (
        PaymentEvent(
            payment_id="1489761950920808960",
            reference="upsb_20261224230158_wh",
            amount=100,
            paid_at=int(datetime.fromisoformat("2026-12-25T04:32:08+05:30").timestamp()),
        ),
    )


async def test_signature_covers_the_raw_bytes() -> None:
    """The same JSON written differently has another signature."""
    headers, body, sent_at = recorded_webhook("success_2025_01_01")
    adapter = _at(sent_at)
    rewritten = json.dumps(json.loads(body), separators=(",", ":")).encode()
    assert json.loads(rewritten) == json.loads(body)
    assert rewritten != body  # 1.00 became 1.0
    for other in (rewritten, body + b" ", body[:-1], body.replace(b"1.00", b"9.00")):
        with pytest.raises(WebhookRejected, match="signature"):
            adapter.verify_webhook(headers, other)
    adapter.verify_webhook(headers, body)


@pytest.mark.parametrize(
    "changes",
    [
        {"x-webhook-signature": None},
        {"x-webhook-signature": ""},
        {"x-webhook-signature": "AAAA"},
        {"x-webhook-signature": "\u00e9\u00e9"},
        {"x-webhook-timestamp": None},
        {"x-webhook-timestamp": ""},
        {"x-webhook-timestamp": "-5"},
        {"x-webhook-timestamp": "\u0661\u0662"},
        {"x-webhook-timestamp": "9" * 400},
        {"x-webhook-timestamp": "1798153330493"},  # a real time, but not the signed one
    ],
)
async def test_wrong_or_missing_signature_headers(changes: dict[str, str | None]) -> None:
    headers, body, sent_at = recorded_webhook("success_2025_01_01")
    merged = {k: v for k, v in {**headers, **changes}.items() if v is not None}
    with pytest.raises(WebhookRejected):
        _at(sent_at).verify_webhook(merged, body)


async def test_another_accounts_signature_is_refused() -> None:
    headers, body, sent_at = recorded_webhook("success_2025_01_01")
    forged = cashfree.sign("some-other-secret", headers["x-webhook-timestamp"], body)
    with pytest.raises(WebhookRejected):
        _at(sent_at).verify_webhook({**headers, "x-webhook-signature": forged}, body)


@pytest.mark.parametrize(
    ("age", "accepted"),
    [
        (0, True),
        (42 * 60, True),  # the last default repeat, if it kept its first timestamp
        (3600, True),
        (3601, False),
        (86_400, False),
        (-300, True),
        (-302, False),
    ],
)
async def test_timestamp_window(age: int, accepted: bool) -> None:
    headers, body, sent_at = recorded_webhook("success_2025_01_01")
    adapter = _at(sent_at + age)
    if accepted:
        assert adapter.verify_webhook(headers, body).payments
    else:
        with pytest.raises(WebhookRejected, match="window"):
            adapter.verify_webhook(headers, body)


async def test_signature_is_compared_in_constant_time(monkeypatch: pytest.MonkeyPatch) -> None:
    compared: list[tuple[bytes, bytes]] = []

    def recording(a: bytes, b: bytes) -> bool:
        compared.append((a, b))
        return a == b

    monkeypatch.setattr(cashfree, "constant_time_equal", recording)
    headers, body, sent_at = recorded_webhook("success_2025_01_01")
    _at(sent_at).verify_webhook(headers, body)
    signature = headers["x-webhook-signature"].encode()
    assert compared == [(signature, signature)]


# --- webhooks: content -------------------------------------------------------


def _signed(change: Any) -> tuple[CashfreeGateway, dict[str, str], bytes]:
    """A correctly signed notification whose content was changed by `change`."""
    entry = RECORDED["webhooks"]["success_2025_01_01"]
    value = json.loads(entry["body"])
    changed = change(value)
    body = json.dumps(value if changed is None else changed).encode()
    headers = webhook_headers(entry, body, entry["timestamp"])
    return _at(int(entry["timestamp"]) // 1000), headers, body


def _set(section: str, name: str, value: Any) -> Any:
    def change(body: dict[str, Any]) -> None:
        body["data"][section][name] = value

    return change


@pytest.mark.parametrize(
    "change",
    [
        lambda body: [],
        lambda body: {"data": body["data"]},
        lambda body: {**body, "data": {"payment": {"payment_status": "SUCCESS"}}},
        _set("payment", "cf_payment_id", None),
        _set("payment", "cf_payment_id", ""),
        _set("payment", "cf_payment_id", True),
        _set("payment", "cf_payment_id", {"a": 1}),
        _set("payment", "payment_currency", "USD"),
        _set("payment", "payment_amount", None),
        _set("payment", "payment_amount", "1.00"),
        _set("payment", "payment_amount", True),
        _set("payment", "payment_amount", 0),
        _set("payment", "payment_amount", -1),
        _set("payment", "payment_amount", 1.005),
        _set("payment", "payment_amount", float("nan")),
        _set("payment", "payment_amount", 1e300),
    ],
)
async def test_authentic_but_senseless_notifications_are_malformed(change: Any) -> None:
    adapter, headers, body = _signed(change)
    with pytest.raises(WebhookMalformed):
        adapter.verify_webhook(headers, body)


async def test_signed_text_that_is_not_json_is_malformed() -> None:
    entry = RECORDED["webhooks"]["success_2025_01_01"]
    headers = webhook_headers(entry, b"not json", entry["timestamp"])
    with pytest.raises(WebhookMalformed):
        _at(int(entry["timestamp"]) // 1000).verify_webhook(headers, b"not json")


@pytest.mark.parametrize(
    "change",
    [
        lambda body: {**body, "type": "PAYMENT_CHARGES_WEBHOOK"},
        lambda body: {**body, "type": "PAYMENT_FAILED_WEBHOOK"},
        _set("payment", "payment_status", "PENDING"),
        _set("payment", "payment_status", None),
        lambda body: {"type": "TEST", "data": None},
    ],
)
async def test_only_a_success_event_with_a_success_status_is_a_payment(change: Any) -> None:
    adapter, headers, body = _signed(change)
    assert adapter.verify_webhook(headers, body).payments == ()


async def test_payment_number_and_text_are_the_same_id() -> None:
    adapter, headers, body = _signed(_set("payment", "cf_payment_id", 1489761950920808960))
    (payment,) = adapter.verify_webhook(headers, body).payments
    assert payment.payment_id == "1489761950920808960"


@pytest.mark.parametrize(
    ("upi_id", "payer"),
    [("ramesh@okaxis", "ramesh@okaxis"), ("1489762575177129472", None), (None, None), (5, None)],
)
async def test_payer_is_taken_only_from_a_upi_address(upi_id: Any, payer: str | None) -> None:
    adapter, headers, body = _signed(_set("payment", "payment_method", {"upi": {"upi_id": upi_id}}))
    (payment,) = adapter.verify_webhook(headers, body).payments
    assert payment.payer == payer


@pytest.mark.parametrize(
    ("value", "paise"),
    [
        ("1", 100),
        ("1.0", 100),
        ("1.00", 100),
        ("125.5", 12550),
        ("0.29", 29),
        ("99999.99", 9999999),
    ],
)
def test_amounts_are_read_exactly(value: str, paise: int) -> None:
    assert cashfree._to_paise(json.loads(value, parse_float=Decimal)) == paise


# --- status, closing, simulation ---------------------------------------------


async def test_status_follows_the_attempt(
    gateway: CashfreeGateway, fake: FakeCashfree, clock: ManualClock
) -> None:
    await gateway.create_qr(_request(clock))
    assert (await gateway.fetch_status(SALE_ID)).state is QrState.PENDING
    await gateway.simulate_payment(SALE_ID)
    status = await gateway.fetch_status(SALE_ID)
    assert status.state is QrState.PAID
    (payment,) = status.payments
    assert payment == PaymentEvent(
        payment_id=fake.orders[SALE_ID].payment_id,
        reference=SALE_ID,
        amount=12550,
        paid_at=payment.paid_at,
    )
    assert payment.paid_at is not None
    # The same payment by both routes has the same ID, so it is counted once.
    headers, body = fake.webhooks(SALE_ID)[0]
    (notified,) = gateway.verify_webhook(headers, body).payments
    assert (notified.payment_id, notified.amount) == (payment.payment_id, payment.amount)
    # The notification only knows when the attempt began, so it is never the later one.
    assert notified.paid_at is not None
    assert notified.paid_at <= payment.paid_at


@pytest.mark.parametrize(
    ("recorded", "reference", "state"),
    [
        ("payments_success", "upsb_20261224230158_wh", QrState.PAID),
        ("payments_not_attempted", "upsb_20261224230321_late", QrState.PENDING),
        ("payments_user_dropped", "upsb_20261224230418_fail", QrState.CLOSED),
        ("payments_failed", "upsb_20261224230418_fail", QrState.CLOSED),
        ("payments_success", "some_other_order", QrState.UNKNOWN),
    ],
)
async def test_recorded_payment_lists(
    gateway: CashfreeGateway, fake: FakeCashfree, recorded: str, reference: str, state: QrState
) -> None:
    fake.break_call["GET /payments"] = httpx.Response(200, content=RECORDED[recorded]["body"])
    status = await gateway.fetch_status(reference)
    assert status.state is state
    assert len(status.payments) == (1 if state is QrState.PAID else 0)


async def test_close_is_accepted_twice_and_after_payment(
    gateway: CashfreeGateway, fake: FakeCashfree, clock: ManualClock
) -> None:
    await gateway.create_qr(_request(clock))
    await gateway.close_qr(SALE_ID)
    assert fake.orders[SALE_ID].status == "TERMINATION_REQUESTED"
    assert fake.requests[-1].method == "PATCH"
    assert json.loads(fake.requests[-1].content) == {"order_status": "TERMINATED"}
    await gateway.close_qr(SALE_ID)  # refused by Cashfree, but the order is over
    await gateway.simulate_payment(SALE_ID)
    await gateway.close_qr(SALE_ID)


async def test_close_fails_when_the_order_is_still_active(
    gateway: CashfreeGateway, fake: FakeCashfree, clock: ManualClock
) -> None:
    await gateway.create_qr(_request(clock))
    fake.break_call["PATCH " + SALE_ID] = httpx.Response(500, content=b"oops")
    with pytest.raises(GatewayError, match="terminate order: HTTP 500"):
        await gateway.close_qr(SALE_ID)


async def test_simulate_is_refused_in_production_without_any_call(
    live: CashfreeGateway, fake: FakeCashfree, clock: ManualClock
) -> None:
    await live.create_qr(_request(clock))
    calls = len(fake.requests)
    with pytest.raises(NotSupported):
        await live.simulate_payment(SALE_ID)
    assert len(fake.requests) == calls
    assert fake.orders[SALE_ID].payment_status == "NOT_ATTEMPTED"


async def test_a_paid_order_cannot_be_paid_again(
    gateway: CashfreeGateway, clock: ManualClock
) -> None:
    await gateway.create_qr(_request(clock))
    await gateway.simulate_payment(SALE_ID)
    with pytest.raises(GatewayError, match="no open payment attempt"):
        await gateway.simulate_payment(SALE_ID)


async def test_a_reference_cannot_change_the_path(
    gateway: CashfreeGateway, fake: FakeCashfree
) -> None:
    fake.break_call["GET /payments"] = httpx.Response(200, json=[])
    await gateway.fetch_status("../simulate?x=1#")
    assert fake.requests[-1].url.raw_path == b"/pg/orders/..%2Fsimulate%3Fx%3D1%23/payments"


# --- failures ----------------------------------------------------------------

FAILURES: list[httpx.Response | Exception] = [
    httpx.ConnectTimeout("slow"),
    httpx.ReadTimeout("slow"),
    httpx.ConnectError("down"),
    httpx.Response(400, content=RECORDED["expiry_too_long"]["body"]),
    httpx.Response(401, json={"code": "request_failed", "message": "authentication Failed"}),
    httpx.Response(429, content=b""),
    httpx.Response(500, content=b"<html>"),
    httpx.Response(302, headers={"location": "https://elsewhere.example/"}),
    httpx.Response(200, content=b"<html>"),
    httpx.Response(200, content=b"[]"),
    httpx.Response(200, content=b"{}"),
]


@pytest.mark.parametrize("answer", FAILURES, ids=repr)
@pytest.mark.parametrize("call", ["POST /orders", "POST /orders/sessions"])
async def test_any_failure_while_creating_is_a_gateway_error(
    gateway: CashfreeGateway,
    fake: FakeCashfree,
    clock: ManualClock,
    call: str,
    answer: httpx.Response | Exception,
) -> None:
    fake.break_call[call] = answer
    with pytest.raises(GatewayError) as caught:
        await gateway.create_qr(_request(clock))
    assert caught.value.__cause__ is None
    assert len(fake.requests) == (1 if call == "POST /orders" else 2)  # nothing is retried


@pytest.mark.parametrize("answer", FAILURES[:-2], ids=repr)
async def test_any_failure_of_a_status_call_is_a_gateway_error(
    gateway: CashfreeGateway, fake: FakeCashfree, answer: httpx.Response | Exception
) -> None:
    fake.break_call["GET /payments"] = answer
    with pytest.raises(GatewayError):
        await gateway.fetch_status(SALE_ID)


async def test_every_call_has_a_timeout(gateway: CashfreeGateway) -> None:
    timeout = gateway._http.timeout
    assert (timeout.connect, timeout.read, timeout.write, timeout.pool) == (5.0, 5.0, 5.0, 5.0)


async def test_no_secret_in_logs_errors_or_repr(
    fake: FakeCashfree, clock: ManualClock, caplog: pytest.LogCaptureFixture
) -> None:
    """Also when Cashfree, or something in between, sends our own headers back."""
    caplog.set_level(logging.DEBUG)
    gateway = fake.gateway()
    echo = httpx.Response(
        400, json={"code": SECRET_KEY, "message": f"{APP_ID} {SECRET_KEY} session_{SALE_ID}"}
    )
    texts = [repr(gateway)]
    for call in ("POST /orders", "POST /orders/sessions", "PATCH " + SALE_ID, "POST /simulate"):
        fake.break_call = {call: echo}
        fake.orders.clear()
        try:
            await gateway.create_qr(_request(clock))
            await gateway.close_qr(SALE_ID)
            fake.orders[SALE_ID].status = "ACTIVE"
            await gateway.simulate_payment(SALE_ID)
        except GatewayError as exc:
            texts.append(f"{exc!r} {exc.__cause__!r}")
    headers, body, sent_at = recorded_webhook("success_2025_01_01")
    headers["x-webhook-signature"] = "wrong"
    with pytest.raises(WebhookRejected) as refused:
        _at(sent_at).verify_webhook(headers, body)
    texts.append(repr(refused.value))
    assert len(texts) == 6
    for record in caplog.records:
        texts.append(record.getMessage() + json.dumps(getattr(record, log._FIELDS_ATTR, {})))
    everything = "\n".join(texts)
    assert "cashfree.refused" in everything
    for hidden in (SECRET_KEY, APP_ID, "session_"):
        assert hidden not in everything
    await gateway.aclose()


# --- through the whole backend -----------------------------------------------


@pytest.fixture
async def shop(
    db_path: Path, monkeypatch: pytest.MonkeyPatch
) -> AsyncIterator[tuple[Harness, FakeCashfree]]:
    """The real app with this adapter behind it, and the fake behind the adapter."""
    clock = ManualClock()
    fake = FakeCashfree(clock)
    monkeypatch.setitem(gateways.FACTORIES, "cashfree", lambda settings, clock: fake.gateway())
    async with running_backend(db_path, clock=clock, gateways=("mock", "cashfree")) as harness:
        yield harness, fake


async def _sale(harness: Harness, amount: int = 12550) -> tuple[DeviceLink, Sale]:
    merchant = await harness.add_merchant(gateway="cashfree")
    link, _ = await harness.connect(await harness.add_device(merchant))
    return link, await harness.open_sale(link, amount)


async def _notify(harness: Harness, notification: tuple[dict[str, str], bytes]) -> httpx.Response:
    headers, body = notification
    return await harness.http.post("/gw/cashfree/webhook", content=body, headers=headers)


async def test_a_whole_sale_and_the_doubled_notification_counts_once(
    shop: tuple[Harness, FakeCashfree],
) -> None:
    harness, fake = shop
    link, sale = await _sale(harness)
    assert sale.gateway_ref == sale.id
    assert sale.expires_at - harness.clock.now() == 140  # the shop's 300 s, shortened
    await harness.backend.gateways["cashfree"].simulate_payment(sale.id)
    first, second = fake.webhooks(sale.id)
    assert first[0]["x-idempotency-key"] != second[0]["x-idempotency-key"]
    assert first[1] != second[1]
    assert (await _notify(harness, first)).status_code == 200
    assert (await _notify(harness, second)).status_code == 200
    assert (await _notify(harness, first)).status_code == 200  # and a plain repeat
    paid = await link.recv()
    assert (paid["t"], paid["amount"], paid["late"]) == ("sale.paid", 12550, False)
    assert await nothing_arrives(link)
    assert (await harness.sale(sale.id)).state == "PAID"
    assert await harness.count("payments") == 1
    assert await harness.count("outbox") == 1
    assert await harness.count("webhook_events") == 2
    await link.close()


async def test_both_notifications_at_the_same_moment_count_once(
    shop: tuple[Harness, FakeCashfree],
) -> None:
    harness, fake = shop
    link, sale = await _sale(harness)
    await harness.backend.gateways["cashfree"].simulate_payment(sale.id)
    pair = fake.webhooks(sale.id)
    answers = await asyncio.gather(*(_notify(harness, item) for item in pair * 5))
    assert {answer.status_code for answer in answers} == {200}
    assert (await link.recv())["t"] == "sale.paid"
    assert await nothing_arrives(link)
    assert await harness.count("payments") == 1
    await link.close()


@pytest.mark.parametrize("event_ids", [("a", "b"), ("b", "a"), ("sha256:1", "sha256:2")])
async def test_the_payment_id_alone_is_enough_whatever_the_event_id(
    shop: tuple[Harness, FakeCashfree], event_ids: tuple[str, str]
) -> None:
    harness, fake = shop
    link, sale = await _sale(harness)
    applied = []
    for event_id, (headers, body) in zip(event_ids, fake.webhooks(sale.id), strict=True):
        payments = harness.backend.gateways["cashfree"].verify_webhook(headers, body).payments
        result = await harness.db(
            ledger.record_notification,
            gateway="cashfree",
            event_id=event_id,
            body_sha256="0" * 64,
            payments=payments,
            now=harness.clock.now(),
        )
        assert not result.duplicate
        applied.append(len(result.applied))
    assert applied == [1, 0]
    assert await harness.count("payments") == 1
    await link.close()


async def test_wrong_amount_is_never_announced_as_paid(
    shop: tuple[Harness, FakeCashfree],
) -> None:
    harness, fake = shop
    link, sale = await _sale(harness)
    for notification in fake.webhooks(sale.id, payment_amount="1.00"):
        assert (await _notify(harness, notification)).status_code == 200
    alert = await link.recv()
    assert (alert["t"], alert["code"], alert["amount"]) == ("alert", "mismatch", 100)
    assert await nothing_arrives(link)
    assert (await harness.sale(sale.id)).state == "OPEN"
    await link.close()


async def test_payment_after_a_cancel_is_a_late_payment(
    shop: tuple[Harness, FakeCashfree],
) -> None:
    """Recorded: terminating the order does not stop the attempt that is open."""
    harness, fake = shop
    link, sale = await _sale(harness)
    await link.send({"t": "sale.cancel", "sale": sale.id})
    assert (await read_until(link, "sale.closed"))[-1]["reason"] == "cancelled"
    await harness.backend.reconciler.run_once()
    assert fake.orders[sale.id].status == "TERMINATION_REQUESTED"
    await harness.backend.gateways["cashfree"].simulate_payment(sale.id)
    for notification in fake.webhooks(sale.id):
        assert (await _notify(harness, notification)).status_code == 200
    paid = await link.recv()
    assert (paid["t"], paid["amount"], paid["late"]) == ("sale.paid", 12550, True)
    assert await nothing_arrives(link)
    assert (await harness.sale(sale.id)).state == "PAID_LATE"
    await link.close()


async def test_a_lost_notification_is_found_when_the_countdown_ends(
    shop: tuple[Harness, FakeCashfree],
) -> None:
    harness, fake = shop
    link, sale = await _sale(harness)
    await harness.backend.gateways["cashfree"].simulate_payment(sale.id)
    harness.clock.advance(140)
    await harness.backend.reconciler.run_once()
    assert (await link.recv())["t"] == "sale.paid"
    assert (await _notify(harness, fake.webhooks(sale.id)[0])).status_code == 200
    assert await nothing_arrives(link)
    assert await harness.count("payments") == 1
    await link.close()


async def test_an_unsigned_notification_leaves_no_trace(
    shop: tuple[Harness, FakeCashfree],
) -> None:
    harness, fake = shop
    link, sale = await _sale(harness)
    headers, body = fake.webhooks(sale.id)[0]
    answer = await _notify(harness, ({**headers, "x-webhook-signature": "AAAA"}, body))
    assert answer.status_code == 401
    assert await harness.count("webhook_events") == 0
    assert await nothing_arrives(link)
    await link.close()


async def test_a_gateway_failure_is_told_to_the_device(
    shop: tuple[Harness, FakeCashfree],
) -> None:
    harness, fake = shop
    fake.break_call["POST /orders/sessions"] = httpx.ReadTimeout("slow")
    merchant = await harness.add_merchant(gateway="cashfree")
    link, _ = await harness.connect(await harness.add_device(merchant))
    await link.send({"t": "sale.create", "ref": "a" * 16, "amount": 12550})
    rejected = (await read_until(link, "sale.rejected"))[-1]
    assert (rejected["ref"], rejected["code"]) == ("a" * 16, "gateway")
    await link.close()


# --- settings ----------------------------------------------------------------

SANDBOX_ENV = {
    "SOUNDBOX_CASHFREE_ENV": "sandbox",
    "SOUNDBOX_CASHFREE_APP_ID": APP_ID,
    "SOUNDBOX_CASHFREE_SECRET_KEY": SECRET_KEY,
}
LIVE_ENV = {
    "SOUNDBOX_CASHFREE_ENV": "production",
    "SOUNDBOX_CASHFREE_APP_ID": "live-app-id-not-a-real-one",
    "SOUNDBOX_CASHFREE_SECRET_KEY": SECRET_KEY,
    "SOUNDBOX_CASHFREE_CUSTOMER_PHONE": "9000000000",
}


def _build(db_path: Path, variables: dict[str, str], **settings: Any) -> CashfreeGateway:
    settings.setdefault("public_url", "https://shop.example")
    return cashfree.build(test_settings(db_path, gateway_env=variables, **settings), ManualClock())


async def test_sandbox_settings(db_path: Path) -> None:
    adapter = _build(db_path, SANDBOX_ENV)
    assert adapter.sandbox
    assert str(adapter._http.base_url) == "https://sandbox.cashfree.com/pg/"
    assert adapter._notify_url == "https://shop.example/gw/cashfree/webhook"
    await adapter.aclose()


async def test_without_a_public_https_address_the_sandbox_gets_no_notify_url(
    db_path: Path,
) -> None:
    adapter = _build(db_path, SANDBOX_ENV, public_url="http://127.0.0.1:8000")
    assert adapter._notify_url is None
    await adapter.aclose()


async def test_production_settings(db_path: Path) -> None:
    adapter = _build(db_path, LIVE_ENV, env="production")
    assert not adapter.sandbox
    assert str(adapter._http.base_url) == "https://api.cashfree.com/pg/"
    await adapter.aclose()


@pytest.mark.parametrize(
    ("variables", "settings", "message"),
    [
        ({}, {}, "SOUNDBOX_CASHFREE_ENV"),
        ({**SANDBOX_ENV, "SOUNDBOX_CASHFREE_ENV": "https://evil.example"}, {}, "_ENV must be"),
        ({**SANDBOX_ENV, "SOUNDBOX_CASHFREE_APP_ID": ""}, {}, "APP_ID is not set"),
        ({**SANDBOX_ENV, "SOUNDBOX_CASHFREE_SECRET_KEY": " "}, {}, "SECRET_KEY is not set"),
        ({**SANDBOX_ENV, "SOUNDBOX_CASHFREE_SECRET_KEY": "a\r\nx: b"}, {}, "characters"),
        ({**SANDBOX_ENV, "SOUNDBOX_CASHFREE_CUSTOMER_PHONE": "12345"}, {}, "10 digits"),
        (LIVE_ENV, {}, "needs SOUNDBOX_ENV=production"),
        (LIVE_ENV, {"env": "dev"}, "needs SOUNDBOX_ENV=production"),
        (
            {**LIVE_ENV, "SOUNDBOX_CASHFREE_APP_ID": "TEST123"},
            {"env": "production"},
            "sandbox ID",
        ),
        (
            {**LIVE_ENV, "SOUNDBOX_CASHFREE_CUSTOMER_PHONE": ""},
            {"env": "production"},
            "CUSTOMER_PHONE is not set",
        ),
        (LIVE_ENV, {"env": "production", "public_url": "http://shop.example"}, "https://"),
    ],
)
def test_settings_that_are_refused(
    db_path: Path, variables: dict[str, str], settings: dict[str, Any], message: str
) -> None:
    with pytest.raises(ConfigError, match=message) as caught:
        _build(db_path, variables, **settings)
    assert SECRET_KEY not in str(caught.value)
    assert "x: b" not in str(caught.value)


async def test_registered_and_built_from_the_environment(db_path: Path) -> None:
    settings = test_settings(
        db_path, gateways=("cashfree",), gateway_env=SANDBOX_ENV, public_url="https://shop.example"
    )
    adapters = gateways.build_adapters(settings, ManualClock())
    assert isinstance(adapters["cashfree"], CashfreeGateway)
    await adapters["cashfree"].aclose()


# --- the opt-in sandbox script -----------------------------------------------


def _load_script() -> Any:
    path = Path(__file__).resolve().parents[1] / "tools" / "cashfree_sandbox_sale.py"
    spec = importlib.util.spec_from_file_location("cashfree_sandbox_sale", path)
    assert spec is not None
    assert spec.loader is not None
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


async def test_sandbox_script_runs_one_sale(
    fake: FakeCashfree, clock: ManualClock, capsys: pytest.CaptureFixture[str]
) -> None:
    script = _load_script()
    assert await script.run_sale(fake.gateway(), clock, pause=0)
    printed = capsys.readouterr().out
    assert "PASS" in printed
    assert SECRET_KEY not in printed
    paid, closed = fake.orders.values()
    assert (paid.amount, paid.payment_status) == (Decimal("1.00"), "SUCCESS")
    assert closed.status == "TERMINATION_REQUESTED"


@pytest.mark.parametrize(
    "variables",
    [
        {},
        {"SOUNDBOX_CASHFREE_ENV": "sandbox"},
        {**LIVE_ENV, "SOUNDBOX_ENV": "production", "SOUNDBOX_PUBLIC_URL": "https://shop.example"},
    ],
)
def test_sandbox_script_makes_no_call_without_sandbox_keys(
    variables: dict[str, str], capsys: pytest.CaptureFixture[str]
) -> None:
    script = _load_script()
    with pytest.raises(SystemExit) as stopped:
        script.gateway_from(variables, ManualClock())
    assert "SKIPPED" in str(stopped.value)
