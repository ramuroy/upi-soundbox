"""diff_wire.py - the same bytes into the C and into the Python side of the link.

The C code (components/link, as a shared library with the plain functions of
wire_lib.c) is the device. The Python code (backend/src/soundbox/link/wire.py)
is what the server uses, and the device simulator too. Docs/protocol.md is the
judge.

Four kinds of case:

  payload  a server message as the device gets it once the tag was accepted.
           Taken or refused alike? The same values in every field?
  frame    a whole binary frame with a tag, for any frame number: the same
           close code, or accepted on both sides?
  text     the handshake texts "challenge" and "welcome"
  device   the other way: what the C code sends must be accepted by the Python
           code, with the values that went in

A third, strict reading of the rules in this file (`strict_rules`) says which
rule a message breaks. So every difference between the two sides gets a name.
A difference without a name, or a verdict of the C code that the strict reading
does not predict, is printed as UNEXPLAINED and the program ends with 1.

The cases depend only on --seed. Run it with the backend's Python:

  python diff_wire.py --lib build/libwire.so --seed 1 --seconds 1200
  python diff_wire.py --lib build/libwire.so --payload 7b7d
"""

from __future__ import annotations

import argparse
import ctypes
import json
import random
import resource
import sys
import time
from collections import Counter
from typing import Any

from soundbox import crypto
from soundbox.link import wire

K_DEV = bytes(range(32))
DEVICE_ID = "0123456789abcdef"
HARD_MAX = 99_999_999_999
SAFE_INT = 2**53 - 1
U32 = 2**32 - 1
KNOWN_TYPES = (
    "ready", "sale.qr", "sale.rejected", "sale.closed", "sale.paid", "alert", "ota.offer",
)  # fmt: skip


# --- the C side ---------------------------------------------------------------


class Device:
    """The C link code, called with bytes."""

    def __init__(self, path: str) -> None:
        self.lib = ctypes.CDLL(path)
        for name in ("wire_messages", "wire_mutate", "wire_hello", "wire_send"):
            getattr(self.lib, name).restype = ctypes.c_size_t
        self.story = ctypes.create_string_buffer(2400)
        self.buf = ctypes.create_string_buffer(16384)
        self.lib.wire_start()
        k_s, ns, nd = (ctypes.create_string_buffer(n) for n in (32, 16, 16))
        self.lib.wire_secrets(k_s, ns, nd)
        self.k_s, self.ns, self.nd = k_s.raw, ns.raw, nd.raw

    def messages(self, table: int) -> list[str]:
        found = []
        while self.lib.wire_messages(table, ctypes.c_size_t(len(found)), self.buf, 16384):
            found.append(self.buf.value.decode())
        return found

    def mutate(self, seed: int, data: bytes, cap: int, as_json: bool) -> bytes:
        ctypes.memmove(self.buf, data, len(data))
        n = self.lib.wire_mutate(
            ctypes.c_uint64(seed), self.buf, ctypes.c_size_t(len(data)), ctypes.c_size_t(cap),
            int(as_json),
        )  # fmt: skip
        return self.buf.raw[:n]

    def payload(self, data: bytes) -> tuple[int, bytes]:
        verdict = self.lib.wire_payload(data, ctypes.c_size_t(len(data)), self.story, 2400)
        return verdict, self.story.value

    def challenge(self, text: bytes) -> int:
        return self.lib.wire_challenge(text, ctypes.c_size_t(len(text)))

    def welcome(self, text: bytes) -> tuple[int, bool]:
        flag = ctypes.c_int(0)
        verdict = self.lib.wire_welcome(text, ctypes.c_size_t(len(text)), ctypes.byref(flag))
        return verdict, bool(flag.value)

    def frame(self, seq: int, data: bytes) -> int:
        return self.lib.wire_frame(ctypes.c_uint64(seq), data, ctypes.c_size_t(len(data)))

    def hello(self, fw: bytes) -> bytes:
        n = self.lib.wire_hello(fw, self.buf, 16384)
        return self.buf.raw[:n]

    def send(self, kind: int, seq: int, a: bytes, b: bytes, n: int, m: int) -> bytes:
        size = self.lib.wire_send(
            kind, ctypes.c_uint64(seq), a, b, ctypes.c_uint64(n), ctypes.c_int64(m), self.buf,
            ctypes.c_size_t(16384),
        )  # fmt: skip
        return self.buf.raw[:size]


# --- the Python side ----------------------------------------------------------


def _sale_story(s: dict[str, Any]) -> str:
    upi = s["upi"]
    size = len(upi.encode("utf-8", "surrogatepass"))
    return f"{s['sale']}|{s['ref']}|{s['amount']}|{upi}|{size}|{s['ttl']}"


def story(m: dict[str, Any]) -> bytes:
    """The same line of text that msg_story() in messages.c makes."""
    t = m["t"]
    if t == "ready":
        cfg, sale = m["cfg"], m.get("sale")
        lang = wire.LANGUAGES.index(cfg["lang"])
        text = (
            f"ready|{m['time']}|{cfg['payee']}|{cfg['min']}|{cfg['max']}|{cfg['ttl']}|{lang}|"
            f"{_sale_story(sale) if sale is not None else ''}"
        )
    elif t == "sale.qr":
        text = f"sale.qr|{_sale_story(m)}"
    elif t == "sale.rejected":
        text = f"sale.rejected|{m['ref']}|{wire.REJECT_CODES.index(m['code'])}"
    elif t == "sale.closed":
        text = f"sale.closed|{m['sale']}|{wire.CLOSE_REASONS.index(m['reason'])}"
    elif t == "sale.paid":
        payer = m.get("payer")
        text = (
            f"sale.paid|{m['msg']}|{m['sale']}|{m['ref']}|{m['amount']}|{int(m['late'])}|"
            f"{m['age']}|{payer if payer is not None else ''}"
        )
    elif t == "alert":
        text = f"alert|{m['msg']}|{wire.ALERT_CODES.index(m['code'])}|{m['amount']}"
    else:
        text = f"ota.offer|{m['version']}|{m['url']}|{m['sha256']}|{m['size']}"
    return text.encode("utf-8", "surrogatepass")


def python_payload(data: bytes) -> tuple[Any, bytes, str]:
    """(verdict, story, reason): 1 taken, 0 ignored, a close code, or the name of
    an exception that is not a ProtocolError."""
    try:
        m = wire.decode(data)
        wire.check_server_message(m)
    except wire.ProtocolError as exc:
        return int(exc.code), b"", str(exc)
    except Exception as exc:  # the thing we look for
        return type(exc).__name__, b"", repr(exc)
    if m["t"] not in KNOWN_TYPES:
        return 0, b"", ""
    return 1, story(m), ""


# --- a strict reading of the rules --------------------------------------------


class Int(int):
    """An integer that remembers how it was written."""

    text = ""


def _int(text: str) -> Int:
    n = Int(text)
    n.text = text
    return n


class Rules:
    """Which rules of the C side a payload breaks. Names are the report's keys."""

    def __init__(self) -> None:
        self.broken: set[str] = set()

    def _pairs(self, pairs: list[tuple[str, Any]]) -> dict[str, Any]:
        if len({k for k, _ in pairs}) != len(pairs):
            self.broken.add("a name twice in one object")
        return dict(pairs)

    def _depth(self, v: Any, level: int) -> None:
        stack = [(v, level)]
        while stack:
            v, level = stack.pop()
            if isinstance(v, dict | list):
                if level > 8:
                    self.broken.add("nesting deeper than 8")
                items = v if isinstance(v, list) else [*v.values(), *v.keys()]
                stack.extend((x, level + 1) for x in items)
            elif isinstance(v, str) and any(0xD800 <= ord(c) <= 0xDFFF for c in v):
                self.broken.add("half a surrogate pair")

    def uint(self, o: dict[str, Any], key: str, low: int, high: int, what: str) -> None:
        v = o.get(key)
        if not isinstance(v, Int):
            self.broken.add("wrong type or missing field")
        elif v < 0 and what != "number":
            self.broken.add(f"{what}: negative")
        elif v < 0 or v.text.startswith("-"):
            self.broken.add("a minus sign in front of a number")
        elif v > high:
            self.broken.add(f"{what} above {high}")
        elif v < low:
            self.broken.add(f"{what} below {low}")

    def string(self, o: dict[str, Any], key: str, chars: int, size: int, empty: bool) -> None:
        v = o.get(key)
        if not isinstance(v, str):
            self.broken.add("wrong type or missing field")
            return
        raw = len(v.encode("utf-8", "surrogatepass"))
        if "\0" in v and len(v) <= chars and raw <= size:
            self.broken.add("U+0000 in a string")
        elif len(v) > chars or raw > size:
            self.broken.add(f"{key} longer than {chars} characters or {size} bytes")
        elif not empty and not v:
            self.broken.add(f"{key} empty")

    def hexa(self, o: dict[str, Any], key: str, n: int) -> None:
        if not wire.is_hex(o.get(key), n):
            self.broken.add("wrong type or missing field")

    def word(self, o: dict[str, Any], key: str, words: tuple[str, ...]) -> None:
        if o.get(key) not in words:
            self.broken.add("wrong type or missing field")

    def sale(self, o: dict[str, Any]) -> None:
        self.string(o, "sale", 40, 160, False)
        self.hexa(o, "ref", 16)
        self.uint(o, "amount", 1, HARD_MAX, "amount")
        self.string(o, "upi", 512, 512, False)
        self.uint(o, "ttl", 0, U32, "ttl")
        upi = o.get("upi")
        if isinstance(upi, str) and upi and not upi.startswith("upi://"):
            self.broken.add("upi without upi://")

    def message(self, o: dict[str, Any]) -> None:
        t = o["t"]
        if t == "ready":
            self.uint(o, "time", 0, SAFE_INT, "time")
            cfg = o.get("cfg")
            if not isinstance(cfg, dict):
                self.broken.add("wrong type or missing field")
                return
            self.string(cfg, "payee", 32, 128, True)
            self.uint(cfg, "min", 1, HARD_MAX, "amount")
            self.uint(cfg, "max", 1, HARD_MAX, "amount")
            self.uint(cfg, "ttl", 0, U32, "ttl")
            self.word(cfg, "lang", wire.LANGUAGES)
            low, high = cfg.get("min"), cfg.get("max")
            if isinstance(low, Int) and isinstance(high, Int) and low > high:
                self.broken.add("min above max")
            if "sale" not in o:
                self.broken.add("ready without the field sale")
            elif o["sale"] is not None:
                if isinstance(o["sale"], dict):
                    self.sale(o["sale"])
                else:
                    self.broken.add("wrong type or missing field")
        elif t == "sale.qr":
            self.sale(o)
        elif t == "sale.rejected":
            self.hexa(o, "ref", 16)
            self.word(o, "code", wire.REJECT_CODES)
        elif t == "sale.closed":
            self.string(o, "sale", 40, 160, False)
            self.word(o, "reason", wire.CLOSE_REASONS)
        elif t == "sale.paid":
            self.uint(o, "msg", 0, SAFE_INT, "msg")
            self.string(o, "sale", 40, 160, False)
            self.hexa(o, "ref", 16)
            self.uint(o, "amount", 1, HARD_MAX, "amount")
            if not isinstance(o.get("late"), bool):
                self.broken.add("wrong type or missing field")
            self.uint(o, "age", 0, U32, "age")
            if o.get("payer") is not None:
                self.string(o, "payer", 32, 128, True)
        elif t == "alert":
            self.uint(o, "msg", 0, SAFE_INT, "msg")
            self.word(o, "code", wire.ALERT_CODES)
            self.uint(o, "amount", 0, HARD_MAX, "alert amount")
        elif t == "ota.offer":
            self.string(o, "version", 32, 128, False)
            self.string(o, "url", 512, 512, False)
            url = o.get("url")
            if isinstance(url, str) and url and (not url.startswith("https://") or len(url) < 9):
                self.broken.add("url without https:// and a host")
            self.hexa(o, "sha256", 64)
            self.uint(o, "size", 1, U32, "size")


def _no_constant(name: str) -> Any:
    raise ValueError(name)


def strict_rules(data: bytes) -> tuple[int, set[str]]:
    """(verdict the C side must give, the rules that are broken)."""
    rules = Rules()
    try:
        o = json.loads(
            data.decode(), parse_int=_int, parse_constant=_no_constant,
            object_pairs_hook=rules._pairs,
        )  # fmt: skip
    except (ValueError, RecursionError):
        return 4400, {"not JSON"}
    if not isinstance(o, dict) or not isinstance(o.get("t"), str):
        return 4400, {"no object with a string t"}
    rules._depth(o, 1)
    known = o["t"] in KNOWN_TYPES
    if known:
        rules.message(o)
    return (4400 if rules.broken else int(known)), rules.broken


# --- making messages ----------------------------------------------------------

NUMBERS = [
    "0", "1", "-1", "-0", "99", "100", "101", "10000000", "10000001", "4294967295", "4294967296",
    "99999999999", "99999999999.0", "100000000000", "9007199254740991", "9007199254740992",
    "9223372036854775807", "9223372036854775808", "18446744073709551615", "18446744073709551616",
    "1" + "0" * 40, "1.0", "1e2", "1E+2", "0.5", "01", "1.", ".5", "+1", "0x10", "NaN", "Infinity",
    "-Infinity", "600", "601",
]  # fmt: skip
STRINGS = [
    "", "a", "a" * 32, "a" * 33, "a" * 40, "a" * 41, "\u20b9" * 32, "\u20b9" * 33, "\u20b9" * 40,
    "\U0001f600" * 32, "\U0001f600" * 40, "\U0001f600" * 41, "upi://", "upi://pay?pa=a@b", "UPI://pay",
    "upi://" + "x" * 506, "upi://" + "x" * 507, "upi://" + "\u20b9" * 168, "upi://" + "\u20b9" * 169,
    "https://", "https://a", "http://a", "https://" + "a" * 504, "https://" + "a" * 505, "HTTPS://a",
    "0123456789abcdef", "0123456789ABCDEF", "0" * 15, "0" * 17, "0" * 64, "expired", "failed", "en",
    "en+hi", "EN", "busy", "rate", "orphan", "mismatch", "\x7f", "\u0085", "\u2028", "\ufeff",
    "\uffff", " ", "\t",
]  # fmt: skip
RAW = [
    '"\\u0000"', '"a\\u0000b"', '"\\ud800"', '"\\udc00\\ud800"', '"upi://\\ud83d"', '"\\ud83d\\ude00"',
    '"\\u20b9"', '"\\/\\b\\f\\n\\r\\t\\"\\\\"', '"\\x41"', '"\\u12"', '"\t"', '"a', "null", "true", "false",
    "{}", "[]", "[1,2]", '{"a":1}', "tru", "", "[[[[[[1]]]]]]", "[[[[[[[1]]]]]]]", "[[[[[[[[1]]]]]]]]",
    '{"a":1,"a":2}', '{"a":1,"\\u0061":2}', "[1,]", '"\\u0030123456789abcdef"',
]  # fmt: skip
NAMES = ["t", "x", "msg", "sale", "ref", "amount", "\u20b9", "", "\\u0074", "\\ud800", "\\u0000", "T"]


def pairs_of(text: str) -> list[list[Any]]:
    """An object as a list of [name, value], each value as written; objects as lists."""

    def convert(v: Any) -> Any:
        if isinstance(v, tuple):
            return [[json.dumps(k)[1:-1], convert(x)] for k, x in v]
        return json.dumps(v, ensure_ascii=False)

    return convert(json.loads(text, object_pairs_hook=tuple))


def write(r: random.Random, pairs: list[list[Any]]) -> str:
    space = (lambda: r.choice(["", "", " ", "\t", "\r\n", "\v", "\u00a0"])) if r.random() < 0.05 else str
    items = [
        f'{space()}"{k}"{space()}:{space()}{write(r, v) if isinstance(v, list) else v}{space()}'
        for k, v in pairs
    ]
    return "{" + ",".join(items) + "}"


def any_value(r: random.Random) -> str:
    n = r.random()
    if n < 0.4:
        return r.choice(NUMBERS)
    if n < 0.75:
        return json.dumps(r.choice(STRINGS), ensure_ascii=r.random() < 0.5)
    return r.choice(RAW)


def reshape(r: random.Random, text: str) -> bytes:
    """Change one to three fields of a good message."""
    top = pairs_of(text)
    for _ in range(r.choice([1, 1, 1, 2, 2, 3])):
        inner = [v for _, v in top if isinstance(v, list)]
        where = r.choice(inner) if inner and r.random() < 0.6 else top
        n = r.random()
        if not where or n < 0.12:
            where.insert(r.randint(0, len(where)), [r.choice(NAMES), any_value(r)])
        elif n < 0.18:
            where.pop(r.randrange(len(where)))
        elif n < 0.24:
            where.append(list(r.choice(where)))
        elif n < 0.28:
            r.shuffle(where)
        elif n < 0.32:
            r.choice(where)[0] = r.choice(NAMES)
        else:
            field = r.choice(where)
            old = field[1]
            if isinstance(old, str) and old[:1].isdigit() and r.random() < 0.8:
                field[1] = r.choice(NUMBERS)
            elif isinstance(old, str) and old[:1] == '"' and r.random() < 0.7:
                field[1] = json.dumps(r.choice(STRINGS), ensure_ascii=r.random() < 0.5)
            else:
                field[1] = any_value(r)
    return write(r, top).encode("utf-8", "surrogatepass")


# --- the comparison -----------------------------------------------------------


class Report:
    def __init__(self) -> None:
        self.kinds: Counter[str] = Counter()
        self.found: Counter[tuple[str, ...]] = Counter()
        self.example: dict[tuple[str, ...], bytes] = {}
        self.unexplained = 0

    def difference(self, kind: str, c: Any, p: Any, why: str, data: bytes) -> None:
        key = (kind, f"C {c}", f"Python {p}", why)
        self.found[key] += 1
        if key not in self.example or len(data) < len(self.example[key]):
            self.example[key] = data

    def unknown(self, kind: str, c: Any, p: Any, why: str, data: bytes) -> None:
        self.unexplained += 1
        if self.unexplained <= 40:
            print(f"UNEXPLAINED {kind}: C {c}, Python {p}: {why}\n  {data.hex()}\n  {data!r}")

    def show(self) -> None:
        for kind, n in sorted(self.kinds.items()):
            print(f"{n:12} cases {kind}")
        print(f"{len(self.found)} differences with a name, {self.unexplained} cases without one\n")
        for key, n in sorted(self.found.items()):
            print(f"{n:9}  {' | '.join(key)}\n           {self.example[key]!r}")


def one_payload(dev: Device, rep: Report, data: bytes) -> None:
    c, c_story = dev.payload(data)
    p, p_story, reason = python_payload(data)
    strict, broken = strict_rules(data)
    if c != strict:
        rep.unknown("payload", c, p, f"the strict reading says {strict}: {sorted(broken)}", data)
    if c == p:
        if c_story != p_story:
            rep.unknown("payload", c, p, f"other values: {c_story!r}, {p_story!r}", data)
        return
    if c == 4400 and p != 4400:
        if len(broken) == 1:
            rep.difference("payload", c, p, next(iter(broken)), data)
        elif not broken:
            rep.unknown("payload", c, p, "no rule is broken", data)
        else:
            rep.kinds["payload, several reasons at once"] += 1
    elif p == 4400:
        rep.difference("payload", c, p, reason, data)
    else:
        rep.unknown("payload", c, p, reason, data)


def one_frame(dev: Device, rep: Report, r: random.Random, data: bytes) -> None:
    seq = r.choice([0, 1, 255, 256, 2**32 - 1, 2**32, 2**63, 2**64 - 2, r.getrandbits(63)])
    how = r.randrange(9)
    if how == 0:
        data = data.ljust(r.choice([4095, 4096, 4097, 4200]))
    elif how == 1:
        data = data[: r.randrange(4)]
    frame = bytearray(wire.seal(dev.k_s, crypto.DIR_SERVER, seq, data))
    if how == 2:
        frame[r.randrange(len(frame))] ^= 1 << r.randrange(8)
    elif how == 3:
        frame = bytearray(wire.seal(dev.k_s, crypto.DIR_DEVICE, seq, data))
    elif how == 4:
        frame = bytearray(wire.seal(dev.k_s, crypto.DIR_SERVER, seq ^ (1 << r.randrange(63)), data))
    elif how == 5:
        frame = frame[: r.choice([0, 1, 31, 32, 33, 34, len(frame) - 1])]
    elif how == 6:
        frame += bytes([r.randrange(256)])
    raw = bytes(frame)
    c = dev.frame(seq, raw)
    try:
        payload = wire.open_frame(dev.k_s, crypto.DIR_SERVER, seq, raw)
    except wire.ProtocolError as exc:
        p: Any = int(exc.code)
    else:
        p = python_payload(payload)[0]
        if strict_rules(payload)[0] != p:
            return  # a difference in the payload: counted by one_payload
    if (c if c >= 1000 else 1) != (p if p >= 1000 else 1):
        rep.unknown("frame", c, p, f"number {seq}", raw)


def python_text(parse: Any, text: bytes) -> tuple[Any, Any]:
    try:
        decoded = text.decode()
    except UnicodeDecodeError:
        return 1007, None  # the WebSocket library closes: RFC 6455, 8.1
    try:
        return 1, parse(decoded)
    except wire.ProtocolError as exc:
        return int(exc.code), None
    except Exception as exc:
        return type(exc).__name__, None


def one_text(dev: Device, rep: Report, r: random.Random, seeds: list[str]) -> None:
    ctx = crypto.handshake_context(DEVICE_ID, dev.ns, dev.nd)
    proof = crypto.server_proof(K_DEV, ctx)
    is_challenge = r.random() < 0.5
    text = wire.challenge_text(dev.ns) if is_challenge else wire.welcome_text(proof)
    n = r.random()
    if n < 0.45:
        data = reshape(r, text)
    elif n < 0.9:
        data = dev.mutate(r.getrandbits(64), text.encode(), 700, True)
    else:
        data = r.choice(seeds).encode()
    if r.random() < 0.1:
        data = data[:-1] + b" " * max(0, r.choice([511, 512, 513]) - len(data)) + data[-1:]
    _, broken = strict_rules(data)
    if is_challenge:
        c = dev.challenge(data)
        p, _ = python_text(wire.parse_challenge, data)
    else:
        c, not_verified = dev.welcome(data)
        p, value = python_text(wire.parse_welcome, data)
        if p == 1 and value != proof:
            p = "wrong proof"
        if c == 4401 and not_verified and p == "wrong proof":
            return
    kind = "challenge" if is_challenge else "welcome"
    if c == p or (c == 4400 and p == 1007):
        return
    broken.discard("wrong type or missing field")
    if c == 4401 and p == 4400:
        rep.difference(kind, c, p, "a proof that is not 64 hex digits", data)
    elif c == 4400 and len(data) > 512 >= len(data.decode("utf-8", "replace")):
        rep.difference(kind, c, p, "over 512 bytes, not over 512 characters", data)
    elif c == 4400 and len(broken) == 1:
        rep.difference(kind, c, p, next(iter(broken)), data)
    elif c == 4400 and broken:
        rep.kinds["text, several reasons at once"] += 1
    else:
        rep.unknown(kind, c, p, str(sorted(broken)), data)


def c_string(r: random.Random) -> bytes:
    s = r.choice(STRINGS) if r.random() < 0.7 else "".join(
        chr(r.choice([1, 9, 10, 31, 34, 92, 127, 128, 0x7FF, 0x800, 0xFFFF, 0x10000, 0x10FFFF, 65]))
        for _ in range(r.randrange(45))
    )
    raw = s.encode()
    if r.random() < 0.1:  # not UTF-8: the device must not send it
        raw += r.choice([b"\xff", b"\xc0\x80", b"\xed\xa0\x80", b"\xe2\x82", b"\xf4\x90\x80\x80"])
    return raw.replace(b"\0", b"")


def one_from_device(dev: Device, rep: Report, r: random.Random) -> None:
    kind = r.randrange(5)
    a, b = c_string(r), c_string(r)
    n = r.choice([0, 1, 99, 100, 10_000_000, 10_000_001, HARD_MAX, r.getrandbits(64)])
    m = r.choice([0, -1, -61, -(2**31), 2**31 - 1])
    seq = r.choice([0, 1, 2**32, 2**63, r.getrandbits(63)])
    if kind == 4:
        text = dev.hello(a)
        if not text:
            return
        p, hello = python_text(wire.parse_hello, text)
        ctx = crypto.handshake_context(DEVICE_ID, dev.ns, hello.nd) if hello else b""
        if p != 1 or hello.fw.encode() != a or hello.proof != crypto.device_proof(K_DEV, ctx):
            rep.unknown("hello", "sent", p, "refused, or other values", text)
        return
    if kind == 0:
        a = r.choice([a, b"0123456789abcdef"])
    frame = dev.send(kind, seq, a, b, n, m)
    if not frame:
        return
    rep.kinds["device, sent"] += 1
    try:
        got = wire.decode(wire.open_frame(dev.k_s, crypto.DIR_DEVICE, seq, frame))
        wire.check_device_message(got)
    except Exception as exc:
        rep.unknown("device", "sent", type(exc).__name__, str(exc), frame)
        return
    want: dict[str, Any] = [
        {"t": "sale.create", "ref": a.decode("utf-8", "replace"), "amount": n},
        {"t": "sale.cancel", "sale": a.decode("utf-8", "replace")},
        {
            "t": "ota.result", "version": a.decode("utf-8", "replace"), "ok": bool(n & 1),
            "detail": b.decode("utf-8", "replace"),
        },
        {
            "t": "status", "up": n & U32, "rssi": m, "heap": n >> 32,
            "power": wire.POWER_VALUES[n % 3], "reset": wire.RESET_VALUES[n % 6],
            "voice": a.decode("utf-8", "replace"),
        },
    ][kind]  # fmt: skip
    if got != want:
        rep.unknown("device", want, got, "other values", frame)


def vectors(path: str) -> list[str]:
    with open(path, encoding="utf-8") as f:
        text = f.read()
    found: list[str] = []

    def walk(v: Any) -> None:
        if isinstance(v, dict):
            for x in v.values():
                walk(x)
        elif isinstance(v, list):
            for x in v:
                walk(x)
        elif isinstance(v, str) and v.startswith("{"):
            found.append(v)

    walk(json.loads(text))
    return found


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--lib", required=True)
    parser.add_argument("--vectors", default="../../../docs/protocol-vectors.json")
    parser.add_argument("--seed", type=int, default=1)
    parser.add_argument("--seconds", type=float, default=0)
    parser.add_argument("--cases", type=int, default=0)
    parser.add_argument("--payload", help="one server payload in hexadecimal")
    args = parser.parse_args()

    resource.setrlimit(resource.RLIMIT_AS, (1 << 30, 1 << 30))
    dev = Device(args.lib)
    rep = Report()
    if args.payload:
        data = bytes.fromhex(args.payload)
        print(f"{data!r}")
        print("C      ", dev.payload(data))
        print("Python ", python_payload(data))
        print("strict ", strict_rules(data))
        return 0

    server = dev.messages(0) + [v for v in vectors(args.vectors) if '"sale.paid"' in v]
    others = dev.messages(1) + dev.messages(2)
    pool = [s.encode() for s in server + others]
    r = random.Random(args.seed)
    start = time.monotonic()
    n = 0
    while (args.cases and n < args.cases) or (args.seconds and time.monotonic() - start < args.seconds):
        n += 1
        k = r.random()
        if k < 0.75:
            if r.random() < 0.6:
                data = reshape(r, r.choice(server))
            else:
                data = dev.mutate(r.getrandbits(64), r.choice(pool), 4096, r.random() < 0.8)
                if len(pool) < 3000 and dev.payload(data)[0] < 1000 and r.random() < 0.02:
                    pool.append(data)
            data = data[:4096]
            if k < 0.6:
                rep.kinds["payload"] += 1
                one_payload(dev, rep, data)
            else:
                rep.kinds["frame"] += 1
                one_frame(dev, rep, r, data)
        elif k < 0.87:
            rep.kinds["text"] += 1
            one_text(dev, rep, r, server + others)
        else:
            rep.kinds["device"] += 1
            one_from_device(dev, rep, r)
    print(f"seed {args.seed}, {n} cases, {time.monotonic() - start:.0f} s")
    rep.show()
    return 1 if rep.unexplained else 0


if __name__ == "__main__":
    sys.exit(main())
