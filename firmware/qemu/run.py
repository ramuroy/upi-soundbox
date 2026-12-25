#!/usr/bin/env python3
"""run.py - the real firmware in QEMU against the real backend.

  certs          make a local test certificate authority and a server
                 certificate in local/qemu/ (the QEMU build trusts only it)
  test [NAME..]  run the scenarios (default: all) and write the device's log
                 and a summary to --out

Before "test": python3 qemu/run.py certs, then ./build.sh with qemu, qemu-next
(the same firmware under another version, for "update") and qemu-nvs (with the
release build's encrypted NVS, for "release-store"). The backend's own
environment must exist (backend/.venv).

What is real: the application, NVS, TLS with certificate checks, WebSocket,
HMAC (also through the emulated eFuse key block), the set-up page, the update
into the other flash slot, the bootloader's rollback, the backend with its
mock payment gateway. What QEMU cannot do is acted, in the QEMU build only:
Wi-Fi is an Ethernet card, keys are characters on the serial port, and screens
and sounds are log lines.

Everything is started and stopped here, on free ports of 127.0.0.1, with a
database of its own. No real board and no real eFuse is touched: the eFuses
are a file.
"""
import argparse
import asyncio
import datetime
import hashlib
import html
import ipaddress
import json
import os
import re
import secrets
import shutil
import signal
import socket
import ssl
import subprocess
import sys
import tempfile
import threading
import time
import urllib.error
import urllib.parse
import urllib.request

HERE = os.path.dirname(os.path.abspath(__file__))
FIRMWARE = os.path.normpath(os.path.join(HERE, ".."))
BACKEND = os.path.normpath(os.path.join(FIRMWARE, "..", "backend"))
LOCAL = os.path.join(FIRMWARE, "local", "qemu")
VOICE = os.path.join(LOCAL, "voice-placeholder.sbvp")
GUEST_HOST = "10.0.2.2"  # this PC, as QEMU's guest sees it
PAY_TOKEN = "insecure-dev-mock-pay-token"  # the backend's public development value


# ---- certificates --------------------------------------------------------
def make_certs(folder, name_in_cert):
    """ca.pem, and three certificates from it: "server" for the address the
    device connects to, "wrong-name" for another one, and "not-yet" for the right
    one but valid only in 300 days."""
    from cryptography import x509
    from cryptography.hazmat.primitives import hashes, serialization
    from cryptography.hazmat.primitives.asymmetric import ec

    start = datetime.datetime.now(datetime.timezone.utc) - datetime.timedelta(days=30)
    end = start + datetime.timedelta(days=395)

    def name(text):
        return x509.Name([x509.NameAttribute(x509.NameOID.COMMON_NAME, text)])

    def builder(subject, issuer, key, start=start):
        return (x509.CertificateBuilder().subject_name(name(subject)).issuer_name(name(issuer))
                .public_key(key.public_key()).serial_number(x509.random_serial_number())
                .not_valid_before(start).not_valid_after(end))

    ca_key = ec.generate_private_key(ec.SECP256R1())
    ca_name = "Soundbox QEMU test authority " + secrets.token_hex(4)
    ca = (builder(ca_name, ca_name, ca_key)
          .add_extension(x509.BasicConstraints(ca=True, path_length=0), critical=True)
          .sign(ca_key, hashes.SHA256()))
    os.makedirs(folder, exist_ok=True)
    pem = serialization.Encoding.PEM
    with open(os.path.join(folder, "ca.pem"), "wb") as f:
        f.write(ca.public_bytes(pem))
    # The authority's own key is not kept at all.
    later = start + datetime.timedelta(days=330)
    for file, address, first in (("server", name_in_cert, start),
                                 ("wrong-name", "10.0.2.99", start),
                                 ("not-yet", name_in_cert, later)):
        key = ec.generate_private_key(ec.SECP256R1())
        cert = (builder("soundbox-qemu", ca_name, key, first)
                .add_extension(x509.SubjectAlternativeName(
                    [x509.IPAddress(ipaddress.ip_address(address))]), critical=False)
                .sign(ca_key, hashes.SHA256()))
        with open(os.path.join(folder, f"{file}.pem"), "wb") as f:
            f.write(cert.public_bytes(pem))
        fd = os.open(os.path.join(folder, f"{file}.key"),
                     os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600)
        with os.fdopen(fd, "wb") as f:
            f.write(key.private_bytes(pem, serialization.PrivateFormat.PKCS8,
                                      serialization.NoEncryption()))


def server_context(folder, name="server"):
    ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    ctx.minimum_version = ssl.TLSVersion.TLSv1_2
    ctx.load_cert_chain(os.path.join(folder, f"{name}.pem"), os.path.join(folder, f"{name}.key"))
    return ctx


# ---- small servers -------------------------------------------------------
def free_port():
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


class Loop:
    """An event loop in a thread, for the TLS front end."""

    def __init__(self):
        self.loop = asyncio.new_event_loop()
        threading.Thread(target=self.loop.run_forever, daemon=True).start()

    def call(self, coro):
        return asyncio.run_coroutine_threadsafe(coro, self.loop).result(20)


class Front:
    """TLS in front of the backend, as Render does it, and a file server for
    updates: GET /fw/<name>."""

    def __init__(self, loop, port, backend_port, certs):
        self.loop, self.port, self.backend_port = loop, port, backend_port
        self.files = {}
        self.server = None
        self.start(certs)

    def start(self, certs, name="server"):
        self.server = self.loop.call(asyncio.start_server(
            self._client, "127.0.0.1", self.port, ssl=server_context(certs, name)))

    def stop(self):
        async def close():
            self.server.close()
            self.server.close_clients()
        self.loop.call(close())

    async def _client(self, reader, writer):
        up_writer = None
        try:
            head = await reader.readuntil(b"\r\n\r\n")
            path = head.split(b" ", 2)[1].decode("ascii")
            if path.startswith("/fw/"):
                data = self.files.get(path[4:])
                status = b"200 OK" if data is not None else b"404 Not Found"
                writer.write(b"HTTP/1.1 " + status + b"\r\nContent-Length: " +
                             str(len(data or b"")).encode() + b"\r\nConnection: close\r\n\r\n" +
                             (data or b""))
                await writer.drain()
                return
            up_reader, up_writer = await asyncio.open_connection("127.0.0.1", self.backend_port)
            up_writer.write(head)
            await asyncio.gather(self._pump(reader, up_writer), self._pump(up_reader, writer))
        except (OSError, asyncio.IncompleteReadError, asyncio.LimitOverrunError, ssl.SSLError):
            pass
        finally:
            for w in (writer, up_writer):
                if w is not None:
                    w.close()

    @staticmethod
    async def _pump(reader, writer):
        try:
            while data := await reader.read(65536):
                writer.write(data)
                await writer.drain()
        except (OSError, ssl.SSLError):
            pass
        finally:
            writer.close()


class Backend:
    def __init__(self, work):
        self.port = free_port()
        self.work = work
        self.log = open(os.path.join(work, "backend.log"), "ab")
        self.env = {"PATH": os.environ["PATH"], "HOME": work, "SOUNDBOX_ENV": "dev",
                    "SOUNDBOX_DB_PATH": os.path.join(work, "sb.db"),
                    "SOUNDBOX_PORT": str(self.port)}
        self.proc = None

    def ctl(self, *args):
        done = subprocess.run([os.path.join(BACKEND, ".venv", "bin", "soundboxctl"), *args],
                              cwd=self.work, env=self.env, capture_output=True, text=True)
        if done.returncode != 0:
            raise RuntimeError(f"soundboxctl {args[0]} {args[1]}: {done.stderr}")
        return done.stdout

    def start(self):
        self.proc = subprocess.Popen([os.path.join(BACKEND, ".venv", "bin", "soundbox-server")],
                                     cwd=self.work, env=self.env, stdout=self.log,
                                     stderr=self.log)
        for _ in range(100):
            try:
                socket.create_connection(("127.0.0.1", self.port), 0.2).close()
                return
            except OSError:
                time.sleep(0.1)
        raise RuntimeError("the backend did not start")

    def stop(self):
        if self.proc is not None:
            self.proc.send_signal(signal.SIGTERM)
            self.proc.wait(20)
            self.proc = None

    def pay(self, reference):
        req = urllib.request.Request(
            f"http://127.0.0.1:{self.port}/mock/pay", method="POST",
            data=json.dumps({"reference": reference}).encode(),
            headers={"Authorization": f"Bearer {PAY_TOKEN}", "Content-Type": "application/json"})
        with urllib.request.urlopen(req, timeout=10) as r:
            return r.status


# ---- the device ----------------------------------------------------------
class Failed(Exception):
    pass


class Device:
    """One flash image and one eFuse file; power_on() and power_off() as often
    as needed."""

    def __init__(self, test, name, nvs, build="qemu", efuse=None):
        self.test, self.name = test, name
        self.flash = os.path.join(test.work, f"{name}.flash")
        self.efuse = efuse
        self.http = free_port()
        self.proc = None
        self.lines = []
        self.cond = threading.Condition()
        self.mark = 0
        make_flash(self.flash, build, nvs)

    def power_on(self):
        cmd = [qemu_binary(), "-machine", "esp32s3", "-display", "none", "-monitor", "none",
               "-serial", "stdio", "-drive", f"file={self.flash},if=mtd,format=raw",
               "-nic", f"user,model=open_eth,hostfwd=tcp:127.0.0.1:{self.http}-:80"]
        if self.efuse:
            cmd += ["-drive", f"file={self.efuse},if=none,format=raw,id=efuse", "-global",
                    "driver=nvram.esp32s3.efuse,property=drive,value=efuse"]
        self.note("power on")
        self.mark = len(self.lines)
        self.proc = subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                     stderr=subprocess.STDOUT)
        self.reader = threading.Thread(target=self._read, args=(self.proc,), daemon=True)
        self.reader.start()

    def power_off(self):
        """As pulling the plug: no warning, no goodbye."""
        if self.proc is not None:
            self.proc.kill()
            self.proc.wait(10)
            self.proc = None
            self.reader.join(10)  # everything it said until then
            self.note("power off")

    def _read(self, proc):
        for raw in proc.stdout:
            text = raw.decode("utf-8", "replace").rstrip()
            self._add(re.sub(r"\x1b\[[0-9;]*m", "", text))

    def _add(self, line):
        with self.cond:
            self.lines.append(line)
            self.cond.notify_all()

    def note(self, text):
        self._add(f"### {text}")

    def keys(self, text):
        for c in text:
            self.proc.stdin.write(c.encode())
            self.proc.stdin.flush()
            time.sleep(0.15)

    def wait(self, pattern, timeout=40):
        """The first match after the last one waited for."""
        end = time.monotonic() + timeout
        rx = re.compile(pattern)
        with self.cond:
            i = self.mark
            while True:
                while i < len(self.lines):
                    m = rx.search(self.lines[i])
                    i += 1
                    if m:
                        self.mark = i
                        return m
                left = end - time.monotonic()
                if left <= 0:
                    raise Failed(f"{self.name}: no line with /{pattern}/ in {timeout} s")
                self.cond.wait(left)

    def count(self, pattern, since=0, to=None):
        with self.cond:
            return sum(1 for line in self.lines[since:to] if re.search(pattern, line))


def qemu_binary():
    found = shutil.which("qemu-system-xtensa")
    if found:
        return found
    base = os.path.expanduser("~/.espressif/tools/qemu-xtensa")
    for d in sorted(os.listdir(base), reverse=True):
        path = os.path.join(base, d, "qemu", "bin", "qemu-system-xtensa")
        if os.path.exists(path):
            return path
    sys.exit("qemu-system-xtensa is missing: idf_tools.py install qemu-xtensa")


def partition(name):
    with open(os.path.join(FIRMWARE, "partitions.csv"), encoding="utf-8") as f:
        for line in f:
            row = [c.strip() for c in line.split(",")]
            if row[0] == name:
                return int(row[3], 0)
    raise KeyError(name)


def make_flash(out, build, nvs):
    folder = os.path.join(FIRMWARE, "build", build)
    with open(os.path.join(folder, "flasher_args.json"), encoding="utf-8") as f:
        parts = json.load(f)["flash_files"]
    image = bytearray(b"\xff" * (16 * 1024 * 1024))
    files = {int(a, 0): os.path.join(folder, p) for a, p in parts.items()}
    files[partition("nvs")] = nvs
    files[partition("audio_a")] = VOICE
    for at, path in files.items():
        with open(path, "rb") as f:
            data = f.read()
        image[at:at + len(data)] = data
    with open(out, "wb") as f:
        f.write(image)


def efuse_file(keys):
    """The emulator's eFuses, as a file: chip revision 0.3 and keys in blocks
    KEY2 to KEY5 ({number: 32 bytes}), purpose HMAC_UP, read-protected. The
    file starts at register EFUSE_RD_WR_DIS (ESP32-S3 reference manual, eFuse
    registers)."""
    regs = 0x2C  # of the first register in the file
    e = bytearray(1024)
    e[0x26] = 0x0C                  # block 1: wafer version 0.3, as ESP-IDF's default
    for n, key in keys.items():
        e[0x30 - regs] |= 1 << n                                       # RD_DIS
        e[0x38 - regs + (n - 2) // 2] |= 8 << (4 * ((n - 2) % 2))      # KEY_PURPOSE_n
        at = 0x9C + 0x20 * n - regs                                    # RD_KEYn_DATA0
        e[at:at + 32] = key
    return bytes(e)


def app_image(build):
    with open(os.path.join(FIRMWARE, "build", build, "upi-soundbox.bin"), "rb") as f:
        data = f.read()
    return data, data[48:80].split(b"\0")[0].decode()  # esp_app_desc_t.version


# ---- the scenarios -------------------------------------------------------
class Test:
    def __init__(self, work):
        self.work = work
        self.loop = Loop()
        self.backend = Backend(work)
        self.front = Front(self.loop, free_port(), self.backend.port, LOCAL)
        self.host = f"{GUEST_HOST}:{self.front.port}"
        self.devices = []
        self.secrets = []
        self.steps = []
        self.backend.ctl("merchant", "add", "--name", "My Shop")
        self.backend.start()

    def ok(self, text):
        self.steps.append(text)
        print(f"  ok: {text}", flush=True)

    def device(self, name, wifi=True, key="nvs", efuse=None, build="qemu"):
        key_file = os.path.join(self.work, f"{name}.key")
        out = self.backend.ctl("device", "add", "--merchant", "1", "--key-out", key_file)
        dev_id = re.search(r"device ([0-9a-f]{16})", out).group(1)
        with open(key_file, encoding="ascii") as f:
            real = f.read().strip()
        self.secrets.append(real)
        if key == "wrong":
            key_file += ".wrong"
            with open(key_file, "w", encoding="ascii") as f:
                f.write(secrets.token_hex(32) + "\n")
        nvs = os.path.join(self.work, f"{name}.nvs")
        cmd = [sys.executable, os.path.join(FIRMWARE, "tools", "provision.py"), "dev", "--id",
               dev_id, "--host", self.host, "--out", nvs]
        if key != "efuse":
            cmd += ["--key-file", key_file]
        if wifi:
            password = secrets.token_hex(8)
            self.secrets.append(password)
            cmd += ["--ssid", "qemu", "--password", password]
        subprocess.run(cmd, check=True, stdout=subprocess.DEVNULL)
        if key == "efuse":
            efuse = os.path.join(self.work, f"{name}.efuse")
            with open(efuse, "wb") as f:
                f.write(efuse_file({3: bytes.fromhex(real)}))
        dev = Device(self, name, nvs, build, efuse)
        dev.id = dev_id
        self.devices.append(dev)
        return dev

    def sale(self, dev, keys, amount):
        """Type an amount; returns the reference in the QR."""
        dev.keys(keys + "E")
        qr = dev.wait(r"QEMU: QR (upi://pay\?\S+)").group(1)
        fields = dict(urllib.parse.parse_qsl(qr.split("?", 1)[1]))
        if fields.get("am") != amount:
            raise Failed(f"the QR asks for {fields.get('am')}, not {amount}")
        return fields["tr"]

    # -- one sale, and everything that may not announce it twice
    def sale_and_restarts(self):
        dev = self.device("sale")
        dev.power_on()
        dev.wait(r"READY: the server is verified")
        self.ok("handshake over TLS, the server's proof checked")
        ref = self.sale(dev, "150", "150.00")
        self.ok("1 5 0 Enter: the QR of a sale of 150.00 is on the screen")
        self.backend.pay(ref)
        m = dev.wait(r"ANNOUNCE .*, 15000 paise, (\d+) clips \(TEST\)")
        if int(m.group(1)) == 0:
            raise Failed("the announcement had no voice clips")
        self.ok(f"paid: announced with {m.group(1)} clips and a tone, and marked as a test, as "
                "the gateway is one")
        begin = dev.mark
        dev.wait(r"QEMU: played \d+ ms")
        if dev.count(r"message \d+ stored", begin, dev.mark):
            raise Failed("the message was stored before the sound had ended")
        dev.wait(r"message \d+ stored")
        self.ok("stored and acknowledged after the end of the sound, not before")
        self.repeat_key(dev)
        if self.backend.ctl("sale", "list").count(" PAID ") != 1:
            raise Failed("the backend does not show one paid sale")

        self.backend.stop()
        dev.wait(r"link down")
        self.backend.start()
        dev.wait(r"READY", 60)
        time.sleep(5)
        self.expect_announced(dev, 15000, 1)
        self.ok("backend restarted: the device came back by itself, nothing announced again")

        dev.power_off()
        dev.power_on()
        dev.wait(r"last message [1-9]")
        dev.wait(r"READY")
        time.sleep(5)
        self.expect_announced(dev, 15000, 1)
        self.ok("power cut after the announcement: not announced again")

        ref = self.sale(dev, "20.50", "20.50")
        dev.power_off()
        self.backend.pay(ref)
        dev.power_on()
        dev.wait(r"ANNOUNCE .*, 2050 paise, \d+ clips \(TEST\)")  # it came before "ready"
        dev.wait(r"message \d+ stored")
        self.ok("paid while the device was off: announced when it came back")

        self.power_cuts(dev)
        if dev.count(r"restarting:"):
            raise Failed("the device restarted by itself")
        dev.power_off()

    def repeat_key(self, dev):
        """Repeat says "last payment", and says nothing while a sale is open."""
        dev.keys("R")
        dev.wait(r"REPEAT Last payment.*, 15000 paise")
        dev.wait(r"QEMU: played \d+ ms")
        time.sleep(6)  # PAID goes by itself
        self.sale(dev, "7", "7.00")
        begin = len(dev.lines)
        dev.keys("R")
        time.sleep(2)
        if dev.count("REPEAT|ANNOUNCE", begin):
            raise Failed("Repeat made a sound while a customer was being asked to pay")
        dev.keys("X")
        dev.wait(r"QEMU: .*Cancelled")
        time.sleep(4)  # so does that screen
        self.ok("Repeat: its own words after the sale, and nothing while a QR is on the screen")

    def power_cuts(self, dev, rounds=10):
        """Cut the power 0 to 5 s after an announcement starts. A payment counts
        as handled when its sound has ended (protocol.md section 6): a cut
        before that repeats it, a cut after its number was stored does not, and
        no cut may ever lose one.
        What was stored is what the next start reads from the flash. The log
        line "message N stored" does not decide it: the power can go after the
        write and before the line."""
        repeated = 0
        last = int(re.findall(r"app: message (\d+) stored", "\n".join(dev.lines))[-1])
        for i in range(rounds):
            begin = len(dev.lines)
            rupees = 31 + i
            said = rf"ANNOUNCE .*, {rupees}00 paise, \d+ clips \(TEST\)"
            self.backend.pay(self.sale(dev, str(rupees), f"{rupees}.00"))
            dev.wait(said)
            after = secrets.randbelow(5001) / 1000
            time.sleep(after)
            dev.power_off()
            heard = dev.count(r"QEMU: played", begin) > 0
            dev.power_on()
            found = int(dev.wait(r"last message (\d+)").group(1))
            if found == last:
                dev.wait(said)  # again
                found = int(dev.wait(r"message (\d+) stored").group(1))
                repeated += 1
                times = 2
            else:
                if not heard:
                    raise Failed(f"cut {i}: message {found} was stored before it was heard")
                dev.wait(r"READY")
                time.sleep(1)
                times = 1
            n = dev.count(said, begin)
            if found <= last or n != times:
                raise Failed(f"cut {i} after {after} s: announced {n} times, stored {last}, "
                             f"then {found}")
            last = found
        if repeated in (0, rounds):
            raise Failed(f"{repeated} of {rounds} cuts came before the end of the sound")
        self.ok(f"{rounds} power cuts 0 to 5 s after an announcement began: none lost; "
                f"{repeated} came before its end and it was announced again; the others were not")

    # -- a supply that fails at every sound
    def weak_supply(self):
        """Announce, voltage dip, restart, announce: this must end."""
        dev = self.device("weak-supply")
        dev.power_on()
        dev.wait(r"READY")
        self.backend.pay(self.sale(dev, "88", "88.00"))
        for level in (1, 2, 3):
            dev.wait(r"ANNOUNCE .*, 8800 paise")
            time.sleep(0.7)
            dev.power_off()
            dev.power_on()
            dev.wait(rf"restarted during a sound: level {level}")
        begin = dev.mark
        dev.wait(r"message \d+ was not heard: it waits for a key")
        dev.wait(r"QEMU: .*88\.00.*No sound")
        time.sleep(3)
        if dev.count("ANNOUNCE", begin):
            raise Failed("it was announced a fourth time")
        self.ok("three restarts during the same sound: then no sound, and the payment is on the "
                "screen")
        dev.keys("E")
        dev.wait(r"message \d+ confirmed by a key")
        dev.wait(r"message \d+ stored")
        self.ok("Enter confirms it: stored and acknowledged")
        self.backend.pay(self.sale(dev, "89", "89.00"))
        dev.wait(r"ANNOUNCE .*, 8900 paise")
        dev.wait(r"QEMU: played \d+ ms")
        dev.wait(r"message \d+ stored")
        self.ok("the next payment is announced again")
        dev.power_off()

    @staticmethod
    def expect_announced(dev, paise, times):
        n = dev.count(rf"ANNOUNCE .*, {paise} paise, \d+ clips")
        if n != times:
            raise Failed(f"{paise} paise was announced {n} times, not {times}")

    # -- servers and devices that are not what they say
    def impostors(self):
        dev = self.device("untrusted")
        other = os.path.join(self.work, "other-ca")
        make_certs(other, GUEST_HOST)
        self.front.stop()
        self.front.start(other)
        dev.power_on()
        dev.wait(r"connection 1: connecting")
        dev.wait(r"link down", 60)
        dev.wait(r"link down", 60)
        if dev.count("READY"):
            raise Failed("a server with an unknown authority was accepted")
        self.ok("a certificate from an unknown authority: refused")
        self.front.stop()
        self.front.start(LOCAL, "wrong-name")
        dev.wait(r"link down", 60)  # may still belong to the server before
        dev.wait(r"link down", 60)
        if dev.count("READY"):
            raise Failed("a certificate for another host was accepted")
        self.ok("the trusted authority, but a certificate for another address: refused")
        self.front.stop()
        self.front.start(LOCAL)
        dev.wait(r"READY", 90)
        self.ok("the right certificate again: connected")
        dev.power_off()

        dev = self.device("wrong-key", key="wrong")
        dev.power_on()
        dev.wait(r"link down", 60)
        dev.wait(r"QEMU: .*(not verified|not registered)", 30)
        if dev.count("READY"):
            raise Failed("a device with a wrong key became ready")
        self.ok("a device with a wrong key: no session, and the screen says so")
        dev.power_off()

    # -- a device whose clock is behind the server's certificate
    def clock_behind(self):
        """The device only knows the day of its build, and the certificate begins
        300 days later. It must not reach an NTP server for that, and QEMU passes
        the internet on. So run this one without a network:
        unshare -rn sh -c "ip link set lo up; python3 qemu/run.py test clock" """
        moved = r"moved up to the first day of the server's certificate"
        dev = self.device("clock")
        other = os.path.join(self.work, "other-ca-not-yet")
        make_certs(other, GUEST_HOST)
        self.front.stop()
        self.front.start(other, "not-yet")
        dev.power_on()
        dev.wait(r"link down", 60)
        dev.wait(r"link down", 60)
        if not dev.count("Clock not set"):
            raise Failed("the device has the time from the internet: run this scenario without "
                         "a network (see clock_behind)")
        if dev.count(moved) or dev.count("READY"):
            raise Failed("a certificate from an unknown authority moved the clock")
        self.ok("not valid yet and from an unknown authority: refused, the clock stays")
        self.front.stop()
        self.front.start(LOCAL, "not-yet")
        dev.wait(moved, 90)
        if dev.count("READY"):
            raise Failed("the certificate was accepted before its first day")
        dev.wait(r"READY", 60)
        self.ok("not valid yet, and right in all else: refused once, the clock moved to its first "
                "day, then connected")
        dev.power_off()
        self.front.stop()
        self.front.start(LOCAL)

    # -- the device key in the (emulated) eFuse block
    def efuse_key(self):
        dev = self.device("efuse", key="efuse")
        dev.power_on()
        dev.wait(r"READY")
        if dev.count("the device key is in NVS"):
            raise Failed("the key did not come from the eFuse block")
        self.ok("device key only in the emulated, read-protected eFuse block KEY3: handshake good")
        dev.power_off()

    # -- what tools/provision.py makes for a release device
    def release_store(self):
        dev_id = secrets.token_hex(8)
        key_file = os.path.join(self.work, "release.key")
        self.backend.ctl("device", "add", "--merchant", "1", "--id", dev_id, "--key-out",
                         key_file)
        folder = os.path.join(self.work, "release")
        subprocess.run([sys.executable, os.path.join(FIRMWARE, "tools", "provision.py"),
                        "release", "--id", dev_id, "--host", self.host, "--key-file", key_file,
                        "--out-dir", folder], check=True, stdout=subprocess.DEVNULL)

        def read(name):
            with open(os.path.join(folder, name), "rb") as f:
                return f.read()

        self.secrets += [read("device-hmac.bin").hex(), read("nvs-hmac.bin").hex()]
        if dev_id.encode() in read("nvs.bin"):
            raise Failed("the NVS image is not encrypted")
        efuse = os.path.join(self.work, "release.efuse")
        with open(efuse, "wb") as f:
            f.write(efuse_file({3: read("device-hmac.bin"), 4: read("nvs-hmac.bin")}))
        dev = Device(self, "release-store", os.path.join(folder, "nvs.bin"), "qemu-nvs", efuse)
        self.devices.append(dev)
        dev.power_on()
        dev.wait(rf"app: device {dev_id}")
        dev.wait(r"Wi-Fi set-up is open")
        self.ok("encrypted NVS image, its key in eFuse block KEY4: identity read")
        self.join(dev, "qemu", "a-good-password")
        dev.wait(r"READY")
        dev.power_off()
        with open(dev.flash, "rb") as f:
            if b"a-good-password" in f.read():
                raise Failed("the Wi-Fi password is readable in the flash")
        dev.power_on()
        dev.wait(r'joining "qemu"')
        dev.wait(r"READY")
        dev.power_off()
        self.ok("Wi-Fi password stored, used after a power cut, and not readable in the flash")

        # The same board without its NVS key: a fault, and no key is burnt.
        with open(efuse, "wb") as f:
            f.write(efuse_file({3: read("device-hmac.bin")}))
        with open(efuse, "rb") as f:
            before = f.read()
        dev.power_on()
        dev.wait(r"QEMU: Fault \| Storage")
        time.sleep(2)
        dev.power_off()
        with open(efuse, "rb") as f:
            if f.read() != before:
                raise Failed("the firmware wrote an eFuse")
        self.ok("no NVS key in the eFuses: the screen says so, and the firmware burns nothing")

    # -- a new device in a shop
    @staticmethod
    def page(dev):
        """The set-up page and its token."""
        for i in range(20):
            try:
                url = f"http://127.0.0.1:{dev.http}/"
                page = urllib.request.urlopen(url, timeout=5).read().decode()
                return page, html.unescape(re.search(r'name="k" value="([^"]+)"', page).group(1))
            except OSError:
                time.sleep(0.5)
        raise Failed("the set-up page does not answer")

    @staticmethod
    def send(dev, ssid, password, token):
        body = urllib.parse.urlencode({"s": ssid, "p": password, "k": token}).encode()
        try:
            return urllib.request.urlopen(f"http://127.0.0.1:{dev.http}/save", body,
                                          timeout=10).status
        except urllib.error.HTTPError as e:
            return e.code

    def join(self, dev, ssid, password):
        self.secrets.append(password)
        self.send(dev, ssid, password, self.page(dev)[1])
        dev.wait(rf'joining "{ssid}"')

    def set_up(self):
        dev = self.device("setup", wifi=False)
        dev.power_on()
        dev.wait(r"Wi-Fi set-up is open")
        dev.wait(r"QEMU: QR WIFI:")
        page, token = self.page(dev)
        if "Other &lt;Shop&gt;" not in page:
            raise Failed("the network list is missing or not escaped")
        self.ok("no Wi-Fi stored: set-up opened by itself, the page lists the networks")

        if (self.send(dev, "qemu", "a-good-password", "0" * len(token)) == 200 or
                dev.count("joining")):
            raise Failed("a form without the page's token was accepted")
        self.ok("a form without the page's token: refused")
        self.join(dev, "nowhere", "a-good-password")
        dev.wait(r"QEMU: .*Network not found", 20)
        self.ok("a network that is not there: said on the screen, set-up stays open")
        self.join(dev, "qemu", "a-good-password")
        dev.wait(r"READY")
        time.sleep(1)
        try:
            urllib.request.urlopen(f"http://127.0.0.1:{dev.http}/", timeout=3)
            raise Failed("the set-up page is still there")
        except OSError:
            pass
        self.ok("the right network: joined, connected, the page is gone")
        dev.power_off()
        dev.power_on()
        dev.wait(r'joining "qemu"')
        dev.wait(r"READY")
        self.ok("after a power cut: joins by itself")
        dev.power_off()
        dev.power_on()
        dev.wait(r"READY")
        dev.keys("F")
        dev.wait(r"restarting: factory reset")
        dev.wait(r"Wi-Fi set-up is open")
        self.ok("factory-reset chord: Wi-Fi forgotten, set-up open, identity kept")
        dev.power_off()

    # -- updates
    def update(self):
        data, version = app_image("qemu-next")
        old_version = app_image("qemu")[1]
        url = f"https://{self.host}/fw/next.bin"
        dev = self.device("update")

        def offer(sha):
            self.backend.ctl("firmware", "offer", "--version", version, "--url", url, "--sha256",
                             sha, "--size", str(len(data)))

        good = hashlib.sha256(data).hexdigest()
        damaged = bytearray(data)
        damaged[len(data) // 2] ^= 1
        self.front.files["next.bin"] = bytes(damaged)
        offer(good)
        dev.power_on()
        dev.wait(r"READY")
        dev.wait(rf"update offered: {re.escape(version)}")
        dev.keys("M5E")
        dev.wait(r"installing version")
        dev.wait(r"not installed: ", 180)
        self.ok("one flipped bit in the download: not installed")
        self.front.files["next.bin"] = data
        dev.keys("M5E")
        dev.wait(r"ota: installed", 180)
        dev.wait(rf"main: soundbox {re.escape(version)}", 60)
        dev.wait(r"READY", 60)
        dev.wait(r"this firmware has proved itself")
        self.ok(f"the good file: {version} installed, started, confirmed after its first READY")
        time.sleep(3)
        dev.power_off()
        dev.power_on()
        dev.wait(rf"main: soundbox {re.escape(version)}")
        dev.wait(r"READY")
        self.ok("after a power cut: still the new version")
        dev.power_off()
        self.backend.ctl("firmware", "clear")

        dev = self.device("rollback")
        offer(good)
        dev.power_on()
        dev.wait(r"READY")
        dev.wait(r"update offered")
        dev.keys("M5E")
        dev.wait(r"ota: installed", 180)
        self.backend.stop()  # the new version will never be able to connect
        dev.wait(rf"main: soundbox {re.escape(version)}", 60)
        dev.wait(r"no connection since the update: going back", 400)
        dev.wait(rf"main: soundbox {re.escape(old_version)}\b", 60)
        dev.wait(r"was rolled back")
        self.backend.start()
        dev.wait(r"READY", 90)
        time.sleep(3)
        self.ok("a new version without a connection for 5 minutes: rolled back by itself")
        dev.power_off()
        self.backend.ctl("firmware", "clear")

    SCENARIOS = {"sale": sale_and_restarts, "weak-supply": weak_supply, "impostors": impostors,
                 "clock": clock_behind, "efuse": efuse_key, "release-store": release_store,
                 "setup": set_up, "update": update}

    def check_logs(self):
        """No key and no password in any log."""
        for dev in self.devices:
            text = "\n".join(dev.lines).lower()
            for s in self.secrets:
                if s.lower() in text:
                    raise Failed(f"{dev.name}: a secret is in the log")
            if re.search(r"guru meditation|abort\(\)|stack overflow|task watchdog got", text):
                raise Failed(f"{dev.name}: crashed")
        self.ok("no key and no Wi-Fi password in any log, no crash, no watchdog")

    def close(self):
        for dev in self.devices:
            dev.power_off()
        self.backend.stop()
        self.front.stop()


def cmd_certs(_):
    make_certs(LOCAL, GUEST_HOST)
    print("local/qemu: ca.pem and three server certificates. Build again: ./build.sh qemu")


def cmd_test(args):
    names = args.names or list(Test.SCENARIOS)
    for n in names:
        if n not in Test.SCENARIOS:
            sys.exit(f"unknown scenario {n}; there are: {', '.join(Test.SCENARIOS)}")
    clips = os.path.join(FIRMWARE, "components", "voice", "data", "clips.tsv")
    if not os.path.exists(VOICE) or os.path.getmtime(VOICE) < os.path.getmtime(clips):
        subprocess.run([sys.executable, os.path.join(FIRMWARE, "tools", "voicepack.py"),
                        "placeholder", VOICE], check=True, stdout=subprocess.DEVNULL)
    os.makedirs(args.work, exist_ok=True)
    work = tempfile.mkdtemp(prefix="run-", dir=args.work)  # readable by the user only
    test = Test(work)
    failed = None
    try:
        for n in names:
            test.steps.append(f"[{n}]")
            print(f"[{n}]", flush=True)
            Test.SCENARIOS[n](test)
        test.check_logs()
    except Failed as e:
        failed = str(e)
        print(f"  FAILED: {failed}")
    finally:
        test.close()
    version = subprocess.run([qemu_binary(), "--version"], capture_output=True, text=True)
    summary = [f"date: {datetime.datetime.now().astimezone().isoformat(timespec='seconds')}",
               f"command: qemu/run.py test {' '.join(names)}",
               f"emulator: {version.stdout.splitlines()[0]}",
               "firmware: " + ", ".join(
                   f"{b} {app_image(b)[1]} sha256 {hashlib.sha256(app_image(b)[0]).hexdigest()}"
                   for b in ("qemu", "qemu-next", "qemu-nvs")
                   if os.path.exists(os.path.join(FIRMWARE, "build", b, "upi-soundbox.bin"))),
               ""]
    summary += [s if s.startswith("[") else f"ok: {s}" for s in test.steps]
    summary.append(f"FAILED: {failed}" if failed else "PASS")
    if args.out:
        os.makedirs(args.out, exist_ok=False)  # never over an earlier run
        with open(os.path.join(args.out, "summary.txt"), "w", encoding="utf-8") as f:
            f.write("\n".join(summary) + "\n")
        for dev in test.devices:
            with open(os.path.join(args.out, f"{dev.name}.log"), "w", encoding="utf-8") as f:
                f.write("\n".join(dev.lines) + "\n")
    print(summary[-1])
    if failed or args.keep:
        print(f"working files kept: {os.path.relpath(work, FIRMWARE)}")
    else:
        shutil.rmtree(work)  # made by mkdtemp above; holds test keys and 16 MB images
    return 1 if failed else 0


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    p = sub.add_parser("certs", help="make the local test authority")
    p.set_defaults(run=cmd_certs)
    p = sub.add_parser("test", help="run scenarios")
    p.add_argument("names", nargs="*", metavar="NAME", help=", ".join(Test.SCENARIOS))
    p.add_argument("--out", help="new folder for the logs and the summary")
    p.add_argument("--work", default=os.path.join(LOCAL, "work"),
                   help="where to make the working folder (default: local/qemu/work)")
    p.add_argument("--keep", action="store_true", help="keep it after a good run")
    p.set_defaults(run=cmd_test)
    args = ap.parse_args()
    sys.exit(args.run(args) or 0)


if __name__ == "__main__":
    main()
