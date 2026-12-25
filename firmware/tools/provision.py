#!/usr/bin/env python3
"""provision.py - make the NVS image that gives one device its identity.

It writes files. It never talks to a board and never burns an eFuse.

  dev      an image for a development board or QEMU. With --key-file the
           device key is in the image, unprotected.
  release  an NVS image encrypted with a fresh key, that key, and the device
           key as a binary file, for burning by hand (README.md, "Release
           builds"). Each device gets its own.

Both refuse to write inside the repository, except in firmware/local/, which
git ignores: the files are secrets.
The image goes to the address of the "nvs" partition in partitions.csv.
Needs the ESP-IDF Python environment (. $IDF_PATH/export.sh).
"""
import argparse
import csv
import os
import re
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
FIRMWARE = os.path.normpath(os.path.join(HERE, ".."))


def fail(text):
    sys.exit(f"provision.py: {text}")


def nvs_partition():
    """(address, size) from the partition table: the one place they are set."""
    with open(os.path.join(FIRMWARE, "partitions.csv"), encoding="utf-8") as f:
        for row in csv.reader(line for line in f if not line.startswith("#")):
            if row and row[0].strip() == "nvs":
                def number(text):
                    text = text.strip()
                    scale = {"K": 1024, "M": 1024 * 1024}.get(text[-1:].upper())
                    return int(text[:-1], 0) * scale if scale else int(text, 0)
                return number(row[3]), number(row[4])
    fail("partitions.csv has no nvs line")


def read_key(path):
    """The key file of `soundboxctl device add --key-out`: 64 hex characters."""
    with open(path, encoding="ascii") as f:
        text = f.read().strip()
    if not re.fullmatch(r"[0-9a-f]{64}", text):
        fail("the device key file must hold 64 lowercase hex characters")
    return text


def check_identity(args):
    if not re.fullmatch(r"[0-9a-f]{16}", args.id):
        fail("a device ID is 16 lowercase hex characters")
    if not re.fullmatch(r"[a-z0-9.-]{1,120}(:[0-9]{1,5})?", args.host):
        fail("the host is a name in lower case, with :port if it is not 443")


def private(path, data):
    fd = os.open(path, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
    with os.fdopen(fd, "wb") as f:
        f.write(data)


def generate(rows, out, hmac_key=None):
    """rows: (key, type, encoding, value). Runs ESP-IDF's generator."""
    _, size = nvs_partition()
    # The table holds secrets: a folder only the user can read, gone afterwards.
    with tempfile.TemporaryDirectory() as tmp:
        table = os.path.join(tmp, "nvs.csv")
        with open(table, "w", newline="", encoding="utf-8") as f:
            w = csv.writer(f)
            w.writerow(("key", "type", "encoding", "value"))
            w.writerows(rows)
        image = os.path.join(tmp, "nvs.bin")
        cmd = [sys.executable, "-m", "esp_idf_nvs_partition_gen"]
        if hmac_key is None:
            cmd += ["generate", table, image, hex(size)]
        else:
            cmd += ["encrypt", table, "nvs.bin", hex(size), "--keygen",
                    "--key_protect_hmac", "--kp_hmac_inputkey", hmac_key, "--outdir", tmp]
        done = subprocess.run(cmd, capture_output=True, text=True, cwd=tmp)
        if done.returncode != 0 or not os.path.exists(image):
            fail(f"the NVS generator failed:\n{done.stdout}{done.stderr}")
        with open(image, "rb") as f:
            private(out, f.read())


def identity_rows(args):
    return [("factory", "namespace", "", ""),
            ("id", "data", "string", args.id),
            ("host", "data", "string", args.host)]


def wifi_blob(ssid, password):
    """As sb_store.c reads it: two fields of fixed length, zeros behind the text."""
    fields = []
    for text, most in ((ssid, 32), (password, 64)):
        data = text.encode("utf-8")
        if len(data) > most or b"\0" in data:
            fail(f"the network's name or password is longer than {most} bytes")
        fields.append(data.ljust(most + 1, b"\0"))
    return b"".join(fields)


def outside_repository(path):
    """The real path. These files hold secrets and the repository is public: they
    are written outside it, or in firmware/local/, which git ignores."""
    where = os.path.realpath(path)
    repo = os.path.dirname(os.path.realpath(FIRMWARE))
    local = os.path.join(os.path.realpath(FIRMWARE), "local")
    if os.path.commonpath((where, repo)) == repo and os.path.commonpath((where, local)) != local:
        fail("not inside the repository: these files are secrets. Use local/, for example "
             "local/nvs.bin")
    return where


def cmd_dev(args):
    check_identity(args)
    out = outside_repository(args.out)
    os.makedirs(os.path.dirname(out), exist_ok=True)
    rows = identity_rows(args)
    if args.key_file:
        rows.append(("kdev", "data", "hex2bin", read_key(args.key_file)))
    if args.ssid:
        rows += [("shop", "namespace", "", ""),
                 ("wifi", "data", "hex2bin", wifi_blob(args.ssid, args.password).hex())]
    generate(rows, out)
    print(f"{args.out}: flash it to {nvs_partition()[0]:#x}")


def cmd_release(args):
    check_identity(args)
    key = bytes.fromhex(read_key(args.key_file))
    where = outside_repository(args.out_dir)
    os.makedirs(where, mode=0o700, exist_ok=True)
    nvs_key = os.path.join(where, "nvs-hmac.bin")
    private(nvs_key, os.urandom(32))
    private(os.path.join(where, "device-hmac.bin"), key)
    generate(identity_rows(args), os.path.join(where, "nvs.bin"), nvs_key)
    print(f"{where}: nvs.bin (to {nvs_partition()[0]:#x}), device-hmac.bin (eFuse KEY3, HMAC_UP), "
          "nvs-hmac.bin (eFuse KEY4, HMAC_UP).\n"
          "Nothing was burnt. Follow README.md, then delete the two key files.")


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    p = sub.add_parser("dev", help="image for a development board or QEMU")
    p.add_argument("--id", required=True, help="device ID, 16 hex characters")
    p.add_argument("--host", required=True, help="backend host name, with :port if not 443")
    p.add_argument("--key-file", help="device key, from soundboxctl device add --key-out")
    p.add_argument("--ssid", help="Wi-Fi network to start with (default: set-up opens)")
    p.add_argument("--password", default="", help="its password")
    p.add_argument("--out", required=True)
    p.set_defaults(run=cmd_dev)
    p = sub.add_parser("release", help="files for one device that leaves the bench")
    p.add_argument("--id", required=True)
    p.add_argument("--host", required=True)
    p.add_argument("--key-file", required=True)
    p.add_argument("--out-dir", required=True, help="a folder outside the repository")
    p.set_defaults(run=cmd_release)
    args = ap.parse_args()
    args.run(args)


if __name__ == "__main__":
    main()
