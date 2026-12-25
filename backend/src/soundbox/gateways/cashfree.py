"""Cashfree Payment Gateway: Order Pay with the UPI `qrcode` channel.

Written from calls and webhooks recorded in Cashfree's sandbox on 24 December
2026 (docs/research/gateway-sandboxes.md section 3). Nothing here has run
against production, and Cashfree gates the QR channel there.

One sale is one Cashfree order with one payment attempt:

1. `POST /orders` with our sale ID as `order_id`. It returns `payment_session_id`.
2. `POST /orders/sessions` with that session. It returns the QR as a PNG image,
   which is decoded here, because the device needs the text.

**The sandbox QR.** It holds an `https://` link to a simulator page, not a
`upi://` string. The device protocol allows only `upi://`, and that rule is not
relaxed: a counter that draws web links is a phishing tool. So in the sandbox
the device gets a stand-in string with our reference and the amount, and a
payee address under `.invalid` that no UPI app can pay. "Paying" it means
calling `simulate_payment`. In production a QR that is not `upi://` is an error.

**Time.** An attempt can live 1 to 3 minutes, whatever the shop's sale time is.
`create_qr` returns the end it can promise and the sale is shortened to that.

**Cancelling** does not stop an attempt that is already open: a customer who
has the QR on their phone can still pay. That payment then arrives as a late one.

**Webhooks.** Every success arrives twice, once per payload version, with
different `x-idempotency-key` headers and the same `cf_payment_id`. The payment
ID is what makes it count once. The header is not used as an event ID, because
the signature does not cover it.
"""

from __future__ import annotations

import base64
import io
import json
import logging
import re
from collections.abc import Mapping
from datetime import UTC, datetime
from decimal import Decimal
from typing import Any
from urllib.parse import parse_qsl, quote, urlsplit

import httpx
import zxingcpp
from PIL import Image

from soundbox import log
from soundbox.clock import Clock
from soundbox.config import ConfigError, Settings
from soundbox.crypto import constant_time_equal, hmac_sha256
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
from soundbox.gateways.upi import demo_upi, rupees

logger = logging.getLogger(__name__)

# The only two addresses this adapter ever talks to.
BASE_URLS = {
    "sandbox": "https://sandbox.cashfree.com/pg",
    "production": "https://api.cashfree.com/pg",
}
API_VERSION = "2025-01-01"
CALL_TIMEOUT = 5.0  # seconds for each step of one HTTP call; the caller bounds the whole

SANDBOX_PAYEE = "cashfree-sandbox@upisb.invalid"
SANDBOX_PHONE = "9999999999"  # the dummy customer the sandbox accepted
SANDBOX_APP_ID_PREFIX = "TEST"

# An attempt may end 60 to 180 s from Cashfree's "now". 170 leaves 10 s for the
# call itself and for a difference between the two clocks.
ATTEMPT_MAX_SECONDS = 170
# The one attempt that was watched to its end was dropped 26 s before the time
# that was asked for, so the countdown stops this much earlier.
ATTEMPT_ENDS_EARLY_SECONDS = 30
# An order must live more than 15 minutes. It cannot be paid without an attempt.
ORDER_SECONDS = 20 * 60

SIGNATURE_HEADER = "x-webhook-signature"
TIMESTAMP_HEADER = "x-webhook-timestamp"
# How old a notification may be. First deliveries arrived within a second of
# their timestamp. Failed ones are repeated after 2, 10 and 30 minutes, and
# Cashfree does not say whether a repeat gets a new timestamp. Its own advice, 5
# minutes, would then throw away the later repeats of a real payment. An hour
# covers all three (42 minutes in a row). Accepting an old one is harmless: it
# is either counted already, and then does nothing, or it is a payment we missed.
WEBHOOK_MAX_AGE = 3600
WEBHOOK_MAX_AHEAD = 300
EVENT_PAID = "PAYMENT_SUCCESS_WEBHOOK"
PAID = "SUCCESS"
OPEN_ATTEMPT = frozenset({"NOT_ATTEMPTED", "PENDING"})
CLOSED_ORDER = frozenset({"TERMINATION_REQUESTED", "TERMINATED", "PAID", "EXPIRED"})

QR_PREFIX = "data:image/png;base64,"
QR_MAX_CHARS = 200_000  # the recorded one has 5,600
QR_MAX_PIXELS = 2000  # on a side; the recorded one has 128
MAX_RUPEES = 10_000_000
NOTIFY_URL_MAX = 250


def sign(secret_key: str, timestamp: str, raw_body: bytes) -> str:
    """base64(HMAC-SHA256(secret key, timestamp || raw body)), nothing in between."""
    return base64.b64encode(
        hmac_sha256(secret_key.encode(), timestamp.encode() + raw_body)
    ).decode()


def decode_qr(image: Any) -> str:
    """The text inside the QR image that Order Pay returns. Raises `GatewayError`."""
    if not isinstance(image, str) or not image.startswith(QR_PREFIX) or len(image) > QR_MAX_CHARS:
        raise GatewayError("cashfree order pay: no usable QR image")
    try:
        png = base64.b64decode(image.removeprefix(QR_PREFIX), validate=True)
        with Image.open(io.BytesIO(png), formats=("PNG",)) as picture:
            if max(picture.size) > QR_MAX_PIXELS:
                raise ValueError("image too large")
            found = zxingcpp.read_barcodes(
                picture.convert("L"), formats=zxingcpp.BarcodeFormat.QRCode
            )
        if len(found) != 1:
            raise ValueError("not exactly one QR code")
        # The bytes themselves, so that nothing is re-interpreted on the way to the device.
        return bytes(found[0].bytes).decode("utf-8")
    except Exception as exc:  # the image libraries raise many types; all mean there is no QR
        raise GatewayError(f"cashfree order pay: unreadable QR ({type(exc).__name__})") from None


class CashfreeGateway(GatewayAdapter):
    name = "cashfree"
    can_close_qr = True

    def __init__(
        self,
        *,
        app_id: str,
        secret_key: str,
        environment: str,
        customer_phone: str,
        notify_url: str | None,
        clock: Clock,
        transport: httpx.AsyncBaseTransport | None = None,
    ) -> None:
        self.sandbox = environment != "production"
        self._secret = secret_key
        self._keys = {"x-client-id": app_id, "x-client-secret": secret_key}
        self._phone = customer_phone
        self._notify_url = notify_url
        self._clock = clock
        self._http = httpx.AsyncClient(
            base_url=BASE_URLS[environment], timeout=CALL_TIMEOUT, transport=transport
        )

    async def aclose(self) -> None:
        await self._http.aclose()

    # --- creating a QR -------------------------------------------------------

    async def create_qr(self, request: QrRequest) -> QrCode:
        order_id = request.sale_id  # allowed: 3 to 45 of letters, digits, "_" and "-"
        session = await self._create_order(order_id, request)
        ends_at = min(request.expires_at, self._clock.now() + ATTEMPT_MAX_SECONDS)
        reply = await self._call(
            "order pay",
            "POST",
            "/orders/sessions",
            {
                "payment_session_id": session,
                "payment_method": {"upi": {"channel": "qrcode"}},
                "transaction_expiry_time": _iso(ends_at),
            },
            keyed=False,  # the session authenticates this call
        )
        text = decode_qr(_dig(reply, "data", "payload", "qrcode"))
        return QrCode(
            reference=order_id,
            upi=self._string_for_device(text, order_id, request),
            expires_at=ends_at - ATTEMPT_ENDS_EARLY_SECONDS,
        )

    async def _create_order(self, order_id: str, request: QrRequest) -> str:
        order: dict[str, Any] = {
            "order_id": order_id,
            "order_currency": "INR",
            # Cashfree insists on a customer. The shop does not ask its customers
            # for anything, so this names the counter.
            "customer_details": {
                "customer_id": f"counter_{request.device_id}",
                "customer_phone": self._phone,
            },
            "order_expiry_time": _iso(self._clock.now() + ORDER_SECONDS),
        }
        if self._notify_url is not None:
            order["order_meta"] = {"notify_url": self._notify_url}
        reply = await self._call("create order", "POST", "/orders", order, amount=request.amount)
        session = _dig(reply, "payment_session_id")
        if not isinstance(session, str) or not session:
            raise GatewayError("cashfree create order: no payment session")
        return session

    def _string_for_device(self, text: str, order_id: str, request: QrRequest) -> str:
        if self.sandbox:
            # Never the gateway's own text: see the module's note on the sandbox QR.
            return demo_upi(
                payee_address=SANDBOX_PAYEE,
                payee_name=request.payee_name,
                reference=order_id,
                amount=request.amount,
            )
        if not text.startswith("upi://"):
            raise GatewayError("cashfree order pay: the QR is not a upi:// string")
        # Exactly one amount, and it is the sale's. Without one the customer would type
        # it; with two (or an "AM" beside the "am") each app might read a different one.
        amounts = _values(text, "am")
        if len(amounts) != 1 or _paise_or_none(amounts[0]) != request.amount:
            raise GatewayError("cashfree order pay: the QR is not for exactly this amount")
        if _values(text, "cu") != ["INR"]:
            raise GatewayError("cashfree order pay: the QR is not in rupees")
        return text

    # --- webhooks ------------------------------------------------------------

    def verify_webhook(self, headers: Mapping[str, str], raw_body: bytes) -> VerifiedWebhook:
        self._check_signature(headers, raw_body)
        try:
            body = json.loads(raw_body, parse_float=Decimal)
        except ValueError as exc:
            raise WebhookMalformed("body is not JSON") from exc
        if not isinstance(body, dict) or not isinstance(body.get("type"), str):
            raise WebhookMalformed("no event type")
        payment = _dig(body, "data", "payment")
        if body["type"] != EVENT_PAID or _dig(payment, "payment_status") != PAID:
            return VerifiedWebhook(event_id=None, payments=())
        try:
            event = _payment_event(payment, _dig(body, "data", "order", "order_id"))
        except ValueError as exc:
            raise WebhookMalformed(str(exc)) from exc
        return VerifiedWebhook(event_id=None, payments=(event,))

    def _check_signature(self, headers: Mapping[str, str], raw_body: bytes) -> None:
        stamp = headers.get(TIMESTAMP_HEADER, "")  # milliseconds
        given = headers.get(SIGNATURE_HEADER, "")
        if not (stamp.isascii() and stamp.isdigit() and len(stamp) <= 15 and given):
            raise WebhookRejected("missing or malformed signature headers")
        expected = sign(self._secret, stamp, raw_body)
        if not constant_time_equal(expected.encode(), given.strip().encode()):
            raise WebhookRejected("wrong signature")
        age = self._clock.now() - int(stamp) // 1000
        if not -WEBHOOK_MAX_AHEAD <= age <= WEBHOOK_MAX_AGE:
            raise WebhookRejected("timestamp outside the allowed window")

    # --- status, closing, simulation -----------------------------------------

    async def fetch_status(self, reference: str) -> QrStatus:
        attempts = await self._attempts(reference)
        try:
            paid = tuple(
                _payment_event(attempt, reference)
                for attempt in attempts
                if attempt.get("payment_status") == PAID
            )
        except ValueError as exc:
            raise GatewayError(f"cashfree get payments: {exc}") from None
        if paid:
            return QrStatus(QrState.PAID, paid)
        if not attempts:
            return QrStatus(QrState.UNKNOWN)
        still_open = any(attempt.get("payment_status") in OPEN_ATTEMPT for attempt in attempts)
        return QrStatus(QrState.PENDING if still_open else QrState.CLOSED)

    async def close_qr(self, reference: str) -> None:
        """Ask Cashfree to end the order. An attempt that is already open can still be paid."""
        path = _order_path(reference)
        try:
            await self._call("terminate order", "PATCH", path, {"order_status": "TERMINATED"})
        except GatewayError:
            # Refused, or the answer was lost. Fine if the order is over anyway.
            order = await self._call("get order", "GET", path)
            if _dig(order, "order_status") not in CLOSED_ORDER:
                raise

    async def simulate_payment(self, reference: str) -> None:
        if not self.sandbox:
            raise NotSupported("simulated payments exist only in a sandbox")
        for attempt in await self._attempts(reference):  # newest first
            if attempt.get("payment_status") in OPEN_ATTEMPT:
                await self._call(
                    "simulate",
                    "POST",
                    "/simulate",
                    {
                        "entity": "PAYMENTS",
                        "entity_id": _payment_id(attempt),
                        "entity_simulation": {"payment_status": PAID},
                    },
                )
                return
        raise GatewayError("cashfree simulate: this order has no open payment attempt")

    async def _attempts(self, reference: str) -> list[dict[str, Any]]:
        reply = await self._call("get payments", "GET", _order_path(reference) + "/payments")
        if not isinstance(reply, list) or not all(isinstance(item, dict) for item in reply):
            raise GatewayError("cashfree get payments: unexpected answer")
        return [item for item in reply if item.get("order_id") == reference]

    # --- one HTTP call -------------------------------------------------------

    async def _call(
        self,
        what: str,
        method: str,
        path: str,
        body: dict[str, Any] | None = None,
        *,
        amount: int | None = None,
        keyed: bool = True,
    ) -> Any:
        """One call to Cashfree. Never retried here.

        Errors and log lines name the call, the HTTP status and Cashfree's error
        code. They never hold a header, the request, or Cashfree's free text.
        """
        headers = {"x-api-version": API_VERSION, "content-type": "application/json"}
        if keyed:
            headers |= self._keys
        content = None if body is None else _json_with_amount(body, amount)
        try:
            response = await self._http.request(method, path, headers=headers, content=content)
        except httpx.HTTPError as exc:
            log.warning(logger, "cashfree.unreachable", call=what, why=type(exc).__name__)
            raise GatewayError(f"cashfree {what}: {type(exc).__name__}") from None
        try:
            reply = json.loads(response.content, parse_float=Decimal)
        except ValueError:
            reply = None
        if response.status_code != 200:
            code = _error_code(reply)
            log.warning(
                logger, "cashfree.refused", call=what, status=response.status_code, code=code
            )
            raise GatewayError(f"cashfree {what}: HTTP {response.status_code} {code}")
        if reply is None:
            raise GatewayError(f"cashfree {what}: the answer is not JSON")
        return reply


# --- reading and writing Cashfree's JSON -------------------------------------


def _json_with_amount(body: dict[str, Any], amount: int | None) -> bytes:
    """The body, with `order_amount` as a JSON number of rupees with two decimals.

    The digits are written from whole paise. A float never holds the amount.
    """
    text = json.dumps(body, separators=(",", ":"))
    if amount is not None:
        text = f'{{"order_amount":{rupees(amount)},{text[1:]}'
    return text.encode()


def _iso(unix_seconds: int) -> str:
    return datetime.fromtimestamp(unix_seconds, UTC).strftime("%Y-%m-%dT%H:%M:%SZ")


def _order_path(reference: str) -> str:
    return "/orders/" + quote(reference, safe="")


def _dig(value: Any, *names: str) -> Any:
    """A field deep inside JSON objects, or None if any step is missing."""
    for name in names:
        if not isinstance(value, dict):
            return None
        value = value.get(name)
    return value


def _error_code(reply: Any) -> str:
    code = _dig(reply, "code")
    return code if isinstance(code, str) and re.fullmatch(r"[a-z0-9_]{1,64}", code) else "no code"


def _payment_id(payment: dict[str, Any]) -> str:
    """`cf_payment_id` as text. Payload versions may send a number or a string."""
    value = payment.get("cf_payment_id")
    if type(value) is int:
        value = str(value)
    if not isinstance(value, str) or not re.fullmatch(r"[0-9A-Za-z_-]{1,64}", value):
        raise ValueError("no payment id")
    return value


def _payment_event(payment: dict[str, Any], order_id: Any) -> PaymentEvent:
    """One successful payment. Raises `ValueError` if it cannot be trusted as read."""
    if payment.get("payment_currency") != "INR":
        raise ValueError("currency is not INR")
    amount = _to_paise(payment.get("payment_amount"))
    payer = _dig(payment, "payment_method", "upi", "upi_id")
    return PaymentEvent(
        payment_id=_payment_id(payment),
        reference=order_id if isinstance(order_id, str) and order_id else None,
        amount=amount,
        # The sandbox puts the payment's own number here; a UPI address has an "@".
        payer=payer if isinstance(payer, str) and "@" in payer else None,
        paid_at=_payment_time(payment),
    )


def _to_paise(value: Any) -> int:
    """Rupees from JSON (an int or an exact Decimal) as whole paise."""
    if type(value) is not int and not isinstance(value, Decimal):
        raise ValueError("amount is not a number")
    if not 0 < value <= MAX_RUPEES:
        raise ValueError("amount out of range")
    paise = Decimal(value) * 100
    if paise != paise.to_integral_value():
        raise ValueError("amount is not whole paise")
    return int(paise)


def _values(upi: str, name: str) -> list[str | None]:
    """The values of one field of a `upi://` string. None for one with a name in other letters."""
    fields = parse_qsl(urlsplit(upi).query, keep_blank_values=True)
    return [value if key == name else None for key, value in fields if key.lower() == name]


def _payment_time(payment: dict[str, Any]) -> int | None:
    """When the customer paid, as Unix seconds. None if Cashfree does not say it clearly.

    `payment_time` is not that moment: in the recordings it is already there on
    an attempt nobody has paid yet (`payments_not_attempted`), so it is the time
    the QR was made, at most three minutes earlier. The status API also gives
    `payment_completion_time`; the notification does not. Both carry "+05:30". A
    time without a zone is not used, because reading it wrongly would be hours off.
    """
    value = payment.get("payment_completion_time") or payment.get("payment_time")
    try:
        moment = datetime.fromisoformat(value)
        return int(moment.timestamp()) if moment.tzinfo is not None else None
    except (TypeError, ValueError, OverflowError):
        return None


def _paise_or_none(text: str | None) -> int | None:
    """Plain digits only: `Decimal` alone would also take "1_00", "1e2" and other scripts."""
    if text is None or not re.fullmatch(r"[0-9]{1,8}(\.[0-9]{1,2})?", text):
        return None
    return int(Decimal(text) * 100)


# --- settings ----------------------------------------------------------------


def build(settings: Settings, clock: Clock) -> CashfreeGateway:
    env = settings.gateway_env
    environment = env.get("SOUNDBOX_CASHFREE_ENV", "").strip().lower()
    if environment not in BASE_URLS:
        raise ConfigError("SOUNDBOX_CASHFREE_ENV must be sandbox or production")
    app_id = _credential(env, "SOUNDBOX_CASHFREE_APP_ID")
    secret_key = _credential(env, "SOUNDBOX_CASHFREE_SECRET_KEY")
    phone = env.get("SOUNDBOX_CASHFREE_CUSTOMER_PHONE", "").strip()
    notify_url: str | None = f"{settings.public_url}/gw/cashfree/webhook"
    reachable = settings.public_url.startswith("https://") and len(notify_url) <= NOTIFY_URL_MAX
    if environment == "production":
        if not settings.is_production:
            raise ConfigError(
                "SOUNDBOX_CASHFREE_ENV=production takes real money and needs "
                "SOUNDBOX_ENV=production, because other modes fall back to public keys"
            )
        if app_id.startswith(SANDBOX_APP_ID_PREFIX):
            raise ConfigError("SOUNDBOX_CASHFREE_APP_ID is a sandbox ID")
        if not phone:
            raise ConfigError("SOUNDBOX_CASHFREE_CUSTOMER_PHONE is not set")
        if not reachable:
            raise ConfigError("SOUNDBOX_PUBLIC_URL must be a short https:// address for Cashfree")
    elif not reachable:
        # Local work without a tunnel: payments are then found by the status check only.
        log.warning(logger, "cashfree.no_webhook", why="SOUNDBOX_PUBLIC_URL is not https")
        notify_url = None
    phone = phone or SANDBOX_PHONE
    if not re.fullmatch(r"[0-9]{10}", phone):
        raise ConfigError("SOUNDBOX_CASHFREE_CUSTOMER_PHONE must be 10 digits")
    return CashfreeGateway(
        app_id=app_id,
        secret_key=secret_key,
        environment=environment,
        customer_phone=phone,
        notify_url=notify_url,
        clock=clock,
    )


def _credential(env: Mapping[str, str], name: str) -> str:
    """A key that can go into an HTTP header. The error never repeats the value."""
    value = env.get(name, "").strip()
    if not value:
        raise ConfigError(f"{name} is not set")
    if not (value.isascii() and value.isprintable() and " " not in value):
        raise ConfigError(f"{name} holds characters that a key cannot have")
    return value
