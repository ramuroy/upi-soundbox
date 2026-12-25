"""Decode the QR codes of the complete screens with an independent decoder.

test_qr_decode.py checks the bare code. This one checks the finished screen:
amount, shop name and notices around the code must not stop it from being read,
and the decoder must find exactly one code. tool_ui_dump draws the screens
through sb_ui_strip(), the call the display driver makes.

Run through "make py" (see test_qr_decode.py for the environment).
"""
import os
import subprocess
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
BUILD = os.environ.get("SB_BUILD") or os.path.join(HERE, "..", "build", "all", "plain")
TOOL = os.path.join(BUILD, "tool_ui_dump")
OUT_DIR = os.path.join(BUILD, "py_ui")
UPI = ("upi://pay?pa=soundbox.test@invalid&pn=Demo%20Kirana%20Store&am=1250.50"
       "&cu=INR&tr=SBX00112233AABBCCDD&tn=Sale%20at%20counter%201")
PLAIN = ["idle", "idle-busy", "checking", "paid", "error", "menu", "menu-info", "menu-language"]


class Grey:
    """The picture as the buffer protocol zxing-cpp accepts (rows x columns)."""

    def __init__(self, path):
        with open(path, "rb") as f:
            assert f.readline() == b"P6\n"
            self.w, self.h = (int(v) for v in f.readline().split())
            assert f.readline() == b"255\n"
            rgb = f.read()
        assert len(rgb) == self.w * self.h * 3
        self.pixels = bytes((rgb[i] * 299 + rgb[i + 1] * 587 + rgb[i + 2] * 114) // 1000
                            for i in range(0, len(rgb), 3))

    def view(self):
        return memoryview(self.pixels).cast("B", (self.h, self.w))


@unittest.skipUnless(os.path.exists(TOOL), "tool_ui_dump is not built")
class Screens(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        os.makedirs(OUT_DIR, exist_ok=True)

    def draw(self, name, *text):
        path = os.path.join(OUT_DIR, name + ".ppm")
        out = subprocess.run([TOOL, name, path, *text], check=True, capture_output=True, text=True)
        return Grey(path), out.stdout.strip()

    def codes(self, picture):
        import zxingcpp
        return [c.text for c in zxingcpp.read_barcodes(picture.view())]

    def test_sale_screen_scans(self):
        picture, _ = self.draw("sale", UPI)
        self.assertEqual(self.codes(picture), [UPI])

    def test_sale_screen_with_a_notice_scans(self):
        picture, _ = self.draw("sale-notice", UPI)
        self.assertEqual(self.codes(picture), [UPI])

    def test_longest_payload_scans(self):
        text = (UPI + "&x=" + "a1B2" * 100)[:425]
        picture, _ = self.draw("sale", text)
        self.assertEqual(self.codes(picture), [text])

    def test_wifi_qr_scans(self):
        picture, printed = self.draw("setup-join")
        self.assertTrue(printed.startswith("WIFI:T:WPA;S:soundbox-ccdd;P:"))
        self.assertEqual(self.codes(picture), [printed])

    def test_page_address_scans(self):
        picture, _ = self.draw("setup-page")
        self.assertEqual(self.codes(picture), ["http://192.168.4.1/"])

    def test_other_screens_have_no_code(self):
        for name in PLAIN:
            with self.subTest(name):
                picture, _ = self.draw(name)
                self.assertEqual(self.codes(picture), [])


if __name__ == "__main__":
    unittest.main()
