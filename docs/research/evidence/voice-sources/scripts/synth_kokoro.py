"""Synthesise the test lines with Kokoro-82M v1.0 through kokoro-onnx. Run with the kokoro venv's python.

usage: synth_kokoro.py MODELS_DIR OUT_DIR
Writes OUT_DIR/native/*.wav (24 kHz) and OUT_DIR/*.wav (16 kHz mono 16-bit), prints timings.
"""
import hashlib, subprocess, sys, time
from pathlib import Path
sys.path.insert(0, str(Path(__file__).parent))
import lines
import soundfile as sf
from kokoro_onnx import Kokoro

models, out = Path(sys.argv[1]), Path(sys.argv[2])
(out / "native").mkdir(parents=True, exist_ok=True)

JOBS = []
for v in ("hf_alpha", "hf_beta", "hm_omega", "hm_psi"):
    JOBS += [
        (f"hi_{v}_sentence", v, "hi", lines.HI_SENT),
        (f"hi_{v}_word", v, "hi", lines.HI_WORD),
        # the same Hindi voice reading English text with British English phonemes
        (f"en_{v}-engb_sentence", v, "en-gb", lines.EN_SENT),
        (f"en_{v}-engb_word", v, "en-gb", lines.EN_WORD),
    ]
JOBS += [
    # the same Hindi voice reading English written in Devanagari
    ("en_hf_alpha-devanagari_sentence", "hf_alpha", "hi", lines.EN_SENT_DEVA),
    ("en_hf_alpha-devanagari_word", "hf_alpha", "hi", lines.EN_WORD_DEVA),
    ("en_hm_omega-devanagari_sentence", "hm_omega", "hi", lines.EN_SENT_DEVA),
    ("en_hm_omega-devanagari_word", "hm_omega", "hi", lines.EN_WORD_DEVA),
    # British English reference voices
    ("en_bf_emma_sentence", "bf_emma", "en-gb", lines.EN_SENT),
    ("en_bf_emma_word", "bf_emma", "en-gb", lines.EN_WORD),
    ("en_bm_george_sentence", "bm_george", "en-gb", lines.EN_SENT),
    ("en_bm_george_word", "bm_george", "en-gb", lines.EN_WORD),
]

def sha(p):
    return hashlib.sha256(Path(p).read_bytes()).hexdigest()[:16]

t0 = time.perf_counter()
k = Kokoro(str(models / "kokoro-v1.0.onnx"), str(models / "voices-v1.0.bin"))
print(f"# model load {time.perf_counter()-t0:.2f} s")
print("stem\tsynth_s\taudio_s\trtf\tsha_native_run1\tsha_native_run2\tdeterministic")
for stem, voice, lang, text in JOBS:
    shas = []
    for run in (1, 2):
        nat = out / "native" / (f"{stem}.wav" if run == 1 else f"{stem}.run2.wav")
        t0 = time.perf_counter()
        samples, sr = k.create(text, voice=voice, speed=1.0, lang=lang)
        dt = time.perf_counter() - t0
        sf.write(str(nat), samples, sr, subtype="PCM_16")
        if run == 1:
            synth_s, audio_s = dt, len(samples) / sr
        shas.append(sha(nat))
    (out / "native" / f"{stem}.run2.wav").unlink()
    subprocess.run(["ffmpeg", "-v", "error", "-y", "-i", str(out / "native" / f"{stem}.wav"),
                    "-af", "aresample=resampler=soxr:precision=28", "-ar", "16000", "-ac", "1",
                    "-c:a", "pcm_s16le", "-bitexact", str(out / f"{stem}.wav")], check=True)
    print(f"{stem}\t{synth_s:.2f}\t{audio_s:.2f}\t{synth_s/audio_s:.3f}\t{shas[0]}\t{shas[1]}\t{shas[0]==shas[1]}")
