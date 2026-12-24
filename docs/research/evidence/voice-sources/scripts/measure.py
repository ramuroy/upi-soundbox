"""Measure what can be measured about the test clips without listening.

usage: measure.py OUT_DIR [OUT_DIR ...]      (run with the measure venv's python)
For every OUT_DIR/*.wav (16 kHz mono 16-bit) prints one tab-separated row:
  bytes, duration, integrated loudness (LUFS, EBU R128 via ffmpeg ebur128), true peak (dBTP),
  sample peak (dBFS), samples at full scale (clipping), leading / trailing silence (ms, below -45 dBFS
  in 5 ms frames), median pitch F0 and its spread over voiced frames (librosa pYIN),
  share of energy above 4 kHz.
"""
import re, subprocess, sys
from pathlib import Path
import numpy as np, soundfile as sf, librosa

def ebur128(path):
    r = subprocess.run(["ffmpeg", "-hide_banner", "-nostats", "-i", str(path), "-af", "ebur128=peak=true",
                        "-f", "null", "-"], capture_output=True, text=True)
    s = r.stderr[r.stderr.rfind("Summary:"):]
    i = re.search(r"I:\s+(-?[\d.]+|-inf) LUFS", s); tp = re.search(r"Peak:\s+(-?[\d.]+|-inf) dBFS", s)
    lra = re.search(r"LRA:\s+(-?[\d.]+) LU", s)
    return (i.group(1) if i else "?", tp.group(1) if tp else "?", lra.group(1) if lra else "?")

def edges_ms(x, sr, thr_db=-45.0, frame_ms=5):
    n = int(sr * frame_ms / 1000)
    frames = x[: len(x) // n * n].reshape(-1, n)
    rms = 20 * np.log10(np.sqrt((frames ** 2).mean(axis=1)) + 1e-12)
    loud = np.nonzero(rms > thr_db)[0]
    if len(loud) == 0:
        return (len(x) / sr * 1000, 0.0)
    return (loud[0] * frame_ms, (len(frames) - 1 - loud[-1]) * frame_ms)

print("file\tbytes\tdur_s\tLUFS_I\ttruepeak_dBTP\tLRA_LU\tpeak_dBFS\tclipped\tlead_ms\ttrail_ms\tF0_med_Hz\tF0_p10-p90_Hz\tvoiced_%\tenergy>4kHz_%\tDC")
for d in sys.argv[1:]:
    for p in sorted(Path(d).glob("*.wav")):
        x16, sr = sf.read(str(p), dtype="int16")
        assert sr == 16000 and x16.ndim == 1, (p, sr, x16.shape)
        x = x16.astype(np.float64) / 32768.0
        i, tp, lra = ebur128(p)
        peak = 20 * np.log10(np.abs(x).max() + 1e-12)
        clipped = int((np.abs(x16.astype(np.int32)) >= 32767).sum())
        lead, trail = edges_ms(x, sr)
        f0, voiced, _ = librosa.pyin(x, fmin=60, fmax=400, sr=sr, frame_length=1024)
        fv = f0[voiced & ~np.isnan(f0)]
        f0s = (f"{np.median(fv):.0f}", f"{np.percentile(fv,10):.0f}-{np.percentile(fv,90):.0f}") if len(fv) else ("-", "-")
        spec = np.abs(np.fft.rfft(x)) ** 2
        freqs = np.fft.rfftfreq(len(x), 1 / sr)
        hi = 100 * spec[freqs > 4000].sum() / spec.sum()
        print(f"{p.parent.name}/{p.name}\t{p.stat().st_size}\t{len(x)/sr:.2f}\t{i}\t{tp}\t{lra}\t{peak:.1f}\t{clipped}\t{lead:.0f}\t{trail:.0f}\t{f0s[0]}\t{f0s[1]}\t{100*voiced.mean():.0f}\t{hi:.1f}\t{x.mean():+.5f}")
