"""A stand-in for Cashfree, in this process, that answers with recorded bodies.

`recorded/cashfree.json` holds what the real sandbox sent. The fake changes only
the order ID, payment ID, amount and times in those bodies, and applies the
rules that were seen: an attempt ends 60 to 180 seconds from now, an order lives
more than 15 minutes, a final state cannot be changed, and an open attempt can
still be paid after the order was told to terminate.

What this cannot prove: that Cashfree still behaves this way, or that production
behaves like the sandbox.
"""

from __future__ import annotations

import base64
import io
import json
import re
from dataclasses import dataclass, field
from datetime import datetime, timedelta, timezone
from decimal import Decimal
from pathlib import Path
from typing import Any

import httpx
import qrcode

from soundbox.clock import Clock
from soundbox.gateways.cashfree import BASE_URLS, CashfreeGateway, sign
from soundbox.gateways.upi import rupees

INDIA = timezone(timedelta(hours=5, minutes=30))

RECORDED: dict[str, Any] = json.loads(
    (Path(__file__).parent / "recorded" / "cashfree.json").read_text(encoding="utf-8")
)
# Test values only. None of these is or was a real credential.
APP_ID = "TESTapp-id-not-a-real-one"
SECRET_KEY = "test-cashfree-secret-not-a-real-one"
NOTIFY_URL = "https://shop.example/gw/cashfree/webhook"


def recorded_webhook(name: str) -> tuple[dict[str, str], bytes, int]:
    """One recorded notification, signed again with the test secret.

    Returns its headers, its exact body, and the second it was sent.
    """
    entry = RECORDED["webhooks"][name]
    return (
        webhook_headers(entry, entry["body"].encode(), entry["timestamp"]),
        entry["body"].encode(),
        int(entry["timestamp"]) // 1000,
    )


def webhook_headers(entry: dict[str, Any], body: bytes, stamp: str) -> dict[str, str]:
    headers = {
        "content-type": "application/json",
        "x-webhook-version": entry["version"],
        "x-webhook-attempt": "1",
        "x-webhook-timestamp": stamp,
        "x-webhook-signature": sign(SECRET_KEY, stamp, body),
    }
    if entry["idempotency_key"]:
        headers["x-idempotency-key"] = entry["idempotency_key"]
    return headers


def qr_png(text: str) -> str:
    """A QR image as Order Pay returns it, holding `text`."""
    buffer = io.BytesIO()
    qrcode.make(text).save(buffer, "PNG")
    return "data:image/png;base64," + base64.b64encode(buffer.getvalue()).decode()


@dataclass
class Order:
    amount: Decimal
    status: str = "ACTIVE"
    payment_id: str = ""
    payment_status: str = ""
    began: int = 0  # `payment_time`: when the attempt was made, not when it was paid
    completed: int = 0


def _with_times(text: str, order: Order) -> str:
    """A recorded body with this order's own times, written as Cashfree writes them."""
    for name, moment in (
        ("payment_time", order.began),
        ("payment_completion_time", order.completed),
    ):
        iso = datetime.fromtimestamp(moment, INDIA).isoformat()
        text = re.sub(rf'"{name}":"[^"]+"', f'"{name}":"{iso}"', text)
    return text


@dataclass
class FakeCashfree:
    clock: Clock
    orders: dict[str, Order] = field(default_factory=dict)
    requests: list[httpx.Request] = field(default_factory=list)
    # Switches. `break_call` maps "METHOD /path-ending" to a response or an exception.
    break_call: dict[str, httpx.Response | Exception] = field(default_factory=dict)
    qr_text: str | None = None  # None: the recorded sandbox image

    def gateway(self, environment: str = "sandbox") -> CashfreeGateway:
        return CashfreeGateway(
            app_id=APP_ID,
            secret_key=SECRET_KEY,
            environment=environment,
            customer_phone="9999999999",
            notify_url=NOTIFY_URL,
            clock=self.clock,
            transport=httpx.MockTransport(self.handle),
        )

    # --- the API -------------------------------------------------------------

    def handle(self, request: httpx.Request) -> httpx.Response:
        self.requests.append(request)
        assert str(request.url).startswith(tuple(url + "/" for url in BASE_URLS.values()))
        assert request.headers["x-api-version"] == "2025-01-01"
        path = request.url.path.removeprefix("/pg")
        for ending, answer in self.break_call.items():
            method, _, tail = ending.partition(" ")
            if request.method == method and path.endswith(tail):
                if isinstance(answer, Exception):
                    raise answer
                return answer
        if path == "/orders/sessions":
            assert "x-client-secret" not in request.headers  # the session is enough
            return self._order_pay(_body(request))
        if request.headers.get("x-client-id") != APP_ID or (
            request.headers.get("x-client-secret") != SECRET_KEY
        ):
            return httpx.Response(401, json={"code": "request_failed", "message": "auth"})
        if path == "/orders":
            return self._create_order(_body(request))
        if path == "/simulate":
            return self._simulate(_body(request))
        order_id = path.split("/")[2]
        if path.endswith("/payments"):
            return self._payments(order_id)
        if request.method == "PATCH":
            return self._terminate(order_id)
        return self._answer("order_after_terminate", order_id)

    def _create_order(self, body: dict[str, Any]) -> httpx.Response:
        assert self._seconds_left(body["order_expiry_time"]) > 15 * 60
        assert body["order_id"] not in self.orders
        self.orders[body["order_id"]] = Order(amount=body["order_amount"])
        reply = self._fields("create_order", body["order_id"])
        return _json(200, {**reply, "payment_session_id": "session_" + body["order_id"]})

    def _order_pay(self, body: dict[str, Any]) -> httpx.Response:
        order_id = body["payment_session_id"].removeprefix("session_")
        order = self.orders[order_id]
        if order.status != "ACTIVE":
            return _recorded("order_inactive")
        if not 60 <= self._seconds_left(body["transaction_expiry_time"]) <= 180:
            return _recorded("expiry_too_long")
        assert body["payment_method"] == {"upi": {"channel": "qrcode"}}
        order.payment_id = str(1489761950920808960 + len(self.orders))
        order.payment_status = "NOT_ATTEMPTED"
        order.began = self.clock.now()
        reply = json.loads(RECORDED["order_pay_qrcode"]["body"])
        reply["cf_payment_id"] = order.payment_id
        if self.qr_text is not None:
            reply["data"]["payload"]["qrcode"] = qr_png(self.qr_text)
        return _json(200, reply)

    def _payments(self, order_id: str) -> httpx.Response:
        order = self.orders[order_id]
        if not order.payment_id:
            return _json(200, [])
        name = "payments_success" if order.payment_status == "SUCCESS" else "payments_not_attempted"
        text = RECORDED[name]["body"]
        (template,) = json.loads(text)
        text = text.replace(template["order_id"], order_id)
        text = text.replace(template["cf_payment_id"], order.payment_id)
        text = text.replace('"payment_status":"NOT_ATTEMPTED"', _status(order.payment_status))
        text = text.replace("1.00", f"{order.amount:.2f}")
        return httpx.Response(200, content=_with_times(text, order).encode())

    def _simulate(self, body: dict[str, Any]) -> httpx.Response:
        assert body["entity"] == "PAYMENTS"
        order = next(o for o in self.orders.values() if o.payment_id == body["entity_id"])
        if order.payment_status in ("SUCCESS", "FAILED", "USER_DROPPED"):
            return _recorded("simulate_final_state")
        # Also after a terminate request: the open attempt wins (recorded, transcripts 11 to 16).
        order.payment_status = body["entity_simulation"]["payment_status"]
        order.status = "PAID"
        order.completed = self.clock.now()
        return _recorded("simulate_success")

    def _terminate(self, order_id: str) -> httpx.Response:
        order = self.orders[order_id]
        if order.status != "ACTIVE":
            return _recorded("order_inactive")
        order.status = "TERMINATION_REQUESTED"
        return self._answer("terminate", order_id)

    # --- the notifications ---------------------------------------------------

    def webhooks(self, order_id: str, **changes: str) -> list[tuple[dict[str, str], bytes]]:
        """The two notifications Cashfree sends for one success, newest version first.

        `changes` replaces text in the bodies: `payment_amount="1.00"` and so on.
        """
        order = self.orders[order_id]
        sent = []
        for name in ("success_2026_01_01", "success_2025_01_01"):
            entry = RECORDED["webhooks"][name]
            data = json.loads(entry["body"])["data"]
            text = entry["body"].replace(data["order"]["order_id"], order_id)
            text = text.replace(data["payment"]["cf_payment_id"], order.payment_id)
            text = _with_times(text.replace("1.00", f"{order.amount:.2f}"), order)
            for key, value in changes.items():
                before = f'"{key}":{order.amount:.2f}'
                assert before in text
                text = text.replace(before, f'"{key}":{value}')
            stamp = f"{self.clock.now()}{len(sent):03d}"
            sent.append((webhook_headers(entry, text.encode(), stamp), text.encode()))
        return sent

    # --- internals -----------------------------------------------------------

    def _seconds_left(self, iso: str) -> float:
        return datetime.fromisoformat(iso).timestamp() - self.clock.now()

    def _fields(self, name: str, order_id: str) -> dict[str, Any]:
        order = self.orders[order_id]
        reply = json.loads(RECORDED[name]["body"])
        return {**reply, "order_id": order_id, "order_status": order.status}

    def _answer(self, name: str, order_id: str) -> httpx.Response:
        return _json(200, self._fields(name, order_id))


def order_body(paise: int) -> str:
    """How the amount must look inside a Create Order body."""
    return f'"order_amount":{rupees(paise)},'


def _status(value: str) -> str:
    return f'"payment_status":"{value}"'


def _body(request: httpx.Request) -> dict[str, Any]:
    return json.loads(request.content, parse_float=Decimal)


def _recorded(name: str) -> httpx.Response:
    entry = RECORDED[name]
    return httpx.Response(entry["status"], content=entry["body"].encode())


def _json(status: int, value: Any) -> httpx.Response:
    return httpx.Response(status, json=value)
