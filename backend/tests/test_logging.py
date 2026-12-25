"""Logs are structured and never carry secrets, keys, proofs, tags or full payer addresses."""

from __future__ import annotations

import io
import json
import logging
import os
from collections.abc import Iterator

import pytest

from conftest import (
    TEST_MASTER_KEY,
    TEST_PAY_TOKEN,
    TEST_WEBHOOK_SECRET,
    Harness,
    drain,
    raw_socket,
    read_until,
)
from soundbox import crypto, log
from soundbox.gateways import mock as mock_gateway
from soundbox.gateways.base import PaymentEvent
from soundbox.link import wire

PAYER = "ramesh.kumar@okaxis"


@pytest.fixture
def json_logs() -> Iterator[io.StringIO]:
    """Everything the process logs, configured as in production but at the DEBUG level."""
    stream = io.StringIO()
    root = logging.getLogger()
    library_loggers = [logging.getLogger(name) for name in (*log._WIRE_LOGGERS, "httpx")]
    before = (root.handlers[:], root.level, [logger.level for logger in library_loggers])
    log.configure("DEBUG", stream)
    yield stream
    root.handlers[:], root.level = before[0], before[1]
    for logger, level in zip(library_loggers, before[2], strict=True):
        logger.setLevel(level)


def test_every_line_is_one_json_object_with_the_event_and_its_fields(
    json_logs: io.StringIO,
) -> None:
    log.info(logging.getLogger("soundbox.test"), "sale.open", device="00aa", upi_bytes=136)
    (line,) = json_logs.getvalue().splitlines()
    entry = json.loads(line)
    assert entry["event"] == "sale.open"
    assert entry["level"] == "info"
    assert entry["logger"] == "soundbox.test"
    assert (entry["device"], entry["upi_bytes"]) == ("00aa", 136)
    assert entry["ts"].endswith("Z")


@pytest.mark.parametrize(
    "field",
    [
        "key",
        "k_dev_key",
        "master_key",
        "secret",
        "webhook_secret",
        "proof",
        "tag",
        "signature",
        "token",
        "pay_token",
        "password",
        "payer",
        "authorization",
        "API-Key",
    ],
)
def test_fields_with_sensitive_names_are_redacted(field: str, json_logs: io.StringIO) -> None:
    log.warning(logging.getLogger("soundbox.test"), "oops", **{field: "do-not-print-me"})
    line = json_logs.getvalue()
    assert "do-not-print-me" not in line
    assert json.loads(line)[field] == log.REDACTED


def test_ordinary_field_names_are_not_redacted() -> None:
    fields = {"device": "00aa", "sale": "s_1", "stage": "x", "payment": "mp_1", "keyboard": 1}
    assert log.scrub(fields) == fields


def test_exceptions_are_logged_as_json(json_logs: io.StringIO) -> None:
    try:
        raise ValueError("broken")
    except ValueError:
        logging.getLogger("soundbox.test").exception("task.failed")
    entry = json.loads(json_logs.getvalue())
    assert entry["event"] == "task.failed"
    assert "ValueError: broken" in entry["exception"]


async def test_a_whole_session_logs_no_secret_material(
    harness: Harness, json_logs: io.StringIO
) -> None:
    """Handshakes (good and bad), frames (good and bad), webhooks (good and bad), a payment."""
    device = await harness.add_device()
    secrets: list[str] = [
        device.key.hex(),
        TEST_MASTER_KEY.hex(),
        TEST_MASTER_KEY.decode(),
        TEST_WEBHOOK_SECRET,
        TEST_PAY_TOKEN,
        PAYER,
        "ramesh",
    ]

    # A handshake done by hand, so that every value on the wire is known to the test.
    async with raw_socket(harness) as ws:
        ns = bytes.fromhex(json.loads(await ws.recv())["ns"])
        nd = os.urandom(16)
        ctx = crypto.handshake_context(device.id, ns, nd)
        proof = crypto.device_proof(device.key, ctx)
        k_s = crypto.session_key(device.key, ctx)
        await ws.send(wire.hello_text(device.id, nd, proof, "1.0.0"))
        welcome = json.loads(await ws.recv())
        secrets += [proof.hex(), welcome["proof"], k_s.hex(), ns.hex(), nd.hex()]
        # One good frame and one with a bad tag.
        good = wire.seal(k_s, crypto.DIR_DEVICE, 0, wire.encode({"t": "ack", "msg": 1}))
        bad = os.urandom(32) + b'{"t":"sale.create","ref":"00112233aabbccdd","amount":12550}'
        secrets += [good[:32].hex(), bad[:32].hex()]
        await ws.send(good)
        await ws.send(bad)
        _, code = await drain(ws)
        assert code == 4403

    # A refused handshake.
    wrong_proof = os.urandom(32)
    secrets.append(wrong_proof.hex())
    async with raw_socket(harness) as ws:
        await ws.recv()
        await ws.send(wire.hello_text(device.id, os.urandom(16), wrong_proof, "1.0.0"))
        assert (await drain(ws))[1] == 4401

    # A sale, a webhook with a bad signature, then the real payment.
    link, _ = await harness.connect(device)
    sale = await harness.open_sale(link)
    payment = PaymentEvent("mp_log_1", sale.gateway_ref, sale.amount, PAYER, device.id)
    body = harness.mock.notification(payment)
    good_headers = harness.mock.signed_headers(body)
    bad_headers = {**good_headers, mock_gateway.SIGNATURE_HEADER: "ab" * 32}
    secrets += [good_headers[mock_gateway.SIGNATURE_HEADER], "ab" * 32, link.k_s.hex()]
    assert (await harness.post_webhook(body, bad_headers)).status_code == 401
    assert (await harness.post_webhook(body, good_headers)).status_code == 200
    await read_until(link, "sale.paid")
    wrong_token = {"authorization": "Bearer guessed-token-value"}
    await harness.http.post("/mock/pay", json={"reference": "x"}, headers=wrong_token)
    secrets.append("guessed-token-value")
    await link.close()

    output = json_logs.getvalue()
    events = [json.loads(line)["event"] for line in output.splitlines()]
    # The session really was logged ...
    for expected in ("link.connected", "link.refused", "link.protocol_error", "sale.open",
                     "webhook.rejected", "payment.sale"):  # fmt: skip
        assert expected in events
    # ... and none of the secret material is in it.
    for secret in secrets:
        assert secret not in output
    assert sale.upi is not None
    assert sale.upi not in output  # the QR string itself is not logged either, only its length


async def test_refusal_reason_is_logged_for_the_operator_only(
    harness: Harness, json_logs: io.StringIO
) -> None:
    """The three refusals look the same to the client; the log tells the operator which it was."""
    device = await harness.add_device()
    async with raw_socket(harness) as ws:
        await ws.recv()
        await ws.send(wire.hello_text("ffffffffffffffff", os.urandom(16), os.urandom(32), "x"))
        received, code = await drain(ws)
    assert (received, code) == ([], 4401)
    async with raw_socket(harness) as ws:
        await ws.recv()
        await ws.send(wire.hello_text(device.id, os.urandom(16), os.urandom(32), "x"))
        await drain(ws)
    reasons = [
        entry["reason"]
        for entry in map(json.loads, json_logs.getvalue().splitlines())
        if entry["event"] == "link.refused"
    ]
    assert reasons == ["unknown device", "wrong proof"]
