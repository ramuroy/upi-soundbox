"""Who is at the other end of a connection, as far as rate limiting goes."""

from __future__ import annotations

import ipaddress
from collections.abc import Iterable

IPV6_NETWORK_BITS = 64  # what one customer gets; the lower half is theirs to choose


def client_address(peer: str, headers: Iterable[tuple[bytes, bytes]], trusted_proxies: int) -> str:
    """The client's address, seen from behind `trusted_proxies` proxies of our own.

    Each proxy adds the address it was called from at the end of
    `X-Forwarded-For`. So the entry that many places from the right was written
    by the outermost of ours, and everything left of it by the client.
    """
    if trusted_proxies == 0:
        return peer
    values = [value.decode("latin-1") for name, value in headers if name == b"x-forwarded-for"]
    entries = ",".join(values).split(",")
    if len(entries) < trusted_proxies:
        return peer
    return entries[-trusted_proxies].strip() or peer


def limit_key(address: str) -> str:
    """One key for all addresses that one customer can use at will."""
    try:
        ip = ipaddress.ip_address(address.partition("%")[0])
    except ValueError:
        return address
    if isinstance(ip, ipaddress.IPv6Address):
        if ip.ipv4_mapped is None:
            return str(ipaddress.ip_network((ip, IPV6_NETWORK_BITS), strict=False))
        return str(ip.ipv4_mapped)
    return str(ip)
