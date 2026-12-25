"""fuzz_server.py - changed bytes into the running backend, and its answers into the C code.

The real ASGI app runs in this process on a free port of 127.0.0.1, with the
mock gateway and a database in a new temporary folder (the helpers of
backend/tests/conftest.py do that). Nothing outside this machine is contacted.

What is sent:

  hello    changed handshake texts, before the device is known
  message  changed messages of a device with a good key and a good tag
  webhook  changed notifications with a good signature of the mock gateway

What must hold (docs/protocol.md, sections 3, 5 and 6):

  - a message is taken, or the connection is closed with 4400; the program
    never ends a connection with "internal error" (1011) and never answers a
    webhook with 5xx
  - after a message that was taken, the next sale.create is answered
  - every frame that the server sends is accepted by the C code of the device

The messages depend only on --seed (IDs and nonces inside the backend do not).

  python fuzz_server.py --lib build/libwire.so --tests ../../../backend/tests --seed 1 --seconds 300
"""

from __future__ import annotations

import argparse
import asyncio
import json
import logging
import random
import re
import resource
import sys
import tempfile
import time
from collections import Counter
from pathlib import Path
from typing import Any

from diff_wire import Device, reshape
from soundbox import crypto
from soundbox.devsim.link import DeviceLink, LinkClosed
from soundbox.gateways.base import PaymentEvent
from soundbox.link import wire


class Findings:
    def __init__(self) -> None:
        self.kinds: Counter[str] = Counter()
        self.found: Counter[str] = Counter()
        self.example: dict[str, bytes] = {}
        self.last_error = ""

    def add(self, what: str, data: bytes) -> None:
        self.found[what] += 1
        if what not in self.example or len(data) < len(self.example[what]):
            self.example[what] = data


class Catch(logging.Handler):
    """Keeps the type of the last exception the backend logged."""

    def __init__(self, findings: Findings) -> None:
        super().__init__(logging.ERROR)
        self.findings = findings

    def emit(self, record: logging.LogRecord) -> None:
        if record.exc_info and record.exc_info[0]:
            self.findings.last_error = record.exc_info[0].__name__


class CheckedLink(DeviceLink):
    """The simulator's link, but every server message also goes through the C code."""

    dev: Device
    findings: Findings

    async def next_message(self) -> dict[str, Any]:
        frame = await self._recv_any()
        assert isinstance(frame, bytes)
        payload = wire.open_frame(self.k_s, crypto.DIR_SERVER, self.recv_seq, frame)
        self.recv_seq += 1
        verdict, _ = self.dev.payload(payload)
        self.findings.kinds["server messages into the C code"] += 1
        if verdict != 1:
            self.findings.add(f"the C code refuses a message of the server: {verdict}", payload)
        return wire.decode(payload)


SEEDS = [
    '{"t":"sale.create","ref":"00112233aabbccdd","amount":12550}',
    '{"t":"sale.cancel","sale":"s_01JG0000000000000000000000"}',
    '{"t":"ack","msg":1}',
    '{"t":"status","up":3600,"rssi":-61,"heap":120000,"power":"mains","reset":"power","voice":"en1"}',
    '{"t":"ota.result","version":"1.2.3","ok":true,"detail":"done"}',
    '{"t":"later","x":[1,2]}',
]  # fmt: skip
ODD = ['"\\ud800"', '"a\\udfff"', '"\\u0000"', '"\\ud83d\\ude00"', '"\\uffff"', '"\u20b9"', '""']


def change(dev: Device, r: random.Random, text: str, cap: int) -> bytes:
    """A changed message. Some keep their shape and only get an odd string."""
    n = r.random()
    if n < 0.15:
        old = r.choice(re.findall(r'"[^"]*"', text))
        return text.replace(old, r.choice(ODD), 1).encode()[:cap]
    if n < 0.75:
        return reshape(r, text)[:cap]
    return dev.mutate(r.getrandbits(64), text.encode(), cap, True)


def verdict_of(parse: Any, data: bytes) -> int:
    """What wire.py alone says: 1, or the close code. 0 if it raises something else."""
    try:
        parse(data)
    except wire.ProtocolError as exc:
        return int(exc.code)
    except Exception:
        return 0
    return 1


def check_message(data: bytes) -> None:
    wire.check_device_message(wire.decode(data))


async def fuzz_messages(h: Any, dev: Device, f: Findings, r: random.Random, device: Any) -> None:
    link = CheckedLink(h.link_url, device.id, device.key)
    link.dev, link.findings = dev, f
    await link.connect()
    while (await link.next_message())["t"] != "ready":
        pass
    sale = "s_none"
    for _ in range(r.randrange(1, 30)):
        text = r.choice(SEEDS).replace("s_01JG0000000000000000000000", sale)
        if r.random() < 0.3:
            text = text.replace("00112233aabbccdd", f"{r.getrandbits(64):016x}")
        data = text.encode() if r.random() < 0.3 else change(dev, r, text, 4096)
        f.kinds["message"] += 1
        want = verdict_of(check_message, data)
        ref = f"{r.getrandbits(64):016x}"
        f.last_error = ""
        try:
            await link.send_frame(wire.seal(link.k_s, crypto.DIR_DEVICE, link.send_seq, data))
            link.send_seq += 1
            await link.send({"t": "sale.create", "ref": ref, "amount": r.choice([100, 200, 12550])})
            async with asyncio.timeout(5):
                while True:
                    m = await link.next_message()
                    if m["t"] == "sale.qr":
                        sale = m["sale"]
                    if m.get("ref") == ref:
                        break
        except LinkClosed as exc:
            if exc.code == 1011:
                f.add(f"message: closed with 1011, {f.last_error}", data)
            elif exc.code != want:
                f.add(f"message: closed with {exc.code}, wire.py says {want}", data)
            return
        except TimeoutError:
            f.add("message: no answer to the next sale.create", data)
            return
        if want != 1:
            f.add(f"message: taken, wire.py says {want}", data)
        if m["t"] == "sale.qr" and r.random() < 0.3:
            await fuzz_webhook(h, dev, f, r, m)
    await link.close()


async def fuzz_webhook(h: Any, dev: Device, f: Findings, r: random.Random, m: dict[str, Any]) -> None:
    payment = PaymentEvent(
        payment_id=f"mp_{r.getrandbits(64):x}",
        reference="MQ" + m["sale"].removeprefix("s_"),
        amount=m["amount"],
        payer=r.choice(["ramesh@okaxis", "a@b", "@", "", "\u20b9" * 60 + "@x", "x" * 300]),
        device_id=None,
    )
    body = h.mock.notification(payment, event_id=f"me_{r.getrandbits(64):x}")
    if r.random() < 0.85:
        body = change(dev, r, body.decode(), 8192)
    f.kinds["webhook"] += 1
    f.last_error = ""
    try:
        status = (await h.post_webhook(body)).status_code
    except Exception as exc:  # the app raised: uvicorn answers 500 or drops
        status = type(exc).__name__
    f.kinds[f"webhook answered {status}"] += 1
    if status not in (200, 400, 401, 413):
        f.add(f"webhook answered {status}, {f.last_error}", body)


async def fuzz_hello(h: Any, dev: Device, f: Findings, r: random.Random, device: Any) -> None:
    link = CheckedLink(h.link_url, device.id, device.key)
    await link.open()
    ns = wire.parse_challenge(await link._recv_text())
    nd = r.randbytes(16)
    proof = crypto.device_proof(device.key, crypto.handshake_context(device.id, ns, nd))
    good = wire.hello_text(device.id, nd, proof, "1.2.3")
    data = change(dev, r, good, 700)
    try:
        text = data.decode()
    except UnicodeDecodeError:
        await link.close()
        return
    f.kinds["hello"] += 1
    want = verdict_of(wire.parse_hello, text)
    f.last_error = ""
    await link.send_text(text)
    try:
        async with asyncio.timeout(5):
            await link._recv_text()  # welcome
            await link._recv_any()  # ready, or a close
        got = 1
    except LinkClosed as exc:
        got = exc.code
    except TimeoutError:
        got = -1
    await link.close()
    if got == 1011:
        f.add(f"hello: closed with 1011, {f.last_error}", data)
    elif got != want and not (want == 1 and got == 4401):
        f.add(f"hello: {got}, wire.py says {want}", data)


async def run(args: argparse.Namespace) -> int:
    sys.path.insert(0, args.tests)
    from conftest import running_backend  # noqa: PLC0415  # only known now

    f = Findings()
    logging.getLogger("soundbox").setLevel(logging.ERROR)
    logging.getLogger("soundbox").addHandler(Catch(f))
    logging.getLogger("uvicorn.error").addHandler(Catch(f))
    logging.getLogger("soundbox").propagate = False
    logging.getLogger("uvicorn.error").propagate = False
    dev = Device(args.lib)
    r = random.Random(args.seed)
    start = time.monotonic()
    rounds = 0
    with tempfile.TemporaryDirectory() as folder:
        while time.monotonic() - start < args.seconds:
            path = Path(folder) / f"{rounds}.db"
            limits = {"address_fail_limit": 10**9, "device_fail_limit": 10**9}
            async with running_backend(
                path, handshake_fail_delay=0.0, sale_rate_limit=10**9, **limits
            ) as h:
                name = "".join(r.choice("a \u20b9\U0001f600\"\\\t\x7f\u0905") for _ in range(32))
                shop = await h.add_merchant(name=name, min_amount=200, sale_ttl=r.choice([60, 300]))
                device = await h.add_device(shop)
                for _ in range(200):
                    if time.monotonic() - start >= args.seconds:
                        break
                    rounds += 1
                    if r.random() < 0.4:
                        await fuzz_hello(h, dev, f, r, device)
                    else:
                        await fuzz_messages(h, dev, f, r, device)
                    h.clock.advance(r.choice([0, 0, 1, 30, 400]))
                    await h.backend.reconciler.run_once()
    print(f"seed {args.seed}, {rounds} connections, {time.monotonic() - start:.0f} s")
    for kind, n in sorted(f.kinds.items()):
        print(f"{n:12} {kind}")
    print(f"{len(f.found)} findings")
    for what, n in sorted(f.found.items()):
        print(f"{n:9}  {what}\n           {f.example[what][:600]!r}")
        print(f"           hex {json.dumps(f.example[what][:600].hex())}")
    return 1 if f.found else 0


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--lib", required=True)
    parser.add_argument("--tests", default="../../../backend/tests")
    parser.add_argument("--seed", type=int, default=1)
    parser.add_argument("--seconds", type=float, default=60)
    args = parser.parse_args()
    resource.setrlimit(resource.RLIMIT_AS, (2 << 30, 2 << 30))
    return asyncio.run(run(args))


if __name__ == "__main__":
    sys.exit(main())
