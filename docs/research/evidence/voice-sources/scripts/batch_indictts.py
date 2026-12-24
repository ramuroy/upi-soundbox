"""AI4Bharat Indic-TTS batch synthesis for the concatenation demo.
usage: batch_indictts.py MODELS_DIR CFG_DIR JOBS.tsv OUT_DIR  (TSV: stem, 'indictts:<hi|en>', male|female, text)"""
import sys
from pathlib import Path
from TTS.utils.synthesizer import Synthesizer
models, cfg, jobs, out = Path(sys.argv[1]), Path(sys.argv[2]), Path(sys.argv[3]), Path(sys.argv[4])
out.mkdir(parents=True, exist_ok=True); synths = {}
for line in jobs.read_text(encoding="utf-8").splitlines():
    stem, model, spk, text = line.split("\t")
    if not model.startswith("indictts:"): continue
    lang = model.split(":")[1]
    if lang not in synths:
        synths[lang] = Synthesizer(tts_checkpoint=str(models / lang / "fastpitch" / "best_model.pth"),
            tts_config_path=str(cfg / f"{lang}-fastpitch.json"), tts_speakers_file=str(models / lang / "fastpitch" / "speakers.pth"),
            vocoder_checkpoint=str(models / lang / "hifigan" / "best_model.pth"), vocoder_config=str(cfg / f"{lang}-hifigan.json"), use_cuda=False)
    s = synths[lang]
    s.save_wav(s.tts(text, speaker_name=spk), str(out / f"{stem}.wav"))
