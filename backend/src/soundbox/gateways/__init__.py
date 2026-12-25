"""Payment-gateway adapters behind one interface, and the list of those that exist."""

from __future__ import annotations

from collections.abc import Callable

from soundbox.clock import Clock
from soundbox.config import ConfigError, Settings
from soundbox.gateways import cashfree, mock
from soundbox.gateways.base import GatewayAdapter

AdapterFactory = Callable[[Settings, Clock], GatewayAdapter]

# Registration: one line per adapter module.
FACTORIES: dict[str, AdapterFactory] = {
    "cashfree": cashfree.build,
    "mock": mock.build,
}


def build_adapters(settings: Settings, clock: Clock) -> dict[str, GatewayAdapter]:
    """Build the adapters named in SOUNDBOX_GATEWAYS."""
    adapters: dict[str, GatewayAdapter] = {}
    for name in settings.gateways:
        factory = FACTORIES.get(name)
        if factory is None:
            known = ", ".join(sorted(FACTORIES))
            raise ConfigError(f"unknown gateway {name!r} in SOUNDBOX_GATEWAYS (known: {known})")
        adapters[name] = factory(settings, clock)
    return adapters
