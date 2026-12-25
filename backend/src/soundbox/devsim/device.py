"""A simulated soundbox: the device's sale state machine on top of the link.

It follows docs/architecture.md section 6.3 and the device rules of
docs/protocol.md sections 5.3 and 6. The screen is a state and a line of text;
the speaker is a list of announcements. Nothing here announces a payment
except an authenticated `sale.paid` (guarantee G6).

Not simulated: the keypad, the 5 s and 3 s screen timers (`dismiss` stands in
for "any key"), Wi-Fi set-up and firmware updates.
"""

from __future__ import annotations

import asyncio
import contextlib
import json
import os
import random
from collections import deque
from collections.abc import Callable
from dataclasses import dataclass, field
from enum import StrEnum
from pathlib import Path
from typing import Any

from soundbox.devsim.link import DEFAULT_FW, DeviceLink, LinkClosed, ServerNotVerified
from soundbox.devsim.speech import amount_in_words, rupees
from soundbox.link.wire import Close

REQUEST_TIMEOUT = 10.0  # architecture 6.3: no answer to sale.create in 10 s
VOICE_MAX_AGE = 600  # protocol section 6: older confirmations get a tone, not a voice
STATUS_INTERVAL = 300.0
BACKOFF_STEPS = (1, 2, 4, 8, 15, 30)
BACKOFF_JITTER = 0.2
STABLE_AFTER = 60.0

_REJECT_TEXT = {
    "amount": "Amount not allowed",
    "busy": "Busy, try again",
    "gateway": "Payment service not reachable",
    "disabled": "Device disabled",
    "rate": "Too many sales, wait a minute",
}
_CLOSED_TEXT = {
    "expired": "Not paid: expired",
    "cancelled": "Cancelled",
    "failed": "Not paid: failed",
    "unknown": "Not confirmed",
}


class Screen(StrEnum):
    IDLE = "IDLE"
    REQUESTING = "REQUESTING"
    SHOWING = "SHOWING"
    CHECKING = "CHECKING"
    PAID = "PAID"
    CLOSED = "CLOSED"
    ERROR = "ERROR"


@dataclass(frozen=True, slots=True)
class Announcement:
    """One thing the speaker did."""

    kind: str  # "paid", "late" or "tone" (a tone with no spoken amount)
    amount: int
    text: str
    sale: str


@dataclass(slots=True)
class ShownSale:
    sale: str
    ref: str
    amount: int
    upi: str
    ttl: int


@dataclass(slots=True)
class DeviceMemory:
    """What survives a restart: the highest reliable message handled (NVS on the device)."""

    last_msg: int = 0
    path: Path | None = None

    @classmethod
    def load(cls, path: Path) -> DeviceMemory:
        if path.is_file():
            return cls(last_msg=int(json.loads(path.read_text())["last_msg"]), path=path)
        return cls(path=path)

    def store(self, msg: int) -> None:
        self.last_msg = msg
        if self.path is not None:
            self.path.write_text(json.dumps({"last_msg": msg}))


def reconnect_delay(attempt: int, close_code: int, jitter: float) -> float:
    """Seconds to wait before reconnect number `attempt` (from 0). `jitter` is in [-1, 1].

    Protocol sections 7 and 8: 1, 2, 4, 8, 15, 30, then 30 s, each varied by
    up to 20%; a refused handshake retries every 30 s; rate-limited waits 60 s.
    """
    if close_code == Close.RATE_LIMITED:
        return 60.0
    if close_code == Close.REFUSED:
        return 30.0
    base = BACKOFF_STEPS[min(attempt, len(BACKOFF_STEPS) - 1)]
    return base * (1 + BACKOFF_JITTER * jitter)


@dataclass(slots=True)
class _Pending:
    ref: str
    amount: int
    timer: asyncio.Task[None] | None = None


@dataclass(eq=False)
class SimDevice:
    url: str
    device_id: str
    k_dev: bytes = field(repr=False)
    fw: str = DEFAULT_FW
    memory: DeviceMemory = field(default_factory=DeviceMemory)
    request_timeout: float = REQUEST_TIMEOUT
    status_interval: float = STATUS_INTERVAL
    speaking_time: float = 0.0  # seconds that one announcement takes
    # Test switch: handle and store reliable messages but never send the ack,
    # as if the connection dropped between the NVS write and the ack.
    send_acks: bool = True
    on_change: Callable[[SimDevice], None] | None = None

    state: Screen = Screen.IDLE
    text: str = "Enter amount"
    notice: str = ""
    online: bool = False
    ready: bool = False
    close_code: int | None = None
    sale: ShownSale | None = None
    cfg: dict[str, Any] = field(default_factory=dict)
    offer: dict[str, Any] | None = None
    announcements: list[Announcement] = field(default_factory=list)
    alerts: list[dict[str, Any]] = field(default_factory=list)
    received: list[dict[str, Any]] = field(default_factory=list)
    link: DeviceLink | None = field(default=None, repr=False)

    _pending: _Pending | None = field(default=None, repr=False)
    _reader: asyncio.Task[None] | None = field(default=None, repr=False)
    _status_task: asyncio.Task[None] | None = field(default=None, repr=False)
    # Reliable messages not yet handled, with what the speaker says for each.
    _to_speak: deque[tuple[int, Announcement | None]] = field(default_factory=deque, repr=False)
    _speaker: asyncio.Task[None] | None = field(default=None, repr=False)
    _changed: asyncio.Event = field(default_factory=asyncio.Event, repr=False)

    # --- connection ----------------------------------------------------------

    async def connect(self) -> None:
        """Open the link and start reading. Raises `LinkClosed` if the server refuses."""
        await self._stop_tasks()
        last = self.memory.last_msg
        self.link = DeviceLink(self.url, self.device_id, self.k_dev, fw=self.fw, last=last)
        self.ready, self.close_code = False, None
        try:
            await self.link.connect()
        except ServerNotVerified:
            self._show_notice("Server not verified")
            raise
        except LinkClosed as exc:
            self.close_code = exc.code
            if exc.code == Close.REFUSED:
                self._show_notice("Device not registered")
            raise
        self.online = True
        self._reader = asyncio.create_task(self._read_loop(self.link), name="devsim-reader")
        self._touch()

    async def disconnect(self) -> None:
        """Drop the link, as a Wi-Fi outage would. The screen keeps what it shows."""
        await self._stop_tasks()
        if self.link is not None:
            await self.link.close()
        self._went_offline(Close.NORMAL)

    async def power_off(self) -> None:
        """Pull the plug, also in the middle of an announcement. Only `memory` survives."""
        if self._speaker is not None:
            self._speaker.cancel()
        await self.disconnect()

    async def run_forever(self, rng: random.Random | None = None) -> None:
        """Stay connected, reconnecting with the back-off of protocol section 7."""
        rng = rng or random.Random()  # noqa: S311 - jitter, not a secret
        attempt, loop = 0, asyncio.get_running_loop()
        while True:
            started = loop.time()
            try:
                await self.connect()
                if self._reader is not None:
                    await asyncio.shield(self._reader)
            except LinkClosed:
                pass
            if loop.time() - started >= STABLE_AFTER:
                attempt = 0
            code = self.close_code or 1006
            await asyncio.sleep(reconnect_delay(attempt, code, rng.uniform(-1, 1)))
            attempt += 1

    # --- the shopkeeper's keys -----------------------------------------------

    async def request_sale(self, amount: int) -> str:
        """Enter with a valid amount: IDLE to REQUESTING. Returns the sale's `ref`."""
        if self.state in (Screen.PAID, Screen.CLOSED, Screen.ERROR):
            self.dismiss()
        if self.state is not Screen.IDLE:
            raise RuntimeError(f"cannot start a sale in state {self.state}")
        ref = os.urandom(8).hex()
        self._pending = _Pending(ref=ref, amount=amount)
        self._pending.timer = asyncio.create_task(self._request_timer(ref))
        self._set(Screen.REQUESTING, "Getting QR…")
        await self._send({"t": "sale.create", "ref": ref, "amount": amount})
        return ref

    async def cancel(self) -> None:
        """The Cancel key. The screen stays until the server answers."""
        if self.state in (Screen.SHOWING, Screen.CHECKING) and self.sale is not None:
            await self._send({"t": "sale.cancel", "sale": self.sale.sale})

    def countdown_finished(self) -> None:
        """The on-screen countdown reached zero. Only the server can say "not paid"."""
        if self.state is Screen.SHOWING:
            self._set(Screen.CHECKING, "Checking payment…")

    def dismiss(self) -> None:
        """Any key on a PAID, CLOSED or ERROR screen: back to amount entry."""
        if self.state in (Screen.PAID, Screen.CLOSED, Screen.ERROR):
            self.sale = None
            self._set(Screen.IDLE, "Enter amount")

    async def report_ota(self, version: str, ok: bool, detail: str = "") -> None:
        await self._send({"t": "ota.result", "version": version, "ok": ok, "detail": detail})

    # --- waiting, for tests and scripts --------------------------------------

    async def wait_until(self, condition: Callable[[SimDevice], bool], within: float = 5.0) -> None:
        """Wait for the device to reach a condition. Raises TimeoutError after `within` seconds."""
        async with asyncio.timeout(within):
            while not condition(self):
                self._changed.clear()
                await self._changed.wait()

    async def wait_ready(self, within: float = 5.0) -> None:
        await self.wait_until(lambda d: d.ready, within)

    async def wait_state(self, state: Screen, within: float = 5.0) -> None:
        await self.wait_until(lambda d: d.state is state, within)

    # --- reading -------------------------------------------------------------

    async def _read_loop(self, link: DeviceLink) -> None:
        try:
            while True:
                message = await link.recv()
                self.received.append(message)
                await self._handle(message)
                self._touch()
        except LinkClosed as exc:
            self._went_offline(exc.code)

    async def _handle(self, message: dict[str, Any]) -> None:
        kind = message["t"]
        if kind == "ready":
            await self._on_ready(message)
        elif kind == "sale.qr":
            self._on_qr(message)
        elif kind == "sale.rejected":
            self._on_rejected(message)
        elif kind == "sale.closed":
            self._on_closed(message)
        elif kind in ("sale.paid", "alert"):
            await self._on_reliable(message)
        elif kind == "ota.offer":
            self.offer = message

    async def _on_ready(self, message: dict[str, Any]) -> None:
        self.cfg, self.ready = message["cfg"], True
        open_sale = message["sale"]
        if open_sale is not None:
            self._adopt(open_sale)
        elif self.state in (Screen.SHOWING, Screen.CHECKING) and self.sale is not None:
            # The server closed it while we were away, and no `sale.paid` came first.
            # It is only "not paid" if the server says so for this very sale.
            closed = message.get("closed") or {}
            reason = closed["reason"] if closed.get("sale") == self.sale.sale else "unknown"
            self._set(Screen.CLOSED, _CLOSED_TEXT[reason])
        elif self.state is Screen.REQUESTING and self._pending is not None:
            # The request may have been lost with the old connection; the same ref is safe.
            pending = self._pending
            await self._send({"t": "sale.create", "ref": pending.ref, "amount": pending.amount})
        await self._send_status()
        self._start_status_task()

    def _adopt(self, fields: dict[str, Any]) -> None:
        """Show the open sale the server reports (after a restart or a reconnect)."""
        pending = self._pending
        if pending is not None and pending.ref == fields["ref"]:
            self._on_qr(fields)
            return
        if self.state in (Screen.IDLE, Screen.SHOWING, Screen.CHECKING):
            self._show_sale(fields)

    def _on_qr(self, message: dict[str, Any]) -> None:
        pending = self._pending
        if self.state is not Screen.REQUESTING or pending is None or message["ref"] != pending.ref:
            return
        self._clear_pending()
        if message["amount"] != pending.amount:
            self._set(Screen.ERROR, "Amount mismatch")
            return
        self._show_sale(message)

    def _show_sale(self, fields: dict[str, Any]) -> None:
        self.sale = ShownSale(
            sale=fields["sale"],
            ref=fields["ref"],
            amount=fields["amount"],
            upi=fields["upi"],
            ttl=fields["ttl"],
        )
        self._set(Screen.SHOWING, f"Scan & Pay with any UPI app  {rupees(self.sale.amount)}")

    def _on_rejected(self, message: dict[str, Any]) -> None:
        pending = self._pending
        if (
            self.state is Screen.REQUESTING
            and pending is not None
            and message["ref"] == pending.ref
        ):
            self._clear_pending()
            self._set(Screen.ERROR, _REJECT_TEXT[message["code"]])

    def _on_closed(self, message: dict[str, Any]) -> None:
        showing = self.state in (Screen.SHOWING, Screen.CHECKING)
        if showing and self.sale is not None and message["sale"] == self.sale.sale:
            self._set(Screen.CLOSED, _CLOSED_TEXT[message["reason"]])

    # --- reliable messages (protocol section 6) ------------------------------

    async def _on_reliable(self, message: dict[str, Any]) -> None:
        """Show a message at once, speak it when its turn comes, and only then acknowledge it."""
        msg = message["msg"]
        if msg <= self.memory.last_msg:
            await self._ack(msg)  # handled before; the first ack did not arrive
        elif all(msg != waiting for waiting, _ in self._to_speak):
            said = (
                self._on_paid(message) if message["t"] == "sale.paid" else self._on_alert(message)
            )
            self._to_speak.append((msg, said))
            if self.speaking_time == 0:
                await self._speak()
            elif self._speaker is None or self._speaker.done():
                self._speaker = asyncio.create_task(self._speak(), name="devsim-speaker")

    async def _speak(self) -> None:
        while self._to_speak:
            msg, said = self._to_speak[0]
            if said is not None:
                self.announcements.append(said)
                self._touch()
                if self.speaking_time:
                    await asyncio.sleep(self.speaking_time)
            # Stored after it was heard, so that a power cut while speaking does not
            # lose it, and before the ack, so that a lost ack does not repeat it.
            self.memory.store(msg)
            self._to_speak.popleft()
            await self._ack(msg)
            self._touch()

    async def _ack(self, msg: int) -> None:
        if self.send_acks:
            await self._send({"t": "ack", "msg": msg})

    def _on_paid(self, message: dict[str, Any]) -> Announcement | None:
        amount, current = message["amount"], self.sale
        is_current = current is not None and current.sale == message["sale"]
        if is_current and current is not None and amount != current.amount:
            self._clear_pending()
            self._set(Screen.ERROR, "Amount mismatch")
            return None
        late = message["late"]
        words = "Late payment received" if late else "Received"
        line = f"{'Late payment received' if late else 'Paid'} {rupees(amount)}"
        if is_current or self.state is Screen.IDLE:
            self._set(Screen.PAID, line)
        else:
            self._show_notice(line)
        kind, text = "late" if late else "paid", f"{words} {amount_in_words(amount)}"
        if message["age"] > VOICE_MAX_AGE:
            kind, text = "tone", "(tone)"
        return Announcement(kind=kind, amount=amount, text=text, sale=message["sale"])

    def _on_alert(self, message: dict[str, Any]) -> None:
        self.alerts.append(message)
        if message["code"] == "mismatch":
            self._show_notice("Amount mismatch, check with customer")
        else:
            self._show_notice(f"Unmatched payment {rupees(message['amount'])}")

    # --- internals -----------------------------------------------------------

    async def _request_timer(self, ref: str) -> None:
        await asyncio.sleep(self.request_timeout)
        if self.state is Screen.REQUESTING and self._pending and self._pending.ref == ref:
            self._pending = None
            self._set(Screen.ERROR, "Server not reachable")

    def _clear_pending(self) -> None:
        pending, self._pending = self._pending, None
        if pending is not None and pending.timer is not None:
            pending.timer.cancel()

    async def _send(self, message: dict[str, Any]) -> None:
        """Send if the link is up. A message lost with the link is never assumed delivered."""
        if self.link is None or not self.online:
            return
        with contextlib.suppress(LinkClosed):
            await self.link.send(message)

    async def _send_status(self) -> None:
        status = {"up": 1, "rssi": -55, "heap": 180_000, "power": "3000", "reset": "poweron"}
        await self._send({"t": "status", **status, "voice": "sim-1"})

    def _start_status_task(self) -> None:
        if self._status_task is None or self._status_task.done():
            self._status_task = asyncio.create_task(self._status_loop())

    async def _status_loop(self) -> None:
        while True:
            await asyncio.sleep(self.status_interval)
            await self._send_status()

    async def _stop_tasks(self) -> None:
        for task in (self._reader, self._status_task):
            if task is not None and not task.done():
                task.cancel()
                with contextlib.suppress(asyncio.CancelledError):
                    await task
        self._reader = self._status_task = None

    def _went_offline(self, code: int) -> None:
        self.online, self.ready, self.close_code = False, False, code
        if self._status_task is not None:
            self._status_task.cancel()
        self._show_notice("Reconnecting…")

    def _set(self, state: Screen, text: str) -> None:
        self.state, self.text, self.notice = state, text, ""
        self._touch()

    def _show_notice(self, notice: str) -> None:
        self.notice = notice
        self._touch()

    def _touch(self) -> None:
        self._changed.set()
        if self.on_change is not None:
            self.on_change(self)
