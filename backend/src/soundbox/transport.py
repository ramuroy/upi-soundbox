"""The two connection classes uvicorn runs, with the time limits it does not have itself.

Everything here answers one question: when is a connection really gone? asyncio's
`transport.close()` first waits until the peer has taken all that was written to
it, and a peer that stops reading makes it wait for ever. `transport.abort()`
does not wait. uvicorn only ever calls `close()`, also when its keepalive finds
that a device is silent (measured with uvicorn 0.58: the socket stayed open).

These limits hold without a proxy. A proxy in front should have its own too
(README, "In front of the server").
"""

from __future__ import annotations

import asyncio
from typing import ClassVar

import h11
from uvicorn.protocols.http.h11_impl import H11Protocol
from uvicorn.protocols.websockets.websockets_sansio_impl import WebSocketsSansIOProtocol
from websockets.http11 import Request

# The key in a WebSocket's `scope["extensions"]` under which the endpoint finds `abort`.
ABORT = "soundbox.abort"


class HttpConnection(H11Protocol):
    """HTTP with one deadline for each request to arrive: headers, body and the wait before it.

    Subclassed by `soundbox.server`, which fills in the numbers and the shared list.
    """

    request_timeout: ClassVar[float]
    max_waiting: ClassVar[int]
    waiting: ClassVar[dict[HttpConnection, asyncio.TimerHandle]]  # oldest first

    def connection_made(self, transport: asyncio.Transport) -> None:  # type: ignore[override]
        super().connection_made(transport)
        self._watch()

    def data_received(self, data: bytes) -> None:
        super().data_received(data)
        self._watch()

    def on_response_complete(self) -> None:
        super().on_response_complete()
        self._watch()

    def handle_websocket_upgrade(self, event: h11.Request) -> None:
        self._stop_watching()
        super().handle_websocket_upgrade(event)

    def connection_lost(self, exc: Exception | None) -> None:
        self._stop_watching()
        super().connection_lost(exc)

    def _watch(self) -> None:
        """Run the clock from the moment a request may come until all of it is here."""
        upgraded = self.transport.get_protocol() is not self
        if upgraded or self.conn.their_state not in (h11.IDLE, h11.SEND_BODY):
            self._stop_watching()
        elif self not in self.waiting:
            if len(self.waiting) >= self.max_waiting:
                # An honest request is complete within a second, so it is not the oldest.
                next(iter(self.waiting)).give_up()
            self.waiting[self] = self.loop.call_later(self.request_timeout, self.give_up)

    def _stop_watching(self) -> None:
        timer = self.waiting.pop(self, None)
        if timer is not None:
            timer.cancel()

    def give_up(self) -> None:
        self._stop_watching()
        self.transport.abort()


class DeviceConnection(WebSocketsSansIOProtocol):
    """A WebSocket that is gone when it is closed, whether the peer reads or not."""

    def handle_connect(self, event: Request) -> None:
        super().handle_connect(event)
        if self.response.status_code == 101:  # otherwise there is no scope and no endpoint
            self.scope["extensions"][ABORT] = self.transport.abort  # type: ignore[index]

    def keepalive_timeout(self) -> None:
        super().keepalive_timeout()
        self.transport.abort()

    async def run_asgi(self) -> None:
        await super().run_asgi()
        # The endpoint is done. The peer gets a moment to take the close frame.
        self.loop.call_later(self.close_timeout, self.transport.abort)
