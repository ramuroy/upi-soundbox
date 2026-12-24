"""Synthesise the test lines with AI4Bharat Indic-TTS v1 (FastPitch + HiFi-GAN) through coqui-tts.

usage: synth_indictts.py MODELS_DIR OUT_DIR PATCHED_CONFIG_DIR      (MODELS_DIR holds hi/ and en/ from the release zips)
"""
import hashlib, subprocess, sys, time
from pathlib import Path
sys.path.insert(0, str(Path(__file__).parent))
import lines
from TTS.utils.synthesizer import Synthesizer

models, out = Path(sys.argv[1]), Path(sys.argv[2])
(out / "native").mkdir(parents=True, exist_ok=True)
TEXT = {"hi": (lines.HI_SENT, lines.HI_WORD), "en": (lines.EN_SENT, lines.EN_WORD)}

def sha(p):
    return hashlib.sha256(Path(p).read_bytes()).hexdigest()[:16]

print("stem\tload_s\tsynth_s\taudio_s\trtf\tsha_run1\tsha_run2\tdeterministic")
for lang in ("hi", "en"):
    t0 = time.perf_counter()
    s = Synthesizer(tts_checkpoint=str(models / lang / "fastpitch" / "best_model.pth"),
                    tts_config_path=str(Path(sys.argv[3]) / f"{lang}-fastpitch.json"),
                    tts_speakers_file=str(models / lang / "fastpitch" / "speakers.pth"),
                    vocoder_checkpoint=str(models / lang / "hifigan" / "best_model.pth"),
                    vocoder_config=str(Path(sys.argv[3]) / f"{lang}-hifigan.json"),
                    use_cuda=False)
    load_s = time.perf_counter() - t0
    for spk in ("male", "female"):
        for kind, text in zip(("sentence", "word"), TEXT[lang]):
            stem = f"{lang}_{spk}_{kind}"
            shas = []
            for run in (1, 2):
                nat = out / "native" / (f"{stem}.wav" if run == 1 else f"{stem}.run2.wav")
                t0 = time.perf_counter()
                wav = s.tts(text, speaker_name=spk)
                dt = time.perf_counter() - t0
                s.save_wav(wav, str(nat))
                if run == 1:
                    synth_s, audio_s = dt, len(wav) / s.output_sample_rate
                shas.append(sha(nat))
            (out / "native" / f"{stem}.run2.wav").unlink()
            subprocess.run(["ffmpeg", "-v", "error", "-y", "-i", str(out / "native" / f"{stem}.wav"),
                            "-af", "aresample=resampler=soxr:precision=28", "-ar", "16000", "-ac", "1",
                            "-c:a", "pcm_s16le", "-bitexact", str(out / f"{stem}.wav")], check=True)
            print(f"{stem}\t{load_s:.2f}\t{synth_s:.2f}\t{audio_s:.2f}\t{synth_s/audio_s:.3f}\t{shas[0]}\t{shas[1]}\t{shas[0]==shas[1]}")
            load_s = 0.0
