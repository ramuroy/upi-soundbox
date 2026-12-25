"""Finding 1: message numbers that start again make the device swallow payments.

These tests state what should happen. They fail on the reviewed code.
"""
# ruff: noqa: S101

from __future__ import annotations

import asyncio
import sqlite3
from pathlib import Path

import pytest

from conftest import TEST_MASTER_KEY, Harness, Registered, running_backend
from soundbox import cli
from soundbox.clock import ManualClock
from soundbox.devsim import SimDevice

SALES_BEFORE = 3


async def _sell(harness: Harness, sim: SimDevice, amount: int = 12550) -> str:
    """One sale, paid by the customer. Returns its ID as soon as the device was told."""
    harness.clock.advance(60)
    await sim.request_sale(amount)
    await sim.wait_until(lambda d: d.state == "SHOWING")
    assert sim.sale is not None
    sale = await harness.sale(sim.sale.sale)
    await harness.mock_pay(sale.gateway_ref or "")
    await sim.wait_until(
        lambda d: any(m["t"] == "sale.paid" and m["sale"] == sale.id for m in d.received)
    )
    await asyncio.sleep(0.1)  # let the acknowledgement arrive
    return sale.id


async def _sell_and_look(harness: Harness, device: Registered, sim: SimDevice) -> None:
    """The first sale after the change must be heard, and never be called unpaid."""
    await sim.connect()
    await sim.wait_ready()
    sale_id = await _sell(harness, sim, amount=99900)
    row = await harness.sale(sale_id)
    acked = await harness.db(
        lambda conn: conn.execute("SELECT COUNT(*) FROM outbox WHERE acked_at IS NULL").fetchone()
    )
    screen_after_payment = sim.text
    # The shopkeeper presses Cancel, then the link drops and comes back.
    await sim.cancel()
    await asyncio.sleep(0.2)
    screen_after_cancel = sim.text
    await sim.disconnect()
    await sim.connect()
    await sim.wait_ready()
    print(f"server: sale {row.state}, unacknowledged messages {acked[0]}")
    print(f"device: announcements {sim.announcements}")
    print(f"screen after the payment:  {screen_after_payment}")
    print(f"screen after Cancel:       {screen_after_cancel}")
    print(f"screen after a reconnect:  {sim.text}")
    await sim.disconnect()
    assert row.state == "PAID"
    assert [a.amount for a in sim.announcements] == [99900]


async def test_payment_is_heard_after_a_backup_was_restored(db_path: Path, tmp_path: Path) -> None:
    clock = ManualClock()
    restored = tmp_path / "restored.db"
    async with running_backend(db_path, clock=clock) as harness:
        device = await harness.add_device()

        def backup(conn: sqlite3.Connection) -> None:
            target = sqlite3.connect(restored)
            conn.backup(target)
            target.close()

        await harness.db(backup)
        sim = await harness.sim_ready(device)
        for _ in range(SALES_BEFORE):
            await _sell(harness, sim)
        memory = sim.memory
        assert memory.last_msg >= SALES_BEFORE
        await sim.disconnect()
    async with running_backend(restored, clock=clock) as harness:
        await _sell_and_look(harness, device, harness.sim(device, memory=memory))


async def test_payment_is_heard_after_the_device_was_registered_again(
    db_path: Path, tmp_path: Path, monkeypatch: pytest.MonkeyPatch
) -> None:
    """The master key or the database is lost, so the device is registered in a new database.

    Its ID and key are burned in, so `device add --id --key-file` is the way back.
    """
    clock = ManualClock()
    async with running_backend(db_path, clock=clock) as harness:
        device = await harness.add_device()
        sim = await harness.sim_ready(device)
        for _ in range(SALES_BEFORE):
            await _sell(harness, sim)
        memory = sim.memory
        await sim.disconnect()
    new_db, key_file = tmp_path / "new.db", tmp_path / "bench.key"
    key_file.write_text(device.key.hex())
    monkeypatch.chdir(tmp_path)  # so that no local settings file is read
    monkeypatch.setenv("SOUNDBOX_ENV", "test")
    monkeypatch.setenv("SOUNDBOX_MASTER_KEY", TEST_MASTER_KEY.hex())
    monkeypatch.setenv("SOUNDBOX_DB_PATH", str(new_db))
    assert cli.main(["merchant", "add", "--name", "Test Kirana"]) == 0
    add = ["device", "add", "--merchant", "1", "--id", device.id, "--key-file", str(key_file)]
    assert cli.main(add) == 0
    async with running_backend(new_db, clock=clock) as harness:
        await _sell_and_look(harness, device, harness.sim(device, memory=memory))
