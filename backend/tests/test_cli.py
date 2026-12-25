"""`soundboxctl`, run in-process against a database file, and against a running backend."""

from __future__ import annotations

import asyncio
import stat
from contextlib import closing
from pathlib import Path

import pytest

from conftest import TEST_MASTER_KEY, Registered, read_until, running_backend
from soundbox import cli, crypto
from soundbox.devsim import LinkClosed
from soundbox.gateways.base import PaymentEvent
from soundbox.sales import ledger
from soundbox.store import connect, queries


@pytest.fixture
def ctl(
    db_path: Path,
    tmp_path: Path,
    monkeypatch: pytest.MonkeyPatch,
    capsys: pytest.CaptureFixture[str],
):
    """Run one soundboxctl command; returns (exit code, stdout, stderr)."""
    monkeypatch.chdir(tmp_path)  # no stray .env is picked up
    monkeypatch.setenv("SOUNDBOX_DB_PATH", str(db_path))
    monkeypatch.setenv("SOUNDBOX_ENV", "production")
    monkeypatch.setenv("SOUNDBOX_MASTER_KEY", TEST_MASTER_KEY.hex())
    monkeypatch.setenv("SOUNDBOX_ALLOW_MOCK", "1")

    def run(*argv: str) -> tuple[int, str, str]:
        code = cli.main(list(argv))
        captured = capsys.readouterr()
        return code, captured.out, captured.err

    return run


def _device_row(db_path: Path, device_id: str):
    conn = connect(db_path)
    try:
        return queries.get_device(conn, device_id)
    finally:
        conn.close()


def test_master_key_prints_a_new_key_each_time(ctl) -> None:
    code, first, _ = ctl("master-key")
    _, second, _ = ctl("master-key")
    assert code == 0
    assert len(bytes.fromhex(first.strip())) == 32
    assert first != second


def test_merchant_add_and_list(ctl) -> None:
    code, out, _ = ctl(
        "merchant", "add", "--name", "Sharma General Store", "--gateway", "mock", "--max", "500000"
    )
    assert (code, out.strip()) == (0, "merchant 1 created")
    code, out, _ = ctl("merchant", "list")
    assert code == 0
    assert "Sharma General Store" in out
    assert "500000" in out
    assert "mock" in out


@pytest.mark.parametrize(
    "arguments",
    [
        ("--name", ""),
        ("--name", "x" * 33),
        ("--name", "Shop", "--gateway", "paypal"),
        ("--name", "Shop", "--min", "99"),
        ("--name", "Shop", "--max", "10000001"),
        ("--name", "Shop", "--min", "5000", "--max", "4000"),
        ("--name", "Shop", "--ttl", "30"),
        ("--name", "Shop", "--ttl", "86400"),
    ],
)
def test_merchant_add_refuses_bad_input(ctl, arguments: tuple[str, ...]) -> None:
    code, out, err = ctl("merchant", "add", "--gateway", "mock", *arguments)
    assert code == 1
    assert out == ""
    assert err.startswith("soundboxctl: ")
    _, listing, _ = ctl("merchant", "list")
    assert "Shop" not in listing


def test_device_add_can_show_the_key_once_and_stores_it_encrypted(ctl, db_path: Path) -> None:
    ctl("merchant", "add", "--name", "Shop", "--gateway", "mock")
    code, out, _ = ctl("device", "add", "--merchant", "1", "--show-key")
    assert code == 0
    lines = out.strip().splitlines()
    device_id = lines[0].split()[1]
    key = bytes.fromhex(lines[-1])
    assert len(device_id) == 16
    assert len(key) == 32

    device = _device_row(db_path, device_id)
    assert device is not None
    assert key not in device.key_enc
    assert key.hex().encode() not in db_path.read_bytes()
    assert crypto.KeyVault(TEST_MASTER_KEY).unwrap(device_id, device.key_enc) == key
    # Listing never shows a key.
    _, listing, _ = ctl("device", "list")
    assert device_id in listing
    assert key.hex() not in listing


def test_device_add_can_write_the_key_to_a_private_file(ctl, tmp_path: Path) -> None:
    ctl("merchant", "add", "--name", "Shop", "--gateway", "mock")
    key_file = tmp_path / "bench" / "device.key"
    key_file.parent.mkdir()
    code, out, _ = ctl("device", "add", "--merchant", "1", "--key-out", str(key_file))
    assert code == 0
    key_hex = key_file.read_text().strip()
    assert len(bytes.fromhex(key_hex)) == 32
    assert key_hex not in out
    assert stat.S_IMODE(key_file.stat().st_mode) == 0o600
    # It never overwrites a key file, and registers nothing when it cannot write.
    code, _, err = ctl("device", "add", "--merchant", "1", "--key-out", str(key_file))
    assert code == 1
    assert "already exists" in err
    assert key_file.read_text().strip() == key_hex
    _, listing, _ = ctl("device", "list")
    assert len(listing.strip().splitlines()) == 2  # the header and one device


def test_device_add_imports_a_key_made_elsewhere(ctl, tmp_path: Path, db_path: Path) -> None:
    ctl("merchant", "add", "--name", "Shop", "--gateway", "mock")
    key = bytes(range(32))
    key_file = tmp_path / "made-at-the-bench.key"
    key_file.write_text(key.hex() + "\n")
    code, out, _ = ctl(
        "device", "add", "--merchant", "1", "--id", "0123456789abcdef", "--key-file", str(key_file)
    )
    assert code == 0
    assert key.hex() not in out
    device = _device_row(db_path, "0123456789abcdef")
    assert device is not None
    assert crypto.KeyVault(TEST_MASTER_KEY).unwrap(device.id, device.key_enc) == key


@pytest.mark.parametrize(
    "arguments",
    [
        ("--merchant", "99"),
        ("--merchant", "1", "--id", "XYZ"),
        ("--merchant", "1", "--id", "0123456789ABCDEF"),
        ("--merchant", "1", "--key-file", "/nonexistent/key"),
    ],
)
def test_device_add_refuses_bad_input(ctl, arguments: tuple[str, ...]) -> None:
    ctl("merchant", "add", "--name", "Shop", "--gateway", "mock")
    code, _, err = ctl("device", "add", "--show-key", *arguments)
    assert code == 1
    assert err.startswith("soundboxctl: ")
    _, listing, _ = ctl("device", "list")
    assert len(listing.strip().splitlines()) == 1


def test_device_add_refuses_a_short_key_and_a_duplicate_id(ctl, tmp_path: Path) -> None:
    ctl("merchant", "add", "--name", "Shop", "--gateway", "mock")
    short = tmp_path / "short.key"
    short.write_text("abcd")
    assert ctl("device", "add", "--merchant", "1", "--key-file", str(short))[0] == 1
    assert ctl("device", "add", "--merchant", "1", "--id", "00000000000000aa", "--show-key")[0] == 0
    code, _, err = ctl("device", "add", "--merchant", "1", "--id", "00000000000000aa", "--show-key")
    assert code == 1
    assert "exists already" in err


def test_device_add_needs_the_master_key(ctl, monkeypatch: pytest.MonkeyPatch) -> None:
    ctl("merchant", "add", "--name", "Shop", "--gateway", "mock")
    monkeypatch.delenv("SOUNDBOX_MASTER_KEY")
    code, out, err = ctl("device", "add", "--merchant", "1", "--show-key")
    assert code == 1
    assert "SOUNDBOX_MASTER_KEY" in err
    assert out == ""
    # Commands that touch no key still work without it.
    assert ctl("device", "list")[0] == 0
    assert ctl("sale", "list")[0] == 0


def test_enable_and_disable(ctl, db_path: Path) -> None:
    ctl("merchant", "add", "--name", "Shop", "--gateway", "mock")
    ctl("device", "add", "--merchant", "1", "--id", "00000000000000aa", "--show-key")
    assert ctl("device", "disable", "00000000000000aa")[0] == 0
    device = _device_row(db_path, "00000000000000aa")
    assert device is not None
    assert device.enabled is False
    assert ctl("device", "enable", "00000000000000aa")[0] == 0
    assert ctl("device", "disable", "ffffffffffffffff")[0] == 1
    assert ctl("merchant", "disable", "1")[0] == 0
    assert "False" in ctl("merchant", "list")[1]
    assert ctl("merchant", "enable", "7")[0] == 1


def test_firmware_offer_show_and_clear(ctl) -> None:
    assert ctl("firmware", "show")[1].strip() == "no firmware is offered"
    good = ("--version", "1.2.0", "--url", "https://fw.example.test/1.2.0.bin")
    good += ("--sha256", "ab" * 32, "--size", "1048576")
    assert ctl("firmware", "offer", *good)[0] == 0
    assert "1.2.0" in ctl("firmware", "show")[1]
    for bad in (
        (
            "--version",
            "1.3.0",
            "--url",
            "http://fw.example.test/x",
            "--sha256",
            "ab" * 32,
            "--size",
            "1",
        ),
        (
            "--version",
            "1.3.0",
            "--url",
            "https://fw.example.test/x",
            "--sha256",
            "zz",
            "--size",
            "1",
        ),
        (
            "--version",
            "1.3.0",
            "--url",
            "https://fw.example.test/x",
            "--sha256",
            "ab" * 32,
            "--size",
            "0",
        ),
        (
            "--version",
            "v" * 33,
            "--url",
            "https://fw.example.test/x",
            "--sha256",
            "ab" * 32,
            "--size",
            "1",
        ),
    ):
        assert ctl("firmware", "offer", *bad)[0] == 1
    assert "1.2.0" in ctl("firmware", "show")[1]  # a refused offer changes nothing
    assert ctl("firmware", "clear")[0] == 0
    assert ctl("firmware", "show")[1].strip() == "no firmware is offered"


async def test_registered_device_connects_sells_and_shows_up_in_the_listings(
    ctl, db_path: Path
) -> None:
    """The bench flow of architecture 6.5: register with soundboxctl, then the device connects."""
    ctl("merchant", "add", "--name", "Sharma General Store", "--gateway", "mock")
    _, out, _ = ctl("device", "add", "--merchant", "1", "--show-key")
    lines = out.strip().splitlines()
    device = Registered(id=lines[0].split()[1], key=bytes.fromhex(lines[-1]), merchant_id=1)

    async with running_backend(db_path) as harness:
        link, messages = await harness.connect(device)
        assert messages[-1]["cfg"]["payee"] == "Sharma General Store"
        sale = await harness.open_sale(link, amount=12550)
        assert sale.gateway_ref is not None
        await harness.mock.simulate_payment(sale.gateway_ref)
        await read_until(link, "sale.paid")

        code, out, _ = ctl("sale", "list")
        assert code == 0
        assert sale.id in out
        assert "125.50" in out
        assert "PAID" in out
        assert sale.id in ctl("sale", "list", "--device", device.id)[1]
        assert sale.id not in ctl("sale", "list", "--device", "ffffffffffffffff")[1]
        payments = ctl("payment", "list")[1]
        assert "de***@mockbank" in payments
        assert "demo.customer" not in payments
        assert "0 of 0 shown" in ctl("payment", "list", "--kind", "orphan")[1]

        # Disabled from the command line while the backend runs: the next handshake is refused.
        await link.close()
        ctl("device", "disable", device.id)
        with pytest.raises(LinkClosed, match="4401"):
            await harness.link(device).connect()
        ctl("device", "enable", device.id)
        link, _ = await harness.connect(device)
        await link.close()


async def test_firmware_offer_is_sent_after_ready_when_the_version_differs(
    ctl, db_path: Path
) -> None:
    ctl("merchant", "add", "--name", "Shop", "--gateway", "mock")
    _, out, _ = ctl("device", "add", "--merchant", "1", "--show-key")
    lines = out.strip().splitlines()
    device = Registered(id=lines[0].split()[1], key=bytes.fromhex(lines[-1]), merchant_id=1)
    url = "https://fw.example.test/1.2.0.bin"
    ctl("firmware", "offer", "--version", "1.2.0", "--url", url, "--sha256", "ab" * 32,
        "--size", "1048576")  # fmt: skip

    async with running_backend(db_path) as harness:
        old = harness.link(device, fw="1.1.0")
        await old.connect()
        messages = await read_until(old, "ota.offer")
        assert [m["t"] for m in messages] == ["ready", "ota.offer"]
        assert messages[-1] == {
            "t": "ota.offer",
            "version": "1.2.0",
            "url": url,
            "sha256": "ab" * 32,
            "size": 1048576,
        }
        await old.send({"t": "ota.result", "version": "1.2.0", "ok": False, "detail": "bad hash"})
        await old.send({"t": "ack", "msg": 1})  # something after it, to know it was handled
        await old.close()

        current = harness.sim(device, fw="1.2.0")
        await current.connect()
        await current.wait_ready()
        assert current.offer is None  # already on the offered version
        await current.disconnect()

        results = await harness.db(
            lambda conn: [
                tuple(r) for r in conn.execute("SELECT version, ok, detail FROM ota_results")
            ]
        )
        assert results == [("1.2.0", 0, "bad hash")]


def test_the_new_key_is_only_shown_when_asked_for(ctl) -> None:
    """S-n5: on the screen it would stay in the terminal's history."""
    ctl("merchant", "add", "--name", "Shop", "--gateway", "mock")
    code, out, err = ctl("device", "add", "--merchant", "1")
    assert code == 1
    assert out == ""
    assert "--key-out" in err
    assert "0 of" not in ctl("device", "list")[1]


def test_production_has_no_default_gateway_and_refuses_the_mock(
    ctl, monkeypatch: pytest.MonkeyPatch
) -> None:
    """S-m7."""
    code, _, err = ctl("merchant", "add", "--name", "Shop")
    assert (code, "--gateway is missing" in err) == (1, True)
    monkeypatch.delenv("SOUNDBOX_ALLOW_MOCK")
    code, _, err = ctl("merchant", "add", "--name", "Shop", "--gateway", "mock")
    assert (code, "SOUNDBOX_ALLOW_MOCK" in err) == (1, True)
    assert ctl("merchant", "add", "--name", "Shop", "--gateway", "cashfree")[0] == 0
    monkeypatch.setenv("SOUNDBOX_ENV", "dev")
    assert ctl("merchant", "add", "--name", "Shop")[0] == 0


def test_the_shortest_sale_depends_on_the_gateway(ctl) -> None:
    """Note 15: with Cashfree the countdown ends 30 s before the sale does."""
    shop = ("merchant", "add", "--name", "Shop", "--gateway")
    assert ctl(*shop, "mock", "--ttl", "90")[0] == 0
    code, _, err = ctl(*shop, "cashfree", "--ttl", "119")
    assert (code, "120" in err) == (1, True)
    assert ctl(*shop, "cashfree", "--ttl", "120")[0] == 0


def test_a_listing_shows_control_characters_and_does_not_send_them(ctl, db_path: Path) -> None:
    """S-m4: an old row may hold what `hello` no longer accepts."""
    ctl("merchant", "add", "--name", "\x1b[2J\u202eShop राम", "--gateway", "mock")
    listing = ctl("merchant", "list")[1]
    assert "\x1b" not in listing
    assert "\\x1b[2J\\u202eShop राम" in listing


def test_a_cut_listing_says_so(ctl, db_path: Path) -> None:
    """Correctness finding 10."""
    ctl("sale", "list")  # makes the database
    with closing(connect(db_path)) as conn:
        for n in range(3):
            payment = PaymentEvent(f"p{n}", None, 500)
            ledger.record_notification(
                conn, gateway="mock", event_id=f"e{n}", body_sha256="0" * 64,
                payments=[payment], now=n,
            )  # fmt: skip
    assert "2 of 3 shown" in ctl("payment", "list", "--limit", "2")[1]
    assert "3 of 3 shown" in ctl("payment", "list")[1]
    assert "0 of 0 shown" in ctl("sale", "list")[1]


async def test_sale_check_has_the_running_server_ask_the_gateway(
    ctl, db_path: Path, monkeypatch: pytest.MonkeyPatch
) -> None:
    async with running_backend(db_path, run_reconciler=True, reconcile_interval=0.05) as harness:
        link, _ = await harness.connect(await harness.add_device())
        sale = await harness.open_sale(link)
        code, _, err = await asyncio.to_thread(ctl, "sale", "check", sale.id)
        assert (code, "still open" in err) == (1, True)
        await link.send({"t": "sale.cancel", "sale": sale.id})
        await read_until(link, "sale.closed")
        harness.mock.deliver_webhooks = False
        await harness.mock.simulate_payment(sale.gateway_ref or "", after_close=True)
        code, out, _ = await asyncio.to_thread(ctl, "sale", "check", sale.id)
        assert (code, out.startswith(f"sale {sale.id} is PAID_LATE")) == (0, True)
        assert (await read_until(link, "sale.paid"))[-1]["late"] is True
        assert "is PAID_LATE" in ctl("sale", "check", sale.id)[1]
        await link.close()
    assert ctl("sale", "check", "s_none")[0] == 1


def test_sale_check_says_when_no_server_is_running(
    ctl, db_path: Path, monkeypatch: pytest.MonkeyPatch
) -> None:
    ctl("sale", "list")
    monkeypatch.setattr(cli, "CHECK_PATIENCE", 0.3)
    with closing(connect(db_path)) as conn:
        conn.execute("PRAGMA foreign_keys = OFF")
        conn.execute(
            "INSERT INTO sales (id, device_id, ref, amount, state, gateway, gateway_ref, "
            "created_at, expires_at) "
            "VALUES ('s_1', 'd', '0123456789abcdef', 100, 'EXPIRED', 'mock', 'g', 1, 2)"
        )
    code, _, err = ctl("sale", "check", "s_1")
    assert (code, "no server" in err) == (1, True)
