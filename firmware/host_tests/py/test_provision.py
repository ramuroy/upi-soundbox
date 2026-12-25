"""provision.py keeps identities out of the repository (security review, S-m1).

An NVS image made by "dev" holds the device key and the Wi-Fi password in clear
text. The repository is public, so the tool must refuse to write one there. Only
firmware/local/ is allowed, which git ignores.

Run through "make py". Nothing is written: the tool refuses before it makes a
file, and the allowed path is only asked about.
"""
import importlib.util
import os
import subprocess
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
FIRMWARE = os.environ.get("SB_FIRMWARE") or os.path.normpath(os.path.join(HERE, "..", ".."))
TOOL = os.path.join(FIRMWARE, "tools", "provision.py")

sys.dont_write_bytecode = True
_spec = importlib.util.spec_from_file_location("provision", TOOL)
provision = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(provision)

INSIDE = ["nvs.bin", "tools/nvs.bin", "../nvs.bin", "../backend/nvs.bin", "local/../nvs.bin",
          "localish/nvs.bin"]


class OutsideTheRepository(unittest.TestCase):
    def test_refused_inside(self):
        for name in INSIDE:
            with self.subTest(name), self.assertRaises(SystemExit):
                provision.outside_repository(os.path.join(FIRMWARE, name))

    def test_refused_through_a_link(self):
        with tempfile.TemporaryDirectory(prefix="sb-provision-") as d:
            os.symlink(FIRMWARE, os.path.join(d, "elsewhere"))
            with self.assertRaises(SystemExit):
                provision.outside_repository(os.path.join(d, "elsewhere", "nvs.bin"))

    def test_allowed(self):
        with tempfile.TemporaryDirectory(prefix="sb-provision-") as d:
            provision.outside_repository(os.path.join(d, "nvs.bin"))
        provision.outside_repository(os.path.join(FIRMWARE, "local", "nvs.bin"))

    def test_both_commands_refuse(self):
        with tempfile.TemporaryDirectory(prefix="sb-provision-") as d:
            key = os.path.join(d, "key")
            with open(key, "w", encoding="ascii") as f:
                f.write("00" * 32 + "\n")
            common = ["--id", "00112233aabbccdd", "--host", "sb.example.in", "--key-file", key]
            target = os.path.join(FIRMWARE, "refused-by-test")
            for command in (["dev", *common, "--out", target],
                            ["release", *common, "--out-dir", target]):
                with self.subTest(command[0]):
                    done = subprocess.run([sys.executable, TOOL, *command], capture_output=True,
                                          text=True)
                    self.assertNotEqual(done.returncode, 0)
                    self.assertIn("repository", done.stderr)
                    self.assertFalse(os.path.exists(target))


if __name__ == "__main__":
    unittest.main()
