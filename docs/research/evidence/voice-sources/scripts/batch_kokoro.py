"""Kokoro batch synthesis for the concatenation demo.
usage: batch_kokoro.py MODELS_DIR JOBS.tsv OUT_DIR  (TSV: stem, 'kokoro:<lang>', voice, text)"""
import sys
from pathlib import Path
import soundfile as sf
from kokoro_onnx import Kokoro
models, jobs, out = Path(sys.argv[1]), Path(sys.argv[2]), Path(sys.argv[3])
out.mkdir(parents=True, exist_ok=True)
k = Kokoro(str(models / "kokoro-v1.0.onnx"), str(models / "voices-v1.0.bin"))
for line in jobs.read_text(encoding="utf-8").splitlines():
    stem, model, voice, text = line.split("\t")
    if not model.startswith("kokoro:"): continue
    samples, sr = k.create(text, voice=voice, speed=1.0, lang=model.split(":")[1], trim=False)
    sf.write(str(out / f"{stem}.wav"), samples, sr, subtype="PCM_16")
