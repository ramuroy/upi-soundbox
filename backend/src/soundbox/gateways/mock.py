"""The mock gateway: a small fake payment gateway inside the backend.

It exists so the whole flow can be tested and shown without any gateway
account. It behaves like a real one where that matters:

- `create_qr` returns a `upi://pay?...` string shaped like a gateway's dynamic
  QR, but its payee address (`mock@upisb.invalid`) is not a UPI address any
  app can resolve, so a phone that scans it cannot send money anywhere.
- A simulated payment is delivered as a signed HTTP POST to the backend's own
  webhook URL. It takes the same route, and the same code, as a real
  notification.

Signature scheme (the adapter's own, modelled on common gateway practice):

    X-Mock-Timestamp: <Unix seconds>
    X-Mock-Signature: hex(HMAC-SHA256(secret, timestamp || "." || raw body))

The timestamp must be within five minutes of the backend's clock.
"""

from __future__ import annotations

import json
import logging
import os
from collections.abc import Mapping
from dataclasses import dataclass, field
from typing import Any
from urllib.parse import quote

import httpx

from soundbox import log
from soundbox.clock import Clock
from soundbox.config import Settings, secret_from_env
from soundbox.crypto import constant_time_equal, hmac_sha256
from soundbox.gateways.base import (
    UPI_RECOMMENDED_MAX_BYTES,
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

logger = logging.getLogger(__name__)

PAYEE_ADDRESS = "mock@upisb.invalid"
DEFAULT_PAYER = "demo.customer@mockbank"
TIMESTAMP_HEADER = "x-mock-timestamp"
SIGNATURE_HEADER = "x-mock-signature"
TIMESTAMP_TOLERANCE = 300
DEV_WEBHOOK_SECRET = "insecure-dev-mock-webhook-secret"  # noqa: S105 - public, dev only
EVENT_PAID = "qr.paid"


@dataclass(slots=True)
class _Qr:
    reference: str
    device_id: str
    amount: int
    expires_at: int
    state: QrState = QrState.PENDING
    payments: list[PaymentEvent] = field(default_factory=list)


def rupees(paise: int) -> str:
    """Paise as the `am` parameter: rupees with exactly two decimals."""
    return f"{paise // 100}.{paise % 100:02d}"


def build_upi(*, payee_name: str, reference: str, amount: int) -> str:
    """A `upi://pay` string of at most 192 bytes; the shop name is shortened to fit."""
    name = payee_name.strip() or "Shop"
    while True:
        params = [
            ("pa", PAYEE_ADDRESS),
            ("pn", name),
            ("mc", "0000"),
            ("tr", reference),
            ("am", rupees(amount)),
            ("cu", "INR"),
            ("mode", "15"),
            ("purpose", "00"),
            ("qrMedium", "04"),
        ]
        upi = "upi://pay?" + "&".join(f"{k}={quote(v, safe='@')}" for k, v in params)
        if len(upi.encode()) <= UPI_RECOMMENDED_MAX_BYTES or len(name) <= 1:
            return upi
        name = name[:-1].rstrip() or "S"


def sign(secret: str, timestamp: str, raw_body: bytes) -> str:
    return hmac_sha256(secret.encode(), timestamp.encode() + b"." + raw_body).hex()


class MockGateway(GatewayAdapter):
    name = "mock"
    sandbox = True
    can_close_qr = True

    def __init__(
        self,
        *,
        webhook_secret: str,
        webhook_url: str,
        clock: Clock,
        transport: httpx.AsyncBaseTransport | None = None,
    ) -> None:
        self._secret = webhook_secret
        self._webhook_url = webhook_url
        self._clock = clock
        self._http = httpx.AsyncClient(transport=transport, timeout=5.0)
        self._qrs: dict[str, _Qr] = {}
        # Switches for tests and demos of failure cases.
        self.fail_create = False
        self.fail_close = False
        self.fail_status = False
        self.deliver_webhooks = True

    # --- the adapter interface -----------------------------------------------

    async def create_qr(self, request: QrRequest) -> QrCode:
        if self.fail_create:
            raise GatewayError("mock gateway told to fail")
        reference = "MQ" + request.sale_id.removeprefix("s_")
        self._qrs[reference] = _Qr(
            reference=reference,
            device_id=request.device_id,
            amount=request.amount,
            expires_at=request.expires_at,
        )
        upi = build_upi(payee_name=request.payee_name, reference=reference, amount=request.amount)
        return QrCode(reference=reference, upi=upi, expires_at=request.expires_at)

    async def close_qr(self, reference: str) -> None:
        if self.fail_close:
            raise GatewayError("mock gateway told to fail")
        qr = self._qrs.get(reference)
        if qr is not None and qr.state is QrState.PENDING:
            qr.state = QrState.CLOSED

    def verify_webhook(self, headers: Mapping[str, str], raw_body: bytes) -> VerifiedWebhook:
        self._check_signature(headers, raw_body)
        return _parse_notification(raw_body)

    async def fetch_status(self, reference: str) -> QrStatus:
        if self.fail_status:
            raise GatewayError("mock gateway told to fail")
        qr = self._qrs.get(reference)
        if qr is None:
            return QrStatus(QrState.UNKNOWN)
        return QrStatus(qr.state, tuple(qr.payments))

    async def simulate_payment(
        self,
        reference: str,
        *,
        amount: int | None = None,
        payer: str = DEFAULT_PAYER,
        after_close: bool = False,
    ) -> None:
        """Pay a QR as a customer would, then send the signed notification.

        `amount` overrides the QR's amount, to produce a mismatch. `after_close`
        lets the payment through although the QR is closed or expired: a real
        customer can be entering their PIN at that moment.
        """
        if not self.sandbox:
            raise NotSupported("simulated payments exist only in a sandbox")
        qr = self._qrs.get(reference)
        if qr is None:
            raise GatewayError("no such QR")
        if qr.state is QrState.PAID:
            raise GatewayError("this QR is single-use and already paid")
        expired = self._clock.now() >= qr.expires_at
        if (qr.state is QrState.CLOSED or expired) and not after_close:
            raise GatewayError("this QR is closed")
        payment = PaymentEvent(
            payment_id="mp_" + os.urandom(8).hex(),
            reference=reference,
            amount=qr.amount if amount is None else amount,
            payer=payer,
            device_id=qr.device_id,
        )
        qr.state = QrState.PAID
        qr.payments.append(payment)
        if self.deliver_webhooks:
            await self.deliver(self.notification(payment))

    async def aclose(self) -> None:
        await self._http.aclose()

    def references(self) -> list[str]:
        """Every QR this gateway has created, oldest first."""
        return list(self._qrs)

    def state_of(self, reference: str) -> QrState:
        qr = self._qrs.get(reference)
        return QrState.UNKNOWN if qr is None else qr.state

    # --- pieces, public so that tests can build hostile notifications --------

    def notification(self, payment: PaymentEvent, *, event_id: str | None = None) -> bytes:
        """The JSON body the mock gateway sends for one payment."""
        body = {
            "id": event_id or "me_" + os.urandom(8).hex(),
            "type": EVENT_PAID,
            "created": self._clock.now(),
            "data": {
                "qr": payment.reference,
                "payment_id": payment.payment_id,
                "amount": payment.amount,
                "currency": "INR",
                "payer": payment.payer,
                "device": payment.device_id,
            },
        }
        return json.dumps(body, separators=(",", ":")).encode()

    def signed_headers(self, raw_body: bytes, *, timestamp: int | None = None) -> dict[str, str]:
        stamp = str(self._clock.now() if timestamp is None else timestamp)
        return {
            "content-type": "application/json",
            TIMESTAMP_HEADER: stamp,
            SIGNATURE_HEADER: sign(self._secret, stamp, raw_body),
        }

    async def deliver(self, raw_body: bytes, headers: dict[str, str] | None = None) -> int:
        """POST a notification to the backend's webhook URL. Returns the HTTP status."""
        try:
            response = await self._http.post(
                self._webhook_url,
                content=raw_body,
                headers=headers or self.signed_headers(raw_body),
            )
        except httpx.HTTPError as exc:
            log.warning(logger, "mock.webhook_undelivered", error=type(exc).__name__)
            return 0
        if response.status_code != 200:
            log.warning(logger, "mock.webhook_refused", status=response.status_code)
        return response.status_code

    # --- internals -----------------------------------------------------------

    def _check_signature(self, headers: Mapping[str, str], raw_body: bytes) -> None:
        stamp = headers.get(TIMESTAMP_HEADER, "")
        given = headers.get(SIGNATURE_HEADER, "")
        if not (stamp.isascii() and stamp.isdigit() and len(stamp) <= 12 and given):
            raise WebhookRejected("missing or malformed signature headers")
        expected = sign(self._secret, stamp, raw_body)
        if not constant_time_equal(expected.encode(), given.strip().lower().encode()):
            raise WebhookRejected("wrong signature")
        # Checked after the signature, so only the gateway learns our clock tolerance.
        if abs(self._clock.now() - int(stamp)) > TIMESTAMP_TOLERANCE:
            raise WebhookRejected("timestamp outside the allowed window")


def _parse_notification(raw_body: bytes) -> VerifiedWebhook:
    try:
        body = json.loads(raw_body)
    except ValueError as exc:
        raise WebhookMalformed("body is not JSON") from exc
    if not isinstance(body, dict) or not isinstance(body.get("id"), str) or not body["id"]:
        raise WebhookMalformed("no event id")
    if body.get("type") != EVENT_PAID:
        return VerifiedWebhook(event_id=body["id"], payments=())
    return VerifiedWebhook(event_id=body["id"], payments=(_parse_payment(body.get("data")),))


def _parse_payment(data: Any) -> PaymentEvent:
    if not isinstance(data, dict):
        raise WebhookMalformed("no payment data")
    payment_id, amount = data.get("payment_id"), data.get("amount")
    reference, payer, device = data.get("qr"), data.get("payer"), data.get("device")
    if not isinstance(payment_id, str) or not payment_id:
        raise WebhookMalformed("no payment id")
    if type(amount) is not int or amount <= 0:
        raise WebhookMalformed("amount is not a positive whole number of paise")
    if data.get("currency") != "INR":
        raise WebhookMalformed("currency is not INR")
    return PaymentEvent(
        payment_id=payment_id,
        reference=reference if isinstance(reference, str) and reference else None,
        amount=amount,
        payer=payer if isinstance(payer, str) else None,
        device_id=device if isinstance(device, str) else None,
    )


def build(settings: Settings, clock: Clock) -> MockGateway:
    secret = secret_from_env(
        settings.gateway_env,
        "SOUNDBOX_MOCK_WEBHOOK_SECRET",
        production=settings.is_production,
        dev_default=DEV_WEBHOOK_SECRET,
    )
    return MockGateway(
        webhook_secret=secret,
        webhook_url=f"{settings.public_url}/gw/mock/webhook",
        clock=clock,
    )
