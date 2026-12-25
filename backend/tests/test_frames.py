"""Authenticated frames (docs/protocol.md section 4): every broken frame closes the link
with the specified code, and nothing in it is processed."""

from __future__ import annotations

import asyncio
import contextlib
import os
from typing import Any

import pytest
from websockets.exceptions import ConnectionClosed

from conftest import Harness, nothing_arrives, read_until
from soundbox import crypto
from soundbox.devsim import DeviceLink, LinkClosed
from soundbox.link import wire

CREATE: dict[str, Any] = {"t": "sale.create", "ref": "00112233aabbccdd", "amount": 12550}


def _sealed(link: DeviceLink, message: dict[str, Any], seq: int | None = None) -> bytes:
    """A correctly tagged frame for the link's next (or a given) counter value."""
    counter = link.send_seq if seq is None else seq
    return wire.seal(link.k_s, crypto.DIR_DEVICE, counter, wire.encode(message))


async def _nothing_was_processed(harness: Harness) -> None:
    await asyncio.sleep(0.05)
    assert await harness.count("sales") == 0


async def test_tampered_tag_closes_with_4403(harness: Harness) -> None:
    device = await harness.add_device()
    link, _ = await harness.connect(device)
    frame = bytearray(_sealed(link, CREATE))
    frame[5] ^= 0x01
    await link.send_frame(bytes(frame))
    assert await link.wait_closed() == 4403
    await _nothing_was_processed(harness)


async def test_tampered_payload_closes_with_4403(harness: Harness) -> None:
    """Raising the amount in a recorded frame breaks its tag."""
    device = await harness.add_device()
    link, _ = await harness.connect(device)
    frame = _sealed(link, CREATE)
    forged = frame.replace(b'"amount":12550', b'"amount":99550')
    assert forged != frame
    assert len(forged) == len(frame)
    await link.send_frame(forged)
    assert await link.wait_closed() == 4403
    await _nothing_was_processed(harness)


async def test_frame_tagged_with_another_key_closes_with_4403(harness: Harness) -> None:
    device = await harness.add_device()
    link, _ = await harness.connect(device)
    await link.send_frame(wire.seal(os.urandom(32), crypto.DIR_DEVICE, 0, wire.encode(CREATE)))
    assert await link.wait_closed() == 4403
    await _nothing_was_processed(harness)


async def test_frame_tagged_with_the_device_key_instead_of_the_session_key(
    harness: Harness,
) -> None:
    device = await harness.add_device()
    link, _ = await harness.connect(device)
    await link.send_frame(wire.seal(device.key, crypto.DIR_DEVICE, 0, wire.encode(CREATE)))
    assert await link.wait_closed() == 4403
    await _nothing_was_processed(harness)


async def test_replayed_frame_closes_with_4403_and_acts_once(harness: Harness) -> None:
    device = await harness.add_device()
    link, _ = await harness.connect(device)
    frame = _sealed(link, CREATE)
    await link.send_frame(frame)
    link.send_seq += 1
    answer = await read_until(link, "sale.qr")
    assert answer[-1]["amount"] == 12550
    await link.send_frame(frame)  # the same bytes again
    assert await link.wait_closed() == 4403
    assert await harness.count("sales") == 1


async def test_dropped_frame_closes_with_4403(harness: Harness) -> None:
    """The device believes it sent frame 0, but it was lost: frame 1 arrives first."""
    device = await harness.add_device()
    link, _ = await harness.connect(device)
    await link.send_frame(_sealed(link, CREATE, seq=1))
    assert await link.wait_closed() == 4403
    await _nothing_was_processed(harness)


async def test_reordered_frames_close_with_4403(harness: Harness) -> None:
    device = await harness.add_device()
    link, _ = await harness.connect(device)
    first = _sealed(link, {"t": "ack", "msg": 1}, seq=0)
    second = _sealed(link, CREATE, seq=1)
    await link.send_frame(second)
    await link.send_frame(first)
    assert await link.wait_closed() == 4403
    await _nothing_was_processed(harness)


async def test_frame_recorded_on_one_connection_is_worthless_on_the_next(harness: Harness) -> None:
    device = await harness.add_device()
    first, _ = await harness.connect(device)
    recorded = _sealed(first, CREATE)
    await first.close()
    second, _ = await harness.connect(device)
    await second.send_frame(recorded)
    assert await second.wait_closed() == 4403
    await _nothing_was_processed(harness)


async def test_servers_own_frame_reflected_back_closes_with_4403(harness: Harness) -> None:
    """The direction byte: a frame the server sent cannot be played back to it."""
    device = await harness.add_device()
    link = harness.link(device)
    await link.connect()
    assert link.ws is not None
    ready_frame = await link.ws.recv()
    assert isinstance(ready_frame, bytes)
    await link.send_frame(ready_frame)
    assert await link.wait_closed() == 4403


async def test_text_frame_after_the_handshake_closes_with_4400(harness: Harness) -> None:
    device = await harness.add_device()
    link, _ = await harness.connect(device)
    await link.send_text(wire.encode(CREATE).decode())
    assert await link.wait_closed() == 4400
    await _nothing_was_processed(harness)


async def test_second_hello_after_the_handshake_closes_with_4400(harness: Harness) -> None:
    device = await harness.add_device()
    link, _ = await harness.connect(device)
    await link.send_text(wire.hello_text(device.id, os.urandom(16), os.urandom(32), "x"))
    assert await link.wait_closed() == 4400


@pytest.mark.parametrize("size", [0, 1, 32, 33])
async def test_short_frame_closes_with_4400(harness: Harness, size: int) -> None:
    device = await harness.add_device()
    link, _ = await harness.connect(device)
    await link.send_frame(os.urandom(size))
    assert await link.wait_closed() == 4400


async def test_oversize_payload_closes_with_4400_even_when_correctly_tagged(
    harness: Harness,
) -> None:
    device = await harness.add_device()
    link, _ = await harness.connect(device)
    payload = b'{"t":"sale.create","ref":"00112233aabbccdd","amount":12550,"pad":"'
    payload += b"a" * (4097 - len(payload) - 2) + b'"}'
    assert len(payload) == 4097
    await link.send_frame(wire.seal(link.k_s, crypto.DIR_DEVICE, 0, payload))
    assert await link.wait_closed() == 4400
    await _nothing_was_processed(harness)


async def test_largest_legal_payload_is_accepted(harness: Harness) -> None:
    device = await harness.add_device()
    link, _ = await harness.connect(device)
    payload = b'{"t":"sale.create","ref":"00112233aabbccdd","amount":12550,"pad":"'
    payload += b"a" * (4096 - len(payload) - 2) + b'"}'
    assert len(payload) == 4096
    await link.send_frame(wire.seal(link.k_s, crypto.DIR_DEVICE, 0, payload))
    link.send_seq += 1
    assert (await read_until(link, "sale.qr"))[-1]["amount"] == 12550
    await link.close()


@pytest.mark.parametrize(
    "payload",
    [b"not json at all", b"[1,2,3]", b'{"no":"type"}', b'{"t":5}', b"\xff\xfe\xfd", b"{}"],
)
async def test_correctly_tagged_payload_that_is_not_a_message_closes_with_4400(
    harness: Harness, payload: bytes
) -> None:
    device = await harness.add_device()
    link, _ = await harness.connect(device)
    await link.send_frame(wire.seal(link.k_s, crypto.DIR_DEVICE, 0, payload))
    assert await link.wait_closed() == 4400


@pytest.mark.parametrize(
    "message",
    [
        {"t": "sale.create", "ref": "00112233aabbccdd", "amount": 99},
        {"t": "sale.create", "ref": "00112233aabbccdd", "amount": 10_000_001},
        {"t": "sale.create", "ref": "00112233aabbccdd", "amount": 125.5},
        {"t": "sale.create", "ref": "00112233aabbccdd", "amount": "12550"},
        {"t": "sale.create", "ref": "00112233aabbccdd", "amount": -12550},
        {"t": "sale.create", "ref": "XYZ", "amount": 12550},
        {"t": "sale.create", "amount": 12550},
        {"t": "sale.cancel"},
        {"t": "ack", "msg": "1"},
        {"t": "status"},
    ],
)
async def test_message_that_breaks_the_field_rules_closes_with_4400(
    harness: Harness, message: dict[str, Any]
) -> None:
    device = await harness.add_device()
    link, _ = await harness.connect(device)
    await link.send(message)
    assert await link.wait_closed() == 4400
    await _nothing_was_processed(harness)


async def test_unknown_message_type_is_ignored_and_counted(harness: Harness) -> None:
    """A newer device may send types this server does not know. The counter still moves on."""
    device = await harness.add_device()
    link, _ = await harness.connect(device)
    await link.send({"t": "future.thing", "x": [1, 2, 3]})
    assert await nothing_arrives(link)
    sale = await harness.open_sale(link)
    assert sale.state == "OPEN"
    await link.close()


async def test_unknown_fields_are_ignored(harness: Harness) -> None:
    device = await harness.add_device()
    link, _ = await harness.connect(device)
    await link.send({**CREATE, "note": "added by a newer firmware"})
    assert (await read_until(link, "sale.qr"))[-1]["ref"] == CREATE["ref"]
    await link.close()


async def test_server_frames_carry_valid_tags_in_counter_order(harness: Harness) -> None:
    """Everything the server sends verifies under K_s with dir S and counters 0, 1, 2, ..."""
    device = await harness.add_device()
    link, _ = await harness.connect(device)
    assert link.recv_seq == 1  # `ready` was frame 0
    await harness.open_sale(link)
    assert link.recv_seq == 2
    await link.send({"t": "sale.create", "ref": "ffffffffffffffff", "amount": 50000})
    closed_then_qr = await read_until(link, "sale.qr")
    assert [m["t"] for m in closed_then_qr] == ["sale.closed", "sale.qr"]
    assert link.recv_seq == 4
    await link.close()


async def test_a_bad_frame_ends_only_its_own_connection(harness: Harness) -> None:
    victim = await harness.add_device()
    attacker = await harness.add_device()
    good, _ = await harness.connect(victim)
    bad, _ = await harness.connect(attacker)
    await bad.send_frame(os.urandom(100))
    assert await bad.wait_closed() == 4403
    sale = await harness.open_sale(good)
    assert sale.device_id == victim.id
    await good.close()


async def test_frames_after_a_close_are_not_processed(harness: Harness) -> None:
    """A bad frame followed at once by a good one: the good one must not be acted on."""
    device = await harness.add_device()
    link, _ = await harness.connect(device)
    assert link.ws is not None
    bad = os.urandom(64)
    good = _sealed(link, CREATE, seq=0)
    await link.ws.send(bad)
    with contextlib.suppress(ConnectionClosed):  # the server may already have closed
        await link.ws.send(good)
    with pytest.raises(LinkClosed):
        await read_until(link, "sale.qr")
    await _nothing_was_processed(harness)
