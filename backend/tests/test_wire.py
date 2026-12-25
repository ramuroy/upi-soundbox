"""The wire format rules of docs/protocol.md sections 3 to 5, without a network."""

from __future__ import annotations

import json
import os
from typing import Any

import pytest

from soundbox import crypto
from soundbox.link import wire
from soundbox.link.wire import Close, ProtocolError

K_S = bytes(range(32))
HELLO: dict[str, Any] = {
    "t": "hello",
    "v": 1,
    "id": "0123456789abcdef",
    "nd": "d0" * 16,
    "proof": "ab" * 32,
    "fw": "1.0.0",
}


def _code(call: Any, *args: Any) -> Close:
    with pytest.raises(ProtocolError) as caught:
        call(*args)
    return caught.value.code


# --- frames ------------------------------------------------------------------


def test_frame_round_trip() -> None:
    payload = wire.encode({"t": "ack", "msg": 3})
    frame = wire.seal(K_S, crypto.DIR_DEVICE, 5, payload)
    assert wire.open_frame(K_S, crypto.DIR_DEVICE, 5, frame) == payload


@pytest.mark.parametrize("size", [0, 1, 32, 33])
def test_short_frame_is_malformed(size: int) -> None:
    assert _code(wire.open_frame, K_S, crypto.DIR_DEVICE, 0, os.urandom(size)) == Close.MALFORMED


def test_shortest_legal_frame_is_34_bytes() -> None:
    frame = wire.seal(K_S, crypto.DIR_DEVICE, 0, b"{}")
    assert len(frame) == 34
    assert wire.open_frame(K_S, crypto.DIR_DEVICE, 0, frame) == b"{}"


def test_payload_of_4096_bytes_is_the_limit() -> None:
    at_limit = b"{" + b" " * 4094 + b"}"
    frame = wire.seal(K_S, crypto.DIR_DEVICE, 0, at_limit)
    assert wire.open_frame(K_S, crypto.DIR_DEVICE, 0, frame) == at_limit
    over = wire.seal(K_S, crypto.DIR_DEVICE, 0, at_limit + b" ")
    assert _code(wire.open_frame, K_S, crypto.DIR_DEVICE, 0, over) == Close.MALFORMED


def test_oversize_is_refused_before_the_tag_is_looked_at() -> None:
    """Size is rule 1 and the tag is rule 2: a huge frame with a bad tag is 4400, not 4403."""
    assert (
        _code(wire.open_frame, K_S, crypto.DIR_DEVICE, 0, os.urandom(32 + 4097)) == Close.MALFORMED
    )


def test_wrong_counter_direction_or_key_is_a_bad_tag() -> None:
    frame = wire.seal(K_S, crypto.DIR_DEVICE, 1, b'{"t":"x"}')
    assert _code(wire.open_frame, K_S, crypto.DIR_DEVICE, 0, frame) == Close.BAD_TAG
    assert _code(wire.open_frame, K_S, crypto.DIR_DEVICE, 2, frame) == Close.BAD_TAG
    assert _code(wire.open_frame, K_S, crypto.DIR_SERVER, 1, frame) == Close.BAD_TAG
    assert _code(wire.open_frame, os.urandom(32), crypto.DIR_DEVICE, 1, frame) == Close.BAD_TAG


@pytest.mark.parametrize("position", [0, 31, 32, 40])
def test_any_changed_byte_is_a_bad_tag(position: int) -> None:
    frame = bytearray(wire.seal(K_S, crypto.DIR_DEVICE, 0, b'{"t":"ack","msg":1}'))
    frame[position] ^= 0x01
    assert _code(wire.open_frame, K_S, crypto.DIR_DEVICE, 0, bytes(frame)) == Close.BAD_TAG


def test_encode_refuses_an_oversize_message() -> None:
    with pytest.raises(ValueError, match="4096"):
        wire.encode({"t": "x", "pad": "a" * 4096})


# --- payloads ----------------------------------------------------------------


@pytest.mark.parametrize(
    "payload",
    [
        b"",
        b"not json",
        b"[]",
        b"null",
        b'"sale.create"',
        b"{}",
        b'{"t":1}',
        b'{"t":null}',
        b'{"t":"ack","msg":NaN}',
        b'{"t":"ack","msg":Infinity}',
        b'{"t":"ack"} trailing',
        b"\xff\xfe{}",
        b"[" * 100_000,
    ],
)
def test_payload_that_is_not_an_object_with_string_t(payload: bytes) -> None:
    assert _code(wire.decode, payload) == Close.MALFORMED


def test_unknown_type_and_unknown_fields_pass() -> None:
    wire.check_device_message({"t": "future.message", "anything": [1, 2]})
    wire.check_server_message({"t": "future.message"})
    wire.check_device_message({"t": "ack", "msg": 1, "extra": True})


@pytest.mark.parametrize(
    "message",
    [
        {"t": "sale.create", "ref": "00112233aabbccdd", "amount": 100},
        {"t": "sale.create", "ref": "00112233aabbccdd", "amount": 10_000_000},
        {"t": "sale.cancel", "sale": "s_01JG0000000000000000000000"},
        {"t": "ack", "msg": 1},
        {
            "t": "status",
            "up": 0,
            "rssi": -70,
            "heap": 1000,
            "power": "1500",
            "reset": "watchdog",
            "voice": "v1",
        },
        {"t": "ota.result", "version": "1.2.3", "ok": False, "detail": "hash mismatch"},
    ],
)
def test_valid_device_messages(message: dict[str, Any]) -> None:
    wire.check_device_message(message)


@pytest.mark.parametrize(
    "message",
    [
        {"t": "sale.create", "ref": "00112233aabbccdd"},
        {"t": "sale.create", "amount": 12550},
        {"t": "sale.create", "ref": "00112233aabbccdd", "amount": 99},
        {"t": "sale.create", "ref": "00112233aabbccdd", "amount": 10_000_001},
        {"t": "sale.create", "ref": "00112233aabbccdd", "amount": 0},
        {"t": "sale.create", "ref": "00112233aabbccdd", "amount": -12550},
        {"t": "sale.create", "ref": "00112233aabbccdd", "amount": 125.5},
        {"t": "sale.create", "ref": "00112233aabbccdd", "amount": 12550.0},
        {"t": "sale.create", "ref": "00112233aabbccdd", "amount": "12550"},
        {"t": "sale.create", "ref": "00112233aabbccdd", "amount": True},
        {"t": "sale.create", "ref": "00112233aabbccdd", "amount": None},
        {"t": "sale.create", "ref": "00112233AABBCCDD", "amount": 12550},
        {"t": "sale.create", "ref": "00112233aabbccd", "amount": 12550},
        {"t": "sale.create", "ref": "00112233aabbccdde", "amount": 12550},
        {"t": "sale.create", "ref": "00112233aabbccdg", "amount": 12550},
        {"t": "sale.create", "ref": "00112233aabbccd\n", "amount": 12550},
        {"t": "sale.create", "ref": 1234567890123456, "amount": 12550},
        {"t": "sale.cancel"},
        {"t": "sale.cancel", "sale": ""},
        {"t": "sale.cancel", "sale": "s" * 41},
        {"t": "sale.cancel", "sale": 7},
        {"t": "ack"},
        {"t": "ack", "msg": 0},
        {"t": "ack", "msg": -1},
        {"t": "ack", "msg": "1"},
        {"t": "ack", "msg": 1.0},
        {"t": "ack", "msg": True},
        {"t": "status", "up": 1},
        {
            "t": "status",
            "up": 1,
            "rssi": -70,
            "heap": 1,
            "power": "2000",
            "reset": "poweron",
            "voice": "v",
        },
        {
            "t": "status",
            "up": 1,
            "rssi": -70,
            "heap": 1,
            "power": "default",
            "reset": "cosmic-ray",
            "voice": "v",
        },
        {"t": "ota.result", "version": "1", "ok": 1, "detail": ""},
        {"t": "ota.result", "version": "1", "ok": True, "detail": "x" * 65},
    ],
)
def test_device_messages_that_break_the_field_rules(message: dict[str, Any]) -> None:
    assert _code(wire.check_device_message, message) == Close.MALFORMED


def _ready(**changes: Any) -> dict[str, Any]:
    cfg = {"payee": "Test Kirana", "min": 100, "max": 10_000_000, "ttl": 300, "lang": "en"}
    return {"t": "ready", "time": 1_800_000_000, "cfg": cfg, "sale": None, **changes}


PAID: dict[str, Any] = {
    "t": "sale.paid",
    "msg": 7,
    "sale": "s_01JG0000000000000000000000",
    "ref": "00112233aabbccdd",
    "amount": 12550,
    "late": False,
    "age": 1,
}
QR: dict[str, Any] = {
    "t": "sale.qr",
    "ref": "00112233aabbccdd",
    "sale": "s_01JG0000000000000000000000",
    "amount": 12550,
    "upi": "upi://pay?pa=mock@upisb.invalid&am=125.50",
    "ttl": 300,
}


@pytest.mark.parametrize(
    "message",
    [
        _ready(),
        _ready(sale={k: v for k, v in QR.items() if k != "t"}),
        QR,
        {"t": "sale.rejected", "ref": "00112233aabbccdd", "code": "busy"},
        {"t": "sale.closed", "sale": "s_1", "reason": "expired"},
        PAID,
        {**PAID, "payer": "ra***@okaxis"},
        {"t": "alert", "msg": 2, "code": "mismatch", "amount": 100},
        {
            "t": "ota.offer",
            "version": "2",
            "url": "https://x.test/fw",
            "sha256": "a" * 64,
            "size": 9,
        },
    ],
)
def test_valid_server_messages(message: dict[str, Any]) -> None:
    wire.check_server_message(message)


@pytest.mark.parametrize(
    "message",
    [
        _ready(time="now"),
        _ready(cfg=None),
        _ready(cfg={"payee": "x" * 33, "min": 100, "max": 200, "ttl": 300, "lang": "en"}),
        _ready(cfg={"payee": "x", "min": 100, "max": 200, "ttl": 300, "lang": "fr"}),
        _ready(sale="s_1"),
        _ready(sale={"sale": "s_1"}),
        {**QR, "amount": "12550"},
        {**QR, "upi": ""},
        {**QR, "upi": "u" * 513},
        {**QR, "sale": "s" * 41},
        {**QR, "ttl": -1},
        {"t": "sale.rejected", "ref": "00112233aabbccdd", "code": "because"},
        {"t": "sale.closed", "sale": "s_1", "reason": "paid"},
        {**PAID, "msg": 0},
        {**PAID, "late": 0},
        {**PAID, "amount": 12550.0},
        {**PAID, "age": -5},
        {**PAID, "payer": "p" * 33},
        {"t": "alert", "msg": 2, "code": "paid", "amount": 100},
        {
            "t": "ota.offer",
            "version": "2",
            "url": "http://x.test/fw",
            "sha256": "a" * 64,
            "size": 9,
        },
        {
            "t": "ota.offer",
            "version": "2",
            "url": "https://x.test/fw",
            "sha256": "A" * 64,
            "size": 9,
        },
    ],
)
def test_server_messages_that_break_the_field_rules(message: dict[str, Any]) -> None:
    assert _code(wire.check_server_message, message) == Close.MALFORMED


def test_upi_limit_is_counted_in_bytes_not_characters() -> None:
    wire.check_server_message({**QR, "upi": "u" * 512})
    multibyte = "upi://pay?pn=" + "क" * 170  # 13 + 510 bytes
    assert len(multibyte) < 512 < len(multibyte.encode())
    assert _code(wire.check_server_message, {**QR, "upi": multibyte}) == Close.MALFORMED


# --- handshake messages ------------------------------------------------------


def test_hello_parses() -> None:
    hello = wire.parse_hello(json.dumps(HELLO))
    assert (hello.device_id, hello.fw) == ("0123456789abcdef", "1.0.0")
    assert len(hello.nd) == 16
    assert len(hello.proof) == 32


@pytest.mark.parametrize(
    "change",
    [
        {"t": "welcome"},
        {"v": 2},
        {"v": "1"},
        {"v": 1.0},
        {"v": True},
        {"v": None},
        {"id": "0123456789ABCDEF"},
        {"id": "0123456789abcde"},
        {"id": "0123456789abcdef0"},
        {"id": "0123456789abcdeg"},
        {"id": None},
        {"nd": "d0" * 15},
        {"nd": "d0" * 17},
        {"nd": "D0" * 16},
        {"proof": "ab" * 31},
        {"proof": "AB" * 32},
        {"proof": "zz" * 32},
        {"proof": ["ab"] * 32},
        {"fw": "f" * 33},
        {"fw": 1},
        {"fw": None},
    ],
)
def test_malformed_hello(change: dict[str, Any]) -> None:
    assert _code(wire.parse_hello, json.dumps({**HELLO, **change})) == Close.MALFORMED


@pytest.mark.parametrize("missing", ["v", "id", "nd", "proof", "fw"])
def test_hello_with_a_field_missing(missing: str) -> None:
    hello = {k: v for k, v in HELLO.items() if k != missing}
    assert _code(wire.parse_hello, json.dumps(hello)) == Close.MALFORMED


def test_hello_that_is_too_long_or_not_json() -> None:
    assert _code(wire.parse_hello, json.dumps({**HELLO, "pad": "x" * 600})) == Close.MALFORMED
    assert _code(wire.parse_hello, "hello") == Close.MALFORMED
    assert _code(wire.parse_hello, "[]") == Close.MALFORMED


@pytest.mark.parametrize("ns", ["a0" * 15, "a0" * 17, "A0" * 16, "zz" * 16, "", None, 5])
def test_device_rejects_a_challenge_whose_ns_is_not_32_hex(ns: Any) -> None:
    text = json.dumps({"t": "challenge", "ns": ns})
    assert _code(wire.parse_challenge, text) == Close.MALFORMED


def test_challenge_and_welcome_round_trip() -> None:
    ns, proof = os.urandom(16), os.urandom(32)
    assert wire.parse_challenge(wire.challenge_text(ns)) == ns
    assert wire.parse_welcome(wire.welcome_text(proof)) == proof
    assert _code(wire.parse_welcome, wire.challenge_text(ns)) == Close.MALFORMED
