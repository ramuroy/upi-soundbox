"""The handshake of docs/protocol.md section 3, against the real server over a real WebSocket."""

from __future__ import annotations

import asyncio
import json
import os
import time
from pathlib import Path
from typing import Any

import pytest
from websockets.asyncio.client import connect
from websockets.exceptions import InvalidStatus

from conftest import Harness, Registered, drain, raw_socket, read_until, running_backend
from soundbox import crypto
from soundbox.devsim import DeviceLink, LinkClosed
from soundbox.link import wire
from soundbox.store import queries

FAIL_DELAY = 0.5  # protocol section 3, server rule 3


def _hello(**changes: Any) -> str:
    """A well-formed `hello` (with a proof that is merely wrong), then one field changed."""
    hello = {"t": "hello", "v": 1, "id": "0123456789abcdef", "nd": "00" * 16, "proof": "00" * 32}
    return json.dumps({**hello, "fw": "x", **changes})


async def _refusal(link: DeviceLink, **handshake: Any) -> tuple[int, str, float]:
    """Open, send `hello`, and return (close code, close reason, seconds from hello to close)."""
    await link.open()
    assert link.ws is not None
    started = time.monotonic()
    with pytest.raises(LinkClosed) as caught:
        await link.handshake(**handshake)
    elapsed = time.monotonic() - started
    return caught.value.code, link.ws.close_reason or "", elapsed


async def test_handshake_succeeds_and_ready_follows(harness: Harness) -> None:
    device = await harness.add_device()
    link, messages = await harness.connect(device)
    assert [m["t"] for m in messages] == ["ready"]
    ready = messages[0]
    assert ready["time"] == harness.clock.now()
    assert ready["sale"] is None
    assert ready["cfg"] == {
        "payee": "Test Kirana",
        "min": 100,
        "max": 10_000_000,
        "ttl": 300,
        "lang": "en",
    }
    assert harness.backend.hub.is_connected(device.id)
    await link.close()


async def test_server_selects_the_subprotocol(harness: Harness) -> None:
    device = await harness.add_device()
    link = harness.link(device)
    await link.open()
    assert link.ws is not None
    assert link.ws.subprotocol == "upisb.v1"
    await link.close()


async def test_connection_without_the_subprotocol_is_refused(harness: Harness) -> None:
    with pytest.raises(InvalidStatus) as caught:
        await connect(harness.link_url)
    assert caught.value.response.status_code == 403
    with pytest.raises(InvalidStatus):
        await raw_socket(harness, "upisb.v2")


async def test_challenge_is_fresh_for_every_connection(harness: Harness) -> None:
    seen = set()
    for _ in range(5):
        async with raw_socket(harness) as ws:
            challenge = json.loads(await ws.recv())
            assert challenge["t"] == "challenge"
            assert wire.is_hex(challenge["ns"], 32)
            seen.add(challenge["ns"])
    assert len(seen) == 5


async def test_wrong_proof_is_refused_with_4401_after_the_delay(harness: Harness) -> None:
    device = await harness.add_device()
    code, _, elapsed = await _refusal(harness.link(device), proof=os.urandom(32))
    assert code == 4401
    assert elapsed >= FAIL_DELAY
    assert not harness.backend.hub.is_connected(device.id)


async def test_unknown_disabled_and_wrong_proof_look_the_same(harness: Harness) -> None:
    """Same code, same reason, same delay: a client cannot tell which of the three it hit."""
    known = await harness.add_device()
    disabled = await harness.add_device()
    await harness.db(queries.set_device_enabled, disabled.id, False)
    unknown = Registered(id=crypto.new_device_id(), key=os.urandom(32), merchant_id=0)

    wrong_proof = await _refusal(harness.link(known), proof=os.urandom(32))
    wrong_key = await _refusal(DeviceLink(harness.link_url, known.id, os.urandom(32)))
    disabled_right_proof = await _refusal(harness.link(disabled))
    unknown_device = await _refusal(harness.link(unknown))

    outcomes = [wrong_proof, wrong_key, disabled_right_proof, unknown_device]
    assert {code for code, _, _ in outcomes} == {4401}
    assert len({reason for _, reason, _ in outcomes}) == 1
    for _, _, elapsed in outcomes:
        assert FAIL_DELAY <= elapsed < FAIL_DELAY + 0.4


async def test_refused_device_never_receives_welcome_or_anything_else(harness: Harness) -> None:
    device = await harness.add_device()
    async with raw_socket(harness) as ws:
        ns = bytes.fromhex(json.loads(await ws.recv())["ns"])
        nd = os.urandom(16)
        await ws.send(wire.hello_text(device.id, nd, os.urandom(32), "x"))
        assert ns  # the challenge is the only thing the server ever sent
        assert await drain(ws) == ([], 4401)


async def test_disabled_device_is_refused_and_enabled_again_connects(harness: Harness) -> None:
    device = await harness.add_device()
    await harness.db(queries.set_device_enabled, device.id, False)
    code, _, _ = await _refusal(harness.link(device))
    assert code == 4401
    await harness.db(queries.set_device_enabled, device.id, True)
    link, _ = await harness.connect(device)
    await link.close()


async def test_proof_for_another_devices_id_is_refused(harness: Harness) -> None:
    """A stolen device's key gives nothing against another device (guarantee G5)."""
    stolen = await harness.add_device()
    victim = await harness.add_device()
    code, _, _ = await _refusal(DeviceLink(harness.link_url, victim.id, stolen.key))
    assert code == 4401
    assert not harness.backend.hub.is_connected(victim.id)


async def test_replayed_hello_is_refused(harness: Harness) -> None:
    """A recorded `hello` fails on a new connection, because the server's nonce is new."""
    device = await harness.add_device()
    async with raw_socket(harness) as ws:
        ns = bytes.fromhex(json.loads(await ws.recv())["ns"])
        nd = os.urandom(16)
        ctx = crypto.handshake_context(device.id, ns, nd)
        recorded = wire.hello_text(device.id, nd, crypto.device_proof(device.key, ctx), "x")
        await ws.send(recorded)
        assert json.loads(await ws.recv())["t"] == "welcome"
    async with raw_socket(harness) as ws:
        await ws.recv()
        await ws.send(recorded)
        assert await drain(ws) == ([], 4401)


async def test_server_proof_cannot_be_used_as_a_device_proof(harness: Harness) -> None:
    device = await harness.add_device()
    async with raw_socket(harness) as ws:
        ns = bytes.fromhex(json.loads(await ws.recv())["ns"])
        nd = os.urandom(16)
        ctx = crypto.handshake_context(device.id, ns, nd)
        await ws.send(wire.hello_text(device.id, nd, crypto.server_proof(device.key, ctx), "x"))
        assert await drain(ws) == ([], 4401)


@pytest.mark.parametrize(
    "hello",
    [
        "not json",
        "{}",
        "[]",
        '{"t":"hello"}',
        _hello(v=2),
        _hello(id="0123456789ABCDEF"),
        _hello(nd="00" * 15),
        _hello(proof="00" * 31),
        _hello(fw="f" * 33),
        '{"t":"sale.create","ref":"00112233aabbccdd","amount":12550}',
        "x" * 2000,
    ],
)
async def test_malformed_hello_closes_with_4400(harness: Harness, hello: str) -> None:
    async with raw_socket(harness) as ws:
        await ws.recv()
        await ws.send(hello)
        assert await drain(ws) == ([], 4400)
    assert await harness.count("sales") == 0


async def test_binary_frame_before_the_handshake_closes_with_4400(harness: Harness) -> None:
    async with raw_socket(harness) as ws:
        await ws.recv()
        await ws.send(os.urandom(64))
        assert await drain(ws) == ([], 4400)


async def test_request_sent_instead_of_hello_creates_nothing(harness: Harness) -> None:
    """No other frame is accepted before the handshake completes."""
    device = await harness.add_device()
    k_s = os.urandom(32)
    request = wire.encode({"t": "sale.create", "ref": "00112233aabbccdd", "amount": 12550})
    async with raw_socket(harness) as ws:
        await ws.recv()
        await ws.send(wire.seal(k_s, crypto.DIR_DEVICE, 0, request))
        assert await drain(ws) == ([], 4400)
    assert await harness.count("sales") == 0
    assert not harness.backend.hub.is_connected(device.id)


async def test_handshake_timeout_closes_with_4408(db_path: Path) -> None:
    async with running_backend(db_path, handshake_timeout=0.3) as harness:
        started = time.monotonic()
        async with raw_socket(harness) as ws:
            await ws.recv()
            assert await drain(ws) == ([], 4408)
        assert 0.3 <= time.monotonic() - started < 1.5


async def test_rate_limit_per_address_closes_with_4429_before_hello(db_path: Path) -> None:
    async with running_backend(db_path, address_fail_limit=3, handshake_fail_delay=0.0) as harness:
        device = await harness.add_device()
        for _ in range(3):
            code, _, _ = await _refusal(harness.link(device), proof=os.urandom(32))
            assert code == 4401
        async with raw_socket(harness) as ws:
            # Closed at once: no challenge is sent and no hello is read.
            assert await drain(ws) == ([], 4429)
        # Even the right key is kept out while the address is over the limit.
        with pytest.raises(LinkClosed) as caught:
            await harness.link(device).connect()
        assert caught.value.code == 4429


async def test_rate_limit_counts_malformed_and_timed_out_handshakes(db_path: Path) -> None:
    async with running_backend(db_path, address_fail_limit=2, handshake_timeout=0.2) as harness:
        async with raw_socket(harness) as ws:
            await ws.recv()
            await ws.send("garbage")
            assert await drain(ws) == ([], 4400)
        async with raw_socket(harness) as ws:
            received, code = await drain(ws)
            assert (len(received), code) == (1, 4408)  # the challenge, then the timeout
        async with raw_socket(harness) as ws:
            assert await drain(ws) == ([], 4429)


async def test_rate_limit_window_passes(db_path: Path) -> None:
    async with running_backend(
        db_path, address_fail_limit=1, fail_window=0.4, handshake_fail_delay=0.0
    ) as harness:
        device = await harness.add_device()
        await _refusal(harness.link(device), proof=os.urandom(32))
        with pytest.raises(LinkClosed) as caught:
            await harness.link(device).connect()
        assert caught.value.code == 4429
        await asyncio.sleep(0.5)
        link, _ = await harness.connect(device)
        await link.close()


async def test_rate_limit_per_device_id(db_path: Path) -> None:
    """Past the per-device limit a failed handshake is told to back off, with the usual delay."""
    async with running_backend(db_path, device_fail_limit=2, handshake_fail_delay=0.1) as harness:
        device = await harness.add_device()
        other = await harness.add_device()
        for _ in range(2):
            code, _, _ = await _refusal(harness.link(device), proof=os.urandom(32))
            assert code == 4401
        code, _, elapsed = await _refusal(harness.link(device), proof=os.urandom(32))
        assert code == 4429
        assert elapsed >= 0.1
        # Another device is not affected.
        code, _, _ = await _refusal(harness.link(other), proof=os.urandom(32))
        assert code == 4401
        # The real device is not locked out by someone who only knows its ID.
        link, _ = await harness.connect(device)
        await link.close()


async def test_successful_handshakes_are_not_counted_as_failures(db_path: Path) -> None:
    async with running_backend(db_path, address_fail_limit=2, device_fail_limit=2) as harness:
        device = await harness.add_device()
        for _ in range(5):
            link, _ = await harness.connect(device)
            await link.close()


async def test_second_connection_replaces_the_first_with_4409(harness: Harness) -> None:
    device = await harness.add_device()
    first, _ = await harness.connect(device)
    second, _ = await harness.connect(device)
    assert await first.wait_closed() == 4409
    # The new connection works, and requests on it are answered.
    sale = await harness.open_sale(second)
    assert sale.state == "OPEN"
    assert harness.backend.hub.is_connected(device.id)
    await second.close()


async def test_replaced_connection_cannot_act(harness: Harness) -> None:
    device = await harness.add_device()
    first, _ = await harness.connect(device)
    second, _ = await harness.connect(device)
    assert await first.wait_closed() == 4409
    with pytest.raises(LinkClosed):
        await first.send({"t": "sale.create", "ref": "00112233aabbccdd", "amount": 12550})
    assert await harness.count("sales") == 0
    await second.close()


async def test_failed_handshake_does_not_replace_a_live_connection(harness: Harness) -> None:
    device = await harness.add_device()
    good, _ = await harness.connect(device)
    code, _, _ = await _refusal(harness.link(device), proof=os.urandom(32))
    assert code == 4401
    assert good.is_open
    sale = await harness.open_sale(good)
    assert sale.state == "OPEN"
    await good.close()


async def test_each_connection_has_its_own_session_key(harness: Harness) -> None:
    device = await harness.add_device()
    first, _ = await harness.connect(device)
    first_key = first.k_s
    await first.close()
    second, _ = await harness.connect(device)
    assert second.k_s != first_key
    assert len(second.k_s) == 32
    await second.close()


async def test_fw_is_recorded_but_decides_nothing(harness: Harness) -> None:
    device = await harness.add_device()
    link = harness.link(device, fw="9.9.9-anything")
    await link.connect()
    await read_until(link, "ready")
    stored = await harness.db(queries.get_device, device.id)
    assert stored is not None
    assert stored.fw == "9.9.9-anything"
    assert stored.last_seen == harness.clock.now()
    await link.close()


async def test_disconnect_forgets_the_session(harness: Harness) -> None:
    device = await harness.add_device()
    link, _ = await harness.connect(device)
    await link.close()
    async with asyncio.timeout(2):
        while harness.backend.hub.is_connected(device.id):
            await asyncio.sleep(0.01)
