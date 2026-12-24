"""Piper batch synthesis for the concatenation demo.
usage: batch_piper.py MODELS_DIR JOBS.tsv OUT_DIR   (TSV: stem, model, speaker-or-dash, text)
Noise scales are set to 0 so that every run gives the same bytes.
Beside each WAV it writes <stem>.cuts: the time in seconds of the middle of every comma pause,
taken from the model's own phoneme alignment (needs piper-tts[alignment])."""
import sys, wave
import numpy as np
from pathlib import Path
from piper_tts import PiperVoice, SynthesisConfig
models, jobs, out = Path(sys.argv[1]), Path(sys.argv[2]), Path(sys.argv[3])
out.mkdir(parents=True, exist_ok=True); voices = {}
for line in jobs.read_text(encoding="utf-8").splitlines():
    stem, model, spk, text = line.split("\t")
    if not model.startswith(("hi_IN", "en_GB")): continue
    v = voices.setdefault(model, PiperVoice.load(models / f"{model}.onnx", include_alignments=True))
    sid = v.config.speaker_id_map[spk] if spk != "-" else None
    cfg = SynthesisConfig(speaker_id=sid, noise_scale=0.0, noise_w_scale=0.0)
    pos, cuts, audio, sr = 0, [], [], 22050
    for c in v.synthesize(text, syn_config=cfg, include_alignments=True):
        sr = c.sample_rate
        for a in (c.phoneme_alignments or []):
            if a.phoneme == ",":
                cuts.append((pos + int(a.num_samples) / 2) / sr)
            pos += int(a.num_samples)
        audio.append(c.audio_int16_array)
    with wave.open(str(out / f"{stem}.wav"), "wb") as w:
        w.setnchannels(1); w.setsampwidth(2); w.setframerate(sr); w.writeframes(np.concatenate(audio).tobytes())
    (out / f"{stem}.cuts").write_text(" ".join(f"{t:.4f}" for t in cuts))
