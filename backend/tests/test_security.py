"""Cross-cutting security properties: constant-time comparison, the failure limiter,
and attacks that combine pieces from different tests."""

from __future__ import annotations

import hmac
import json
import os
from typing import Any

import pytest

from conftest import TEST_PAY_TOKEN, Harness, drain, nothing_arrives, raw_socket
from soundbox import crypto
from soundbox.gateways.base import PaymentEvent
from soundbox.link import wire
from soundbox.link.limiter import MAX_TRACKED_KEYS, FailureLimiter
from soundbox.sales.ledger import mask_payer


@pytest.fixture
def compared(monkeypatch: pytest.MonkeyPatch) -> list[tuple[bytes, bytes]]:
    """Records every call to hmac.compare_digest made through soundbox.crypto."""
    calls: list[tuple[bytes, bytes]] = []
    real = hmac.compare_digest

    def recording(a: Any, b: Any) -> bool:
        calls.append((bytes(a), bytes(b)))
        return real(a, b)

    monkeypatch.setattr(crypto.hmac, "compare_digest", recording)
    return calls


def _was_compared(calls: list[tuple[bytes, bytes]], value: bytes) -> bool:
    return any(value in pair for pair in calls)


async def test_device_proof_is_compared_in_constant_time(
    harness: Harness, compared: list[tuple[bytes, bytes]]
) -> None:
    device = await harness.add_device()
    wrong = os.urandom(32)
    async with raw_socket(harness) as ws:
        await ws.recv()
        await ws.send(wire.hello_text(device.id, os.urandom(16), wrong, "x"))
        await drain(ws)
    assert _was_compared(compared, wrong)


async def test_unknown_device_costs_the_same_comparison(
    harness: Harness, compared: list[tuple[bytes, bytes]]
) -> None:
    """An unknown ID is checked against a decoy key, not answered early."""
    wrong = os.urandom(32)
    async with raw_socket(harness) as ws:
        await ws.recv()
        await ws.send(wire.hello_text("ffffffffffffffff", os.urandom(16), wrong, "x"))
        await drain(ws)
    assert _was_compared(compared, wrong)


async def test_frame_tag_is_compared_in_constant_time(
    harness: Harness, compared: list[tuple[bytes, bytes]]
) -> None:
    device = await harness.add_device()
    link, _ = await harness.connect(device)
    tag = os.urandom(32)
    await link.send_frame(tag + b'{"t":"ack","msg":1}')
    assert await link.wait_closed() == 4403
    assert _was_compared(compared, tag)


async def test_webhook_signature_and_pay_token_are_compared_in_constant_time(
    harness: Harness, compared: list[tuple[bytes, bytes]]
) -> None:
    body = b'{"id":"e1","type":"qr.created","data":{}}'
    headers = harness.mock.signed_headers(body)
    signature = "5a" * 32
    await harness.post_webhook(body, {**headers, "x-mock-signature": signature})
    assert _was_compared(compared, signature.encode())
    await harness.http.post(
        "/mock/pay", json={"reference": "x"}, headers={"authorization": "Bearer a-wrong-token"}
    )
    assert _was_compared(compared, b"Bearer a-wrong-token")
    assert _was_compared(compared, f"Bearer {TEST_PAY_TOKEN}".encode())


async def test_server_proof_is_checked_by_the_device_in_constant_time(
    harness: Harness, compared: list[tuple[bytes, bytes]]
) -> None:
    device = await harness.add_device()
    link = harness.link(device)
    await link.connect()
    assert len(link.k_s) == 32
    assert any(len(a) == 32 and a == b for a, b in compared)  # the accepted welcome proof
    await link.close()


# --- attacks that cross boundaries -------------------------------------------


async def test_forged_sale_paid_cannot_be_injected_through_the_webhook_route(
    harness: Harness,
) -> None:
    """Someone who knows the URL, a device ID and a live sale, but no secret."""
    device = await harness.add_device()
    link, _ = await harness.connect(device)
    sale = await harness.open_sale(link)
    payment = PaymentEvent("mp_forged", sale.gateway_ref, sale.amount, None, device.id)
    body = harness.mock.notification(payment)
    attempts = [
        {},
        {"x-mock-signature": "00" * 32},
        {"x-mock-timestamp": str(harness.clock.now())},
        {"x-mock-timestamp": str(harness.clock.now()), "x-mock-signature": ""},
        {"x-mock-timestamp": str(harness.clock.now()), "x-mock-signature": "00" * 32},
        {"x-mock-timestamp": str(harness.clock.now()), "x-mock-signature": "zz"},
        {"x-mock-timestamp": "0", "x-mock-signature": "00" * 32},
    ]
    for headers in attempts:
        assert (await harness.post_webhook(body, headers)).status_code == 401
    assert await nothing_arrives(link)
    assert (await harness.sale(sale.id)).state == "OPEN"
    assert await harness.count("payments") == 0
    assert await harness.count("outbox") == 0
    await link.close()


async def test_device_cannot_send_server_messages_to_itself_or_pay_its_own_sale(
    harness: Harness,
) -> None:
    """A stolen, opened device with a valid session sends `sale.paid` upstream: ignored."""
    device = await harness.add_device()
    link, _ = await harness.connect(device)
    sale = await harness.open_sale(link)
    forged = {"t": "sale.paid", "msg": 1, "sale": sale.id, "ref": sale.ref, "amount": sale.amount,
              "late": False, "age": 0}  # fmt: skip
    await link.send(forged)
    assert await nothing_arrives(link)
    assert (await harness.sale(sale.id)).state == "OPEN"
    assert await harness.count("payments") == 0
    await link.close()


async def test_one_devices_session_cannot_touch_another_devices_sale(harness: Harness) -> None:
    victim, thief = await harness.add_device(), await harness.add_device()
    victim_link, _ = await harness.connect(victim)
    thief_link, _ = await harness.connect(thief)
    sale = await harness.open_sale(victim_link, ref="00000000000000a1")
    # Same ref from the thief makes the thief's own sale, not the victim's.
    await thief_link.send({"t": "sale.create", "ref": "00000000000000a1", "amount": 100})
    answer = await thief_link.recv()
    assert answer["sale"] != sale.id
    await thief_link.send({"t": "sale.cancel", "sale": sale.id})
    assert await nothing_arrives(thief_link)
    assert (await harness.sale(sale.id)).state == "OPEN"
    await victim_link.close()
    await thief_link.close()


async def test_hello_fields_cannot_smuggle_sql_or_paths(harness: Harness) -> None:
    for device_id in ("' OR 1=1 --    ", "../../etc/passwd", "0123456789abcde\x00"):
        async with raw_socket(harness) as ws:
            await ws.recv()
            hello = {"t": "hello", "v": 1, "id": device_id, "nd": "00" * 16, "proof": "00" * 32,
                     "fw": "x"}  # fmt: skip
            await ws.send(json.dumps(hello))
            assert await drain(ws) == ([], 4400)


# --- the failure limiter -----------------------------------------------------


class _Time:
    def __init__(self) -> None:
        self.now = 1000.0

    def __call__(self) -> float:
        return self.now


def test_limiter_blocks_at_the_limit_and_frees_after_the_window() -> None:
    time = _Time()
    limiter = FailureLimiter(limit=3, window=60, monotonic=time)
    for _ in range(2):
        limiter.record("10.0.0.1")
    assert not limiter.blocked("10.0.0.1")
    limiter.record("10.0.0.1")
    assert limiter.blocked("10.0.0.1")
    assert not limiter.blocked("10.0.0.2")
    time.now += 59
    assert limiter.blocked("10.0.0.1")
    time.now += 2
    assert not limiter.blocked("10.0.0.1")


def test_limiter_window_slides() -> None:
    time = _Time()
    limiter = FailureLimiter(limit=2, window=60, monotonic=time)
    limiter.record("a")
    time.now += 40
    limiter.record("a")
    assert limiter.blocked("a")
    time.now += 30  # the first failure is now older than the window
    assert not limiter.blocked("a")
    limiter.record("a")
    assert limiter.blocked("a")


def test_limiter_memory_is_bounded() -> None:
    """An attacker inventing device IDs cannot grow the table without limit."""
    time = _Time()
    limiter = FailureLimiter(limit=3, window=60, monotonic=time)
    for n in range(MAX_TRACKED_KEYS + 500):
        limiter.record(f"{n:016x}")
    assert len(limiter._failures) <= MAX_TRACKED_KEYS


# --- payer masking -----------------------------------------------------------


@pytest.mark.parametrize(
    ("raw", "masked"),
    [
        ("ramesh.kumar@okaxis", "ra***@okaxis"),
        ("9876543210@ybl", "98***@ybl"),
        ("Ramesh Kumar", "Ra***"),
        ("abc@upi", "a***@upi"),
        ("ab@upi", "***@upi"),
        ("a", "***"),
        ("  ", None),
        ("", None),
        (None, None),
        ("line\nbreak@upi", "li***@upi"),
    ],
)
def test_payer_is_masked(raw: str | None, masked: str | None) -> None:
    assert mask_payer(raw) == masked


def test_masked_payer_fits_the_protocol_field() -> None:
    masked = mask_payer("someone@" + "h" * 200)
    assert masked is not None
    assert len(masked) <= 32
    assert mask_payer("x" * 500) == "xx***"
