"""Configuration, read once from environment variables.

Every variable is documented in `.env.example`. Secrets come only from the
environment (decision UP-004); nothing here writes them anywhere.
"""

from __future__ import annotations

import ipaddress
import os
from collections.abc import Mapping
from dataclasses import dataclass, field
from pathlib import Path

ENVIRONMENTS = ("production", "dev", "test")

# Used only when SOUNDBOX_ENV is dev or test and no key is given. It is public,
# so it protects nothing; production refuses to start with it.
DEV_MASTER_KEY = b"insecure-dev-master-key-32bytes!"

MIN_SECRET_CHARS = 16

# The law wants logs and the personal data in them kept for one year
# (docs/research/india-compliance.md section 8).
MIN_RETENTION_DAYS = 366


class ConfigError(Exception):
    """The environment does not describe a configuration the backend can run with."""


@dataclass(frozen=True, slots=True)
class Settings:
    env: str
    master_key: bytes = field(repr=False)
    db_path: Path = Path("data/soundbox.db")
    host: str = "127.0.0.1"
    port: int = 8000
    public_url: str = "http://127.0.0.1:8000"
    gateways: tuple[str, ...] = ("mock",)
    # The raw SOUNDBOX_* variables, so that each gateway adapter can read its
    # own settings without this module knowing about it.
    gateway_env: Mapping[str, str] = field(default_factory=dict, repr=False)
    # How to find a client's real address behind a proxy: by the proxy's own
    # address, or (0 = off) by the number of proxies in front of the server.
    forwarded_allow_ips: str = "127.0.0.1"
    trusted_proxies: int = 0
    log_level: str = "INFO"

    # Device link (protocol sections 3 and 7).
    handshake_timeout: float = 10.0
    handshake_fail_delay: float = 0.5
    fail_window: float = 60.0
    address_fail_limit: int = 10
    device_fail_limit: int = 5
    # Connections that have not sent `hello`. One more drops the oldest of them.
    max_waiting_per_address: int = 20
    max_waiting_handshakes: int = 200
    # A device that has not taken a message by then loses its connection.
    send_timeout: float = 10.0
    # Frames one session may send at once, and per second after that.
    frame_burst: int = 100
    frame_rate: float = 10.0
    # The same question within this time gets no second answer.
    repeat_answer_gap: float = 1.0
    # A peer that stops answering pings is closed after interval + timeout = 60 s.
    ws_ping_interval: float = 20.0
    ws_ping_timeout: float = 40.0
    # Frames up to this size reach the link, which closes oversize ones with 4400.
    ws_max_message_bytes: int = 65536

    # Sales.
    gateway_timeout: float = 8.0
    sale_rate_limit: int = 20
    sale_rate_window: float = 60.0

    # Status checks (README, "How often the gateway is asked"). The gateway answers
    # at most `status_answers_max` of them per sale: when the countdown ends, again
    # after `status_pending_delay` while the payment is pending, and the rest at
    # `status_recheck_delays` (seconds after the sale closed).
    status_answers_max: int = 3
    status_pending_delay: int = 30
    status_silent_delay: int = 5
    status_recheck_delays: tuple[int, ...] = (600, 3600)

    # The background loop.
    reconcile_interval: float = 1.0
    reconcile_stale_after: float = 60.0  # `/healthz` fails when the last good pass is older
    reconcile_retry_delay: float = 60.0  # after work whose result could not be stored
    expiries_at_once: int = 32
    follow_ups_at_once: int = 8  # closing QRs and late status checks
    close_qr_attempts: int = 3
    close_qr_retry_delay: int = 60

    retention_days: int = 400

    # HTTP requests.
    webhook_max_bytes: int = 65536
    body_timeout: float = 10.0
    request_timeout: float = 15.0  # for the whole request, from the connection on
    max_waiting_requests: int = 200  # connections with an incomplete request
    shutdown_timeout: int = 10

    @property
    def is_production(self) -> bool:
        return self.env == "production"

    @classmethod
    def from_env(cls, environ: Mapping[str, str] | None = None) -> Settings:
        env = os.environ if environ is None else environ
        mode = env.get("SOUNDBOX_ENV", "production").strip().lower()
        if mode not in ENVIRONMENTS:
            raise ConfigError(f"SOUNDBOX_ENV must be one of {', '.join(ENVIRONMENTS)}")
        port = _int(env, "SOUNDBOX_PORT", 8000)
        trusted_proxies = _int(env, "SOUNDBOX_TRUSTED_PROXIES", 0, minimum=0)
        return cls(
            env=mode,
            master_key=read_master_key(env, mode),
            db_path=Path(env.get("SOUNDBOX_DB_PATH", "data/soundbox.db")),
            host=env.get("SOUNDBOX_HOST", "127.0.0.1"),
            port=port,
            public_url=env.get("SOUNDBOX_PUBLIC_URL", f"http://127.0.0.1:{port}").rstrip("/"),
            gateways=_gateways(env, mode),
            gateway_env={k: v for k, v in env.items() if k.startswith("SOUNDBOX_")},
            forwarded_allow_ips=_forwarded_allow_ips(env, mode, trusted_proxies),
            trusted_proxies=trusted_proxies,
            retention_days=_int(env, "SOUNDBOX_RETENTION_DAYS", 400, minimum=MIN_RETENTION_DAYS),
            log_level=env.get("SOUNDBOX_LOG_LEVEL", "INFO").upper(),
        )


def mock_allowed(env: Mapping[str, str], mode: str) -> bool:
    """Whether the mock gateway may be used: anybody with its token can "pay" there."""
    return mode != "production" or env.get("SOUNDBOX_ALLOW_MOCK", "").strip() == "1"


def _gateways(env: Mapping[str, str], mode: str) -> tuple[str, ...]:
    raw = env.get("SOUNDBOX_GATEWAYS", "")
    names = tuple(part.strip().lower() for part in raw.split(",") if part.strip())
    if not names:
        if mode == "production":
            raise ConfigError("SOUNDBOX_GATEWAYS is not set. Name the gateway, such as cashfree.")
        return ("mock",)
    if "mock" in names and not mock_allowed(env, mode):
        raise ConfigError(
            "SOUNDBOX_GATEWAYS names mock, whose payments are not money. "
            "Set SOUNDBOX_ALLOW_MOCK=1 as well if this production server is a demo."
        )
    return names


def _forwarded_allow_ips(env: Mapping[str, str], mode: str, trusted_proxies: int) -> str:
    raw = env.get("SOUNDBOX_FORWARDED_ALLOW_IPS", "").strip()
    if raw and trusted_proxies:
        raise ConfigError("Set SOUNDBOX_FORWARDED_ALLOW_IPS or SOUNDBOX_TRUSTED_PROXIES, not both")
    if mode == "production" and any(_is_everyone(part.strip()) for part in raw.split(",")):
        raise ConfigError(
            "SOUNDBOX_FORWARDED_ALLOW_IPS trusts everyone, so every client could choose the "
            "address that its failures are counted for. Give the proxy's address, or set "
            "SOUNDBOX_TRUSTED_PROXIES to the number of proxies."
        )
    return raw or "127.0.0.1"


def _is_everyone(entry: str) -> bool:
    try:
        return entry == "*" or ipaddress.ip_network(entry, strict=False).prefixlen == 0
    except ValueError:
        return False


def read_master_key(env: Mapping[str, str], mode: str) -> bytes:
    raw = env.get("SOUNDBOX_MASTER_KEY", "").strip()
    if not raw:
        if mode == "production":
            raise ConfigError(
                "SOUNDBOX_MASTER_KEY is not set. Create one with `soundboxctl master-key` "
                "and put it in the environment, or set SOUNDBOX_ENV=dev for local work."
            )
        return DEV_MASTER_KEY
    try:
        key = bytes.fromhex(raw)
    except ValueError as exc:
        raise ConfigError("SOUNDBOX_MASTER_KEY must be 64 hex characters") from exc
    if len(key) != 32:
        raise ConfigError("SOUNDBOX_MASTER_KEY must be 64 hex characters")
    if mode == "production" and key == DEV_MASTER_KEY:
        raise ConfigError("SOUNDBOX_MASTER_KEY is the public development key")
    return key


def secret_from_env(
    env: Mapping[str, str], name: str, *, production: bool, dev_default: str
) -> str:
    """Read a secret for a gateway adapter.

    Outside production a missing secret falls back to `dev_default`, which is a
    public constant. Production needs a real value of a sensible length.
    """
    value = env.get(name, "").strip()
    if not production:
        return value or dev_default
    if not value:
        raise ConfigError(f"{name} is not set")
    if value == dev_default or len(value) < MIN_SECRET_CHARS:
        raise ConfigError(f"{name} must be a private value of at least {MIN_SECRET_CHARS} chars")
    return value


def load_env_file(path: Path, environ: dict[str, str] | None = None) -> None:
    """Load `KEY=value` lines from a local `.env`. Variables already set win."""
    target = os.environ if environ is None else environ
    if not path.is_file():
        return
    for raw_line in path.read_text(encoding="utf-8").splitlines():
        line = raw_line.strip()
        if not line or line.startswith("#") or "=" not in line:
            continue
        key, _, value = line.partition("=")
        value = value.strip()
        if len(value) >= 2 and value[0] == value[-1] and value[0] in "'\"":
            value = value[1:-1]
        target.setdefault(key.strip(), value)


def _int(env: Mapping[str, str], name: str, default: int, *, minimum: int = 1) -> int:
    raw = env.get(name, "").strip()
    if not raw:
        return default
    try:
        value = int(raw)
    except ValueError as exc:
        raise ConfigError(f"{name} must be a whole number") from exc
    if value < minimum:
        raise ConfigError(f"{name} must be at least {minimum}")
    return value
