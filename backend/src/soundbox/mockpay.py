"""`POST /mock/pay`: plays the customer when the gateway is the mock.

A real customer scans the QR and pays in a UPI app. With the mock gateway
nobody can, so this route stands in for the phone: it tells the mock gateway
that a QR was paid, and the mock gateway then sends its signed notification to
the webhook like any gateway would. The route exists only when the mock
gateway is enabled and a token is configured, and every call needs the token.
"""

from __future__ import annotations

import json
from typing import Any

from fastapi import APIRouter, Request
from fastapi.responses import JSONResponse

from soundbox.config import Settings, secret_from_env
from soundbox.crypto import constant_time_equal
from soundbox.gateways.base import GatewayError
from soundbox.gateways.mock import MockGateway
from soundbox.webhooks import BodyRefused, read_body

DEV_PAY_TOKEN = "insecure-dev-mock-pay-token"  # noqa: S105 - public, dev only
MAX_BODY_BYTES = 1024


def pay_token(settings: Settings) -> str | None:
    """The token for `/mock/pay`. None in production when none was set: no route then."""
    if settings.is_production and not settings.gateway_env.get("SOUNDBOX_MOCK_PAY_TOKEN"):
        return None
    return secret_from_env(
        settings.gateway_env,
        "SOUNDBOX_MOCK_PAY_TOKEN",
        production=settings.is_production,
        dev_default=DEV_PAY_TOKEN,
    )


def _authorised(request: Request, token: str) -> bool:
    given = request.headers.get("authorization", "")
    return constant_time_equal(given.encode(), f"Bearer {token}".encode())


def _parse(raw: bytes) -> tuple[str, int | None, bool] | None:
    """`{"reference": str, "amount"?: paise, "after_close"?: bool}`, or None if it is not that."""
    try:
        body: Any = json.loads(raw)
    except ValueError:
        return None
    if not isinstance(body, dict) or not isinstance(body.get("reference"), str):
        return None
    amount, after_close = body.get("amount"), body.get("after_close", False)
    if amount is not None and (type(amount) is not int or amount <= 0):
        return None
    if not isinstance(after_close, bool):
        return None
    return body["reference"], amount, after_close


def build_router(*, gateway: MockGateway, token: str, body_timeout: float) -> APIRouter:
    router = APIRouter()

    @router.post("/mock/pay")
    async def pay(request: Request) -> JSONResponse:
        if not _authorised(request, token):
            return JSONResponse({"error": "not authorised"}, status_code=401)
        try:
            raw = await read_body(request, limit=MAX_BODY_BYTES, within=body_timeout)
        except BodyRefused as exc:
            return exc.response()
        parsed = _parse(raw)
        if parsed is None:
            return JSONResponse({"error": "bad request"}, status_code=400)
        reference, amount, after_close = parsed
        try:
            await gateway.simulate_payment(reference, amount=amount, after_close=after_close)
        except GatewayError as exc:
            return JSONResponse({"error": str(exc)}, status_code=409)
        return JSONResponse({"ok": True})

    return router
