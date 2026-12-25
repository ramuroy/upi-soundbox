"""`soundbox-server`: read the environment and serve the app with uvicorn."""

from __future__ import annotations

import logging
import sys
from pathlib import Path

import uvicorn

from soundbox import log
from soundbox.app import build_backend, create_app
from soundbox.config import ConfigError, Settings, load_env_file
from soundbox.transport import DeviceConnection, HttpConnection

logger = logging.getLogger(__name__)


def uvicorn_config(app: object, settings: Settings) -> uvicorn.Config:
    """The server settings the device link relies on (protocol sections 4 and 7)."""

    class Http(HttpConnection):
        request_timeout = settings.request_timeout
        max_waiting = settings.max_waiting_requests
        waiting = {}  # noqa: RUF012 - shared by all connections of this server, on purpose

    return uvicorn.Config(
        app,  # type: ignore[arg-type]
        host=settings.host,
        port=settings.port,
        http=Http,
        ws=DeviceConnection,
        ws_max_size=settings.ws_max_message_bytes,
        ws_ping_interval=settings.ws_ping_interval,
        ws_ping_timeout=settings.ws_ping_timeout,
        # Frames are tagged per message; compression would add nothing but attack surface.
        ws_per_message_deflate=False,
        proxy_headers=settings.trusted_proxies == 0,
        forwarded_allow_ips=settings.forwarded_allow_ips,
        # uvicorn's records go through our JSON formatter. No access log: the
        # webhook and link modules log every request that matters themselves.
        log_config=None,
        access_log=False,
        # Without a limit, one connection that never ends would block a restart.
        timeout_graceful_shutdown=settings.shutdown_timeout,
    )


def main() -> None:
    load_env_file(Path(".env"))
    try:
        settings = Settings.from_env()
        log.configure(settings.log_level)
        backend = build_backend(settings)
    except ConfigError as exc:
        sys.exit(f"soundbox-server: {exc}")
    for name, adapter in backend.gateways.items():
        if settings.is_production and adapter.sandbox:
            # Its payments are simulated: nothing it reports is money.
            log.warning(logger, "backend.sandbox_gateway_in_production", gateway=name)
    uvicorn.Server(uvicorn_config(create_app(backend), settings)).run()


if __name__ == "__main__":
    main()
