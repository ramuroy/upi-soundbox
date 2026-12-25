"""Findings 7 and 10: a server clock that is set back, and times without a time zone.

These tests state what should happen. They fail on the reviewed code.
"""
# ruff: noqa: S101

from __future__ import annotations

import time
from contextlib import closing
from datetime import datetime, timedelta, timezone
from pathlib import Path

import pytest

from conftest import running_backend
from soundbox import cli
from soundbox.clock import ManualClock
from soundbox.gateways.base import PaymentEvent
from soundbox.sales import ledger
from soundbox.store import connect, migrate

INDIA = timezone(timedelta(hours=5, minutes=30))


async def test_a_device_can_sell_after_a_crash_and_a_clock_set_back(db_path: Path) -> None:
    """Finding 7. The server died while it waited for a QR; its clock was an hour fast."""
    clock = ManualClock()
    async with running_backend(db_path, clock=clock) as harness:
        device = await harness.add_device()
        await harness.db(
            ledger.begin_sale,
            device_id=device.id,
            ref="0" * 16,
            amount=500,
            sale_id="s_waiting_for_a_qr",
            now=clock.now(),
            rate_limit=20,
            rate_window=60,
            recheck_delay=600,
        )
    clock.advance(-3600)
    async with running_backend(db_path, clock=clock) as harness:
        link, _ = await harness.connect(device)
        clock.advance(1800)  # half an hour later it is still refused
        await harness.backend.reconciler.run_once()
        await link.send({"t": "sale.create", "ref": "1" * 16, "amount": 500})
        answer = await link.recv()
        print(f"answer: {answer}")
        await link.close()
        assert answer["t"] == "sale.qr"


async def test_a_slow_day_is_not_rate_limited_after_the_clock_was_set_back(db_path: Path) -> None:
    """Finding 7. One sale a minute, then the clock is put right by half an hour."""
    clock = ManualClock()
    async with running_backend(db_path, clock=clock, sale_rate_limit=20) as harness:
        link, _ = await harness.connect(await harness.add_device())
        for _ in range(25):
            clock.advance(60)
            await harness.open_sale(link)
        clock.advance(-1800)
        await link.send({"t": "sale.create", "ref": "1" * 16, "amount": 500})
        answer = await link.recv()
        while answer["t"] == "sale.closed":  # the sale before it
            answer = await link.recv()
        print(f"answer: {answer}")
        await link.close()
        assert answer.get("code") != "rate"


def test_the_payment_list_shows_the_indian_day(
    tmp_path: Path, monkeypatch: pytest.MonkeyPatch, capsys: pytest.CaptureFixture[str]
) -> None:
    """Finding 10. The container runs in UTC, so 02:30 in India is still the day before."""
    paid_at = datetime(2026, 12, 26, 2, 30, tzinfo=INDIA)
    with closing(connect(tmp_path / "soundbox.db")) as conn:
        migrate(conn)
        ledger.record_notification(
            conn,
            gateway="mock",
            event_id="event-1",
            body_sha256="0" * 64,
            payments=(PaymentEvent("payment-1", None, 500),),
            now=int(paid_at.timestamp()),
        )
    monkeypatch.chdir(tmp_path)  # so that no local settings file is read
    monkeypatch.setenv("SOUNDBOX_DB_PATH", str(tmp_path / "soundbox.db"))
    with monkeypatch.context() as patch:
        patch.setenv("TZ", "UTC")
        time.tzset()
        assert cli.main(["payment", "list"]) == 0
    time.tzset()
    listing = capsys.readouterr().out
    print(listing)
    assert "2026-12-26" in listing or "UTC" in listing
