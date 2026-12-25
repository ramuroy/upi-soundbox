"""certs/roots.pem: public certificates only, the ones certs/README.md lists,
and in the repository. The repository ignores *.pem files, so that no secret
slips in; this file is the one exception."""
import hashlib
import re
import shutil
import ssl
import subprocess
import unittest
from pathlib import Path

CERTS = Path(__file__).resolve().parents[2] / "certs"
BLOCK = re.compile(r"-----BEGIN ([A-Z0-9 ]+)-----.*?-----END \1-----", re.S)


class TrustRoots(unittest.TestCase):
    def setUp(self):
        self.pem = (CERTS / "roots.pem").read_text(encoding="ascii")

    def test_only_certificates(self):
        kinds = [m.group(1) for m in BLOCK.finditer(self.pem)]
        self.assertTrue(kinds)
        self.assertEqual(set(kinds), {"CERTIFICATE"})
        rest = BLOCK.sub("", self.pem)
        self.assertNotIn("-----", rest)
        self.assertNotIn("PRIVATE", self.pem)

    def test_the_ones_the_readme_lists(self):
        got = [hashlib.sha256(ssl.PEM_cert_to_DER_cert(m.group(0))).hexdigest()
               for m in BLOCK.finditer(self.pem)]
        table = (CERTS / "README.md").read_text(encoding="utf-8")
        self.assertEqual(got, re.findall(r"`([0-9a-f]{64})`", table))

    @unittest.skipUnless(shutil.which("git"), "git is not installed")
    def test_not_ignored(self):
        def ignored(name):
            return subprocess.run(["git", "check-ignore", "-q", name], cwd=CERTS,
                                  capture_output=True, check=False).returncode

        # 0: ignored, 1: not ignored, 128: no repository. The README beside it
        # tells whether this folder belongs to the repository at all, or is a
        # copy somewhere in an ignored folder.
        if ignored("README.md") != 1:
            self.skipTest("not a git working copy of this project")
        self.assertEqual(ignored("roots.pem"), 1,
                         "roots.pem is ignored: nobody else can build the firmware")


if __name__ == "__main__":
    unittest.main()
