"""Machine round-trip check: transcribe each test clip with Whisper and print what it heard.

usage: asr_check.py OUT_DIR [OUT_DIR ...]     (run with the measure venv's python)
This is NOT a listening test. It only shows whether a speech recogniser recovers the words.
"""
import sys, time
from pathlib import Path
import soundfile as sf
from faster_whisper import WhisperModel
m = WhisperModel("large-v3-turbo", device="cpu", compute_type="int8", cpu_threads=12)
print("file\tlang\tavg_logprob\theard")
for d in sys.argv[1:]:
    for p in sorted(Path(d).glob("*.wav")):
        lang = "hi" if p.name.startswith("hi_") else "en"
        audio, sr = sf.read(str(p), dtype="float32"); assert sr == 16000
        segs, info = m.transcribe(audio, language=lang, beam_size=5, condition_on_previous_text=False, temperature=0.0)
        segs = list(segs)
        text = " ".join(s.text.strip() for s in segs)
        lp = sum(s.avg_logprob for s in segs) / max(len(segs), 1)
        print(f"{p.parent.name}/{p.name}\t{lang}\t{lp:.2f}\t{text}", flush=True)
