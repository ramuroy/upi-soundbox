"""`POST /gw/<adapter>/webhook`: where gateways report payments.

The order is fixed (architecture section 5.3): read the raw bytes, let the
adapter check the signature over exactly those bytes, store everything in one
transaction, answer 200, and only then try to reach the device. A request that
fails the signature check leaves no trace in the database.
"""

from __future__ import annotations

import logging
from collections.abc import Mapping

from fastapi import APIRouter, BackgroundTasks, Request
from fastapi.responses import JSONResponse

from soundbox import log
from soundbox.crypto import sha256_hex
from soundbox.gateways.base import GatewayAdapter, WebhookMalformed, WebhookRejected
from soundbox.sales import SalesService

logger = logging.getLogger(__name__)


async def read_limited(request: Request, limit: int) -> bytes | None:
    """The raw request body, or None if it is larger than `limit` bytes."""
    body = bytearray()
    async for chunk in request.stream():
        body += chunk
        if len(body) > limit:
            return None
    return bytes(body)


def build_router(
    *, gateways: Mapping[str, GatewayAdapter], sales: SalesService, max_bytes: int
) -> APIRouter:
    router = APIRouter()

    @router.post("/gw/{adapter_name}/webhook")
    async def webhook(
        adapter_name: str, request: Request, background: BackgroundTasks
    ) -> JSONResponse:
        adapter = gateways.get(adapter_name)
        if adapter is None:
            return JSONResponse({"error": "unknown gateway"}, status_code=404)
        raw_body = await read_limited(request, max_bytes)
        if raw_body is None:
            return JSONResponse({"error": "body too large"}, status_code=413)
        headers = {name.lower(): value for name, value in request.headers.items()}
        try:
            verified = adapter.verify_webhook(headers, raw_body)
        except WebhookRejected as exc:
            log.warning(logger, "webhook.rejected", gateway=adapter_name, reason=str(exc))
            return JSONResponse({"error": "not verified"}, status_code=401)
        except WebhookMalformed as exc:
            log.warning(logger, "webhook.malformed", gateway=adapter_name, reason=str(exc))
            return JSONResponse({"error": "not understood"}, status_code=400)
        result = await sales.record_notification(adapter_name, verified, sha256_hex(raw_body))
        # Runs after the response has gone out: commit, answer, then tell the device.
        background.add_task(sales.deliver, result.applied)
        return JSONResponse({"ok": True})

    return router
