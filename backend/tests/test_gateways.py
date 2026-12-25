"""The mock gateway, and the adapter interface as a second gateway would use it."""

from __future__ import annotations

import base64
import json
from collections.abc import AsyncIterator, Mapping
from pathlib import Path
from urllib.parse import parse_qs, urlsplit

import httpx
import pytest

from conftest import TEST_WEBHOOK_SECRET, Harness, nothing_arrives, running_backend
from soundbox import gateways
from soundbox.clock import Clock, ManualClock
from soundbox.config import Settings
from soundbox.crypto import constant_time_equal, hmac_sha256
from soundbox.gateways import mock, upi
from soundbox.gateways.base import (
    GatewayAdapter,
    GatewayError,
    NotSupported,
    PaymentEvent,
    QrCode,
    QrRequest,
    QrState,
    QrStatus,
    VerifiedWebhook,
    WebhookMalformed,
    WebhookRejected,
)
from soundbox.gateways.mock import MockGateway


def _request(
    amount: int = 12550, name: str = "Test Kirana", expires_at: int = 2_000_000_000
) -> QrRequest:
    return QrRequest(
        sale_id="s_01JG0000000000000000000000",
        device_id="0123456789abcdef",
        amount=amount,
        payee_name=name,
        expires_at=expires_at,
    )


@pytest.fixture
async def gateway() -> AsyncIterator[MockGateway]:
    """A mock gateway whose webhooks go nowhere."""

    def refuse(request: httpx.Request) -> httpx.Response:
        return httpx.Response(503)

    adapter = MockGateway(
        webhook_secret=TEST_WEBHOOK_SECRET,
        webhook_url="http://backend.invalid/gw/mock/webhook",
        clock=ManualClock(),
        transport=httpx.MockTransport(refuse),
    )
    yield adapter
    await adapter.aclose()


# --- the upi:// string -------------------------------------------------------


async def test_upi_string_has_the_shape_of_a_gateways_dynamic_qr(gateway: MockGateway) -> None:
    qr = await gateway.create_qr(_request(12550, "Sharma General Store"))
    parts = urlsplit(qr.upi)
    assert (parts.scheme, parts.netloc) == ("upi", "pay")
    query = parse_qs(parts.query, strict_parsing=True)
    assert query == {
        "pa": ["mock@upisb.invalid"],
        "pn": ["Sharma General Store"],
        "mc": ["0000"],
        "tr": [qr.reference],
        "am": ["125.50"],
        "cu": ["INR"],
        "mode": ["15"],
        "purpose": ["00"],
        "qrMedium": ["04"],
    }
    assert " " not in qr.upi  # spaces are sent as %20
    assert len(qr.reference) <= 35  # the `tr` limit of the UPI linking specification
    assert qr.expires_at == 2_000_000_000


async def test_payee_address_cannot_be_resolved_by_any_upi_app(gateway: MockGateway) -> None:
    """`.invalid` is reserved (RFC 2606) and is no UPI handle: a real phone cannot pay it."""
    qr = await gateway.create_qr(_request())
    (payee,) = parse_qs(urlsplit(qr.upi).query)["pa"]
    assert payee.endswith("@upisb.invalid")
    assert payee == mock.PAYEE_ADDRESS


@pytest.mark.parametrize(
    ("paise", "text"),
    [
        (100, "1.00"),
        (105, "1.05"),
        (12550, "125.50"),
        (99_999, "999.99"),
        (10_000_000, "100000.00"),
    ],
)
async def test_amount_has_exactly_two_decimals(gateway: MockGateway, paise: int, text: str) -> None:
    qr = await gateway.create_qr(_request(paise))
    assert parse_qs(urlsplit(qr.upi).query)["am"] == [text]
    assert upi.rupees(paise) == text


@pytest.mark.parametrize(
    "name",
    [
        "A",
        "Test Kirana",
        "x" * 32,
        "श्री गणेश किराना एवं जनरल स्टोर",
        "दुकान" * 6,
        "& = ? # % +" * 2,
        "  ",
    ],
)
async def test_upi_string_is_at_most_192_bytes_for_any_shop_name(
    gateway: MockGateway, name: str
) -> None:
    qr = await gateway.create_qr(_request(10_000_000, name))
    assert len(qr.upi.encode()) <= 192
    query = parse_qs(urlsplit(qr.upi).query, strict_parsing=True)
    assert query["am"] == ["100000.00"]
    assert query["tr"] == [qr.reference]
    assert query["pn"][0]  # never empty
    assert name.strip().startswith(query["pn"][0]) or query["pn"] == ["Shop"]


async def test_each_sale_gets_its_own_reference(gateway: MockGateway) -> None:
    one = await gateway.create_qr(_request())
    other = QrRequest("s_01JG0000000000000000000001", "0123456789abcdef", 12550, "x", 2_000_000_000)
    two = await gateway.create_qr(other)
    assert one.reference != two.reference
    assert gateway.references() == [one.reference, two.reference]


# --- paying ------------------------------------------------------------------


async def test_qr_is_single_use(gateway: MockGateway) -> None:
    qr = await gateway.create_qr(_request())
    await gateway.simulate_payment(qr.reference)
    assert gateway.state_of(qr.reference) is QrState.PAID
    with pytest.raises(GatewayError, match="single-use"):
        await gateway.simulate_payment(qr.reference)
    status = await gateway.fetch_status(qr.reference)
    assert status.state is QrState.PAID
    assert [p.amount for p in status.payments] == [12550]


async def test_closed_or_expired_qr_cannot_be_paid_unless_the_customer_was_mid_payment(
    gateway: MockGateway,
) -> None:
    closed = await gateway.create_qr(_request())
    await gateway.close_qr(closed.reference)
    await gateway.close_qr(closed.reference)  # closing twice is not an error
    with pytest.raises(GatewayError, match="closed"):
        await gateway.simulate_payment(closed.reference)
    expired = await gateway.create_qr(
        QrRequest("s_EXPIRED", "0123456789abcdef", 100, "x", expires_at=1)
    )
    with pytest.raises(GatewayError, match="closed"):
        await gateway.simulate_payment(expired.reference)
    await gateway.simulate_payment(closed.reference, after_close=True)
    assert gateway.state_of(closed.reference) is QrState.PAID


async def test_closing_a_paid_qr_leaves_it_paid(gateway: MockGateway) -> None:
    qr = await gateway.create_qr(_request())
    await gateway.simulate_payment(qr.reference)
    await gateway.close_qr(qr.reference)
    assert gateway.state_of(qr.reference) is QrState.PAID


async def test_unknown_reference(gateway: MockGateway) -> None:
    with pytest.raises(GatewayError, match="no such QR"):
        await gateway.simulate_payment("MQ-NOPE")
    assert (await gateway.fetch_status("MQ-NOPE")).state is QrState.UNKNOWN
    await gateway.close_qr("MQ-NOPE")


async def test_simulated_payment_is_refused_outside_a_sandbox(gateway: MockGateway) -> None:
    qr = await gateway.create_qr(_request())
    gateway.sandbox = False
    with pytest.raises(NotSupported):
        await gateway.simulate_payment(qr.reference)
    assert gateway.state_of(qr.reference) is QrState.PENDING


async def test_undelivered_webhook_does_not_lose_the_payment_at_the_gateway(
    gateway: MockGateway,
) -> None:
    """The backend was down (503): the payment stays visible to a later status check."""
    qr = await gateway.create_qr(_request())
    await gateway.simulate_payment(qr.reference)
    assert (await gateway.fetch_status(qr.reference)).state is QrState.PAID


# --- the mock's signature ----------------------------------------------------


def test_signature_is_hmac_sha256_over_timestamp_dot_body(gateway: MockGateway) -> None:
    body = b'{"id":"e1","type":"qr.created","data":{}}'
    headers = gateway.signed_headers(body, timestamp=1_800_000_000)
    expected = hmac_sha256(TEST_WEBHOOK_SECRET.encode(), b"1800000000." + body).hex()
    assert headers["x-mock-signature"] == expected
    assert headers["x-mock-timestamp"] == "1800000000"
    assert gateway.verify_webhook(headers, body) == VerifiedWebhook(event_id="e1", payments=())


def test_verify_returns_the_payment_inside(gateway: MockGateway) -> None:
    payment = PaymentEvent("mp_1", "MQ1", 12550, "a.b@okaxis", "0123456789abcdef")
    body = gateway.notification(payment, event_id="evt-9")
    verified = gateway.verify_webhook(gateway.signed_headers(body), body)
    assert verified == VerifiedWebhook(event_id="evt-9", payments=(payment,))


def test_verify_refuses_before_it_parses(gateway: MockGateway) -> None:
    """A body that is not even JSON is 'rejected' (401), not 'malformed' (400), when unsigned."""
    with pytest.raises(WebhookRejected):
        gateway.verify_webhook(
            {"x-mock-timestamp": "1800000000", "x-mock-signature": "00"}, b"junk"
        )
    with pytest.raises(WebhookMalformed):
        gateway.verify_webhook(gateway.signed_headers(b"junk"), b"junk")


# --- the interface -----------------------------------------------------------


class _Minimal(GatewayAdapter):
    """Only the abstract methods: what an adapter gets for free."""

    name = "minimal"

    async def create_qr(self, request: QrRequest) -> QrCode:
        raise GatewayError("not used")

    def verify_webhook(self, headers: Mapping[str, str], raw_body: bytes) -> VerifiedWebhook:
        raise WebhookRejected("not used")

    async def fetch_status(self, reference: str) -> QrStatus:
        return QrStatus(QrState.UNKNOWN)


async def test_interface_defaults_are_the_safe_ones() -> None:
    adapter = _Minimal()
    assert adapter.sandbox is False
    assert adapter.can_close_qr is False
    with pytest.raises(NotSupported):
        await adapter.close_qr("x")
    with pytest.raises(NotSupported):
        await adapter.simulate_payment("x")
    await adapter.aclose()


def test_an_adapter_must_implement_the_three_core_operations() -> None:
    class Incomplete(GatewayAdapter):
        name = "incomplete"

    with pytest.raises(TypeError, match="abstract"):
        Incomplete()  # type: ignore[abstract]


class OtherGateway(GatewayAdapter):
    """A second gateway with different habits, to show the interface carries them.

    It signs the body alone (no timestamp), sends the signature in base64 in
    its own header, has no event IDs, reports amounts in rupees as a string,
    and cannot close a QR.
    """

    name = "other"
    sandbox = True
    can_close_qr = False

    def __init__(self, secret: bytes) -> None:
        self._secret = secret
        self.created: list[QrRequest] = []

    async def create_qr(self, request: QrRequest) -> QrCode:
        self.created.append(request)
        upi = f"upi://pay?pa=other@upisb.invalid&tr=OT{len(self.created)}&am=1.00"
        return QrCode(reference=f"OT{len(self.created)}", upi=upi, expires_at=request.expires_at)

    def sign(self, raw_body: bytes) -> str:
        return base64.b64encode(hmac_sha256(self._secret, raw_body)).decode()

    def verify_webhook(self, headers: Mapping[str, str], raw_body: bytes) -> VerifiedWebhook:
        given = headers.get("x-other-hmac", "")
        if not constant_time_equal(given.encode(), self.sign(raw_body).encode()):
            raise WebhookRejected("wrong signature")
        body = json.loads(raw_body)
        rupees, _, paise = body["amount_inr"].partition(".")
        payment = PaymentEvent(
            payment_id=body["utr"],
            reference=body["order"],
            amount=int(rupees) * 100 + int(paise),
            payer=body.get("vpa"),
        )
        return VerifiedWebhook(event_id=None, payments=(payment,))

    async def fetch_status(self, reference: str) -> QrStatus:
        return QrStatus(QrState.PENDING)


async def test_a_second_adapter_is_one_class_plus_one_registration(
    db_path: Path, monkeypatch: pytest.MonkeyPatch
) -> None:
    """Registered in FACTORIES and named in SOUNDBOX_GATEWAYS, it gets its own webhook route
    and the same exactly-once handling, with nothing else in the backend changed."""
    other = OtherGateway(b"test-secret-of-the-other-gateway")

    def build(settings: Settings, clock: Clock) -> GatewayAdapter:
        return other

    monkeypatch.setitem(gateways.FACTORIES, "other", build)
    async with running_backend(db_path, gateways=("mock", "other")) as harness:
        device = await harness.add_device(await harness.add_merchant(gateway="other"))
        link, _ = await harness.connect(device)
        sale = await harness.open_sale(link, amount=100)
        assert (sale.gateway, sale.gateway_ref) == ("other", "OT1")
        assert other.created[0].sale_id == sale.id

        body = b'{"utr":"412345678901","order":"OT1","amount_inr":"1.00","vpa":"someone@upi"}'
        unsigned = await harness.http.post("/gw/other/webhook", content=body)
        assert unsigned.status_code == 401
        # The mock's signature is no use on the other gateway's route.
        cross = await harness.http.post(
            "/gw/other/webhook", content=body, headers=harness.mock.signed_headers(body)
        )
        assert cross.status_code == 401
        assert (await harness.sale(sale.id)).state == "OPEN"

        headers = {"x-other-hmac": other.sign(body)}
        for _ in range(2):  # no event ID: the repeat is recognised by the body's hash
            response = await harness.http.post("/gw/other/webhook", content=body, headers=headers)
            assert response.status_code == 200
        paid = await link.recv()
        assert (paid["t"], paid["amount"], paid["payer"]) == ("sale.paid", 100, "so***@upi")
        assert await nothing_arrives(link)
        assert await harness.count("webhook_events") == 1
        assert await harness.count("payments") == 1

        # This gateway cannot close a QR: a cancelled sale leaves no close work behind.
        sale_two = await harness.open_sale(link, amount=100)
        await link.send({"t": "sale.cancel", "sale": sale_two.id})
        assert (await link.recv())["reason"] == "cancelled"
        await harness.backend.reconciler.run_once()
        await link.close()


async def test_merchant_on_a_gateway_that_is_not_configured_cannot_sell(harness: Harness) -> None:
    device = await harness.add_device(await harness.add_merchant(gateway="absent"))
    link, _ = await harness.connect(device)
    await link.send({"t": "sale.create", "ref": "00112233aabbccdd", "amount": 100})
    assert await link.recv() == {"t": "sale.rejected", "ref": "00112233aabbccdd", "code": "gateway"}
    await link.close()
