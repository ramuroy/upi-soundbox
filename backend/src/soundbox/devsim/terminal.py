"""`soundbox-devsim`: the simulated soundbox as a terminal program.

Type an amount and it asks the backend for a QR, draws it in the terminal and
prints what the speaker would say when the payment is confirmed. With the mock
gateway, `p` plays the customer.

The device key is read from a file or from SOUNDBOX_DEVSIM_KEY, never from the
command line, where other users of the machine could see it.
"""

from __future__ import annotations

import argparse
import asyncio
import contextlib
import io
import os
import re
import sys
import threading
from pathlib import Path
from urllib.parse import parse_qs

import httpx
import qrcode

from soundbox.config import load_env_file
from soundbox.devsim.device import Announcement, DeviceMemory, Screen, SimDevice
from soundbox.devsim.link import LinkClosed, ws_url
from soundbox.devsim.speech import rupees
from soundbox.link import wire
from soundbox.mockpay import DEV_PAY_TOKEN

SPEAKING_TIME = 2.0  # seconds, about as long as the real voice takes
_AMOUNT = re.compile(r"(\d{1,6})(?:\.(\d{1,2}))?")
HELP = "Type an amount in rupees (for example 125.50), c = cancel, p = pay (mock), q = quit."


def parse_amount(text: str) -> int | None:
    """`125`, `125.5` or `125.50` to paise. None if it is not an amount."""
    match = _AMOUNT.fullmatch(text.strip())
    if match is None:
        return None
    return int(match.group(1)) * 100 + int((match.group(2) or "0").ljust(2, "0"))


def qr_text(data: str) -> str:
    """The QR code as terminal text, with its quiet zone."""
    code = qrcode.QRCode(border=4, error_correction=qrcode.constants.ERROR_CORRECT_M)
    code.add_data(data)
    code.make(fit=True)
    out = io.StringIO()
    code.print_ascii(out=out, invert=True)
    return out.getvalue()


def gateway_reference(upi: str) -> str | None:
    """The `tr` parameter of a `upi://pay` string: what a paying app sends back to the gateway."""
    values = parse_qs(upi.partition("?")[2]).get("tr")
    return values[0] if values else None


class Terminal:
    """Prints the device's screen and speaker as they change."""

    def __init__(self, base_url: str, pay_token: str) -> None:
        self._base_url = base_url
        self._pay_token = pay_token
        self._last_line = ""
        self._spoken = 0
        self._drawn_sale = ""

    def render(self, device: SimDevice) -> None:
        self._print_qr(device)
        test = device.cfg.get("test", False)
        line = f"[screen] {'TEST  ' if test else ''}{device.state}: {device.text}"
        if device.notice:
            line += f"  ({device.notice})"
        if line != self._last_line:
            print(line, flush=True)
            self._last_line = line
        for announcement in device.announcements[self._spoken :]:
            self._speak(announcement, "Test. " if test else "")
        self._spoken = len(device.announcements)

    def _print_qr(self, device: SimDevice) -> None:
        sale = device.sale
        if device.state is not Screen.SHOWING or sale is None or sale.sale == self._drawn_sale:
            return
        self._drawn_sale = sale.sale
        print(qr_text(sale.upi))
        payee = device.cfg.get("payee", "")
        print(f"{payee}   {rupees(sale.amount)}   expires in {sale.ttl} s")
        print(f"({len(sale.upi.encode())} bytes) {sale.upi}", flush=True)

    @staticmethod
    def _speak(announcement: Announcement, before: str) -> None:
        bell = "\a" if sys.stdout.isatty() else ""
        print(f"{bell}[speaker] {before}{announcement.text}", flush=True)

    async def pay(self, device: SimDevice, amount: int | None = None) -> str:
        """Play the customer: ask the mock gateway to pay the QR on screen."""
        if device.sale is None or device.state not in (Screen.SHOWING, Screen.CHECKING):
            return "No QR on screen."
        reference = gateway_reference(device.sale.upi)
        body: dict[str, object] = {"reference": reference}
        if amount is not None:
            body["amount"] = amount
        async with httpx.AsyncClient(timeout=10.0) as client:
            response = await client.post(
                f"{self._base_url}/mock/pay",
                json=body,
                headers={"authorization": f"Bearer {self._pay_token}"},
            )
        if response.status_code == 200:
            return "Customer paid (mock gateway)."
        return f"The mock gateway refused: HTTP {response.status_code}."


def _stdin_lines() -> asyncio.Queue[str]:
    """Lines typed on stdin, read by a daemon thread so Ctrl-C can still end the program."""
    lines: asyncio.Queue[str] = asyncio.Queue()
    loop = asyncio.get_running_loop()

    def pump() -> None:
        for line in sys.stdin:
            loop.call_soon_threadsafe(lines.put_nowait, line)
        loop.call_soon_threadsafe(lines.put_nowait, "q")  # end of input

    threading.Thread(target=pump, daemon=True, name="devsim-stdin").start()
    return lines


async def _interactive(device: SimDevice, terminal: Terminal) -> None:
    print(HELP)
    lines = _stdin_lines()
    while True:
        line = (await lines.get()).strip().lower()
        if line in ("q", "quit"):
            return
        if line == "c":
            await device.cancel()
        elif line == "p":
            print(await terminal.pay(device))
        elif (amount := parse_amount(line)) is None:
            print(HELP)
        elif not wire.AMOUNT_MIN <= amount <= wire.AMOUNT_MAX:
            print("The amount must be between ₹1 and ₹1,00,000.")
        else:
            await _start_sale(device, amount)


async def _start_sale(device: SimDevice, amount: int) -> None:
    try:
        await device.request_sale(amount)
    except RuntimeError:
        print("A sale is on screen. Press c to cancel it first.")


async def _demo(device: SimDevice, terminal: Terminal, amount: int) -> int:
    """One whole sale without typing: request, show, pay, announce. Returns the exit code."""
    await device.wait_ready(within=15)
    await device.request_sale(amount)
    await device.wait_until(lambda d: d.state in (Screen.SHOWING, Screen.ERROR), within=15)
    if device.state is Screen.ERROR:
        return 1
    handled = device.memory.last_msg
    print(await terminal.pay(device))
    # Not before the announcement is over, or the server would send it again next time.
    await device.wait_until(
        lambda d: d.memory.last_msg != handled or d.state is Screen.CLOSED, within=15
    )
    return 0 if device.state is Screen.PAID else 1


def _read_key(args: argparse.Namespace) -> bytes:
    text = os.environ.get("SOUNDBOX_DEVSIM_KEY", "")
    if args.key_file is not None:
        text = Path(args.key_file).read_text(encoding="ascii")
    try:
        key = bytes.fromhex(text.strip())
    except ValueError:
        key = b""
    if len(key) != 32:
        sys.exit("The device key must be 64 hex characters (--key-file or SOUNDBOX_DEVSIM_KEY).")
    return key


def _parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(prog="soundbox-devsim", description=__doc__.split("\n")[0])
    parser.add_argument("--url", default="http://127.0.0.1:8000", help="the backend's base URL")
    parser.add_argument("--id", required=True, help="device ID, 16 hex characters")
    parser.add_argument("--key-file", help="file holding the device key as 64 hex characters")
    parser.add_argument("--state-file", help="where the device keeps its last message number")
    parser.add_argument(
        "--demo", metavar="RUPEES", help="run one sale for this amount, pay it, and exit"
    )
    return parser


async def _run(args: argparse.Namespace) -> int:
    pay_token = os.environ.get("SOUNDBOX_MOCK_PAY_TOKEN") or DEV_PAY_TOKEN
    terminal = Terminal(args.url.rstrip("/"), pay_token)
    memory = DeviceMemory.load(Path(args.state_file)) if args.state_file else DeviceMemory()
    device = SimDevice(
        url=ws_url(args.url),
        device_id=args.id,
        k_dev=_read_key(args),
        memory=memory,
        speaking_time=SPEAKING_TIME,
        on_change=terminal.render,
    )
    keep_connected = asyncio.create_task(device.run_forever())
    try:
        if args.demo is None:
            await _interactive(device, terminal)
            return 0
        amount = parse_amount(args.demo)
        if amount is None:
            sys.exit("--demo needs an amount in rupees, for example 125.50")
        return await _demo(device, terminal, amount)
    except TimeoutError:
        print("Timed out waiting for the backend.")
        return 1
    finally:
        device.on_change = None
        keep_connected.cancel()
        with contextlib.suppress(asyncio.CancelledError, LinkClosed):
            await keep_connected
        await device.disconnect()


def main(argv: list[str] | None = None) -> None:
    load_env_file(Path(".env"))
    args = _parser().parse_args(argv)
    with contextlib.suppress(KeyboardInterrupt):
        sys.exit(asyncio.run(_run(args)))


if __name__ == "__main__":
    main()
