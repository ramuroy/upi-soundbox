"""The interface every payment-gateway adapter implements (architecture section 5.6).

To add a gateway:

1. Write one module in this package with a subclass of `GatewayAdapter` and a
   `build(settings, clock)` function that reads the adapter's own
   `SOUNDBOX_<NAME>_...` variables from `settings.gateway_env`.
2. Add one line to `FACTORIES` in `soundbox/gateways/__init__.py`.

Nothing else in the backend changes. The points on which Indian gateways differ
are all inside the adapter:

- **Signature scheme.** Which header carries it, its encoding, and exactly
  which bytes are signed (the raw body, the body plus a salt, a timestamp plus
  the body, a JWT). `verify_webhook` gets every header and the untouched body.
- **Replay protection.** If the gateway sends a timestamp, the adapter checks
  its age. If it sends an event ID, the adapter returns it; if not, the backend
  falls back to the hash of the body.
- **Closing a QR.** Not every gateway can. `can_close_qr` says so.
- **Status query.** `fetch_status`, used rarely (NPCI limits status checks).
- **Simulated payment.** Sandbox only. `simulate_payment` must refuse when the
  adapter is configured for live use.

Adapters never write to the database and never talk to a device. They return
plain records; the `sales` module decides what a payment means.
"""

from __future__ import annotations

from abc import ABC, abstractmethod
from collections.abc import Mapping
from dataclasses import dataclass
from enum import StrEnum
from typing import ClassVar

UPI_RECOMMENDED_MAX_BYTES = 192  # version-8 QR at 0.72 mm modules (decision UP-014)
UPI_PROTOCOL_MAX_BYTES = 512  # `sale.qr` field limit (protocol.md section 5.2)


class GatewayError(Exception):
    """A call to the gateway failed, timed out or was refused."""


class NotSupported(GatewayError):
    """This gateway, or this mode of it, has no such operation."""


class WebhookRejected(Exception):
    """The notification is not proven to come from the gateway. Answered with 401."""


class WebhookMalformed(Exception):
    """The notification is authentic but cannot be understood. Answered with 400."""


@dataclass(frozen=True, slots=True)
class QrRequest:
    """What the backend asks a gateway for: one single-use QR for one exact amount."""

    sale_id: str  # unique, at most 40 chars of [0-9A-Za-z_]; usable as a merchant-side reference
    device_id: str
    amount: int  # paise
    payee_name: str  # the shop name, at most 32 characters
    expires_at: int  # Unix seconds; the QR must not be payable after this


@dataclass(frozen=True, slots=True)
class QrCode:
    reference: str  # the ID that the gateway's notifications and status calls use for this QR
    upi: str  # the raw `upi://pay?...` string; the device draws it byte for byte
    # Unix seconds. The adapter promises the QR can be paid until then, so a gateway
    # with short-lived QRs returns less than `QrRequest.expires_at`. The device's
    # countdown ends at the earlier of the two.
    expires_at: int


@dataclass(frozen=True, slots=True)
class PaymentEvent:
    """One successful payment, as a gateway reports it."""

    payment_id: str  # the gateway's own unique ID for the payment
    reference: str | None  # the QR it paid; None if the gateway did not say
    amount: int  # paise actually paid
    payer: str | None = None  # name or UPI address as given; the backend masks it before storing
    device_id: str | None = None  # set only if the gateway's data names the device itself
    # Unix seconds. When the customer paid, or the nearest earlier moment the
    # gateway states: too early only makes the device cautious, too late would let
    # it speak an old payment as a new one. None if the gateway does not say.
    paid_at: int | None = None


@dataclass(frozen=True, slots=True)
class VerifiedWebhook:
    """The content of a notification whose signature was accepted."""

    event_id: str | None  # the gateway's ID for this notification, if it has one
    payments: tuple[PaymentEvent, ...]  # empty for notifications that are not payments


class QrState(StrEnum):
    PENDING = "pending"  # it can still be paid, or a payment is under way
    PAID = "paid"
    # It was not paid and can no longer be. Only this answer lets the backend
    # tell a shopkeeper "not paid", so an adapter must never guess it.
    CLOSED = "closed"
    UNKNOWN = "unknown"  # the gateway does not know this QR


@dataclass(frozen=True, slots=True)
class QrStatus:
    state: QrState
    payments: tuple[PaymentEvent, ...] = ()


class GatewayAdapter(ABC):
    """One payment gateway. Instances live as long as the process."""

    name: ClassVar[str]
    # True when the adapter talks to a sandbox, or is a fake. Only then may
    # `simulate_payment` do anything.
    sandbox: bool = False
    # False when the gateway has no call that stops a QR being paid.
    can_close_qr: bool = False

    @abstractmethod
    async def create_qr(self, request: QrRequest) -> QrCode:
        """Create a single-use QR for exactly `request.amount`. Raises `GatewayError`."""

    async def close_qr(self, reference: str) -> None:
        """Stop the QR from being paid. Closing an already closed QR is not an error."""
        raise NotSupported(f"{self.name} cannot close a QR")

    @abstractmethod
    def verify_webhook(self, headers: Mapping[str, str], raw_body: bytes) -> VerifiedWebhook:
        """Check the signature over the raw bytes and return the payments inside.

        `headers` has lower-case names. Raises `WebhookRejected` when the
        signature or its timestamp is missing, wrong or too old, and
        `WebhookMalformed` when a correctly signed body makes no sense. The
        comparison of signatures must take constant time. Only successful
        payments are returned; failures and other event types give an empty
        tuple.
        """

    @abstractmethod
    async def fetch_status(self, reference: str) -> QrStatus:
        """Ask the gateway about one QR over its authenticated API. Raises `GatewayError`."""

    async def simulate_payment(self, reference: str) -> None:
        """Sandbox only: make the gateway behave as if a customer had paid this QR."""
        raise NotSupported(f"{self.name} cannot simulate a payment")

    async def aclose(self) -> None:  # noqa: B027 - optional hook, nothing to release by default
        """Release network clients. Called once at shutdown."""
