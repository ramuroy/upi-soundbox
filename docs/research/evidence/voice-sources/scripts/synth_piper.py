"""Synthesise the test lines with Piper. Run with the piper venv's python.

usage: synth_piper.py MODELS_DIR OUT_DIR
Writes OUT_DIR/native/*.wav (22.05 kHz, as the model produces) and
OUT_DIR/*.wav (16 kHz mono 16-bit, resampled by ffmpeg/soxr), and prints timings.
"""
import hashlib, subprocess, sys, time, wave
from pathlib import Path
sys.path.insert(0, str(Path(__file__).parent))
import lines
from piper_tts import PiperVoice, SynthesisConfig

models, out = Path(sys.argv[1]), Path(sys.argv[2])
(out / "native").mkdir(parents=True, exist_ok=True)

# (file stem, model, speaker id or None, text)
JOBS = [
    ("hi_rohan_sentence", "hi_IN-rohan-medium", None, lines.HI_SENT),
    ("hi_rohan_word", "hi_IN-rohan-medium", None, lines.HI_WORD),
    ("en_rohan-latin_sentence", "hi_IN-rohan-medium", None, lines.EN_SENT),
    ("en_rohan-latin_word", "hi_IN-rohan-medium", None, lines.EN_WORD),
    ("en_rohan-devanagari_sentence", "hi_IN-rohan-medium", None, lines.EN_SENT_DEVA),
    ("en_rohan-devanagari_word", "hi_IN-rohan-medium", None, lines.EN_WORD_DEVA),
    ("en_vctk-p248_sentence", "en_GB-vctk-medium", "p248", lines.EN_SENT),
    ("en_vctk-p248_word", "en_GB-vctk-medium", "p248", lines.EN_WORD),
    ("en_vctk-p251_sentence", "en_GB-vctk-medium", "p251", lines.EN_SENT),
    ("en_vctk-p251_word", "en_GB-vctk-medium", "p251", lines.EN_WORD),
    ("en_vctk-p376_sentence", "en_GB-vctk-medium", "p376", lines.EN_SENT),
    ("en_vctk-p376_word", "en_GB-vctk-medium", "p376", lines.EN_WORD),
    ("en_cori_sentence", "en_GB-cori-medium", None, lines.EN_SENT),
    ("en_cori_word", "en_GB-cori-medium", None, lines.EN_WORD),
    ("en_alba_sentence", "en_GB-alba-medium", None, lines.EN_SENT),
    ("en_alba_word", "en_GB-alba-medium", None, lines.EN_WORD),
]

def sha(p):
    return hashlib.sha256(Path(p).read_bytes()).hexdigest()[:16]

voices = {}
print("stem\tload_s\tsynth_s\taudio_s\trtf\tsha_native_run1\tsha_native_run2\tdeterministic")
for stem, model, spk, text in JOBS:
    load_s = 0.0
    if model not in voices:
        t0 = time.perf_counter()
        voices[model] = PiperVoice.load(models / f"{model}.onnx")
        load_s = time.perf_counter() - t0
    v = voices[model]
    sid = v.config.speaker_id_map[spk] if spk else None
    cfg = SynthesisConfig(speaker_id=sid)          # the voice's own default noise settings
    shas = []
    for run in (1, 2):                             # twice, to see whether output repeats
        nat = out / "native" / (f"{stem}.wav" if run == 1 else f"{stem}.run2.wav")
        t0 = time.perf_counter()
        with wave.open(str(nat), "wb") as w:
            v.synthesize_wav(text, w, syn_config=cfg)
        dt = time.perf_counter() - t0
        if run == 1:
            synth_s = dt
            with wave.open(str(nat), "rb") as w:
                audio_s = w.getnframes() / w.getframerate()
        shas.append(sha(nat))
    (out / "native" / f"{stem}.run2.wav").unlink()
    subprocess.run(["ffmpeg", "-v", "error", "-y", "-i", str(out / "native" / f"{stem}.wav"),
                    "-af", "aresample=resampler=soxr:precision=28", "-ar", "16000", "-ac", "1",
                    "-c:a", "pcm_s16le", "-bitexact", str(out / f"{stem}.wav")], check=True)
    print(f"{stem}\t{load_s:.2f}\t{synth_s:.2f}\t{audio_s:.2f}\t{synth_s/audio_s:.3f}\t{shas[0]}\t{shas[1]}\t{shas[0]==shas[1]}")
