"""Tests of firmware/tools/voicepack.py and of its agreement with the C code.

Run by "make py" in firmware/host_tests, which sets:
  SB_BUILD     the plain build folder (holds the helper program tool_voice_dump)
  SB_FIRMWARE  the firmware folder
Standard library only. Nothing is written inside the repository: every file
goes to a temporary folder.

What is proven here:
  - clips.tsv, the generated C files and the compiled C table all agree;
  - a pack written by voicepack.py is accepted by the C reader, clip for clip;
  - a pack written by the C test writer is accepted by voicepack.py;
  - both refuse the same damaged packs;
  - "build" refuses WAV files that are not 16 kHz 16-bit mono;
  - "placeholder" makes a complete, flagged pack with espeak-ng (skipped
    when espeak-ng or ffmpeg is not installed).
"""
import hashlib
import importlib.util
import math
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest
import wave

HERE = os.path.dirname(os.path.abspath(__file__))
FIRMWARE = os.environ.get("SB_FIRMWARE") or os.path.normpath(os.path.join(HERE, "..", ".."))
BUILD = os.environ.get("SB_BUILD") or os.path.join(FIRMWARE, "host_tests", "build", "all",
                                                   "plain")
TOOL = os.path.join(FIRMWARE, "tools", "voicepack.py")
DUMP = os.path.join(BUILD, "tool_voice_dump")

sys.dont_write_bytecode = True  # no __pycache__ beside the tool
_spec = importlib.util.spec_from_file_location("voicepack", TOOL)
vp = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(vp)


def run_tool(*args):
    """Runs voicepack.py. Returns (exit status, stdout, stderr)."""
    res = subprocess.run([sys.executable, TOOL, *args], capture_output=True, text=True,
                         encoding="utf-8")
    return res.returncode, res.stdout, res.stderr


def run_dump(*args):
    res = subprocess.run([DUMP, *args], capture_output=True, text=True, encoding="utf-8")
    return res.returncode, res.stdout, res.stderr


def tone_pcm(clip_id, samples):
    """A short tone whose pitch depends on the clip, as 16-bit PCM bytes."""
    freq = 200.0 + (clip_id % 97) * 20.0
    return b"".join(
        struct.pack("<h", int(12000 * math.sin(2 * math.pi * freq * k / 16000.0)))
        for k in range(samples))


def write_wav(path, pcm, rate=16000, width=2, channels=1):
    with wave.open(path, "wb") as w:
        w.setnchannels(channels)
        w.setsampwidth(width)
        w.setframerate(rate)
        w.writeframes(pcm)


def c_check(path):
    """Opens a pack with the C reader. Returns (status name, fields, clips)."""
    code, out, _err = run_dump("check", path)
    fields = {}
    clips = []
    for line in out.splitlines():
        cols = line.split("\t")
        if cols[0] == "clip":
            clips.append((int(cols[1]), int(cols[2]), cols[3]))
        else:
            fields[cols[0]] = cols[1] if len(cols) > 1 else ""
    return fields.get("status", f"exit {code}"), fields, clips


class Base(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        if not os.path.isfile(DUMP):
            raise unittest.SkipTest(f"{DUMP} is not built (run: make build-plain)")
        cls.clips = vp.load_clips()

    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory(prefix="sb-voicepack-test-")
        self.tmp = self._tmp.name
        self.addCleanup(self._tmp.cleanup)

    def wav_dir(self, clips=None, by_id=False):
        """A folder with one valid WAV per clip. Returns (folder, {id: pcm})."""
        d = os.path.join(self.tmp, "wav")
        os.makedirs(d, exist_ok=True)
        pcm_by_id = {}
        for c in (self.clips if clips is None else clips):
            pcm = tone_pcm(c.id, 160 + (c.id % 7) * 16)
            name = (str(c.id) if by_id else c.stem) + ".wav"
            write_wav(os.path.join(d, name), pcm)
            pcm_by_id[c.id] = pcm
        return d, pcm_by_id


class ClipTable(Base):
    def test_table_shape(self):
        ids = [c.id for c in self.clips]
        self.assertEqual(ids, sorted(set(ids)))
        self.assertEqual(len({c.stem for c in self.clips}), len(self.clips))
        en = [c for c in self.clips if c.lang == "en"]
        hi = [c for c in self.clips if c.lang == "hi"]
        self.assertEqual(len(en) + len(hi), len(self.clips))
        # Hindi: one clip for each number from 1 to 99.
        hi_numbers = {c.stem for c in hi}
        for n in range(1, 100):
            self.assertIn(f"hi_{n}", hi_numbers)
        self.assertEqual(len({c.text for c in hi if c.stem[3:].isdigit()}), 99)

    def test_generated_c_files_match_the_tsv(self):
        code, out, err = run_tool("gen-c", "--check")
        self.assertEqual(code, 0, err)
        self.assertIn("match", out)

    def test_compiled_c_table_equals_the_tsv(self):
        code, out, err = run_dump("table")
        self.assertEqual(code, 0, err)
        rows = [line.split("\t") for line in out.splitlines()]
        want = [[str(c.id), c.stem, c.lang, c.text, c.translit] for c in self.clips]
        self.assertEqual(rows, want)

    def test_list_command_prints_the_table(self):
        code, out, _ = run_tool("list")
        self.assertEqual(code, 0)
        self.assertEqual(len(out.splitlines()), len(self.clips))
        code, out, _ = run_tool("list", "--lang", "hi")
        self.assertEqual(len(out.splitlines()), sum(1 for c in self.clips if c.lang == "hi"))
        self.assertIn("\u092a\u091a\u094d\u091a\u0940\u0938", out)  # the word for 25

    def test_no_brand_names_in_any_clip(self):
        banned = ("upi", "bhim", "npci", "paytm", "phonepe", "gpay", "google", "razorpay",
                  "rupay", "\u092f\u0942\u092a\u0940\u0906\u0908")
        for c in self.clips:
            words = set(re.findall(r"\w+", (c.text + " " + c.translit).lower()))
            for word in banned:
                self.assertNotIn(word, words, c.stem)

    def test_a_bad_table_is_refused(self):
        good = "257\ten_1\ten\tone\tone\n"
        cases = {
            "duplicate id": good + "257\ten_2\ten\ttwo\ttwo\n",
            "descending": "258\ten_2\ten\ttwo\ttwo\n" + good,
            "id out of range": "5000\ten_x\ten\tx\tx\n",
            "wrong prefix": "257\thi_1\ten\tone\tone\n",
            "four columns": "257\ten_1\ten\tone\n",
            "empty text": "257\ten_1\ten\t\tone\n",
            "non-ascii translit": "1025\thi_1\thi\t\u090f\u0915\t\u090f\u0915\n",
            "hindi not devanagari": "1025\thi_1\thi\tek\tek\n",
            "not NFC": "1025\thi_1\thi\t\u0958\tqa\n",
            "carriage return": "257\ten_1\ten\tone\tone\r\n",
            "empty": "# nothing\n",
        }
        for name, text in cases.items():
            path = os.path.join(self.tmp, "bad.tsv")
            with open(path, "w", encoding="utf-8", newline="") as f:
                f.write(text)
            with self.assertRaises(vp.PackError, msg=name):
                vp.load_clips(path)


class BuildAndVerify(Base):
    def test_full_pack_round_trip_and_c_agrees(self):
        d, pcm_by_id = self.wav_dir()
        out = os.path.join(self.tmp, "full.sbvp")
        code, stdout, err = run_tool("build", d, out, "--label", "Test voice",
                                     "--pack-version", "12", "--meta", "licence=CC0-1.0")
        self.assertEqual(code, 0, err)
        self.assertIn(f"{len(self.clips)} clips", stdout)

        with open(out, "rb") as f:
            blob = f.read()
        pack = vp.parse_pack(blob)
        self.assertEqual(len(pack.entries), len(self.clips))
        self.assertEqual(pack.pack_version, 12)
        self.assertFalse(pack.placeholder)
        self.assertEqual(dict(pack.meta_pairs())["label"], "Test voice")
        self.assertEqual(dict(pack.meta_pairs())["licence"], "CC0-1.0")
        for cid, pcm in pcm_by_id.items():
            self.assertEqual(pack.pcm(cid), pcm)

        code, stdout, err = run_tool("verify", out, "--require-all")
        self.assertEqual(code, 0, err)
        self.assertIn("OK:", stdout)
        self.assertIn("0 missing", stdout)

        # The C reader sees the same pack, clip for clip.
        status, fields, clips = c_check(out)
        self.assertEqual(status, "OK")
        self.assertEqual(int(fields["total_size"]), len(blob))
        self.assertEqual(int(fields["clip_count"]), len(self.clips))
        self.assertEqual(int(fields["pack_version"]), 12)
        self.assertEqual(fields["placeholder"], "0")
        self.assertEqual(fields["label"], "Test voice")
        self.assertEqual(fields["missing_en"], "0")
        self.assertEqual(fields["missing_hi"], "0")
        want = [(cid, len(pcm_by_id[cid]), hashlib.sha256(pcm_by_id[cid]).hexdigest())
                for cid in sorted(pcm_by_id)]
        self.assertEqual(clips, want)

    def test_build_is_reproducible(self):
        d, _ = self.wav_dir()
        a = os.path.join(self.tmp, "a.sbvp")
        b = os.path.join(self.tmp, "b.sbvp")
        self.assertEqual(run_tool("build", d, a)[0], 0)
        self.assertEqual(run_tool("build", d, b)[0], 0)
        with open(a, "rb") as fa, open(b, "rb") as fb:
            self.assertEqual(fa.read(), fb.read())

    def test_wavs_named_by_id(self):
        d, pcm_by_id = self.wav_dir(by_id=True)
        out = os.path.join(self.tmp, "ids.sbvp")
        code, _, err = run_tool("build", d, out)
        self.assertEqual(code, 0, err)
        with open(out, "rb") as f:
            pack = vp.parse_pack(f.read())
        self.assertEqual({e[0] for e in pack.entries}, set(pcm_by_id))

    def test_incomplete_pack_needs_the_flag_and_c_reports_what_is_missing(self):
        english = [c for c in self.clips if c.lang == "en"]
        d, _ = self.wav_dir(english)
        out = os.path.join(self.tmp, "en.sbvp")
        code, _, err = run_tool("build", d, out)
        self.assertEqual(code, 1)
        self.assertIn("--allow-missing", err)
        self.assertFalse(os.path.exists(out))
        code, stdout, err = run_tool("build", d, out, "--allow-missing")
        self.assertEqual(code, 0, err)
        self.assertIn("MISSING", stdout)
        self.assertEqual(run_tool("verify", out)[0], 0)
        code, _, err = run_tool("verify", out, "--require-all")
        self.assertEqual(code, 1)
        status, fields, _ = c_check(out)
        self.assertEqual(status, "OK")
        self.assertEqual(fields["missing_en"], "0")
        self.assertEqual(int(fields["missing_hi"]),
                         sum(1 for c in self.clips if c.lang == "hi"))

    def test_placeholder_flag_from_build(self):
        d, _ = self.wav_dir(self.clips[:3])
        out = os.path.join(self.tmp, "ph.sbvp")
        code, stdout, err = run_tool("build", d, out, "--allow-missing", "--placeholder")
        self.assertEqual(code, 0, err)
        self.assertIn("PLACEHOLDER", stdout)
        status, fields, _ = c_check(out)
        self.assertEqual(status, "OK")
        self.assertEqual(fields["placeholder"], "1")
        self.assertIn("PLACEHOLDER", run_tool("verify", out)[1])

    def test_wrong_wav_formats_are_refused(self):
        clip = self.clips[0]
        pcm = tone_pcm(clip.id, 160)
        cases = {
            "8 kHz": dict(rate=8000),
            "44.1 kHz": dict(rate=44100),
            "stereo": dict(channels=2),
            "8-bit": dict(width=1),
            "24-bit": dict(width=3),
        }
        for name, kw in cases.items():
            d = os.path.join(self.tmp, "bad-" + name.replace(" ", ""))
            os.makedirs(d)
            data = pcm if kw.get("width", 2) != 3 else pcm + pcm[: len(pcm) // 2]
            write_wav(os.path.join(d, clip.stem + ".wav"), data, **kw)
            out = os.path.join(self.tmp, "bad.sbvp")
            code, _, err = run_tool("build", d, out, "--allow-missing")
            self.assertEqual(code, 1, name)
            self.assertIn("want 16000 Hz, 16-bit, 1 channel", err, name)
            self.assertFalse(os.path.exists(out), name)

    def test_other_bad_inputs_are_refused(self):
        clip = self.clips[0]
        out = os.path.join(self.tmp, "x.sbvp")

        d = os.path.join(self.tmp, "unknown")
        os.makedirs(d)
        write_wav(os.path.join(d, "no_such_clip.wav"), tone_pcm(1, 160))
        code, _, err = run_tool("build", d, out, "--allow-missing")
        self.assertEqual(code, 1)
        self.assertIn("no clip has the stem or ID", err)

        d = os.path.join(self.tmp, "twice")
        os.makedirs(d)
        write_wav(os.path.join(d, clip.stem + ".wav"), tone_pcm(1, 160))
        write_wav(os.path.join(d, f"{clip.id}.wav"), tone_pcm(1, 160))
        code, _, err = run_tool("build", d, out, "--allow-missing")
        self.assertEqual(code, 1)
        self.assertIn("two files", err)

        d = os.path.join(self.tmp, "silent")
        os.makedirs(d)
        write_wav(os.path.join(d, clip.stem + ".wav"), b"")
        code, _, err = run_tool("build", d, out, "--allow-missing")
        self.assertEqual(code, 1)
        self.assertIn("no audio", err)

        d = os.path.join(self.tmp, "notwav")
        os.makedirs(d)
        with open(os.path.join(d, clip.stem + ".wav"), "wb") as f:
            f.write(b"this is not a wav file at all")
        code, _, err = run_tool("build", d, out, "--allow-missing")
        self.assertEqual(code, 1)
        self.assertIn("not a readable WAV", err)

        d = os.path.join(self.tmp, "none")
        os.makedirs(d)
        code, _, err = run_tool("build", d, out, "--allow-missing")
        self.assertEqual(code, 1)
        self.assertIn("no .wav files", err)

        code, _, err = run_tool("build", os.path.join(self.tmp, "does-not-exist"), out)
        self.assertEqual(code, 1)
        self.assertFalse(os.path.exists(out))

    def test_size_limit(self):
        d, _ = self.wav_dir(self.clips[:4])
        out = os.path.join(self.tmp, "big.sbvp")
        code, _, err = run_tool("build", d, out, "--allow-missing", "--max-size", "300")
        self.assertEqual(code, 1)
        self.assertIn("limit", err)
        self.assertFalse(os.path.exists(out))

    def test_bad_metadata_is_refused(self):
        d, _ = self.wav_dir(self.clips[:2])
        out = os.path.join(self.tmp, "m.sbvp")
        for meta in ("novalue", "Bad Key=1", "a=line\nbreak", "label=x"):
            args = ["build", d, out, "--allow-missing", "--meta", meta]
            if meta == "label=x":
                args += ["--label", "y"]  # the same key twice
            code, _, _err = run_tool(*args)
            self.assertEqual(code, 1, meta)
        code, _, err = run_tool("build", d, out, "--allow-missing", "--meta",
                                "note=" + "x" * 5000)
        self.assertEqual(code, 1)
        self.assertIn("limit", err)

    def test_extract_gives_the_wavs_back(self):
        d, pcm_by_id = self.wav_dir(self.clips[:5])
        out = os.path.join(self.tmp, "e.sbvp")
        self.assertEqual(run_tool("build", d, out, "--allow-missing")[0], 0)
        back = os.path.join(self.tmp, "back")
        code, _, err = run_tool("extract", out, back)
        self.assertEqual(code, 0, err)
        for c in self.clips[:5]:
            self.assertEqual(vp.read_wav(os.path.join(back, c.stem + ".wav")), pcm_by_id[c.id])


class CrossChecks(Base):
    def small_pack(self):
        pcm = {257: tone_pcm(257, 40), 361: tone_pcm(361, 24), 1049: tone_pcm(1049, 80)}
        return vp.build_pack(pcm, vp.make_meta([("label", "x")]), 0, 3), pcm

    def write(self, blob, name="p.sbvp"):
        path = os.path.join(self.tmp, name)
        with open(path, "wb") as f:
            f.write(blob)
        return path

    def test_c_written_pack_is_accepted_by_the_tool(self):
        path = os.path.join(self.tmp, "c.sbvp")
        code, _, err = run_dump("make", path)
        self.assertEqual(code, 0, err)
        with open(path, "rb") as f:
            pack = vp.parse_pack(f.read())
        self.assertEqual([e[0] for e in pack.entries], [257, 361, 1049])
        self.assertEqual(pack.pack_version, 42)
        self.assertEqual(dict(pack.meta_pairs())["label"], "made by the C test writer")
        # Sample k of clip number c is c * 1000 + k.
        for c, (cid, samples) in enumerate(((257, 8), (361, 20), (1049, 32))):
            want = b"".join(struct.pack("<H", c * 1000 + k) for k in range(samples))
            self.assertEqual(pack.pcm(cid), want)
        code, stdout, err = run_tool("verify", path)
        self.assertEqual(code, 0, err)
        self.assertIn("OK: 3 clips", stdout)
        self.assertEqual(c_check(path)[0], "OK")

    def test_layout_is_what_the_header_file_says(self):
        blob, pcm = self.small_pack()
        self.assertEqual(blob[:4], b"SBVP")
        self.assertEqual(struct.unpack_from("<HH", blob, 4), (1, 64))
        self.assertEqual(struct.unpack_from("<I", blob, 8)[0], len(blob))
        self.assertEqual(struct.unpack_from("<IBB", blob, 12), (16000, 16, 1))
        count, meta_len, data_len = struct.unpack_from("<III", blob, 24)
        self.assertEqual(count, 3)
        self.assertEqual(meta_len, len(b"label=x\n"))
        self.assertEqual(data_len, sum(len(p) for p in pcm.values()))
        self.assertEqual(blob[36:64], bytes(28))
        self.assertEqual(len(blob), 64 + 12 * 3 + 8 + data_len + 32)
        self.assertEqual(blob[-32:], hashlib.sha256(blob[:-32]).digest())
        self.assertEqual(struct.unpack_from("<III", blob, 64), (257, 0, 80))
        self.assertEqual(struct.unpack_from("<III", blob, 76), (361, 80, 48))

    def test_tool_and_c_refuse_the_same_damage(self):
        blob, _ = self.small_pack()

        def rehash(b):
            return bytes(b[:-32]) + hashlib.sha256(bytes(b[:-32])).digest()

        def patched(offset, fmt, *values, fix_hash=True):
            b = bytearray(blob)
            struct.pack_into(fmt, b, offset, *values)
            return rehash(b) if fix_hash else bytes(b)

        data_at = 64 + 36 + 8
        cases = {
            "magic": (patched(0, "<4s", b"SBVQ"), "ERR_MAGIC"),
            "version": (patched(4, "<H", 2), "ERR_VERSION"),
            "header size": (patched(6, "<H", 60), "ERR_HEADER"),
            "reserved": (patched(40, "<B", 1), "ERR_HEADER"),
            "rate": (patched(12, "<I", 8000), "ERR_AUDIO"),
            "bits": (patched(16, "<B", 8), "ERR_AUDIO"),
            "channels": (patched(17, "<B", 2), "ERR_AUDIO"),
            "flags": (patched(18, "<H", 4), "ERR_HEADER"),
            "count 0": (patched(24, "<I", 0), "ERR_HEADER"),
            "count big": (patched(24, "<I", 4097), "ERR_HEADER"),
            "count off by one": (patched(24, "<I", 2), "ERR_SIZE"),
            "meta too long": (patched(28, "<I", 4097), "ERR_HEADER"),
            "data odd": (patched(32, "<I", 303), "ERR_HEADER"),
            "data zero": (patched(32, "<I", 0), "ERR_HEADER"),
            "total": (patched(8, "<I", len(blob) + 4), "ERR_SIZE"),
            "id zero": (patched(64, "<I", 0), "ERR_INDEX"),
            "id duplicate": (patched(76, "<I", 257), "ERR_INDEX"),
            "id too big": (patched(88, "<I", 65536), "ERR_INDEX"),
            "length odd": (patched(72, "<I", 79), "ERR_INDEX"),
            "length zero": (patched(72, "<I", 0), "ERR_INDEX"),
            "gap": (patched(80, "<I", 82), "ERR_INDEX"),
            "overlap": (patched(80, "<I", 78), "ERR_INDEX"),
            "offset huge": (patched(80, "<I", 0xFFFFFFF0), "ERR_INDEX"),
            "length huge": (patched(96, "<I", 0xFFFFFFFE), "ERR_INDEX"),
            "meta control": (patched(64 + 36 + 2, "<B", 9), "ERR_META"),
            "meta bad utf-8": (patched(64 + 36 + 2, "<B", 0xFF), "ERR_META"),
            "hash": (patched(len(blob) - 1, "<B", blob[-1] ^ 1, fix_hash=False), "ERR_HASH"),
            "pcm bit": (patched(data_at + 3, "<B", blob[data_at + 3] ^ 0x40, fix_hash=False),
                        "ERR_HASH"),
            "truncated": (blob[:-1], "ERR_SIZE"),
            "header only": (blob[:64], "ERR_TOO_SHORT"),
            "empty": (b"", "ERR_TOO_SHORT"),
        }
        for name, (bad, want) in cases.items():
            with self.assertRaises(vp.PackError, msg=name):
                vp.parse_pack(bad)
            path = self.write(bad, "bad.sbvp")
            self.assertEqual(c_check(path)[0], want, name)
            code, _, err = run_tool("verify", path)
            self.assertEqual(code, 1, name)
            self.assertIn("error:", err, name)
        # And the untouched pack is fine in both.
        path = self.write(blob, "good.sbvp")
        self.assertEqual(c_check(path)[0], "OK")
        self.assertEqual(run_tool("verify", path)[0], 0)

    def test_every_single_byte_flip_is_refused_by_both(self):
        blob, _ = self.small_pack()
        for i in range(len(blob)):
            bad = bytearray(blob)
            bad[i] ^= 0x01
            with self.assertRaises(vp.PackError, msg=f"byte {i}"):
                vp.parse_pack(bytes(bad))
        # The C side on a sample of positions (one process per check).
        for i in list(range(0, len(blob), 7)) + [len(blob) - 1]:
            bad = bytearray(blob)
            bad[i] ^= 0x80
            self.assertNotEqual(c_check(self.write(bytes(bad), "flip.sbvp"))[0], "OK",
                                f"byte {i}")

    def test_pack_followed_by_other_bytes_is_still_the_pack(self):
        blob, _ = self.small_pack()
        path = self.write(blob + b"\xff" * 1000, "partition.bin")
        self.assertEqual(c_check(path)[0], "OK")
        code, stdout, _ = run_tool("verify", path)
        self.assertEqual(code, 0)
        self.assertIn("1000 more bytes", stdout)

    def test_build_pack_refuses_bad_clips(self):
        for bad in ({}, {0: b"ab"}, {70000: b"ab"}, {257: b""}, {257: b"abc"}):
            with self.assertRaises(vp.PackError, msg=repr(bad)):
                vp.build_pack(bad)
        with self.assertRaises(vp.PackError):
            vp.build_pack({257: b"ab"}, flags=2)

    def test_announcement_helper_speaks_in_table_words(self):
        code, out, _ = run_dump("say", "0", "en+hi", "12550")
        self.assertEqual(code, 0)
        stems = [line.split("\t")[1] for line in out.splitlines()]
        self.assertEqual(stems, [
            "en_payment_received", "en_1", "en_hundred", "en_20", "en_5", "en_rupees",
            "en_and", "en_50", "en_paise",
            "hi_1", "hi_sau", "hi_25", "hi_rupaye", "hi_50", "hi_paise", "hi_praapt_hue"])
        known = {c.stem for c in self.clips}
        self.assertTrue(set(stems) <= known)


@unittest.skipUnless(shutil.which("espeak-ng") and shutil.which("ffmpeg"),
                     "espeak-ng and ffmpeg are needed for the placeholder voice")
class Placeholder(Base):
    def test_placeholder_pack_is_complete_flagged_and_fits_the_partition(self):
        out = os.path.join(self.tmp, "placeholder.sbvp")
        wavs = os.path.join(self.tmp, "wavs")
        code, stdout, err = run_tool("placeholder", out, "--keep-wav", wavs, "--jobs", "2")
        self.assertEqual(code, 0, err)
        self.assertIn("PLACEHOLDER VOICE", stdout)
        with open(out, "rb") as f:
            blob = f.read()
        self.assertLessEqual(len(blob), 4 * 1024 * 1024)
        pack = vp.parse_pack(blob)
        self.assertTrue(pack.placeholder)
        meta = dict(pack.meta_pairs())
        self.assertEqual(meta["placeholder"], "1")
        self.assertIn("PLACEHOLDER", meta["label"])
        self.assertIn("eSpeak NG", meta["voice"])
        self.assertIn("Not a release voice", meta["licence"])
        self.assertEqual({e[0] for e in pack.entries}, {c.id for c in self.clips})
        # Every clip has sound in it: at least 0.1 s, at most 8 s, not silence.
        for cid, off, length in pack.entries:
            seconds = length / 32000.0
            self.assertGreater(seconds, 0.1, cid)
            self.assertLess(seconds, 8.0, cid)
            samples = struct.unpack_from(f"<{length // 2}h", pack.data, off)
            self.assertGreater(max(abs(s) for s in samples), 2000, cid)
        # The WAV files that were kept are named by stem and are 16 kHz mono.
        for c in self.clips:
            with wave.open(os.path.join(wavs, c.stem + ".wav"), "rb") as w:
                self.assertEqual((w.getframerate(), w.getsampwidth(), w.getnchannels()),
                                 (16000, 2, 1))
        # The C reader accepts it and finds every clip of both languages.
        status, fields, clips = c_check(out)
        self.assertEqual(status, "OK")
        self.assertEqual(fields["placeholder"], "1")
        self.assertEqual(fields["missing_en"], "0")
        self.assertEqual(fields["missing_hi"], "0")
        self.assertEqual(len(clips), len(self.clips))
        code, stdout, err = run_tool("verify", out, "--require-all")
        self.assertEqual(code, 0, err)
        self.assertIn("PLACEHOLDER VOICE", stdout)


if __name__ == "__main__":
    unittest.main()
