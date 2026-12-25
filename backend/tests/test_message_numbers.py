"""Numbers of reliable messages never start again, so a device never swallows a payment.

A device keeps the highest number it has handled for good, and acknowledges a
lower one in silence (protocol section 6). These tests restore old databases and
register devices again, which must not lead there (S-M1; correctness finding 1).
"""

from __future__ import annotations

import asyncio
import logging
import sqlite3
from pathlib import Path

import pytest

from conftest import FIRST_MSG, TEST_MASTER_KEY, Harness, Registered, read_until, running_backend
from soundbox import cli
from soundbox.clock import ManualClock
from soundbox.devsim import DeviceMemory, SimDevice
from soundbox.sales import ledger
from soundbox.store import queries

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
    # The shopkeeper presses Cancel, then the link drops and comes back.
    await sim.cancel()
    await asyncio.sleep(0.2)
    await sim.disconnect()
    await sim.connect()
    await sim.wait_ready()
    await sim.disconnect()
    assert sim.text == "Paid ₹999.00"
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


async def test_messages_waiting_when_the_backup_was_made(db_path: Path, tmp_path: Path) -> None:
    """They come back with their old numbers: heard once if new to the device, silent if not."""
    clock = ManualClock()
    restored = tmp_path / "restored.db"
    async with running_backend(db_path, clock=clock) as harness:
        heard, away = await harness.add_device(), await harness.add_device()
        for device in (heard, away):
            link, _ = await harness.connect(device)
            sale = await harness.open_sale(link)
            await link.close()
            await harness.mock.simulate_payment(sale.gateway_ref or "")
        await harness.db(lambda conn: conn.execute("VACUUM INTO ?", (str(restored),)))
        sim = await harness.sim_ready(heard)
        await sim.wait_until(lambda d: len(d.announcements) == 1)
        memory = sim.memory
        await sim.disconnect()
    clock.advance(3600)
    async with running_backend(restored, clock=clock) as harness:
        again = await harness.sim_ready(heard, memory=memory)
        first_time = await harness.sim_ready(away)
        assert again.announcements == []
        assert len(first_time.announcements) == 1
        for sim in (again, first_time):
            await sim.disconnect()


async def test_numbers_continue_above_what_the_device_reports(
    harness: Harness, caplog: pytest.LogCaptureFixture
) -> None:
    """The restore went along with a clock set back. `last` in `hello` is then the only help."""
    ahead = FIRST_MSG + 86_400_000
    device = await harness.add_device()
    with caplog.at_level(logging.WARNING):
        sim = await harness.sim_ready(device, memory=DeviceMemory(last_msg=ahead))
    (record,) = [r for r in caplog.records if r.getMessage() == "link.numbers_behind"]
    assert record.soundbox_fields["last"] == ahead
    assert record.soundbox_fields["next"] == 1
    await _sell(harness, sim)
    assert [a.kind for a in sim.announcements] == ["paid"]
    assert sim.memory.last_msg == ahead + 1
    # The next connection finds nothing to say about the numbers.
    caplog.clear()
    await sim.disconnect()
    await sim.connect()
    await sim.wait_ready()
    assert "link.numbers_behind" not in caplog.text
    await sim.disconnect()


async def test_a_device_cannot_push_the_numbers_out_of_range(
    harness: Harness, caplog: pytest.LogCaptureFixture
) -> None:
    device = await harness.add_device()
    link = harness.link(device, last=2**53 - 1)
    await link.connect()
    await read_until(link, "ready")
    stored = await harness.db(queries.get_device, device.id)
    assert stored is not None
    assert stored.next_msg < 2**52
    assert any(
        r.getMessage() == "link.numbers_behind" and r.levelno == logging.ERROR
        for r in caplog.records
    )
    await link.close()


async def test_a_device_that_does_not_report_its_number_still_works(harness: Harness) -> None:
    device = await harness.add_device()
    link = harness.link(device)
    await link.open()
    send_text = link.send_text

    async def without_last(text: str) -> None:
        assert text.endswith(',"last":0}')
        await send_text(text.removesuffix(',"last":0}') + "}")

    link.send_text = without_last  # type: ignore[method-assign]
    await link.handshake()
    assert (await read_until(link, "ready"))[-1]["sale"] is None
    await link.close()


def test_numbers_from_the_clock_stay_exact_in_json() -> None:
    year_2200 = 7_258_118_400
    assert year_2200 * 1000 < ledger.HIGHEST_MSG_TO_FOLLOW < 2**53


async def test_a_payment_is_heard_again_if_the_power_failed_while_it_was_spoken(
    harness: Harness,
) -> None:
    """The device acknowledges after speaking, and the server keeps the message until then."""
    device = await harness.add_device()
    sim = await harness.sim_ready(device, speaking_time=30.0)
    await sim.request_sale(12550)
    await sim.wait_until(lambda d: d.state == "SHOWING")
    assert sim.sale is not None
    sale = await harness.sale(sim.sale.sale)
    await harness.mock.simulate_payment(sale.gateway_ref or "")
    await sim.wait_until(lambda d: bool(d.announcements))
    await sim.power_off()
    assert sim.memory.last_msg == 0
    again = await harness.sim_ready(device, memory=sim.memory, speaking_time=0.05)
    await again.wait_until(lambda d: d.memory.last_msg == FIRST_MSG)
    assert [a.amount for a in again.announcements] == [12550]
    await again.disconnect()
