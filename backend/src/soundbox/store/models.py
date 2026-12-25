"""Rows of the database as plain immutable records."""

from __future__ import annotations

import sqlite3
from dataclasses import dataclass
from enum import StrEnum


class SaleState(StrEnum):
    OPEN = "OPEN"
    PAID = "PAID"
    EXPIRED = "EXPIRED"
    CANCELLED = "CANCELLED"
    FAILED = "FAILED"
    PAID_LATE = "PAID_LATE"


UNPAID_CLOSED = (SaleState.EXPIRED, SaleState.CANCELLED, SaleState.FAILED)
PAID_STATES = (SaleState.PAID, SaleState.PAID_LATE)


class PaymentKind(StrEnum):
    SALE = "sale"  # paid an open sale in full
    LATE = "late"  # paid a sale that had already closed unpaid
    EXTRA = "extra"  # a further payment for a sale that was already paid
    MISMATCH = "mismatch"  # the amount differs from the sale's
    ORPHAN = "orphan"  # matches no sale


@dataclass(frozen=True, slots=True)
class Merchant:
    id: int
    name: str
    gateway: str
    min_amount: int
    max_amount: int
    sale_ttl: int
    lang: str
    enabled: bool
    created_at: int


@dataclass(frozen=True, slots=True)
class Device:
    id: str
    merchant_id: int
    key_enc: bytes
    enabled: bool
    next_msg: int
    fw: str | None
    last_seen: int | None
    last_status: str | None
    created_at: int


@dataclass(frozen=True, slots=True)
class Sale:
    id: str
    device_id: str
    ref: str
    amount: int
    state: SaleState
    gateway: str
    gateway_ref: str | None
    upi: str | None
    created_at: int
    expires_at: int
    closed_at: int | None
    paid_at: int | None
    close_attempts: int
    status_checks: int  # checks that the gateway answered
    status_misses: int  # tries in a row that it did not
    status_answer: str | None  # a `QrState`, from its last answer
    next_status_at: int | None

    @property
    def has_qr(self) -> bool:
        return self.upi is not None


@dataclass(frozen=True, slots=True)
class Payment:
    id: int
    gateway: str
    gateway_payment_id: str
    gateway_ref: str | None
    amount: int
    payer_masked: str | None
    sale_id: str | None
    device_id: str | None
    kind: PaymentKind
    source: str
    received_at: int
    paid_at: int | None


@dataclass(frozen=True, slots=True)
class OutboxMessage:
    device_id: str
    msg: int
    payload: str
    sale_id: str | None
    created_at: int
    paid_at: int
    acked_at: int | None


@dataclass(frozen=True, slots=True)
class FirmwareOffer:
    version: str
    url: str
    sha256: str
    size: int


def merchant_from_row(row: sqlite3.Row) -> Merchant:
    return Merchant(
        id=row["id"],
        name=row["name"],
        gateway=row["gateway"],
        min_amount=row["min_amount"],
        max_amount=row["max_amount"],
        sale_ttl=row["sale_ttl"],
        lang=row["lang"],
        enabled=bool(row["enabled"]),
        created_at=row["created_at"],
    )


def device_from_row(row: sqlite3.Row) -> Device:
    return Device(
        id=row["id"],
        merchant_id=row["merchant_id"],
        key_enc=bytes(row["key_enc"]),
        enabled=bool(row["enabled"]),
        next_msg=row["next_msg"],
        fw=row["fw"],
        last_seen=row["last_seen"],
        last_status=row["last_status"],
        created_at=row["created_at"],
    )


def sale_from_row(row: sqlite3.Row) -> Sale:
    return Sale(
        id=row["id"],
        device_id=row["device_id"],
        ref=row["ref"],
        amount=row["amount"],
        state=SaleState(row["state"]),
        gateway=row["gateway"],
        gateway_ref=row["gateway_ref"],
        upi=row["upi"],
        created_at=row["created_at"],
        expires_at=row["expires_at"],
        closed_at=row["closed_at"],
        paid_at=row["paid_at"],
        close_attempts=row["close_attempts"],
        status_checks=row["status_checks"],
        status_misses=row["status_misses"],
        status_answer=row["status_answer"],
        next_status_at=row["next_status_at"],
    )


def payment_from_row(row: sqlite3.Row) -> Payment:
    return Payment(
        id=row["id"],
        gateway=row["gateway"],
        gateway_payment_id=row["gateway_payment_id"],
        gateway_ref=row["gateway_ref"],
        amount=row["amount"],
        payer_masked=row["payer_masked"],
        sale_id=row["sale_id"],
        device_id=row["device_id"],
        kind=PaymentKind(row["kind"]),
        source=row["source"],
        received_at=row["received_at"],
        paid_at=row["paid_at"],
    )


def outbox_from_row(row: sqlite3.Row) -> OutboxMessage:
    return OutboxMessage(
        device_id=row["device_id"],
        msg=row["msg"],
        payload=row["payload"],
        sale_id=row["sale_id"],
        created_at=row["created_at"],
        paid_at=row["paid_at"],
        acked_at=row["acked_at"],
    )
