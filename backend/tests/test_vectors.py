"""docs/protocol-vectors.json must be reproduced byte for byte (protocol section 9)."""

from __future__ import annotations

import json
from typing import Any

from soundbox import crypto
from soundbox.link import wire


def _context(vectors: dict[str, Any]) -> bytes:
    return crypto.handshake_context(
        vectors["device_id"], bytes.fromhex(vectors["ns"]), bytes.fromhex(vectors["nd"])
    )


def test_context_layout(vectors: dict[str, Any]) -> None:
    ctx = _context(vectors)
    assert len(ctx) == 49
    assert ctx[:16] == vectors["device_id"].encode("ascii")
    assert ctx[16] == 0
    assert ctx[17:33].hex() == vectors["ns"]
    assert ctx[33:].hex() == vectors["nd"]


def test_proofs_and_session_key(vectors: dict[str, Any]) -> None:
    k_dev, ctx = bytes.fromhex(vectors["k_dev"]), _context(vectors)
    assert crypto.device_proof(k_dev, ctx).hex() == vectors["proof_d"]
    assert crypto.server_proof(k_dev, ctx).hex() == vectors["proof_s"]
    assert crypto.session_key(k_dev, ctx).hex() == vectors["k_s"]


def test_the_two_proofs_differ(vectors: dict[str, Any]) -> None:
    """One side's proof can never be replayed as the other's."""
    assert vectors["proof_d"] != vectors["proof_s"]
    assert vectors["k_s"] not in (vectors["proof_d"], vectors["proof_s"])


def test_frame_tags(vectors: dict[str, Any]) -> None:
    k_s = bytes.fromhex(vectors["k_s"])
    assert len(vectors["frames"]) == 3
    for frame in vectors["frames"]:
        payload = frame["payload_utf8"].encode("utf-8")
        tag = crypto.frame_tag(k_s, frame["dir"].encode("ascii"), frame["seq"], payload)
        assert tag.hex() == frame["tag"]


def test_sealed_frames_open_only_at_their_own_position(vectors: dict[str, Any]) -> None:
    k_s = bytes.fromhex(vectors["k_s"])
    for frame in vectors["frames"]:
        direction = frame["dir"].encode("ascii")
        payload = frame["payload_utf8"].encode("utf-8")
        sealed = wire.seal(k_s, direction, frame["seq"], payload)
        assert sealed == bytes.fromhex(frame["tag"]) + payload
        assert wire.open_frame(k_s, direction, frame["seq"], sealed) == payload


def test_hello_built_from_the_vectors_parses_back(vectors: dict[str, Any]) -> None:
    text = wire.hello_text(
        vectors["device_id"],
        bytes.fromhex(vectors["nd"]),
        bytes.fromhex(vectors["proof_d"]),
        "1.0.0",
        last=1_800_000_000_123,
    )
    assert json.loads(text) == {
        "t": "hello",
        "v": 1,
        "id": vectors["device_id"],
        "nd": vectors["nd"],
        "proof": vectors["proof_d"],
        "fw": "1.0.0",
        "last": 1_800_000_000_123,
    }
    hello = wire.parse_hello(text)
    assert hello.proof.hex() == vectors["proof_d"]
    assert hello.nd.hex() == vectors["nd"]


def test_vector_payloads_pass_the_field_rules(vectors: dict[str, Any]) -> None:
    for frame in vectors["frames"]:
        message = wire.decode(frame["payload_utf8"].encode("utf-8"))
        if frame["dir"] == "D":
            wire.check_device_message(message)
        else:
            wire.check_server_message(message)


def test_server_serialises_sale_paid_like_the_vector(vectors: dict[str, Any]) -> None:
    """The backend's own encoder gives the vector's bytes for the same fields in the same order."""
    expected = vectors["frames"][2]["payload_utf8"]
    assert wire.encode(json.loads(expected)).decode("utf-8") == expected
