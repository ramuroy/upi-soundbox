"""HMAC helpers, constant-time comparison and encryption of device keys at rest.

The handshake and frame formulas are those of docs/protocol.md sections 3 and 4.
"""

from __future__ import annotations

import hashlib
import hmac
import os

from cryptography.exceptions import InvalidTag
from cryptography.hazmat.primitives.ciphers.aead import AESGCM

KEY_BYTES = 32
NONCE_BYTES = 16
TAG_BYTES = 32

DIR_DEVICE = b"D"
DIR_SERVER = b"S"

_LABEL_DEVICE_PROOF = b"upisb1/device-proof\x00"
_LABEL_SERVER_PROOF = b"upisb1/server-proof\x00"
_LABEL_SESSION_KEY = b"upisb1/session-key\x00"

_WRAP_VERSION = b"\x01"
_WRAP_NONCE_BYTES = 12
_WRAP_AAD_LABEL = b"upisb1/device-key\x00"


def hmac_sha256(key: bytes, message: bytes) -> bytes:
    return hmac.new(key, message, hashlib.sha256).digest()


def constant_time_equal(a: bytes, b: bytes) -> bool:
    return hmac.compare_digest(a, b)


def sha256_hex(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def handshake_context(device_id: str, ns: bytes, nd: bytes) -> bytes:
    """`ctx = ASCII(id) || 0x00 || ns || nd`, 49 bytes."""
    if len(ns) != NONCE_BYTES or len(nd) != NONCE_BYTES:
        raise ValueError("nonces must be 16 bytes")
    return device_id.encode("ascii") + b"\x00" + ns + nd


def device_proof(k_dev: bytes, ctx: bytes) -> bytes:
    return hmac_sha256(k_dev, _LABEL_DEVICE_PROOF + ctx)


def server_proof(k_dev: bytes, ctx: bytes) -> bytes:
    return hmac_sha256(k_dev, _LABEL_SERVER_PROOF + ctx)


def session_key(k_dev: bytes, ctx: bytes) -> bytes:
    return hmac_sha256(k_dev, _LABEL_SESSION_KEY + ctx)


def frame_tag(k_s: bytes, direction: bytes, seq: int, payload: bytes) -> bytes:
    """`HMAC(K_s, dir || seq || payload)` with `seq` as 8 bytes, big-endian."""
    if direction not in (DIR_DEVICE, DIR_SERVER):
        raise ValueError("direction must be b'D' or b'S'")
    return hmac_sha256(k_s, direction + seq.to_bytes(8, "big") + payload)


class KeyVaultError(Exception):
    """A stored device key could not be decrypted with this master key."""


class KeyVault:
    """Encrypts each device key under the master key with AES-256-GCM.

    The device ID is bound in as associated data, so a ciphertext copied onto
    another device's row does not decrypt.
    """

    def __init__(self, master_key: bytes) -> None:
        if len(master_key) != KEY_BYTES:
            raise ValueError("the master key must be 32 bytes")
        self._aead = AESGCM(master_key)

    def wrap(self, device_id: str, k_dev: bytes) -> bytes:
        if len(k_dev) != KEY_BYTES:
            raise ValueError("a device key must be 32 bytes")
        nonce = os.urandom(_WRAP_NONCE_BYTES)
        sealed = self._aead.encrypt(nonce, k_dev, _aad(device_id))
        return _WRAP_VERSION + nonce + sealed

    def unwrap(self, device_id: str, blob: bytes) -> bytes:
        if blob[:1] != _WRAP_VERSION:
            raise KeyVaultError("unknown key format")
        nonce = blob[1 : 1 + _WRAP_NONCE_BYTES]
        sealed = blob[1 + _WRAP_NONCE_BYTES :]
        try:
            return self._aead.decrypt(nonce, sealed, _aad(device_id))
        except InvalidTag as exc:
            raise KeyVaultError("device key does not decrypt under this master key") from exc


def _aad(device_id: str) -> bytes:
    return _WRAP_AAD_LABEL + device_id.encode("ascii")


def new_device_id() -> str:
    return os.urandom(8).hex()


def new_device_key() -> bytes:
    return os.urandom(KEY_BYTES)
