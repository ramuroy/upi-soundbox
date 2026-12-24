"""Concatenation demo: does a sentence built from separately made word clips hold together?

usage: concat_demo.py plan JOBS.tsv        -> writes the synthesis job list
       concat_demo.py build RAW_DIR OUT_DIR -> cuts, trims, joins; prints a table
(run with the measure venv's python; the engines' batch_*.py scripts make RAW_DIR between the two steps)

For every voice it writes three 16 kHz mono 16-bit files to OUT_DIR:
  <voice>_A_whole.wav     the whole sentence synthesised in one go (the reference for how it should flow)
  <voice>_B_isolated.wav  each word synthesised alone, trimmed, joined (the naive way)
  <voice>_C_carrier.wav   each word cut from the middle of a three-item list "W, W, W." (the last word from
                          the end of the list), trimmed, joined with a 10 ms crossfade and a 40 ms gap
"""
import sys
from pathlib import Path
import numpy as np

SR = 16000
VOICES = {  # name: (model, speaker/voice, language)
    "piper-hi-rohan": ("hi_IN-rohan-medium", "-", "hi"),
    "piper-en-vctk-p251": ("en_GB-vctk-medium", "p251", "en"),
    "piper-en-vctk-p248": ("en_GB-vctk-medium", "p248", "en"),
    "kokoro-hi-hf_alpha": ("kokoro:hi", "hf_alpha", "hi"),
    "kokoro-en-hf_alpha": ("kokoro:en-gb", "hf_alpha", "en"),
    "indictts-hi-female": ("indictts:hi", "female", "hi"),
    "indictts-en-female": ("indictts:en", "female", "en"),
}
WORDS = {
    "en": ["Payment received", "one", "thousand", "two", "hundred", "fifty", "rupees", "and", "fifty", "paise"],
    "hi": ["भुगतान प्राप्त हुआ", "एक", "हज़ार", "दो", "सौ", "पचास", "रुपये", "और", "पचास", "पैसे"],
}
WHOLE = {"en": "Payment received. One thousand two hundred fifty rupees and fifty paise.",
         "hi": "भुगतान प्राप्त हुआ। एक हज़ार दो सौ पचास रुपये और पचास पैसे।"}
STOP = {"en": ".", "hi": "।"}

def plan(path):
    rows = []
    for name, (model, spk, lang) in VOICES.items():
        rows.append((f"{name}__whole", model, spk, WHOLE[lang]))
        for i, w in enumerate(dict.fromkeys(WORDS[lang])):
            rows.append((f"{name}__iso{i}", model, spk, w + STOP[lang]))
            rows.append((f"{name}__list{i}", model, spk, f"{w}, {w}, {w}{STOP[lang]}"))
    Path(path).write_text("\n".join("\t".join(r) for r in rows) + "\n", encoding="utf-8")

def load16k(p):
    import librosa
    x, _ = librosa.load(str(p), sr=SR, mono=True, res_type="soxr_vhq")
    return x.astype(np.float64)

def frames_db(x, ms=5):
    n = SR * ms // 1000
    f = x[: len(x) // n * n].reshape(-1, n)
    return 20 * np.log10(np.sqrt((f ** 2).mean(axis=1)) + 1e-9), n

def threshold(db):
    """Speech/silence threshold for one clip: 35 dB under its loudest frame, but at least 8 dB over its
    noise floor (5th percentile). A fixed -45 dBFS fails on voices with audible background hiss."""
    return max(db.max() - 35.0, np.percentile(db, 5) + 8.0)

def trim(x, pad_ms=10):
    db, n = frames_db(x)
    loud = np.nonzero(db > threshold(db))[0]
    if len(loud) == 0: return x
    a = max(loud[0] * n - SR * pad_ms // 1000, 0); b = min((loud[-1] + 1) * n + SR * pad_ms // 1000, len(x))
    y = x[a:b].copy(); k = SR * 5 // 1000
    y[:k] *= np.linspace(0, 1, k); y[-k:] *= np.linspace(1, 0, k)       # 5 ms fades: no click at the cut
    return y

def split3(x, cuts=None):
    """Split a 'W, W, W.' recording into its 3 items. With cuts (seconds, from a phoneme alignment) the
    split is exact; without, it uses the pause nearest to 1/3 and to 2/3 of the spoken span (>= 30 ms)."""
    if cuts is not None and len(cuts) == 2:
        c1, c2 = (int(t * SR) for t in cuts)
        return (x[:c1], x[c1:c2], x[c2:]), "alignment"
    db, n = frames_db(x); thr = threshold(db)
    loud = np.nonzero(db > thr)[0]
    if len(loud) == 0: return None, "silent"
    quiet = db <= thr; gaps = []; i = loud[0]
    while i <= loud[-1]:
        if quiet[i]:
            j = i
            while j <= loud[-1] and quiet[j]: j += 1
            if (j - i) * 5 >= 30: gaps.append(((i + j) // 2, j - i))
            i = j
        else: i += 1
    if len(gaps) < 2: return None, "fewer than two pauses"
    span = loud[-1] - loud[0]; picks = []
    for frac in (1 / 3, 2 / 3):
        target = loud[0] + span * frac
        picks.append(min(gaps, key=lambda g: abs(g[0] - target)))
    if picks[0] == picks[1] or abs(picks[0][0] - (loud[0] + span / 3)) > span / 8 or abs(picks[1][0] - (loud[0] + 2 * span / 3)) > span / 8:
        return None, "pauses not near the thirds"
    c1, c2 = picks[0][0] * n, picks[1][0] * n
    return (x[:c1], x[c1:c2], x[c2:]), "pauses"

def join(parts, gap_ms=40, xfade_ms=10):
    gap = np.zeros(SR * gap_ms // 1000); k = SR * xfade_ms // 1000; out = parts[0]
    for p in parts[1:]:
        p = np.concatenate([gap, p])
        out = np.concatenate([out[:-k], out[-k:] * np.linspace(1, 0, k) + p[:k] * np.linspace(0, 1, k), p[k:]])
    return out

def f0_stats(x):
    import librosa
    f0, v, _ = librosa.pyin(x, fmin=60, fmax=400, sr=SR, frame_length=1024)
    fv = f0[v & ~np.isnan(f0)]
    return (np.median(fv), np.percentile(fv, 90) - np.percentile(fv, 10)) if len(fv) else (float("nan"),) * 2

def build(raw, out):
    import soundfile as sf
    raw, out = Path(raw), Path(out); out.mkdir(parents=True, exist_ok=True)
    print("voice\tversion\tdur_s\tF0_med_Hz\tF0_p10-p90_spread_Hz\tper-word_F0_medians_Hz\tnotes")
    for name, (_, _, lang) in VOICES.items():
        uniq = list(dict.fromkeys(WORDS[lang])); idx = {w: i for i, w in enumerate(uniq)}
        whole = trim(load16k(raw / f"{name}__whole.wav"))
        iso, mid, fin, failed, methods = {}, {}, {}, [], set()
        for w, i in idx.items():
            iso[w] = trim(load16k(raw / f"{name}__iso{i}.wav"))
            cf = raw / f"{name}__list{i}.cuts"
            cuts = [float(t) for t in cf.read_text().split()] if cf.exists() else None
            parts, how = split3(load16k(raw / f"{name}__list{i}.wav"), cuts)
            methods.add(how)
            if parts is None:
                failed.append(w); mid[w] = fin[w] = iso[w]
            else:
                mid[w], fin[w] = trim(parts[1]), trim(parts[2])
        seq = WORDS[lang]
        B = join([iso[w] for w in seq])
        C = join([iso[seq[0]]] + [mid[w] for w in seq[1:-1]] + [fin[seq[-1]]])
        note = "cut by " + "/".join(sorted(m for m in methods if m in ("alignment", "pauses")) or ["nothing"])
        if failed: note += f"; split failed for {len(failed)} of {len(idx)} items ({', '.join(failed)}), isolated clip used for those"
        for tag, x, clips in (("A_whole", whole, None), ("B_isolated", B, [iso[w] for w in seq]),
                              ("C_carrier", C, [iso[seq[0]]] + [mid[w] for w in seq[1:-1]] + [fin[seq[-1]]])):
            y = x / max(np.abs(x).max(), 1e-9) * 10 ** (-3 / 20)          # peak to -3 dBFS for a fair listen
            sf.write(str(out / f"{name}_{tag}.wav"), y, SR, subtype="PCM_16")
            med, spread = f0_stats(x)
            per = "-" if clips is None else " ".join(("-" if np.isnan(f0_stats(c)[0]) else f"{f0_stats(c)[0]:.0f}") for c in clips)
            print(f"{name}\t{tag}\t{len(x)/SR:.2f}\t{med:.0f}\t{spread:.0f}\t{per}\t{note if tag=='C_carrier' else ''}")

if __name__ == "__main__":
    plan(sys.argv[2]) if sys.argv[1] == "plan" else build(sys.argv[2], sys.argv[3])
