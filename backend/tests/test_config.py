"""Configuration from the environment, and the rule that production needs real secrets."""

from __future__ import annotations

from pathlib import Path

import pytest

from soundbox import mockpay
from soundbox.clock import ManualClock
from soundbox.config import DEV_MASTER_KEY, ConfigError, Settings, load_env_file, secret_from_env
from soundbox.gateways import build_adapters
from soundbox.gateways.mock import DEV_WEBHOOK_SECRET

TEST_KEY_HEX = "7e57" * 16  # a test value
PRODUCTION = {"SOUNDBOX_MASTER_KEY": TEST_KEY_HEX, "SOUNDBOX_GATEWAYS": "cashfree"}
DEMO = {**PRODUCTION, "SOUNDBOX_GATEWAYS": "mock", "SOUNDBOX_ALLOW_MOCK": "1"}


def test_production_is_the_default_and_refuses_to_start_without_a_master_key() -> None:
    with pytest.raises(ConfigError, match="SOUNDBOX_MASTER_KEY"):
        Settings.from_env({})
    with pytest.raises(ConfigError, match="SOUNDBOX_MASTER_KEY"):
        Settings.from_env({"SOUNDBOX_ENV": "production", "SOUNDBOX_MASTER_KEY": "  "})


def test_production_accepts_a_real_key() -> None:
    settings = Settings.from_env(PRODUCTION)
    assert settings.is_production
    assert settings.master_key == bytes.fromhex(TEST_KEY_HEX)


def test_production_refuses_the_public_development_key() -> None:
    with pytest.raises(ConfigError, match="development key"):
        Settings.from_env({"SOUNDBOX_MASTER_KEY": DEV_MASTER_KEY.hex()})


@pytest.mark.parametrize("value", ["abc", "zz" * 32, "ab" * 31, "ab" * 33])
def test_a_malformed_master_key_is_refused_in_every_mode(value: str) -> None:
    for mode in ("production", "dev", "test"):
        with pytest.raises(ConfigError, match="64 hex"):
            Settings.from_env({"SOUNDBOX_ENV": mode, "SOUNDBOX_MASTER_KEY": value})


@pytest.mark.parametrize("mode", ["dev", "test"])
def test_dev_and_test_modes_fall_back_to_the_public_key(mode: str) -> None:
    settings = Settings.from_env({"SOUNDBOX_ENV": mode})
    assert settings.master_key == DEV_MASTER_KEY
    assert not settings.is_production


def test_unknown_mode_is_refused() -> None:
    with pytest.raises(ConfigError, match="SOUNDBOX_ENV"):
        Settings.from_env({"SOUNDBOX_ENV": "staging", "SOUNDBOX_MASTER_KEY": TEST_KEY_HEX})


def test_settings_repr_does_not_show_secrets() -> None:
    env = {**PRODUCTION, "SOUNDBOX_MOCK_WEBHOOK_SECRET": "s3cret-test-value"}
    text = repr(Settings.from_env(env))
    assert TEST_KEY_HEX not in text
    assert str(bytes.fromhex(TEST_KEY_HEX)) not in text
    assert "s3cret-test-value" not in text


def test_values_are_read_from_the_environment() -> None:
    settings = Settings.from_env(
        {
            "SOUNDBOX_ENV": "dev",
            "SOUNDBOX_PORT": "9001",
            "SOUNDBOX_DB_PATH": "/var/lib/soundbox/x.db",
            "SOUNDBOX_GATEWAYS": "mock, Mock ,",
            "SOUNDBOX_PUBLIC_URL": "https://pay.example.test/",
        }
    )
    assert settings.port == 9001
    assert settings.db_path == Path("/var/lib/soundbox/x.db")
    assert settings.gateways == ("mock", "mock")
    assert settings.public_url == "https://pay.example.test"
    with pytest.raises(ConfigError, match="SOUNDBOX_PORT"):
        Settings.from_env({"SOUNDBOX_ENV": "dev", "SOUNDBOX_PORT": "http"})


def test_handshake_defaults_match_the_protocol() -> None:
    settings = Settings.from_env({"SOUNDBOX_ENV": "dev"})
    assert settings.handshake_timeout == 10.0
    assert settings.handshake_fail_delay == 0.5
    assert settings.ws_ping_interval + settings.ws_ping_timeout == 60.0


def test_production_refuses_missing_short_or_default_gateway_secrets() -> None:
    name = "SOUNDBOX_MOCK_WEBHOOK_SECRET"
    for value in ("", "short", DEV_WEBHOOK_SECRET):
        with pytest.raises(ConfigError, match=name):
            secret_from_env({name: value}, name, production=True, dev_default=DEV_WEBHOOK_SECRET)
    real = "a-long-private-test-value"
    assert secret_from_env({name: real}, name, production=True, dev_default="x") == real
    assert secret_from_env({}, name, production=False, dev_default="dev") == "dev"


def test_mock_gateway_in_production_needs_its_own_secret() -> None:
    settings = Settings.from_env(DEMO)
    with pytest.raises(ConfigError, match="SOUNDBOX_MOCK_WEBHOOK_SECRET"):
        build_adapters(settings, ManualClock())


def test_unknown_gateway_name_is_refused() -> None:
    settings = Settings.from_env({"SOUNDBOX_ENV": "dev", "SOUNDBOX_GATEWAYS": "paypal"})
    with pytest.raises(ConfigError, match="unknown gateway"):
        build_adapters(settings, ManualClock())


def test_mock_pay_route_is_off_in_production_unless_a_token_is_set() -> None:
    base = DEMO
    assert mockpay.pay_token(Settings.from_env(base)) is None
    token = "a-long-private-test-token"
    settings = Settings.from_env({**base, "SOUNDBOX_MOCK_PAY_TOKEN": token})
    assert mockpay.pay_token(settings) == token
    with pytest.raises(ConfigError):
        mockpay.pay_token(Settings.from_env({**base, "SOUNDBOX_MOCK_PAY_TOKEN": "short"}))
    assert mockpay.pay_token(Settings.from_env({"SOUNDBOX_ENV": "dev"})) == mockpay.DEV_PAY_TOKEN


def test_env_file_is_loaded_without_overriding_the_environment(tmp_path: Path) -> None:
    path = tmp_path / ".env"
    path.write_text(
        "# a comment\n\nSOUNDBOX_PORT=9100\nSOUNDBOX_HOST = '0.0.0.0'\nnot a line\n"
        'SOUNDBOX_LOG_LEVEL="debug"\n'
    )
    environ = {"SOUNDBOX_PORT": "9200"}
    load_env_file(path, environ)
    assert environ == {
        "SOUNDBOX_PORT": "9200",
        "SOUNDBOX_HOST": "0.0.0.0",  # noqa: S104 - a parsed value, nothing binds to it
        "SOUNDBOX_LOG_LEVEL": "debug",
    }
    load_env_file(tmp_path / "missing.env", environ)


def test_production_has_no_default_gateway() -> None:
    """S-m7: forgetting the setting must not give a shop simulated payments."""
    with pytest.raises(ConfigError, match="SOUNDBOX_GATEWAYS"):
        Settings.from_env({"SOUNDBOX_MASTER_KEY": TEST_KEY_HEX})
    assert Settings.from_env({"SOUNDBOX_ENV": "dev"}).gateways == ("mock",)


def test_production_refuses_the_mock_gateway_without_a_second_setting() -> None:
    env = {**PRODUCTION, "SOUNDBOX_GATEWAYS": "cashfree,mock"}
    for value in ({}, {"SOUNDBOX_ALLOW_MOCK": "0"}, {"SOUNDBOX_ALLOW_MOCK": ""}):
        with pytest.raises(ConfigError, match="SOUNDBOX_ALLOW_MOCK"):
            Settings.from_env({**env, **value})
    allowed = Settings.from_env({**env, "SOUNDBOX_ALLOW_MOCK": "1"})
    assert allowed.gateways == ("cashfree", "mock")


@pytest.mark.parametrize("value", ["*", "10.0.0.1, *", "0.0.0.0/0", "::/0"])
def test_production_refuses_to_trust_every_proxy(value: str) -> None:
    """S-M4: with `*` a client chooses the address its own failures are counted for."""
    with pytest.raises(ConfigError, match="SOUNDBOX_TRUSTED_PROXIES"):
        Settings.from_env({**PRODUCTION, "SOUNDBOX_FORWARDED_ALLOW_IPS": value})


def test_the_proxy_is_named_by_address_or_by_number_not_both() -> None:
    named = Settings.from_env({**PRODUCTION, "SOUNDBOX_FORWARDED_ALLOW_IPS": "10.0.0.0/8"})
    assert (named.forwarded_allow_ips, named.trusted_proxies) == ("10.0.0.0/8", 0)
    counted = Settings.from_env({**PRODUCTION, "SOUNDBOX_TRUSTED_PROXIES": "1"})
    assert counted.trusted_proxies == 1
    both = {"SOUNDBOX_FORWARDED_ALLOW_IPS": "10.0.0.1", "SOUNDBOX_TRUSTED_PROXIES": "1"}
    with pytest.raises(ConfigError, match="not both"):
        Settings.from_env({**PRODUCTION, **both})


def test_old_data_is_kept_for_at_least_a_year() -> None:
    assert Settings.from_env(PRODUCTION).retention_days == 400
    with pytest.raises(ConfigError, match="SOUNDBOX_RETENTION_DAYS"):
        Settings.from_env({**PRODUCTION, "SOUNDBOX_RETENTION_DAYS": "30"})
