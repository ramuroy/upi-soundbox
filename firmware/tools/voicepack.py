#!/usr/bin/env python3
"""voicepack.py - build, check and inspect soundbox voice packs.

A voice pack is one file that holds every recorded word and phrase the
soundbox can say, as 16 kHz 16-bit mono PCM. The device maps it from the
voice-pack flash partition and checks it with sb_voicepack_open()
(firmware/components/voice/include/sb_voicepack.h, where the byte layout is
written down). This tool is the other implementation of that layout.

The list of clips (ID, file name, text to record) is ONE file:
firmware/components/voice/data/clips.tsv. This tool reads it at run time and
generates the C table from it.

Commands:
  list                       print the clip table
  gen-c [--check]            write (or check) the generated C files
                             include/sb_voice_clips.h and src/sb_voice_clips.c
  build WAVDIR OUT.sbvp      make a pack from WAV files named <stem>.wav or
                             <id>.wav (for example hi_25.wav or 1049.wav).
                             Every WAV must be 16 kHz, 16-bit, mono PCM.
  verify PACK.sbvp           check a pack completely and print its index
  placeholder OUT.sbvp       make a PLACEHOLDER pack with espeak-ng (machine
                             voice, for development only; the pack is flagged
                             as a placeholder and says so in its metadata)
  extract PACK.sbvp OUTDIR   write every clip of a pack back out as a WAV

Standard library only. "placeholder" also runs espeak-ng and ffmpeg.
"""
import argparse
import hashlib
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import unicodedata
import wave
from concurrent.futures import ThreadPoolExecutor

TOOL_VERSION = "1"

HERE = os.path.dirname(os.path.abspath(__file__))
VOICE_DIR = os.path.normpath(os.path.join(HERE, "..", "components", "voice"))
CLIPS_TSV = os.path.join(VOICE_DIR, "data", "clips.tsv")
GEN_HEADER = os.path.join(VOICE_DIR, "include", "sb_voice_clips.h")
GEN_SOURCE = os.path.join(VOICE_DIR, "src", "sb_voice_clips.c")

# ---- the pack format, version 1 (keep in step with sb_voicepack.h) --------
MAGIC = b"SBVP"
FORMAT_VERSION = 1
HEADER_SIZE = 64
INDEX_ENTRY_SIZE = 12
HASH_SIZE = 32
SAMPLE_RATE = 16000
BITS = 16
CHANNELS = 1
FLAG_PLACEHOLDER = 0x0001
KNOWN_FLAGS = FLAG_PLACEHOLDER
MAX_CLIPS = 4096
MAX_META = 4096
MAX_CLIP_ID = 0xFFFF
DEFAULT_MAX_SIZE = 4 * 1024 * 1024  # the audio_a / audio_b partitions are 4 MB

# ID ranges of clips.tsv: (language, first ID, last ID, C value of sb_lang_t)
LANGS = (("en", 256, 1023, 0), ("hi", 1024, 2047, 1))
STEM_RE = re.compile(r"[a-z][a-z0-9_]*")
META_KEY_RE = re.compile(r"[a-z][a-z0-9_.-]*")


class PackError(Exception):
    """Something is wrong with a pack, a WAV file or the clip table."""


# ---- clip table -----------------------------------------------------------

class Clip:
    __slots__ = ("id", "stem", "lang", "text", "translit")

    def __init__(self, cid, stem, lang, text, translit):
        self.id, self.stem, self.lang, self.text, self.translit = cid, stem, lang, text, translit

    @property
    def c_name(self):
        return "SB_CLIP_" + self.stem.upper()


def load_clips(path=CLIPS_TSV):
    """Read and check clips.tsv. Returns the clips sorted by ID."""
    clips = []
    with open(path, encoding="utf-8", newline="") as f:
        raw = f.read()
    if "\r" in raw:
        raise PackError(f"{path}: carriage returns are not allowed")
    for num, line in enumerate(raw.split("\n"), 1):
        if not line or line.startswith("#"):
            continue
        fields = line.split("\t")
        if len(fields) != 5:
            raise PackError(f"{path}:{num}: want 5 TAB-separated columns, got {len(fields)}")
        sid, stem, lang, text, translit = fields
        if not re.fullmatch(r"[1-9][0-9]*", sid):
            raise PackError(f"{path}:{num}: bad ID {sid!r}")
        cid = int(sid)
        rng = [r for r in LANGS if r[0] == lang]
        if not rng:
            raise PackError(f"{path}:{num}: unknown language {lang!r}")
        if not rng[0][1] <= cid <= rng[0][2]:
            raise PackError(f"{path}:{num}: ID {cid} is outside the {lang} range "
                            f"{rng[0][1]}..{rng[0][2]}")
        if not STEM_RE.fullmatch(stem) or not stem.startswith(lang + "_"):
            raise PackError(f"{path}:{num}: stem {stem!r} must be lower case and start "
                            f"with {lang}_")
        if stem.isdigit():
            raise PackError(f"{path}:{num}: a stem must not be all digits")
        for what, value in (("text", text), ("transliteration", translit)):
            if not value or value != value.strip():
                raise PackError(f"{path}:{num}: {what} is empty or has outer spaces")
            if any(ord(ch) < 0x20 or ord(ch) == 0x7F for ch in value):
                raise PackError(f"{path}:{num}: control character in {what}")
            if unicodedata.normalize("NFC", value) != value:
                raise PackError(f"{path}:{num}: {what} is not in Unicode form NFC")
        if not translit.isascii():
            raise PackError(f"{path}:{num}: the transliteration must be plain ASCII")
        if lang == "en" and not text.isascii():
            raise PackError(f"{path}:{num}: English text must be plain ASCII")
        if lang == "hi" and not any("\u0900" <= ch <= "\u097f" for ch in text):
            raise PackError(f"{path}:{num}: Hindi text must be in Devanagari")
        clips.append(Clip(cid, stem, lang, text, translit))
    if not clips:
        raise PackError(f"{path}: no clips")
    if [c.id for c in clips] != sorted(c.id for c in clips):
        raise PackError(f"{path}: rows must be in ascending ID order")
    for attr in ("id", "stem"):
        seen = set()
        for c in clips:
            v = getattr(c, attr)
            if v in seen:
                raise PackError(f"{path}: duplicate {attr} {v!r}")
            seen.add(v)
    if len(clips) > MAX_CLIPS:
        raise PackError(f"{path}: more than {MAX_CLIPS} clips")
    # The firmware computes number clips from the number: the IDs must fit.
    by_stem = {c.stem: c.id for c in clips}
    for n in list(range(1, 21)) + list(range(30, 100, 10)):
        if by_stem.get(f"en_{n}") != 256 + n:
            raise PackError(f"{path}: en_{n} must have ID {256 + n}")
    for n in range(1, 100):
        if by_stem.get(f"hi_{n}") != 1024 + n:
            raise PackError(f"{path}: hi_{n} must have ID {1024 + n}")
    return clips


# ---- generated C ----------------------------------------------------------

def c_string(text):
    """A C string literal. Non-ASCII bytes become octal escapes."""
    out = []
    for b in text.encode("utf-8"):
        ch = chr(b)
        if ch == '"':
            out.append('\\"')
        elif ch == "\\":
            out.append("\\\\")
        elif 0x20 <= b < 0x7F and ch != "?":  # "?" escaped: no trigraphs
            out.append(ch)
        else:
            out.append(f"\\{b:03o}")
    return '"' + "".join(out) + '"'


def c_comment(text):
    return text.replace("*/", "* /").replace("/*", "/ *")


def generate_c(clips):
    """Returns (header text, source text)."""
    note = ("/*\n"
            " * GENERATED by firmware/tools/voicepack.py gen-c from data/clips.tsv.\n"
            " * DO NOT EDIT. Edit clips.tsv, then run:\n"
            " *     python3 firmware/tools/voicepack.py gen-c\n"
            " * The host tests fail if this file and clips.tsv disagree.\n"
            " */\n")
    h = [note]
    h.append("#ifndef SB_VOICE_CLIPS_H\n#define SB_VOICE_CLIPS_H\n\n")
    h.append("/* Number of clips in the table, in total and for each language. */\n")
    h.append(f"#define SB_VOICE_CLIP_COUNT {len(clips)}u\n")
    for lang, first, last, _c in LANGS:
        n = sum(1 for c in clips if c.lang == lang)
        h.append(f"#define SB_VOICE_CLIP_COUNT_{lang.upper()} {n}u\n")
    h.append("\n/* ID ranges. A number word n has the ID <base> + n. */\n")
    for lang, first, last, _c in LANGS:
        h.append(f"#define SB_CLIP_{lang.upper()}_BASE {first}\n")
        h.append(f"#define SB_CLIP_{lang.upper()}_LAST {last}\n")
    h.append("\n/* Clip IDs. Stable for ever: packs in the field are indexed by them. */\n")
    h.append("enum {\n    SB_CLIP_NONE = 0,\n")
    width = max(len(c.c_name) for c in clips)
    for c in clips:
        h.append(f"    {c.c_name.ljust(width)} = {c.id:4d}, /* {c_comment(c.translit)} */\n")
    h.append("    SB_CLIP_ID_LIMIT = 65536 /* IDs are below this: they fit sb_clip_id_t */\n")
    h.append("};\n\n#endif /* SB_VOICE_CLIPS_H */\n")

    s = [note]
    s.append('#include "sb_voice.h"\n\n')
    s.append("/* Sorted by ID, so sb_voice_clip_find() can search it by halving. */\n")
    s.append("const sb_voice_clip_t sb_voice_clips[SB_VOICE_CLIP_COUNT] = {\n")
    lang_c = {lang: f"SB_LANG_{lang.upper()}" for lang, _f, _l, _c in LANGS}
    for c in clips:
        s.append(f"    /* {c_comment(c.text)} */\n")
        s.append(f"    {{ {c.c_name}, {lang_c[c.lang]}, {c_string(c.stem)},\n")
        s.append(f"      {c_string(c.text)},\n")
        s.append(f"      {c_string(c.translit)} }},\n")
    s.append("};\n")
    return "".join(h), "".join(s)


# ---- pack: write ----------------------------------------------------------

def pad4(n):
    return (n + 3) & ~3


def make_meta(pairs):
    """pairs: list of (key, value). Returns the metadata bytes."""
    lines = []
    seen = set()
    for key, value in pairs:
        if not META_KEY_RE.fullmatch(key):
            raise PackError(f"metadata key {key!r}: use lower-case letters, digits, _ . -")
        if key in seen:
            raise PackError(f"metadata key {key!r} given twice")
        seen.add(key)
        if any(ord(ch) < 0x20 or ord(ch) == 0x7F for ch in value):
            raise PackError(f"metadata value of {key!r} has a control character or line break")
        lines.append(f"{key}={value}\n")
    data = "".join(lines).encode("utf-8")
    if len(data) > MAX_META:
        raise PackError(f"metadata is {len(data)} bytes; the limit is {MAX_META}")
    return data


def build_pack(pcm_by_id, meta=b"", flags=0, pack_version=0):
    """Returns the bytes of a version-1 pack. pcm_by_id: {clip ID: PCM bytes}."""
    if not pcm_by_id:
        raise PackError("a pack needs at least one clip")
    if len(pcm_by_id) > MAX_CLIPS:
        raise PackError(f"more than {MAX_CLIPS} clips")
    if flags & ~KNOWN_FLAGS:
        raise PackError(f"unknown flag bits 0x{flags & ~KNOWN_FLAGS:04x}")
    if not 0 <= pack_version <= 0xFFFFFFFF:
        raise PackError("pack version must fit 32 bits")
    index = []
    data = []
    offset = 0
    for cid in sorted(pcm_by_id):
        pcm = pcm_by_id[cid]
        if not 1 <= cid <= MAX_CLIP_ID:
            raise PackError(f"clip ID {cid} is outside 1..{MAX_CLIP_ID}")
        if len(pcm) == 0 or len(pcm) % 2 != 0:
            raise PackError(f"clip {cid}: PCM length {len(pcm)} must be even and not zero")
        index.append(struct.pack("<III", cid, offset, len(pcm)))
        data.append(pcm)
        offset += len(pcm)
    meta_padded = meta + b"\0" * (pad4(len(meta)) - len(meta))
    total = HEADER_SIZE + INDEX_ENTRY_SIZE * len(index) + len(meta_padded) + offset + HASH_SIZE
    if total > 0xFFFFFFFF:
        raise PackError("pack would be larger than 4 GB")
    header = struct.pack("<4sHHIIBBHIIII", MAGIC, FORMAT_VERSION, HEADER_SIZE, total,
                         SAMPLE_RATE, BITS, CHANNELS, flags, pack_version, len(index),
                         len(meta), offset)
    header += b"\0" * (HEADER_SIZE - len(header))
    body = header + b"".join(index) + meta_padded + b"".join(data)
    return body + hashlib.sha256(body).digest()


# ---- pack: read -----------------------------------------------------------

class Pack:
    def __init__(self):
        self.total_size = 0
        self.flags = 0
        self.pack_version = 0
        self.meta = b""
        self.entries = []  # (id, offset in the data area, length)
        self.data = b""
        self.sha256 = b""

    @property
    def placeholder(self):
        return bool(self.flags & FLAG_PLACEHOLDER)

    def meta_pairs(self):
        out = []
        for line in self.meta.decode("utf-8").split("\n"):
            if line:
                key, _, value = line.partition("=")
                out.append((key, value))
        return out

    def pcm(self, cid):
        for eid, off, length in self.entries:
            if eid == cid:
                return self.data[off:off + length]
        return None


def parse_pack(buf):
    """Check a pack completely, the same way sb_voicepack_open() does.

    buf may be longer than the pack (a whole partition image). Raises
    PackError with the reason on any fault.
    """
    if len(buf) < HEADER_SIZE + INDEX_ENTRY_SIZE + 2 + HASH_SIZE:
        raise PackError("too short to be a pack")
    (magic, version, header_size, total, rate, bits, channels, flags, pack_version, count,
     meta_len, data_len) = struct.unpack_from("<4sHHIIBBHIIII", buf, 0)
    if magic != MAGIC:
        raise PackError("bad magic: not a voice pack")
    if version != FORMAT_VERSION:
        raise PackError(f"format version {version} is not supported (this tool reads 1)")
    if header_size != HEADER_SIZE:
        raise PackError(f"header size {header_size}, want {HEADER_SIZE}")
    if any(buf[36:HEADER_SIZE]):
        raise PackError("reserved header bytes are not zero")
    if rate != SAMPLE_RATE or bits != BITS or channels != CHANNELS:
        raise PackError(f"audio format {rate} Hz {bits}-bit {channels} ch; "
                        f"want {SAMPLE_RATE} Hz {BITS}-bit {CHANNELS} ch")
    if flags & ~KNOWN_FLAGS:
        raise PackError(f"unknown flag bits 0x{flags & ~KNOWN_FLAGS:04x}")
    if not 1 <= count <= MAX_CLIPS:
        raise PackError(f"clip count {count} is outside 1..{MAX_CLIPS}")
    if meta_len > MAX_META:
        raise PackError(f"metadata length {meta_len} is over {MAX_META}")
    if data_len == 0 or data_len % 2 != 0:
        raise PackError(f"data length {data_len} must be even and not zero")
    want_total = HEADER_SIZE + INDEX_ENTRY_SIZE * count + pad4(meta_len) + data_len + HASH_SIZE
    if total != want_total:
        raise PackError(f"total size {total} does not match the parts ({want_total})")
    if total > len(buf):
        raise PackError(f"pack says {total} bytes but only {len(buf)} are there")
    index_off = HEADER_SIZE
    meta_off = index_off + INDEX_ENTRY_SIZE * count
    data_off = meta_off + pad4(meta_len)
    hash_off = data_off + data_len

    p = Pack()
    p.total_size, p.flags, p.pack_version = total, flags, pack_version
    prev_id = 0
    expect = 0
    for i in range(count):
        cid, off, length = struct.unpack_from("<III", buf, index_off + INDEX_ENTRY_SIZE * i)
        if not 1 <= cid <= MAX_CLIP_ID:
            raise PackError(f"index entry {i}: clip ID {cid} is outside 1..{MAX_CLIP_ID}")
        if cid <= prev_id:
            raise PackError(f"index entry {i}: clip ID {cid} is not above the one before "
                            f"({prev_id}); IDs must be unique and ascending")
        if length == 0 or length % 2 != 0:
            raise PackError(f"index entry {i} (clip {cid}): length {length} must be even "
                            f"and not zero")
        if off != expect:
            raise PackError(f"index entry {i} (clip {cid}): offset {off}, want {expect}; "
                            f"clips must follow each other with no gap and no overlap")
        if length > data_len - off:
            raise PackError(f"index entry {i} (clip {cid}): runs past the end of the data")
        expect = off + length
        prev_id = cid
        p.entries.append((cid, off, length))
    if expect != data_len:
        raise PackError(f"the clips cover {expect} bytes but the data area is {data_len}")
    meta = bytes(buf[meta_off:meta_off + meta_len])
    if any(buf[meta_off + meta_len:data_off]):
        raise PackError("padding after the metadata is not zero")
    try:
        text = meta.decode("utf-8")
    except UnicodeDecodeError as e:
        raise PackError(f"metadata is not valid UTF-8: {e}") from None
    if any((ord(ch) < 0x20 and ch != "\n") or ord(ch) == 0x7F for ch in text):
        raise PackError("metadata has a control character")
    p.meta = meta
    digest = hashlib.sha256(bytes(buf[:hash_off])).digest()
    if digest != bytes(buf[hash_off:total]):
        raise PackError("SHA-256 mismatch: the pack is damaged")
    p.sha256 = digest
    p.data = bytes(buf[data_off:hash_off])
    return p


# ---- WAV ------------------------------------------------------------------

def read_wav(path):
    """Returns the PCM bytes of a 16 kHz 16-bit mono WAV, or raises PackError."""
    try:
        with wave.open(path, "rb") as w:
            params = w.getparams()
            if params.comptype != "NONE":
                raise PackError(f"{path}: compressed WAV ({params.comptype}); want plain PCM")
            if (params.framerate, params.sampwidth, params.nchannels) != (SAMPLE_RATE, 2, 1):
                raise PackError(
                    f"{path}: {params.framerate} Hz, {params.sampwidth * 8}-bit, "
                    f"{params.nchannels} channel(s); want {SAMPLE_RATE} Hz, 16-bit, 1 channel")
            pcm = w.readframes(params.nframes)
    except (wave.Error, EOFError, struct.error) as e:
        raise PackError(f"{path}: not a readable WAV file: {e}") from None
    if len(pcm) == 0:
        raise PackError(f"{path}: no audio")
    if len(pcm) % 2 != 0:
        raise PackError(f"{path}: odd number of PCM bytes")
    return pcm


def write_wav(path, pcm):
    with wave.open(path, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(SAMPLE_RATE)
        w.writeframes(pcm)


def collect_wavs(wav_dir, clips):
    """Maps the WAV files of a folder to clips. Returns {clip ID: PCM}."""
    by_stem = {c.stem: c for c in clips}
    by_id = {str(c.id): c for c in clips}
    found = {}
    source = {}
    try:
        names = sorted(os.listdir(wav_dir))
    except OSError as e:
        raise PackError(f"{wav_dir}: {e.strerror}") from None
    for name in names:
        if not name.lower().endswith(".wav"):
            continue
        key = name[:-4]
        clip = by_stem.get(key) or by_id.get(key)
        if clip is None:
            raise PackError(f"{os.path.join(wav_dir, name)}: no clip has the stem or ID {key!r}")
        if clip.id in found:
            raise PackError(f"clip {clip.id} ({clip.stem}) has two files: "
                            f"{source[clip.id]} and {name}")
        found[clip.id] = read_wav(os.path.join(wav_dir, name))
        source[clip.id] = name
    return found


# ---- commands -------------------------------------------------------------

def cmd_list(args):
    for c in load_clips():
        if args.lang and c.lang != args.lang:
            continue
        print(f"{c.id}\t{c.stem}\t{c.lang}\t{c.text}\t{c.translit}")
    return 0


def cmd_gen_c(args):
    header, source = generate_c(load_clips())
    status = 0
    for path, text in ((GEN_HEADER, header), (GEN_SOURCE, source)):
        if args.check:
            try:
                with open(path, encoding="utf-8") as f:
                    same = f.read() == text
            except OSError:
                same = False
            if not same:
                print(f"OUT OF DATE: {path} (run: voicepack.py gen-c)", file=sys.stderr)
                status = 1
        else:
            os.makedirs(os.path.dirname(path), exist_ok=True)
            with open(path, "w", encoding="utf-8", newline="\n") as f:
                f.write(text)
            print(f"wrote {path}")
    if args.check and status == 0:
        print("generated C files match clips.tsv")
    return status


def finish_pack(args, pcm_by_id, clips, flags, meta_pairs):
    missing = [c for c in clips if c.id not in pcm_by_id]
    if missing and not args.allow_missing:
        names = ", ".join(c.stem for c in missing[:8]) + (" ..." if len(missing) > 8 else "")
        raise PackError(f"{len(missing)} of {len(clips)} clips have no WAV file ({names}). "
                        f"Use --allow-missing to build an incomplete pack.")
    pairs = list(meta_pairs)
    for item in args.meta or []:
        key, sep, value = item.partition("=")
        if not sep:
            raise PackError(f"--meta {item!r}: want KEY=VALUE")
        pairs.append((key, value))
    pairs.append(("tool", f"voicepack.py {TOOL_VERSION}"))
    blob = build_pack(pcm_by_id, make_meta(pairs), flags, args.pack_version)
    if len(blob) > args.max_size:
        raise PackError(f"the pack is {len(blob)} bytes; the limit is {args.max_size} "
                        f"(the voice-pack partition). Shorten clips or pass --max-size.")
    parse_pack(blob)  # never write a pack this tool itself would refuse
    with open(args.out, "wb") as f:
        f.write(blob)
    seconds = sum(len(p) for p in pcm_by_id.values()) / (SAMPLE_RATE * 2)
    print(f"wrote {args.out}: {len(pcm_by_id)} clips, {seconds:.1f} s of audio, "
          f"{len(blob)} bytes" + (f", {len(missing)} clips MISSING" if missing else "")
          + (", PLACEHOLDER VOICE" if flags & FLAG_PLACEHOLDER else ""))
    return 0


def cmd_build(args):
    clips = load_clips()
    pcm_by_id = collect_wavs(args.wavdir, clips)
    if not pcm_by_id:
        raise PackError(f"{args.wavdir}: no .wav files")
    pairs = []
    if args.label:
        pairs.append(("label", args.label))
    flags = FLAG_PLACEHOLDER if args.placeholder else 0
    if args.placeholder:
        pairs.append(("placeholder", "1"))
    return finish_pack(args, pcm_by_id, clips, flags, pairs)


def cmd_verify(args):
    with open(args.pack, "rb") as f:
        buf = f.read()
    pack = parse_pack(buf)
    clips = load_clips()
    by_id = {c.id: c for c in clips}
    if not args.quiet:
        print(f"pack: {args.pack}")
        print(f"format version {FORMAT_VERSION}, {SAMPLE_RATE} Hz {BITS}-bit mono, "
              f"pack version {pack.pack_version}, {pack.total_size} bytes"
              + (f" (file has {len(buf) - pack.total_size} more bytes after the pack)"
                 if len(buf) > pack.total_size else ""))
        print(f"sha256 {pack.sha256.hex()}")
        if pack.placeholder:
            print("PLACEHOLDER VOICE: for development only, not a release voice")
        for key, value in pack.meta_pairs():
            print(f"meta {key}={value}")
        print("id\tstem\tbytes\tseconds\tsha256 of the clip")
        for cid, off, length in pack.entries:
            stem = by_id[cid].stem if cid in by_id else "(not in clips.tsv)"
            digest = hashlib.sha256(pack.data[off:off + length]).hexdigest()
            print(f"{cid}\t{stem}\t{length}\t{length / (SAMPLE_RATE * 2):.3f}\t{digest}")
    have = {e[0] for e in pack.entries}
    unknown = sorted(have - set(by_id))
    missing = [c for c in clips if c.id not in have]
    for lang, _first, _last, _c in LANGS:
        miss = [c.stem for c in missing if c.lang == lang]
        if miss and not args.quiet:
            print(f"missing {lang}: {len(miss)} clips: {' '.join(miss)}")
    if unknown and not args.quiet:
        print(f"clips not in clips.tsv: {' '.join(map(str, unknown))}")
    if args.require_all and missing:
        raise PackError(f"{len(missing)} clips of clips.tsv are not in the pack")
    print(f"OK: {len(pack.entries)} clips, {len(missing)} missing, {len(unknown)} unknown"
          + (", PLACEHOLDER VOICE" if pack.placeholder else ""))
    return 0


def cmd_extract(args):
    with open(args.pack, "rb") as f:
        pack = parse_pack(f.read())
    by_id = {c.id: c for c in load_clips()}
    os.makedirs(args.outdir, exist_ok=True)
    for cid, off, length in pack.entries:
        name = (by_id[cid].stem if cid in by_id else str(cid)) + ".wav"
        write_wav(os.path.join(args.outdir, name), pack.data[off:off + length])
    print(f"wrote {len(pack.entries)} WAV files to {args.outdir}")
    return 0


# ---- placeholder voice ----------------------------------------------------

# espeak-ng voice names asked for, per language.
ESPEAK_VOICE = {"en": "en-in", "hi": "hi"}
# Cut the silence espeak-ng puts before and after a word, so words played
# one after another do not drag. The player adds its own gap between clips.
TRIM = ("silenceremove=start_periods=1:start_threshold=-50dB:start_silence=0.01,"
        "areverse,"
        "silenceremove=start_periods=1:start_threshold=-50dB:start_silence=0.02,"
        "areverse")


def run(cmd):
    res = subprocess.run(cmd, capture_output=True)
    if res.returncode != 0:
        err = res.stderr.decode("utf-8", "replace").strip()
        raise PackError(f"{cmd[0]} failed ({res.returncode}): {err[:300]}")
    return res.stdout.decode("utf-8", "replace")


def espeak_has_voice(espeak, code):
    """Does this espeak-ng list a voice whose language code is exactly code?

    espeak-ng does not fail for a regional code it does not have: "-v en-in"
    silently speaks with its default English voice. So the list is checked.
    """
    listing = run([espeak, "--voices=" + code.split("-")[0]])
    for line in listing.splitlines()[1:]:
        cols = line.split()
        if len(cols) >= 2 and cols[1].lower() == code.lower():
            return True
    return False


def synth_clip(espeak, ffmpeg, clip, tmp, speed):
    raw = os.path.join(tmp, clip.stem + ".raw.wav")
    out = os.path.join(tmp, clip.stem + ".wav")
    run([espeak, "-v", ESPEAK_VOICE[clip.lang], "-s", str(speed), "-w", raw, "--", clip.text])
    run([ffmpeg, "-hide_banner", "-loglevel", "error", "-nostdin", "-y", "-i", raw,
         "-af", TRIM, "-ar", str(SAMPLE_RATE), "-ac", "1", "-c:a", "pcm_s16le",
         "-map_metadata", "-1", "-bitexact", out])
    os.remove(raw)
    read_wav(out)  # fails here, with the clip named, if nothing audible is left
    return out


def cmd_placeholder(args):
    espeak = shutil.which("espeak-ng")
    ffmpeg = shutil.which("ffmpeg")
    if not espeak or not ffmpeg:
        raise PackError("placeholder needs espeak-ng and ffmpeg on the PATH")
    clips = load_clips()
    version = run([espeak, "--version"]).strip().split("  ")[0]
    notes = []
    for lang, code in ESPEAK_VOICE.items():
        if espeak_has_voice(espeak, code):
            notes.append(f"{lang}={code}")
        else:
            notes.append(f"{lang}={code} asked, not in this espeak-ng, its default "
                         f"{code.split('-')[0]} voice was used")
    keep = args.keep_wav
    tmp_ctx = None
    if keep:
        os.makedirs(keep, exist_ok=True)
        tmp = keep
    else:
        tmp_ctx = tempfile.TemporaryDirectory(prefix="sbvp-")
        tmp = tmp_ctx.name
    try:
        with ThreadPoolExecutor(max_workers=max(1, args.jobs)) as pool:
            list(pool.map(lambda c: synth_clip(espeak, ffmpeg, c, tmp, args.speed), clips))
        pcm_by_id = collect_wavs(tmp, clips)
    finally:
        if tmp_ctx is not None:
            tmp_ctx.cleanup()
    pairs = [
        ("label", "PLACEHOLDER machine voice, for development only"),
        ("placeholder", "1"),
        ("voice", f"{version}; " + "; ".join(notes)),
        ("licence", "Placeholder audio made by the espeak-ng program (GPL-3.0-or-later). "
                    "Not a release voice: replace it before shipping."),
    ]
    args.allow_missing = False
    return finish_pack(args, pcm_by_id, clips, FLAG_PLACEHOLDER, pairs)


def main(argv=None):
    ap = argparse.ArgumentParser(description="Build, check and inspect soundbox voice packs.")
    sub = ap.add_subparsers(dest="cmd", required=True)

    p = sub.add_parser("list", help="print the clip table")
    p.add_argument("--lang", choices=[r[0] for r in LANGS])
    p.set_defaults(fn=cmd_list)

    p = sub.add_parser("gen-c", help="write the generated C files from clips.tsv")
    p.add_argument("--check", action="store_true",
                   help="write nothing; fail if the files on disk are out of date")
    p.set_defaults(fn=cmd_gen_c)

    def pack_options(p):
        p.add_argument("--pack-version", type=int, default=0,
                       help="voice-pack version number stored in the header (default 0)")
        p.add_argument("--meta", action="append", metavar="KEY=VALUE",
                       help="extra metadata line (may be repeated)")
        p.add_argument("--max-size", type=int, default=DEFAULT_MAX_SIZE,
                       help=f"largest pack allowed, in bytes (default {DEFAULT_MAX_SIZE})")

    p = sub.add_parser("build", help="make a pack from a folder of WAV files")
    p.add_argument("wavdir")
    p.add_argument("out")
    p.add_argument("--label", help="voice name, stored in the metadata")
    p.add_argument("--placeholder", action="store_true",
                   help="mark the pack as a placeholder voice")
    p.add_argument("--allow-missing", action="store_true",
                   help="build even if some clips of clips.tsv have no WAV")
    pack_options(p)
    p.set_defaults(fn=cmd_build)

    p = sub.add_parser("verify", help="check a pack and print its index")
    p.add_argument("pack")
    p.add_argument("--require-all", action="store_true",
                   help="fail if any clip of clips.tsv is not in the pack")
    p.add_argument("--quiet", action="store_true", help="print only the result line")
    p.set_defaults(fn=cmd_verify)

    p = sub.add_parser("placeholder", help="make a PLACEHOLDER pack with espeak-ng")
    p.add_argument("out")
    p.add_argument("--keep-wav", metavar="DIR", help="keep the generated WAV files here")
    p.add_argument("--jobs", type=int, default=2, help="clips made at once (default 2)")
    p.add_argument("--speed", type=int, default=150, help="espeak-ng words per minute")
    pack_options(p)
    p.set_defaults(fn=cmd_placeholder)

    p = sub.add_parser("extract", help="write the clips of a pack as WAV files")
    p.add_argument("pack")
    p.add_argument("outdir")
    p.set_defaults(fn=cmd_extract)

    args = ap.parse_args(argv)
    try:
        return args.fn(args)
    except PackError as e:
        print(f"error: {e}", file=sys.stderr)
        return 1
    except OSError as e:
        print(f"error: {e.filename or ''}: {e.strerror}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
