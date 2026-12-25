"""Key encryption at rest and the HMAC helpers."""

from __future__ import annotations

import os

import pytest

from soundbox import crypto
from soundbox.crypto import KeyVault, KeyVaultError

MASTER = b"test-master-key-test-master-key!"
OTHER_MASTER = b"another-test-master-key-32-bytes"
DEVICE = "0123456789abcdef"
KEY = bytes(range(32))


def test_wrap_and_unwrap_round_trip() -> None:
    vault = KeyVault(MASTER)
    assert vault.unwrap(DEVICE, vault.wrap(DEVICE, KEY)) == KEY


def test_wrapped_key_does_not_contain_the_key() -> None:
    blob = KeyVault(MASTER).wrap(DEVICE, KEY)
    assert KEY not in blob
    assert KEY[:8] not in blob


def test_each_wrap_uses_a_fresh_nonce() -> None:
    vault = KeyVault(MASTER)
    assert vault.wrap(DEVICE, KEY) != vault.wrap(DEVICE, KEY)


def test_device_id_is_bound_in() -> None:
    """A ciphertext moved to another device's row must not decrypt."""
    vault = KeyVault(MASTER)
    blob = vault.wrap(DEVICE, KEY)
    with pytest.raises(KeyVaultError):
        vault.unwrap("fedcba9876543210", blob)


def test_wrong_master_key_is_refused() -> None:
    blob = KeyVault(MASTER).wrap(DEVICE, KEY)
    with pytest.raises(KeyVaultError):
        KeyVault(OTHER_MASTER).unwrap(DEVICE, blob)


@pytest.mark.parametrize("position", [0, 1, 13, 20, -1])
def test_any_flipped_bit_is_refused(position: int) -> None:
    vault = KeyVault(MASTER)
    blob = bytearray(vault.wrap(DEVICE, KEY))
    blob[position] ^= 0x01
    with pytest.raises(KeyVaultError):
        vault.unwrap(DEVICE, bytes(blob))


def test_truncated_blob_is_refused() -> None:
    vault = KeyVault(MASTER)
    with pytest.raises(KeyVaultError):
        vault.unwrap(DEVICE, vault.wrap(DEVICE, KEY)[:20])
    with pytest.raises(KeyVaultError):
        vault.unwrap(DEVICE, b"")


@pytest.mark.parametrize("size", [0, 16, 31, 33])
def test_keys_must_be_32_bytes(size: int) -> None:
    with pytest.raises(ValueError, match="32 bytes"):
        KeyVault(os.urandom(size))
    with pytest.raises(ValueError, match="32 bytes"):
        KeyVault(MASTER).wrap(DEVICE, os.urandom(size))


def test_frame_tag_depends_on_direction_counter_and_payload() -> None:
    k_s, payload = os.urandom(32), b'{"t":"ack","msg":1}'
    tag = crypto.frame_tag(k_s, crypto.DIR_DEVICE, 0, payload)
    assert len(tag) == 32
    assert tag != crypto.frame_tag(k_s, crypto.DIR_SERVER, 0, payload)
    assert tag != crypto.frame_tag(k_s, crypto.DIR_DEVICE, 1, payload)
    assert tag != crypto.frame_tag(k_s, crypto.DIR_DEVICE, 0, payload + b" ")
    assert tag != crypto.frame_tag(os.urandom(32), crypto.DIR_DEVICE, 0, payload)


def test_frame_tag_refuses_an_unknown_direction() -> None:
    with pytest.raises(ValueError, match="direction"):
        crypto.frame_tag(os.urandom(32), b"X", 0, b"{}")


def test_counter_is_eight_bytes_big_endian() -> None:
    k_s = os.urandom(32)
    expected = crypto.hmac_sha256(k_s, b"D" + bytes([0, 0, 0, 0, 0, 0, 1, 2]) + b"{}")
    assert crypto.frame_tag(k_s, crypto.DIR_DEVICE, 258, b"{}") == expected


def test_context_refuses_wrong_nonce_sizes() -> None:
    with pytest.raises(ValueError, match="16 bytes"):
        crypto.handshake_context(DEVICE, b"short", os.urandom(16))


def test_new_identifiers_have_the_protocol_sizes() -> None:
    device_id, key = crypto.new_device_id(), crypto.new_device_key()
    assert len(device_id) == 16
    assert device_id == device_id.lower()
    bytes.fromhex(device_id)
    assert len(key) == 32
    assert crypto.new_device_key() != key
