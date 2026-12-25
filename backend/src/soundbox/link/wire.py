"""The device-link wire format of docs/protocol.md, with no I/O.

Both ends use this module: the server (`soundbox.link.server`) and the device
simulator (`soundbox.devsim`). The firmware implements the same rules in C and
is checked against the same test vectors.
"""

from __future__ import annotations

import json
import re
from dataclasses import dataclass
from enum import IntEnum
from typing import Any

from soundbox.crypto import TAG_BYTES, constant_time_equal, frame_tag

PATH = "/device/v1"
SUBPROTOCOL = "upisb.v1"
VERSION = 1

MAX_PAYLOAD_BYTES = 4096
MIN_FRAME_BYTES = TAG_BYTES + 2  # a tag and the shortest JSON object, `{}`
MAX_FRAME_BYTES = TAG_BYTES + MAX_PAYLOAD_BYTES
MAX_HANDSHAKE_CHARS = 512
MSG_LIMIT = 2**53  # numbers of reliable messages stay below this (section 6)

AMOUNT_MIN = 100
AMOUNT_MAX = 10_000_000
SALE_ID_MAX_CHARS = 40
UPI_MAX_BYTES = 512
FW_MAX_CHARS = 32
PAYEE_MAX_CHARS = 32
PAYER_MAX_CHARS = 32
OTA_DETAIL_MAX_CHARS = 64

POWER_VALUES = ("default", "1500", "3000")
RESET_VALUES = ("poweron", "software", "watchdog", "brownout", "panic", "other")
REJECT_CODES = ("amount", "busy", "gateway", "disabled", "rate")
CLOSE_REASONS = ("expired", "cancelled", "failed", "unknown")
ALERT_CODES = ("mismatch", "orphan")
LANGUAGES = ("en", "hi", "en+hi")

_HEX = re.compile(r"[0-9a-f]*")


class Close(IntEnum):
    """WebSocket close codes (protocol section 8)."""

    NORMAL = 1000
    GOING_AWAY = 1001
    RESTARTING = 1012
    MALFORMED = 4400
    REFUSED = 4401
    BAD_TAG = 4403
    HANDSHAKE_TIMEOUT = 4408
    REPLACED = 4409
    RATE_LIMITED = 4429


class ProtocolError(Exception):
    """The peer broke the protocol. `code` is the close code to answer with."""

    def __init__(self, code: Close, detail: str) -> None:
        super().__init__(detail)
        self.code = code


def _malformed(detail: str) -> ProtocolError:
    return ProtocolError(Close.MALFORMED, detail)


# --- field checks ------------------------------------------------------------


def is_hex(value: Any, chars: int) -> bool:
    """True for a string of exactly `chars` lowercase hex characters."""
    return isinstance(value, str) and len(value) == chars and _HEX.fullmatch(value) is not None


def is_int(value: Any) -> bool:
    """True for a JSON integer. `true`, `false` and `1.0` are not integers."""
    return type(value) is int


def is_text(value: Any, max_chars: int | None = None) -> bool:
    return isinstance(value, str) and (max_chars is None or len(value) <= max_chars)


def _require(condition: bool, detail: str) -> None:
    if not condition:
        raise _malformed(detail)


# --- JSON payloads -----------------------------------------------------------


def _reject_constant(name: str) -> Any:
    raise ValueError(f"{name} is not JSON")


def parse_object(text: str) -> dict[str, Any]:
    """Parse one JSON object that has a string `t`."""
    try:
        value = json.loads(text, parse_constant=_reject_constant)
    except (ValueError, RecursionError) as exc:
        raise _malformed("not JSON") from exc
    if not isinstance(value, dict) or not isinstance(value.get("t"), str):
        raise _malformed("not a JSON object with a string t")
    return value


def encode(message: dict[str, Any]) -> bytes:
    """Serialise a message compactly. Raises ValueError if it is over 4096 bytes."""
    payload = json.dumps(message, ensure_ascii=False, separators=(",", ":")).encode()
    if len(payload) > MAX_PAYLOAD_BYTES:
        raise ValueError("payload over 4096 bytes")
    return payload


def decode(payload: bytes) -> dict[str, Any]:
    """Parse a payload whose tag has already been accepted."""
    try:
        text = payload.decode("utf-8")
    except UnicodeDecodeError as exc:
        raise _malformed("payload is not UTF-8") from exc
    return parse_object(text)


# --- authenticated frames (section 4) ----------------------------------------


def seal(k_s: bytes, direction: bytes, seq: int, payload: bytes) -> bytes:
    """`tag || payload` for the sender's frame number `seq`."""
    return frame_tag(k_s, direction, seq, payload) + payload


def open_frame(k_s: bytes, direction: bytes, seq: int, frame: bytes) -> bytes:
    """Check size and tag against the receiver's own count. Returns the payload."""
    if len(frame) < MIN_FRAME_BYTES or len(frame) > MAX_FRAME_BYTES:
        raise _malformed("frame size out of range")
    tag, payload = frame[:TAG_BYTES], frame[TAG_BYTES:]
    if not constant_time_equal(tag, frame_tag(k_s, direction, seq, payload)):
        raise ProtocolError(Close.BAD_TAG, "bad tag")
    return payload


# --- handshake (section 3) ---------------------------------------------------


@dataclass(frozen=True, slots=True)
class Hello:
    device_id: str
    nd: bytes
    proof: bytes
    fw: str
    last: int = 0  # the highest `msg` the device has handled; 0 if none or not said


def challenge_text(ns: bytes) -> str:
    return json.dumps({"t": "challenge", "ns": ns.hex()}, separators=(",", ":"))


def hello_text(device_id: str, nd: bytes, proof: bytes, fw: str, last: int = 0) -> str:
    message = {"t": "hello", "v": VERSION, "id": device_id, "nd": nd.hex(), "proof": proof.hex()}
    return json.dumps({**message, "fw": fw, "last": last}, separators=(",", ":"))


def welcome_text(proof: bytes) -> str:
    return json.dumps({"t": "welcome", "proof": proof.hex()}, separators=(",", ":"))


def _handshake_object(text: str, expected: str) -> dict[str, Any]:
    _require(len(text) <= MAX_HANDSHAKE_CHARS, "handshake message too long")
    message = parse_object(text)
    _require(message["t"] == expected, f"expected {expected}")
    return message


def parse_hello(text: str) -> Hello:
    message = _handshake_object(text, "hello")
    _require(is_int(message.get("v")) and message["v"] == VERSION, "unsupported version")
    _require(is_hex(message.get("id"), 16), "bad id")
    _require(is_hex(message.get("nd"), 32), "bad nd")
    _require(is_hex(message.get("proof"), 64), "bad proof")
    fw, last = message.get("fw"), message.get("last", 0)
    # Shown in the operator's terminal, so nothing that a terminal would act on.
    _require(is_text(fw, FW_MAX_CHARS) and fw.isascii() and fw.isprintable(), "bad fw")
    _require(is_int(last) and 0 <= last < MSG_LIMIT, "bad last")
    return Hello(
        device_id=message["id"],
        nd=bytes.fromhex(message["nd"]),
        proof=bytes.fromhex(message["proof"]),
        fw=fw,
        last=last,
    )


def parse_challenge(text: str) -> bytes:
    message = _handshake_object(text, "challenge")
    _require(is_hex(message.get("ns"), 32), "bad ns")
    return bytes.fromhex(message["ns"])


def parse_welcome(text: str) -> bytes:
    message = _handshake_object(text, "welcome")
    _require(is_hex(message.get("proof"), 64), "bad proof")
    return bytes.fromhex(message["proof"])


# --- message field rules (section 5) -----------------------------------------


def _is_amount(value: Any) -> bool:
    return is_int(value) and AMOUNT_MIN <= value <= AMOUNT_MAX


def _is_count(value: Any) -> bool:
    return is_int(value) and value >= 0


def check_device_message(message: dict[str, Any]) -> None:
    """Field rules for device-to-server messages. Unknown types pass (they are ignored)."""
    kind = message["t"]
    if kind == "sale.create":
        _require(is_hex(message.get("ref"), 16), "sale.create: bad ref")
        _require(_is_amount(message.get("amount")), "sale.create: bad amount")
    elif kind == "sale.cancel":
        sale = message.get("sale")
        _require(is_text(sale, SALE_ID_MAX_CHARS) and bool(sale), "sale.cancel: bad sale")
    elif kind == "ack":
        _require(is_int(message.get("msg")) and message["msg"] >= 1, "ack: bad msg")
    elif kind == "status":
        _check_status(message)
    elif kind == "ota.result":
        _require(is_text(message.get("version")), "ota.result: bad version")
        _require(isinstance(message.get("ok"), bool), "ota.result: bad ok")
        _require(is_text(message.get("detail"), OTA_DETAIL_MAX_CHARS), "ota.result: bad detail")


def _check_status(message: dict[str, Any]) -> None:
    _require(_is_count(message.get("up")), "status: bad up")
    _require(is_int(message.get("rssi")), "status: bad rssi")
    _require(_is_count(message.get("heap")), "status: bad heap")
    _require(message.get("power") in POWER_VALUES, "status: bad power")
    _require(message.get("reset") in RESET_VALUES, "status: bad reset")
    _require(is_text(message.get("voice")), "status: bad voice")


def _check_sale_fields(message: dict[str, Any], where: str) -> None:
    sale, upi = message.get("sale"), message.get("upi")
    _require(is_text(sale, SALE_ID_MAX_CHARS) and bool(sale), f"{where}: bad sale")
    _require(is_hex(message.get("ref"), 16), f"{where}: bad ref")
    _require(_is_amount(message.get("amount")), f"{where}: bad amount")
    _require(is_text(upi) and 0 < len(upi.encode()) <= UPI_MAX_BYTES, f"{where}: bad upi")
    _require(_is_count(message.get("ttl")), f"{where}: bad ttl")


def _check_closed_fields(message: dict[str, Any], where: str) -> None:
    sale = message.get("sale")
    _require(is_text(sale, SALE_ID_MAX_CHARS) and bool(sale), f"{where}: bad sale")
    _require(message.get("reason") in CLOSE_REASONS, f"{where}: bad reason")


def _check_ready(message: dict[str, Any]) -> None:
    cfg, sale, closed = message.get("cfg"), message.get("sale"), message.get("closed")
    _require(is_int(message.get("time")), "ready: bad time")
    _require(isinstance(cfg, dict), "ready: bad cfg")
    _require(is_text(cfg.get("payee"), PAYEE_MAX_CHARS), "ready: bad payee")
    _require(_is_amount(cfg.get("min")) and _is_amount(cfg.get("max")), "ready: bad limits")
    _require(_is_count(cfg.get("ttl")), "ready: bad ttl")
    _require(cfg.get("lang") in LANGUAGES, "ready: bad lang")
    _require(isinstance(cfg.get("test", False), bool), "ready: bad test")
    _require(sale is None or isinstance(sale, dict), "ready: bad sale")
    if sale is not None:
        _check_sale_fields(sale, "ready.sale")
    _require(closed is None or isinstance(closed, dict), "ready: bad closed")
    if closed is not None:
        _check_closed_fields(closed, "ready.closed")


def _check_paid(message: dict[str, Any]) -> None:
    sale = message.get("sale")
    _require(is_int(message.get("msg")) and message["msg"] >= 1, "sale.paid: bad msg")
    _require(is_text(sale, SALE_ID_MAX_CHARS) and bool(sale), "sale.paid: bad sale")
    _require(is_hex(message.get("ref"), 16), "sale.paid: bad ref")
    _require(_is_amount(message.get("amount")), "sale.paid: bad amount")
    _require(isinstance(message.get("late"), bool), "sale.paid: bad late")
    _require(_is_count(message.get("age")), "sale.paid: bad age")
    payer = message.get("payer")
    _require(payer is None or is_text(payer, PAYER_MAX_CHARS), "sale.paid: bad payer")


def _check_offer(message: dict[str, Any]) -> None:
    url = message.get("url")
    _require(is_text(message.get("version")), "ota.offer: bad version")
    _require(is_text(url) and url.startswith("https://"), "ota.offer: bad url")
    _require(is_hex(message.get("sha256"), 64), "ota.offer: bad sha256")
    _require(is_int(message.get("size")) and message["size"] > 0, "ota.offer: bad size")


def check_server_message(message: dict[str, Any]) -> None:
    """Field rules for server-to-device messages. Unknown types pass (they are ignored)."""
    kind = message["t"]
    if kind == "ready":
        _check_ready(message)
    elif kind == "sale.qr":
        _check_sale_fields(message, "sale.qr")
    elif kind == "sale.rejected":
        _require(is_hex(message.get("ref"), 16), "sale.rejected: bad ref")
        _require(message.get("code") in REJECT_CODES, "sale.rejected: bad code")
    elif kind == "sale.closed":
        _check_closed_fields(message, "sale.closed")
    elif kind == "sale.paid":
        _check_paid(message)
    elif kind == "alert":
        _require(is_int(message.get("msg")) and message["msg"] >= 1, "alert: bad msg")
        _require(message.get("code") in ALERT_CODES, "alert: bad code")
        _require(is_int(message.get("amount")), "alert: bad amount")
    elif kind == "ota.offer":
        _check_offer(message)
