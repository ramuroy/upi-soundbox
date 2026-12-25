"""Decode the QR screen the firmware draws, with a decoder it does not share code with.

The C program tool_qr_dump draws the whole 240 x 320 screen through
sb_qr_render_strip(), the same call the display driver will make, and writes it
as a PGM image at the real on-screen module size. This test hands that image to
the ZXing C++ decoder (the zxing-cpp wheel) and requires the decoded bytes to be
exactly the bytes that went in.

Run through "make py" in firmware/host_tests, which builds the tool, makes the
virtual environment from requirements.txt and sets:
    SB_BUILD     the build folder that holds tool_qr_dump (the plain build)
    SB_FIRMWARE  the firmware folder
The whole file is skipped when tool_qr_dump has not been built (a run narrowed
to another component). It fails, not skips, when the tool is there but the
decoder is not installed.
"""
import os
import subprocess
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
BUILD = os.environ.get("SB_BUILD") or os.path.join(HERE, "..", "build", "all", "plain")
TOOL = os.path.join(BUILD, "tool_qr_dump")
OUT_DIR = os.path.join(BUILD, "py_qr")

SCREEN_W, SCREEN_H = 240, 320
QUIET = 4  # modules on each side

# Bytes that fit in byte mode per version (index 0 unused), ISO/IEC 18004:2015
# table 7. Typed in here separately from the table in sb_qr.c.
CAP_M = [0, 14, 26, 42, 62, 84, 106, 122, 152]
CAP_L = [0, 17, 32, 53, 78, 106, 134, 154, 192, 230, 271, 321, 367, 425]

# A made-up payee under a handle no UPI app can resolve. No real merchant.
SAMPLE = (b"upi://pay?pa=soundbox.test@invalid&pn=Demo%20Kirana%20Store&am=125.50"
          b"&cu=INR&tr=SBX00112233AABBCCDD&tn=Sale%20at%20counter%201")


def expected(length):
    """(ecc, version, module_px) the firmware must choose, or None if too long."""
    for v in range(1, 9):
        if length <= CAP_M[v]:
            return ("M", v, 4)
    for v in range(1, 14):
        if length <= CAP_L[v]:
            return ("L", v, 4 if v <= 8 else 3)
    return None


def payload_of(length, seed=1):
    """A payload of exactly `length` bytes: a UPI-style head, then URL-safe filler."""
    head = b"upi://pay?pa=soundbox.test@invalid&pn=Test%20Shop&am=125.50&cu=INR&tn="
    alphabet = b"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-._~%"
    out = bytearray(head[:length])
    x = (0x9E3779B9 ^ seed) & 0xFFFFFFFF
    while len(out) < length:
        x = (x * 1664525 + 1013904223) & 0xFFFFFFFF
        out.append(alphabet[(x >> 16) % len(alphabet)])
    return bytes(out)


class Rendered:
    """One run of tool_qr_dump: the layout it printed, the image and the modules."""

    def __init__(self, name, payload, strip_rows=32):
        os.makedirs(OUT_DIR, exist_ok=True)
        base = os.path.join(OUT_DIR, name)
        with open(base + ".bin", "wb") as f:
            f.write(payload)
        res = subprocess.run(
            [TOOL, "render", base + ".bin", base + ".pgm", str(strip_rows), base + ".txt"],
            capture_output=True, text=True, timeout=60)
        self.status = res.returncode
        self.info = dict(kv.split("=", 1) for kv in res.stdout.split())
        self.stderr = res.stderr
        self.pixels = None
        self.matrix = None
        if self.status == 0:
            with open(base + ".pgm", "rb") as f:
                data = f.read()
            header = b"P5\n%d %d\n255\n" % (SCREEN_W, SCREEN_H)
            if not data.startswith(header) or len(data) != len(header) + SCREEN_W * SCREEN_H:
                raise AssertionError("tool_qr_dump wrote a malformed PGM for " + name)
            self.pixels = data[len(header):]
            with open(base + ".txt", encoding="ascii") as f:
                self.matrix = [line.strip() for line in f if line.strip()]

    def num(self, key):
        return int(self.info[key])


def decode(pixels, width, height):
    """All QR codes ZXing finds in an 8-bit grey image."""
    import zxingcpp
    view = memoryview(pixels).cast("B", (height, width))
    return zxingcpp.read_barcodes(view, formats=zxingcpp.BarcodeFormat.QRCode,
                                  try_rotate=False, try_invert=False)


def on_black_bezel(r, margin=24):
    """The white square (code plus quiet zone) alone, surrounded by black.

    This is the hardest surrounding the code can have: only the 4-module quiet
    zone separates it from dark pixels, as if the screen had a black frame
    right at the edge of the square.
    """
    sq, x0 = r.num("square_px"), r.num("x0")
    w = h = sq + 2 * margin
    out = bytearray(w * h)  # zero = black
    for y in range(sq):
        row = r.pixels[y * SCREEN_W + x0: y * SCREEN_W + x0 + sq]
        out[(y + margin) * w + margin: (y + margin) * w + margin + sq] = row
    return bytes(out), w, h


@unittest.skipUnless(os.path.isfile(TOOL), "tool_qr_dump is not built in " + BUILD)
class QrDecodeTest(unittest.TestCase):

    @classmethod
    def setUpClass(cls):
        try:
            import zxingcpp  # noqa: F401
        except ImportError as exc:  # the check is required: fail, do not skip
            raise AssertionError(
                "the zxing-cpp decoder is not installed; run the tests with 'make py' "
                "(it installs py/requirements.txt into host_tests/.venv)") from exc

    def check_round_trip(self, name, payload):
        """Render, decode, compare everything. Returns the Rendered object."""
        want = expected(len(payload))
        self.assertIsNotNone(want, name)
        r = Rendered(name, payload)
        self.assertEqual(r.status, 0, f"{name}: {r.info} {r.stderr}")
        ecc, version, px = want
        modules = 17 + 4 * version

        # What the firmware says it chose.
        self.assertEqual(r.num("len"), len(payload), name)
        self.assertEqual((r.info["ecc"], r.num("version"), r.num("module_px")), want, name)
        self.assertEqual(r.num("modules"), modules, name)
        self.assertEqual(r.num("square_px"), (modules + 2 * QUIET) * px, name)
        self.assertEqual(r.num("x0"), (SCREEN_W - r.num("square_px")) // 2, name)
        self.assertEqual(r.num("y0"), 0, name)
        self.assertEqual(r.num("qr_x"), r.num("x0") + QUIET * px, name)
        self.assertEqual(r.num("qr_y"), QUIET * px, name)
        self.assertEqual(r.num("text_y"), r.num("square_px"), name)
        self.assertEqual(r.num("text_rows"), SCREEN_H - r.num("square_px"), name)
        self.assertLessEqual(r.num("x0") + r.num("square_px"), SCREEN_W, name)

        # The image holds the two colours only, and is the module matrix drawn
        # at that layout (rebuilt here in Python, independently of the C code).
        self.assertEqual(set(r.pixels), {0, 255}, name)
        self.assertEqual(len(r.matrix), modules, name)
        self.assertTrue(all(len(row) == modules for row in r.matrix), name)
        rebuilt = bytearray(b"\xff" * (SCREEN_W * SCREEN_H))
        for my, row in enumerate(r.matrix):
            for mx, bit in enumerate(row):
                if bit == "1":
                    for dy in range(px):
                        start = (r.num("qr_y") + my * px + dy) * SCREEN_W + r.num("qr_x") + mx * px
                        rebuilt[start:start + px] = b"\x00" * px
        self.assertEqual(bytes(rebuilt), r.pixels, name + ": image is not the matrix at the layout")

        # The decoder reads it back: one code, the same bytes, the same
        # version and level, at the place the layout says.
        found = decode(r.pixels, SCREEN_W, SCREEN_H)
        self.assertEqual(len(found), 1, f"{name}: decoder found {len(found)} codes")
        code = found[0]
        self.assertTrue(code.valid, name)
        self.assertEqual(code.bytes, payload, name + ": decoded bytes differ")
        self.assertEqual(code.ec_level, ecc, name)
        self.assertEqual(code.extra.get("Version"), str(version), name)
        pos = code.position
        right = r.num("qr_x") + modules * px
        bottom = r.num("qr_y") + modules * px
        for got, want_xy in ((pos.top_left, (r.num("qr_x"), r.num("qr_y"))),
                             (pos.top_right, (right, r.num("qr_y"))),
                             (pos.bottom_right, (right, bottom)),
                             (pos.bottom_left, (r.num("qr_x"), bottom))):
            self.assertLessEqual(abs(got.x - want_xy[0]), 2, f"{name}: corner {got} vs {want_xy}")
            self.assertLessEqual(abs(got.y - want_xy[1]), 2, f"{name}: corner {got} vs {want_xy}")
        return r

    def test_sample_upi_string_decodes_to_the_same_bytes(self):
        r = self.check_round_trip("sample", SAMPLE)
        # 126 bytes: level M, version 8, 4 px modules, the case architecture 6.4 draws.
        self.assertEqual(len(SAMPLE), 126)
        self.assertEqual((r.info["ecc"], r.num("version"), r.num("module_px")), ("M", 8, 4))
        self.assertEqual((r.num("square_px"), r.num("x0"), r.num("text_rows")), (228, 6, 92))
        # As text too: nothing was re-cased, trimmed or re-encoded.
        self.assertEqual(decode(r.pixels, SCREEN_W, SCREEN_H)[0].text, SAMPLE.decode("ascii"))

    def test_named_lengths(self):
        table = {
            100: ("M", 6, 4), 134: ("M", 8, 4), 152: ("M", 8, 4), 153: ("L", 7, 4),
            154: ("L", 7, 4), 192: ("L", 8, 4), 193: ("L", 9, 3), 230: ("L", 9, 3),
            231: ("L", 10, 3), 300: ("L", 11, 3), 425: ("L", 13, 3),
        }
        for length, want in table.items():
            with self.subTest(length=length):
                self.assertEqual(expected(length), want)  # the oracle agrees with the brief
                self.check_round_trip(f"len{length}", payload_of(length, seed=length))

    def test_every_version_and_level_decodes(self):
        """The longest payload of each version at each level the rule can pick."""
        lengths = sorted(set(CAP_M[1:] + CAP_L[7:]) | {1})
        seen = set()
        for length in lengths:
            with self.subTest(length=length):
                r = self.check_round_trip(f"cap{length}", payload_of(length, seed=1000 + length))
                seen.add((r.info["ecc"], r.num("version")))
        self.assertEqual(seen, {("M", v) for v in range(1, 9)} | {("L", v) for v in range(7, 14)})

    def test_non_ascii_utf8_payload(self):
        payload = ("upi://pay?pa=soundbox.test@invalid&pn=परीक्षण दुकान ₹ café 店&am=1.00&cu=INR"
                   ).encode("utf-8")
        self.assertTrue(any(b >= 0x80 for b in payload))
        self.check_round_trip("utf8", payload)

    def test_every_printable_ascii_character(self):
        payload = b"upi://pay?tn=" + bytes(range(0x20, 0x7F))
        self.assertEqual(len(set(payload) & set(range(0x20, 0x7F))), 95)
        self.check_round_trip("ascii", payload)

    def test_all_256_byte_values(self):
        self.check_round_trip("bytes256", bytes(range(256)))
        self.check_round_trip("bytes256rev", bytes(range(255, -1, -1)) + b"\x00\x00\xff")

    def test_strip_height_does_not_change_the_picture(self):
        payload = payload_of(300, seed=5)
        base = Rendered("strip32", payload, 32)
        self.assertEqual(base.status, 0)
        for rows in (1, 7, 16, 100, 320):
            with self.subTest(rows=rows):
                other = Rendered(f"strip{rows}", payload, rows)
                self.assertEqual(other.status, 0)
                self.assertEqual(other.pixels, base.pixels)

    def test_quiet_zone_alone_is_enough(self):
        """Surrounded by black right up to the 4-module quiet zone, it still decodes."""
        for length in (100, 192, 193, 425):
            with self.subTest(length=length):
                payload = payload_of(length, seed=77 + length)
                r = Rendered(f"bezel{length}", payload)
                self.assertEqual(r.status, 0)
                px, sq, x0 = r.num("module_px"), r.num("square_px"), r.num("x0")
                # The quiet zone and everything outside the modules is white.
                q = QUIET * px
                for y in range(SCREEN_H):
                    row = r.pixels[y * SCREEN_W:(y + 1) * SCREEN_W]
                    if y < q or y >= sq - q:
                        self.assertEqual(row, b"\xff" * SCREEN_W, f"row {y}")
                    else:
                        self.assertEqual(row[:x0 + q], b"\xff" * (x0 + q), f"row {y}")
                        self.assertEqual(row[x0 + sq - q:], b"\xff" * (SCREEN_W - x0 - sq + q),
                                         f"row {y}")
                image, w, h = on_black_bezel(r)
                found = decode(image, w, h)
                self.assertEqual(len(found), 1)
                self.assertEqual(found[0].bytes, payload)

    def test_too_long_and_empty_are_refused(self):
        for length, error in ((0, "EMPTY"), (426, "TOO_LONG"), (512, "TOO_LONG"),
                              (513, "TOO_LONG"), (2000, "TOO_LONG")):
            with self.subTest(length=length):
                r = Rendered(f"refused{length}", payload_of(length))
                self.assertEqual(r.status, 3)
                self.assertEqual(r.info, {"error": error})

    def test_plan_for_every_length(self):
        """sb_qr_plan against the capacity table typed in above, 1 to 426 bytes."""
        for length in range(0, 428):
            res = subprocess.run([TOOL, "plan", str(length)], capture_output=True, text=True,
                                 timeout=60)
            info = dict(kv.split("=", 1) for kv in res.stdout.split())
            want = expected(length) if length > 0 else None
            if want is None:
                self.assertEqual(res.returncode, 3, length)
                self.assertEqual(info, {"error": "EMPTY" if length == 0 else "TOO_LONG"}, length)
            else:
                self.assertEqual(res.returncode, 0, length)
                got = (info["ecc"], int(info["version"]), int(info["module_px"]))
                self.assertEqual(got, want, length)
                self.assertEqual(int(info["text_rows"]),
                                 SCREEN_H - (17 + 4 * want[1] + 8) * want[2], length)


if __name__ == "__main__":
    unittest.main()
