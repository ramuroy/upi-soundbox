"""Findings 8, 11 and 13: what the background loop does when something is slow or full.

These tests state what should happen. They fail on the reviewed code.
"""
# ruff: noqa: S101

from __future__ import annotations

import asyncio
import contextlib
import time
from pathlib import Path

import pytest

from conftest import Harness, read_until, running_backend
from soundbox.gateways.base import QrStatus

GATEWAY_TIMEOUT = 0.4  # 8 s in the real settings
CANCELLED = 10


async def test_slow_closings_do_not_hold_up_another_shops_sale(
    db_path: Path, monkeypatch: pytest.MonkeyPatch
) -> None:
    """Finding 8. Ten shops cancel while the gateway's close call hangs; an eleventh waits."""
    async with running_backend(
        db_path, gateway_timeout=GATEWAY_TIMEOUT, reconcile_interval=0.05
    ) as harness:

        async def hang(_: str) -> None:
            await asyncio.sleep(3600)

        monkeypatch.setattr(harness.mock, "close_qr", hang)
        waiting, _ = await harness.connect(await harness.add_device())
        await harness.open_sale(waiting)
        harness.clock.advance(299)  # one second before it expires
        for _ in range(CANCELLED):
            link, _ = await harness.connect(await harness.add_device())
            other = await harness.open_sale(link)
            await link.send({"t": "sale.cancel", "sale": other.id})
            await read_until(link, "sale.closed")
            await link.close()
        loop = asyncio.create_task(harness.backend.reconciler.run())
        await asyncio.sleep(0.1)  # the loop is closing the ten QRs now
        harness.clock.advance(1)
        started = time.monotonic()
        await read_until(waiting, "sale.closed", within=30)
        took = time.monotonic() - started
        loop.cancel()
        with contextlib.suppress(asyncio.CancelledError):
            await loop
        await waiting.close()
        print(f"expired after {took:.1f} s, that is {took / GATEWAY_TIMEOUT:.0f} gateway timeouts")
        assert took < 2 * GATEWAY_TIMEOUT


async def test_a_full_disk_does_not_turn_status_checks_into_polling(
    harness: Harness, monkeypatch: pytest.MonkeyPatch
) -> None:
    """Finding 11. A trigger that refuses every change of a sale stands in for the full disk."""
    calls: list[str] = []
    fetch_status = harness.mock.fetch_status

    async def counted(reference: str) -> QrStatus:
        calls.append(reference)
        return await fetch_status(reference)

    monkeypatch.setattr(harness.mock, "fetch_status", counted)
    link, _ = await harness.connect(await harness.add_device())
    await harness.open_sale(link)
    await harness.db(
        lambda conn: conn.execute(
            "CREATE TEMP TRIGGER disk_full BEFORE UPDATE ON main.sales "
            "BEGIN SELECT RAISE(ABORT, 'database or disk is full'); END"
        )
    )
    harness.clock.advance(300)
    for _ in range(60):  # one minute of passes, one a second
        with contextlib.suppress(Exception):
            await harness.backend.reconciler.run_once()
    healthy = (await harness.http.get("/healthz")).status_code
    await link.close()
    print(f"status calls in one minute: {len(calls)}; /healthz answered {healthy}")
    assert len(calls) <= 3


@pytest.mark.parametrize("column", ["next_close_at", "next_status_at"])
async def test_a_pass_does_not_read_every_sale_ever_made(harness: Harness, column: str) -> None:
    """Finding 13. The loop asks these two questions every second, on the only database thread."""
    query = f"SELECT * FROM sales WHERE {column} IS NOT NULL AND {column} <= 0 ORDER BY {column}"  # noqa: S608
    plan = await harness.db(lambda conn: conn.execute(f"EXPLAIN QUERY PLAN {query}").fetchall())
    steps = [row["detail"] for row in plan]
    print(steps)
    assert not any(step.startswith("SCAN sales") and "INDEX" not in step for step in steps)
