"""The two pieces of a `upi://pay` string that more than one adapter needs."""

from __future__ import annotations

from urllib.parse import quote

from soundbox.gateways.base import UPI_RECOMMENDED_MAX_BYTES


def rupees(paise: int) -> str:
    """Whole paise as rupees with exactly two decimals: 12550 is `125.50`."""
    return f"{paise // 100}.{paise % 100:02d}"


def demo_upi(*, payee_address: str, payee_name: str, reference: str, amount: int) -> str:
    """A string shaped like a gateway's dynamic QR, for a payee that does not exist.

    `payee_address` must end in `.invalid` (RFC 2606): no UPI app can resolve
    it, so nobody can send money by scanning it. The result is at most 192
    bytes; the shop name is shortened to fit.
    """
    if not payee_address.endswith(".invalid"):
        raise ValueError("a demo payee address must end in .invalid")
    name = payee_name.strip() or "Shop"
    while True:
        params = [
            ("pa", payee_address),
            ("pn", name),
            ("mc", "0000"),
            ("tr", reference),
            ("am", rupees(amount)),
            ("cu", "INR"),
            ("mode", "15"),
            ("purpose", "00"),
            ("qrMedium", "04"),
        ]
        upi = "upi://pay?" + "&".join(f"{k}={quote(v, safe='@')}" for k, v in params)
        if len(upi.encode()) <= UPI_RECOMMENDED_MAX_BYTES or len(name) <= 1:
            return upi
        name = name[:-1].rstrip() or "S"
