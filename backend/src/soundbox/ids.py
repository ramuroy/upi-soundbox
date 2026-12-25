"""Identifiers the backend makes up."""

from __future__ import annotations

import os
import time

_CROCKFORD = "0123456789ABCDEFGHJKMNPQRSTVWXYZ"
SALE_ID_MAX_CHARS = 40  # protocol.md section 5.2


def _base32(value: int, chars: int) -> str:
    digits = []
    for _ in range(chars):
        digits.append(_CROCKFORD[value & 31])
        value >>= 5
    return "".join(reversed(digits))


def ulid(now_ms: int | None = None) -> str:
    """A 26-character ULID: 48 bits of milliseconds, then 80 random bits.

    IDs made later sort later, which keeps listings and logs in time order.
    """
    millis = int(time.time() * 1000) if now_ms is None else now_ms
    randomness = int.from_bytes(os.urandom(10), "big")
    return _base32(millis, 10) + _base32(randomness, 16)


def new_sale_id(now_ms: int | None = None) -> str:
    """`s_` plus a ULID: 28 characters, only `[0-9A-Z_s]`."""
    return "s_" + ulid(now_ms)
