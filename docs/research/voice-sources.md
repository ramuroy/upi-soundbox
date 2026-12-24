# Where the voice comes from

Research date: 2026-12-25. Method: licence texts, model cards and dataset pages read at their primary source with `curl` and WebFetch; three text-to-speech engines installed on the owner's PC without root and run on the test lines; the output measured with ffmpeg, librosa and a speech recogniser. No sign-ups, no logins, no forms, no browser.

Notes on sources:
- Every claim carries its source URL. Anything not confirmed at a primary source is marked **UNVERIFIED**; section 11 lists all of them.
- **Nobody has listened to these clips.** Everything said about quality here is a measurement or a maker's own statement. A person must listen before a voice is chosen (section 7 says what to listen to first).
- Nothing here is legal advice. Where a licence question is open, it is stated as open.
- Scripts, raw results, checksums and copies of the licence texts are in [`evidence/voice-sources/`](evidence/voice-sources/). The test WAV files are **not** in the repository, because some come from voices whose licence is not settled; their SHA-256 values are in [`evidence/voice-sources/results/wav-sha256.txt`](evidence/voice-sources/results/wav-sha256.txt) and section 10 regenerates them.
- Two sites did not answer from this PC on 25 Dec 2026: `www.iitm.ac.in/donlab` (time-outs, then a human-verification page) and `www.gnu.org` (time-out). Both were read from Internet Archive copies, named where used.

---

## 1. Short answer

**No free voice was found that is good in both languages and has a fully clean licence chain in both.** English is easy. Hindi is not: every open Hindi voice found traces back either to one IIT Madras database with two different licences in circulation, or to training audio its maker does not name.

Ranked by the order in the brief (licence first, then quality, then offline use, then the same voice in both languages):

1. **English clips: Piper, voice `en_GB-vctk-medium`, speaker `p248`** (a woman with an Indian accent).
   - The licence chain is confirmed at the primary source from end to end: recordings CC BY 4.0, base model's recordings CC BY 4.0, the program's GPL does not reach its output (section 3.1).
2. **Hindi clips: AI4Bharat Indic-TTS v1, Hindi model, speaker `female`.**
   - Its recordings (IIT Madras "Hindi Female Mono") are listed as CC BY 4.0 on the Government of India's AIKOSH portal, read today. Two catches are in section 3.2.
3. **If the same voice in both languages matters more than the last bit of licence certainty:** AI4Bharat Indic-TTS `female` for both (its Indian English model is trained on Indian speakers), or Kokoro `hf_alpha` for both (one voice, Apache-2.0 weights, but its Hindi training audio is not named and its maker grades its Hindi voices "C").
4. **The only route with no licence question at all is a human recording** with a signed release (section 6). About 160 words and 20 phrases is an afternoon's work. The synthetic clips can ship until then.

**Before any of this is used:** listen (section 7), fix the English pronunciation of "paise", "lakh" and "crore" (section 8.3), and add an attribution file (section 9).

---

## 2. Comparison table

Tested = installed and run on the owner's PC on 25 Dec 2026 (section 4). "Out" = generated audio.

| Source | Voice's licence (model + training data) | May the audio go in an Apache-2.0 repo and be sold in devices? | Hindi | Indian English | Offline, no GPU | Same voice in both languages | Tested |
|---|---|---|---|---|---|---|---|
| **Piper** `en_GB-vctk-medium` (`p248`, `p251`, `p376`) | Voice repo MIT; VCTK CC BY 4.0; base model's data CC BY 4.0 ([card][pc-vctk], [VCTK][vctk], [Hi-Fi TTS][hifi]) | **Yes, with attribution** | No | Yes: 3 speakers marked "Indian" in the corpus | Yes, 0.03× real time | No | Yes |
| **Piper** `hi_IN-rohan-medium` | IIT Madras "Hindi Mono Male", IITM licence ([card][pc-rohan]) | **Open**: the IITM licence limits resale by third parties; a CC BY 4.0 listing for the male set was not found (section 3.2) | Yes, 1 male | Only by writing English in Devanagari | Yes | Yes, with a Hindi accent | Yes |
| **Piper** `hi_IN-pratham`, `hi_IN-priyamvada` | Card: dataset CC BY-NC-SA 4.0 ([card][pc-pratham]) | **No** (non-commercial) | Yes | No | Yes | No | No |
| **AI4Bharat Indic-TTS v1** (FastPitch + HiFi-GAN) | Repo MIT; trained on the IIT Madras IndicTTS database ([repo][ai4b-repo]) | Hindi female data: CC BY 4.0 per AIKOSH. Male and English sets: **UNVERIFIED** (section 3.2) | Yes, male and female | Yes, male and female, Indian speakers | Yes, 0.2× real time; 1.5 GB per language | Matching pair; same person **UNVERIFIED** | Yes |
| **Kokoro-82M v1.0** (`hf_alpha`, `hf_beta`, `hm_omega`, `hm_psi`) | Weights Apache-2.0; Hindi training audio not named ([card][kokoro], [voices][kokoro-voices]) | Licence grant: yes. Training data: **cannot be checked** | Yes, 2 female, 2 male, maker's grade "C" | British and American voices; a Hindi voice can read English | Yes, 0.3–0.5× real time | Yes | Yes |
| **AI4Bharat Indic Parler-TTS** | Apache-2.0; datasets listed as CC BY 4.0 and "CC V1" ([card][parler]) | Probably yes; "CC V1" for GLOBE is not a licence name, so **UNVERIFIED** | Yes (Rohit, Divya, Aman, Rani) | Yes (Thoma, Mary and others) | **UNVERIFIED** on CPU; 0.9 billion parameters | No speaker listed in both | No: files are gated behind a Hugging Face account |
| **AI4Bharat IndicF5** | MIT; gated ([card][indicf5]) | Depends on the reference recording it clones | Yes | No | **UNVERIFIED** | Clones a reference voice | No (gated) |
| **Coqui XTTS-v2** | Coqui Public Model License 1.0.0 ([licence][xtts]) | **No**: non-commercial, and the licence covers the outputs | Yes | Accent from the reference | Yes, slow | Clones a reference voice | No |
| **Meta MMS-TTS** (`mms-tts-hin`, `mms-tts-eng`) | CC BY-NC 4.0 ([hin][mms-hin], [eng][mms-eng]) | **No** (non-commercial) | Yes | No | Yes | No | No |
| **espeak-ng** | GPL-3.0 program; no recorded voice ([repo][espeak]) | **Yes**: the GPL does not reach the output (section 3.5) | Yes | No Indian English voice | Yes | Same robot | Used only as the phonemiser |
| **Supertonic 3** | Code MIT, model OpenRAIL-M; training data not stated ([card][supertonic]) | Yes, with conditions: output must be disclosed as machine-made, use limits pass on | Yes | English, accent unknown | Yes (maker's claim) | Preset voices across languages | No |
| **Chatterbox Multilingual** | MIT; "trained on 0.5M hours of cleaned data", not named; output watermarked ([card][chatterbox]) | Licence grant: yes. Training data: cannot be checked | Yes (a Hindi fine-tune exists) | From the reference clip | **UNVERIFIED** on CPU; 0.5 billion parameters | Clones a reference voice | No |
| **Amazon Polly** | Service terms ([FAQ][polly]) | Storage and replay of prompts: yes, per the FAQ. Open-source redistribution: **UNVERIFIED** | **UNVERIFIED** today | **UNVERIFIED** today | No: paid cloud service, needs an account | **UNVERIFIED** | No |
| **Google Cloud Text-to-Speech** | Google Cloud terms ([page][gtts]) | "in your applications or media"; open-source redistribution **UNVERIFIED** | **UNVERIFIED** today | **UNVERIFIED** today | No | **UNVERIFIED** | No |
| **Azure AI Speech** | Microsoft Product Terms (not read) | **UNVERIFIED**: the official FAQ is silent ([FAQ][azure]) | **UNVERIFIED** today | **UNVERIFIED** today | No | **UNVERIFIED** | No |
| **A human recording** | Whatever the speaker signs (section 6) | **Yes**, if the release says so | Yes | Yes | Yes | Yes | No |

---

## 3. Licences, source by source

### 3.1 Piper

**Which voices exist now** (catalogue `voices.json`, 190 voices, repository commit `6f75de49`, last changed 24 Dec 2026): https://huggingface.co/rhasspy/piper-voices/blob/main/voices.json
- **`en_IN`: none.** There is no Indian English voice in the catalogue.
- **`hi_IN`: three**, all "medium" quality, 22.05 kHz: `pratham`, `priyamvada`, `rohan`.
- **`en_GB`: twelve.** With the licence each model card gives for its recordings:

| Voice | Speakers | Dataset licence on the model card | Usable here? |
|---|---|---|---|
| `vctk-medium` | 109 | CC BY 4.0 ([card][pc-vctk]) | Yes |
| `alba-medium` | 1 | CC BY 4.0 | Yes |
| `aru-medium` | 12 | CC BY 4.0 | Yes |
| `cori-medium` | 1 | CC BY 4.0 (Hi-Fi TTS) | Yes |
| `cori-high` | 1 | "public domain" (LibriVox) | Yes |
| `northern_english_male-medium`, `southern_english_female-low`/`-medium` | 1, 1, 28 | CC BY-SA 4.0 | Share-alike: the clips would have to be CC BY-SA, not Apache-2.0 |
| `jenny_dioco-medium` | 1 | "See URL" | **UNVERIFIED**, not read |
| `semaine-medium` | 4 | CC BY-NC-SA 4.0 | No |
| `alan-low`, `alan-medium` | 1 | "All rights reserved ... **Not licensed for commercial use.**" | No |

  The cards of the two `-low` variants were not read; they are assumed to use the same recordings as their `-medium` versions. Model cards are in the same repository, for example https://huggingface.co/rhasspy/piper-voices/blob/main/en/en_GB/alan/medium/MODEL_CARD. Copies of the cards read are in [`evidence/voice-sources/licences/`](evidence/voice-sources/licences/).

**`en_GB-vctk-medium`: the chain, checked link by link**
- The voice repository is tagged `license: mit`. https://huggingface.co/rhasspy/piper-voices
- The recordings are the CSTR VCTK Corpus 0.92. Its `README.txt` says: "This corpus is licensed under the Creative Commons License: Attribution 4.0 International", and the `license_text.txt` beside it is the CC BY 4.0 text. Both files were downloaded from the University of Edinburgh's page. https://datashare.ed.ac.uk/handle/10283/3443 (DOI https://doi.org/10.7488/ds/2645)
- Three speakers are marked "Indian" in the corpus's own `speaker-info.txt`: **`p248` (female, 23), `p251` (male, 26), `p376` (male, 22)**. The file was read from inside the corpus archive. Copy: [`evidence/voice-sources/licences/vctk-speaker-info.txt`](evidence/voice-sources/licences/vctk-speaker-info.txt).
- The voice was fine-tuned from Piper's `hifi_tts_92` base model ([card][pc-vctk]). That base was trained on the Hi-Fi TTS dataset, which is CC BY 4.0. https://www.openslr.org/109/
- CC BY 4.0 allows commercial use and redistribution with attribution. https://creativecommons.org/licenses/by/4.0/
- Whether synthetic speech is legally a "derivative" of the recordings a model learned from is unsettled. With CC BY 4.0 the question does not matter in practice: giving attribution satisfies the licence either way.

**`hi_IN-rohan-medium`**
- The card names the dataset "Hindi Mono Male" from IIT Madras and points to the IITM licence. Section 3.2 covers that licence. [card][pc-rohan]
- Its base model is `rdh`, "one Flemish speaker, CC0". Same card.

**`hi_IN-pratham-medium`, `hi_IN-priyamvada-medium`**
- Both cards give the dataset licence as CC BY-NC-SA 4.0. Non-commercial: not usable. [card][pc-pratham]

**The program's own licence**
- The current Piper is `piper-tts` 1.9.2 from the Open Home Foundation, **GPL-3.0-or-later** (it embeds espeak-ng). https://pypi.org/project/piper-tts/ and https://github.com/OHF-voice/piper1-gpl
- The older `rhasspy/piper` repository is MIT and archived. https://github.com/rhasspy/piper
- The GPL does not reach generated audio (section 3.5). Piper is used here only as a build tool on a PC; nothing of it goes into the device.

### 3.2 The IIT Madras IndicTTS database (the root of almost every open Hindi voice)

Piper `rohan`, AI4Bharat Indic-TTS, Indic Parler-TTS and IndicF5 all use it. Two licences are in circulation.

**(a) The IITM end-user licence**
- The model card of Piper `rohan` and the Hugging Face mirror of the Hindi set both point to `https://www.iitm.ac.in/donlab/indictts/downloads/license.pdf`. [card][pc-rohan], https://huggingface.co/datasets/SPRINGLab/IndicTTS-Hindi
- That URL did not answer from this PC today, and the Internet Archive's capture of 4 Feb 2026 is an HTTP 404. The last archived copy is from 16 Mar 2025 (PDF created 14 Dec 2017), and that is the text read: http://web.archive.org/web/20250316100552/https://www.iitm.ac.in/donlab/indictts/downloads/license.pdf (copy and SHA-256 in the evidence folder).
- What it grants (clause 2.1): "a perpetual, non-exclusive, worldwide, transferable, sub-licensable, royalty-free license to a) make copies ... b) modify copies of the Licensed Software and data to create derivative works". The licensee "will exclusively own" the derivative work and "shall be allowed to freely distribute the Derivative Work".
- **The catch (clause 2.2):** "The Licensee shall ensure that the third party to whom the Derivative Work is sold is made aware that the Derivative Work has few open source component along with Licensee's IP. Such third party shall not be allowed to further sell, lease, license, sub-license, decompile, disassemble or reverse engineer any portion of the Licensed Software or the Derivative Work."
  - If voice clips made from this data count as a "Derivative Work", clause 2.2 stops a buyer from reselling or relicensing them. That does not fit an Apache-2.0 repository whose clips others may ship commercially.
  - Whether clips from a model count as a derivative work of its training recordings is not settled.
- It also requires this notice to be kept: "COPYRIGHT 2016 TTS Consortium, TDIL, Meity represented by Hema A Murthy & S Umesh, DEPARTMENT OF Computer Science and Engineering and Electrical Engineering, IIT Madras. ALL RIGHTS RESERVED".
- An older version (archived 19 Oct 2016) was much stricter: use "within the Licensee's organisation" only, and the data "can not be distributed sub-licensed to any third party in any form". http://web.archive.org/web/20161019121724/http://www.iitm.ac.in:80/donlab/tts/downloads/license.pdf

**(b) CC BY 4.0 on the government's AIKOSH portal**
- "Hindi Female Mono (IndicTTS Phase3)", author "SMT Lab, IIT Madras", source organisation "Digital India BHASHINI Division", licence "Attribution 4.0 International (CC BY- 4.0)". Read today with `curl`. https://aikosh.indiaai.gov.in/home/datasets/details/hindi_female_mono_indictts_phase3.html
- The same series is listed as CC BY 4.0 for other languages (Nepali, Malayalam). https://aikosh.indiaai.gov.in/home/datasets/details/nepali_male_mono_indictts_phase_3.html
- AI4Bharat's Indic Parler-TTS card also lists "IndicTTS ... CC BY 4.0". [card][parler]
- **A matching listing for "Hindi Male Mono" and for the English recordings was not found** (five guessed addresses returned "No data found"; a site-restricted search did not show them). So CC BY 4.0 for those sets is **UNVERIFIED**.

**What this means**
- Clips from the **Hindi female** recordings rest on a CC BY 4.0 listing from the dataset's own author on a government portal. That is usable with attribution.
- Clips from the **Hindi male** recordings (Piper `rohan`, Indic-TTS `male`) and from the **Indian English** recordings (Indic-TTS English model) rest, as far as this research could confirm, only on the IITM licence with its clause 2.2.
- One e-mail to IIT Madras would settle it. That is the owner's to send.

### 3.3 AI4Bharat Indic-TTS v1

- Repository licence: MIT ("Copyright (c) 2023 AI4Bhārat"). https://github.com/AI4Bharat/Indic-TTS/blob/master/LICENSE.txt
- Checkpoints: release `v1-checkpoints-release`, 18 Jan 2023; `hi.zip` 1.52 GB, `en.zip` 1.53 GB. The release note says only "Just creating a release to upload checkpoints." No separate licence for the weights is stated, so the MIT file is taken to cover them: **UNVERIFIED**. https://github.com/AI4Bharat/Indic-TTS/releases/tag/v1-checkpoints-release
- Training data: the IndicTTS database (README: "Format IndicTTS dataset in LJSpeech format"). The checkpoint's own configuration names the dataset folders `indictts/hi` and `indictts/indianenglish`, two speakers each (`male`, `female`). https://github.com/AI4Bharat/Indic-TTS
- **Catch 1:** the Hindi model was trained on the male and the female speaker together, so the `female` voice is not built from the CC BY 4.0-listed set alone.
- **Catch 2:** the English model's recordings fall under section 3.2's unverified part.
- The models work on characters, not phonemes, so no GPL phonemiser is involved.
- Paper: https://arxiv.org/abs/2211.09536

### 3.4 Kokoro-82M

- Weights: Apache-2.0. The card says: "This is an Apache-licensed model, and Kokoro has been deployed in numerous projects and commercial APIs. We welcome the deployment of the model in real use cases." [card][kokoro]
- Training data, in the maker's words: "trained exclusively on **permissive/non-copyrighted audio data**", which includes "Synthetic audio generated by closed TTS models from large providers". Only two datasets are named (Koniwa and SIWIS, both CC BY, neither Hindi). Same card.
- Hindi voices: `hf_alpha`, `hf_beta` (female), `hm_omega`, `hm_psi` (male). Each has target quality "B", overall grade **"C"**, and the training duration is a placeholder ("MM minutes"). No dataset is named for them. [voices][kokoro-voices]
- The maker warns of "Weakness on short utterances, especially less than 10-20 tokens." Single number words are exactly that. Same page.
- So: the licence grant is clear and explicitly commercial. What cannot be done is the check the brief asks for, because the Hindi recordings (or the cloud voices they were generated with) are not named. If they came from a cloud provider's voices, that provider's terms were the trainer's to keep, not ours; the risk to this project is small but cannot be measured.
- Runner used here: `kokoro-onnx` 0.6.1, MIT. https://github.com/thewh1teagle/kokoro-onnx

### 3.5 espeak-ng and the GPL question

- espeak-ng is GPL-3.0. https://github.com/espeak-ng/espeak-ng
- **Does the program's licence reach the audio it makes? No.** The Free Software Foundation's own FAQ:
  - "The output of a program is not, in general, covered by the copyright on the code of the program. So the license of the code of the program does not apply to the output, whether you pipe it into a file, make a screenshot, screencast, or video."
  - The exception is output that copies art or text from the program: "Programs that output audio, such as video games, would also fit into this exception. If the art/music is under the GPL, then the GPL applies when you copy it".
  - Source: https://www.gnu.org/licenses/gpl-faq.html#WhatCaseIsOutputGPL (read from the Internet Archive copy of 15 Dec 2026, because gnu.org timed out).
- espeak-ng makes speech from rules, not from stored recordings, so there is no GPL-licensed audio in its output for the exception to catch. The same reasoning covers Piper and Kokoro, which use espeak-ng only to turn text into phonemes.
- espeak-ng has a Hindi voice but no Indian English voice (`espeak-ng --voices=en` on version 1.52.0 lists none).
- Its sound is robotic formant synthesis. It is the fallback if everything else fails, not a candidate.

### 3.6 Ruled out on licence

- **Coqui XTTS-v2.** Coqui Public Model License 1.0.0: "This license allows only non-commercial use of a machine learning model and its outputs." [licence][xtts] The company that could sell a commercial licence is reported to have closed: **UNVERIFIED**.
- **Meta MMS-TTS.** `facebook/mms-tts-hin` and `facebook/mms-tts-eng` are tagged `cc-by-nc-4.0`. [hin][mms-hin], [eng][mms-eng]
- **Piper `pratham`, `priyamvada`, `semaine`, `alan`.** Section 3.1.

### 3.7 Not tested, worth knowing

- **AI4Bharat Indic Parler-TTS.** Apache-2.0. Training data per the card: GLOBE "CC V1", IndicTTS "CC BY 4.0", LIMMITS "CC BY 4.0", Rasa "CC BY 4.0". Hindi speakers Rohit, Divya, Aman, Rani; English speakers include Thoma and Mary; the card shows no speaker in both lists. 0.9 billion parameters. [card][parler]
  - Its files are gated: "You need to agree to share your Hugging Face information to access this model." That needs an account, so it was not installed.
  - It generates token by token with sampling, so repeatable output and CPU speed are both **UNVERIFIED**.
- **AI4Bharat IndicF5.** MIT, gated. It clones a reference clip, so the reference speaker's consent becomes the licence question. [card][indicf5]
- **Supertonic 3.** 31 languages including Hindi, runs on ONNX Runtime on a CPU. Model under the BigScience OpenRAIL-M licence: "Licensor claims no rights in the Output You generate", but content must not be passed on "without expressly and intelligibly disclaiming that the information and/or content is machine generated", and its use limits must be passed on with the model. Training data is not stated. https://huggingface.co/Supertone/supertonic-3/blob/main/LICENSE
- **Chatterbox Multilingual.** MIT, 0.5 billion parameters, a Hindi fine-tune, every output carries an inaudible watermark, "Trained on 0.5M hours of cleaned data" (unnamed). [card][chatterbox]

### 3.8 Cloud services (paid, need an account; not tested)

- **Amazon Polly.** "Can I use the service for generating static voice prompts that will be replayed multiple times? Yes, you can. The service does not restrict this". "As between you and AWS, your Polly output belongs to you." "You can cache and replay Amazon Polly's generated speech at no additional cost." [FAQ][polly]
- **Google Cloud Text-to-Speech.** "You can use the audio data files you create using Cloud Text-to-Speech in your applications or media in compliance with the Google Cloud Platform Terms of Service". [page][gtts]
- **Azure AI Speech.** The official FAQ says nothing about rights in the audio. Forum answers say paid-tier output may be used commercially and may not be used to train a competing voice: **UNVERIFIED**, the Product Terms were not read. [FAQ][azure]
- **For all three:** the pages speak of using audio in *your* product. Putting the clips in a public repository under an open licence, for anyone to reuse, is a different act; none of the pages read covers it: **UNVERIFIED**. Current prices and the current Hindi and Indian English voice lists were not read: **UNVERIFIED**.
- Other drawbacks: not reproducible from a script without an account and a card, and a provider can withdraw or change a voice.

---

## 4. What was installed and run

**Machine:** the owner's PC, AMD Ryzen 7 8845HS (16 threads), 15 GB RAM, Fedora 45, kernel 7.3.10, no GPU used. Python 3.12.15 from `uv` (the system Python is 3.15). ffmpeg 9.0.3. 25 Dec 2026, about 04:30 to 05:15 IST. Nothing needed root.

| | Piper | Kokoro | AI4Bharat Indic-TTS v1 |
|---|---|---|---|
| Package | `piper-tts` 1.9.2 (+ `onnx` for alignments) | `kokoro-onnx` 0.6.1 | `coqui-tts[codec]` 0.29.0, `torch` 2.16.0+cpu |
| Install time | 2.0 s | 2.5 s | 21 s |
| Environment size | 453 MB with four voices | 497 MB with the model | 1.6 GB, plus 3.1 GB of checkpoints |
| Model download | 63–77 MB per voice | 325 MB + 28 MB voices file | 1.52 GB (Hindi), 1.53 GB (English); 195 s for one |
| Model load | 0.45–0.95 s | 1.34 s | 3.5 s (Hindi), 2.5 s (English) |
| Sentence (4–7 s of audio) | 0.15–0.19 s | 1.2–1.9 s | 0.9–1.6 s |
| One word | 0.03–0.04 s | 0.31–0.53 s | 0.28–0.35 s |
| Speed (compute time ÷ audio time) | 0.03–0.04 | 0.27–0.55 | 0.16–0.25 |
| Native sample rate | 22.05 kHz | 24 kHz | 22.05 kHz |
| Same bytes on a second run | **No** with default settings; **yes** with both noise settings at 0 (3 of 3 runs) | **Yes** (24 of 24 clips) | **Yes** (8 of 8 clips) |
| Extra step needed | none | none | checkpoint configs hold a path that does not exist; a patched copy is needed (in the evidence folder) |

- All three are fast enough that speed does not matter: a full pack of about 180 clips, even made three times over inside carrier phrases, takes minutes.
- "Same bytes" was tested on this one machine. Whether another CPU or library version gives the same bytes is **UNVERIFIED**. The committed WAV files, with their checksums, should be the reference; the script shows how they were made.
- Every clip was resampled to 16 kHz mono 16-bit with ffmpeg's `soxr` resampler.
- Raw timings: [`evidence/voice-sources/results/`](evidence/voice-sources/results/) (`piper.timing.txt`, `kokoro.timing.txt`, `indictts.timing.txt`). Package versions: `pip-freeze.txt`. Model checksums: `model-and-licence-sha256.txt`.

**Test lines**
- English: "Payment received. One thousand two hundred fifty rupees and fifty paise." and "ninety-nine".
- Hindi: "भुगतान प्राप्त हुआ। एक हज़ार दो सौ पचास रुपये और पचास पैसे।" and "निन्यानवे".
- Also tried: a Hindi voice reading the English line as Latin text, and reading it written in Devanagari ("पेमेंट रिसीव्ड। वन थाउज़ेंड …"), to see whether one voice can serve both languages.

---

## 5. What the measurements say (and do not say)

All figures are for the 16 kHz files. Full tables: [`measure.piper-kokoro.tsv`](evidence/voice-sources/results/measure.piper-kokoro.tsv), [`measure.indictts.tsv`](evidence/voice-sources/results/measure.indictts.tsv).

### 5.1 Size and duration

| Clip | Piper | Kokoro | Indic-TTS |
|---|---|---|---|
| Hindi sentence | 5.40 s, 173 kB (`rohan`) | 4.29–5.16 s, 137–165 kB | 5.62–5.63 s, 180 kB |
| English sentence | 4.04–5.56 s, 129–178 kB | 4.03–4.91 s, 129–157 kB (British voices); 4.10–4.63 s (Hindi voices reading English) | 6.24–6.78 s, 200–217 kB |
| "निन्यानवे" | 1.28 s, 41 kB | 0.92–1.05 s, 29–33 kB | 1.34–1.41 s, 43–45 kB |
| "ninety-nine" | 0.93–1.18 s, 30–38 kB | 0.92–1.13 s, 29–36 kB | 1.42–1.59 s, 45–51 kB |

- 16 kHz 16-bit mono is 32 kB per second, so these sizes are just the durations.
- The durations are all plausible for the text: 10 to 13 words in 4 to 7 seconds. Nothing is cut short or runs on. Indic-TTS is the slowest speaker, and about 0.5 s of each of its clips is trailing silence.
- **Estimate** for a whole pack after trimming: about 160 word clips at roughly 0.5 s and 20 phrases at roughly 1.5 s is about 110 s, or 3.5 MB. This is an estimate, not a measurement.

### 5.2 Silence to trim

Frames below −45 dBFS at the start and end of each file:

| | Leading | Trailing |
|---|---|---|
| Piper `rohan` | 250–265 ms | 180–280 ms |
| Piper `vctk` `p248` | 205–250 ms | 80–120 ms |
| Piper `vctk` `p251`, `p376` | **0 ms** | **0–45 ms** |
| Kokoro (all voices) | 20–60 ms | 75–135 ms |
| Indic-TTS | 0–110 ms | **450–560 ms** |

- Every source needs trimming before clips are joined; Indic-TTS most of all.
- `p251` and `p376` show no silence at all at this threshold. That means their background noise sits above −45 dBFS: an audible hiss between words. `p248` does not show this. A fixed threshold fails on them; the scripts use one relative to each clip.

### 5.3 Loudness and clipping

- Integrated loudness (EBU R128, ffmpeg `ebur128`) ranges from **−12.6 to −21.4 LUFS** across clips, and differs by up to 4.3 LU between the sentence and the single word of the same voice. Clips must be levelled against each other, or the announcement will jump in volume word by word.
- R128 is built for programmes, not one-second words (its gating needs 400 ms blocks), so for word clips the figure is rough. Level word clips by the RMS of their voiced part and check with a meter on the joined sentence.
- **Peaks touch full scale.** Piper normalises every clip to 0 dBFS; true peak reads up to +0.2 dBTP. Samples at full scale: 0–2 per Piper clip, 0–12 per Kokoro Hindi-voice clip (12 in `en_hf_alpha-devanagari_sentence`), 0–2 per Indic-TTS clip. That is too few to be audible clipping, but it leaves no headroom: scale clips so peaks sit near −3 dBFS.
- Kokoro's British voices come out quieter (peaks −3 to −7 dBFS), so they are the only ones with headroom as generated.
- A small constant offset (DC) is present in Kokoro's Hindi voices (up to −0.0023) and Indic-TTS English female (+0.0026). A high-pass filter at about 80 Hz removes it and costs nothing on a small speaker.

### 5.4 Pitch, as a check on "the same voice"

Median pitch of voiced frames (librosa pYIN):

| Voice | Hindi sentence | English sentence |
|---|---|---|
| Kokoro `hf_alpha` | 205 Hz | 211 Hz (English text), 214 Hz (Devanagari) |
| Kokoro `hm_omega` | 129 Hz | 131 Hz |
| Indic-TTS `female` | 194 Hz | 220 Hz |
| Indic-TTS `male` | 109 Hz | 112 Hz |
| Piper `rohan` (male) | 157 Hz | 151 Hz (Devanagari) |
| Piper `vctk` | — | `p248` 255 Hz, `p251` 126 Hz, `p376` 96 Hz |

- Kokoro uses one voice for both languages by construction, and the pitch agrees.
- Indic-TTS male is close across the two models; female differs by 26 Hz. Whether the Hindi and English models share speakers is **UNVERIFIED**; pitch cannot prove identity.
- A Piper pair (`rohan` for Hindi, a `vctk` speaker for English) is two different people whichever speaker is picked.

### 5.5 What a speech recogniser heard

Every clip was transcribed with Whisper `large-v3-turbo` (`faster-whisper` 1.2.1, on the CPU). **This is not a listening test.** A recogniser can understand speech a person finds ugly, and it guesses on single words. Full output: [`asr-roundtrip.tsv`](evidence/voice-sources/results/asr-roundtrip.tsv).

- **Hindi sentence:** the amount came back right from all seven voices ("1250 रुपए और 50 पैसे", with spelling variants). Piper `rohan` was heard as "बुगतान" for "भुगतान" (the first consonant lost its breath); Kokoro `hf_alpha` and `hf_beta` as "प्राप्थ".
- **English sentence:** the amount (1,250 and 50) came back right from every English voice. Two failures:
  - Piper `rohan` given Latin text: "Payment is 8.1 as and 250 rupees and 50 bucks." A Hindi voice must not be fed Latin text.
  - Kokoro `hm_omega` given Devanagari English: "1,000 to 150 rupees".
- **"paise" is said wrong by every espeak-based English voice.** It was heard as "pays", "pence" or "bays" in all eleven such clips (five Piper voices, six Kokoro voices). espeak-ng turns "paise" into /peɪz/. The clips where English was written in Devanagari, and Indic-TTS `female`, came back as "paise" or as ".50"; Indic-TTS `male` came back as "Pays". Section 8.3 has the fix.
- **"ninety-nine" alone:** heard as "Nine to nine" or "Nine to none" from four of the five Piper English voices; right from all eight Kokoro clips; "Ninety-nin" and "Ninety-nine" from Indic-TTS. This may be the recogniser or may be Piper swallowing the middle syllable. Listen to it.
- **"निन्यानवे" alone:** right from Piper and all four Kokoro voices; Indic-TTS `female` came back split ("निन यान्वे") and `male` wrong at the start ("देन यान वे").

### 5.6 What cannot be measured here

- Naturalness, accent, and whether a shopkeeper would trust the voice.
- Intelligibility over a noisy shop through a 3 W speaker in a plastic case. The only hint: in every clip less than 2% of the energy is above 4 kHz (4–6% for one Kokoro British voice). Speech on a small speaker is carried by the 1–4 kHz band, so the pack build should be tried with a presence boost and light compression **on the real speaker**. No board exists yet.

---

## 6. Recording a human voice

For about 180 short clips this is practical, and it is the only source with no licence question.

**What the repository should carry** (a file such as `voice/LICENSE-voice.md`, not legal advice):
- What was recorded: the clip list, the languages, the date, the recording set-up.
- Who made the recording, by a name or a credit line the speaker chooses. No contact details, no ID numbers.
- The licence the speaker grants on the recordings. Pick one and name it exactly:
  - **CC BY 4.0** if the speaker wants a credit, or **CC0 1.0** if not. Both allow commercial use, modification and redistribution and cannot be withdrawn. https://creativecommons.org/licenses/by/4.0/ and https://creativecommons.org/publicdomain/zero/1.0/
  - Apache-2.0 is written for software. Media in an Apache-2.0 repository is commonly given a Creative Commons licence in its own folder.
- A plain statement that the speaker understood, before signing, that:
  - the clips will be public, shipped in devices and sold by people they will never meet;
  - they may be cut, re-ordered, changed in speed or pitch, and joined into sentences the speaker never said;
  - an open licence cannot stop someone training a voice model on them;
  - the licence cannot be taken back.
- A statement that the speaker is an adult and is the only voice on the recordings.

**What stays out of the repository:** the signed release itself, with the speaker's real name, signature and date. The owner keeps it. A voice identifies a person, so the consent record is personal data.

**Recording notes:** one speaker for both languages; one session, one microphone position; every number said inside a counting list, not alone (section 8); 48 kHz, then converted to 16 kHz by the same script that would process synthetic clips.

---

## 7. Listen before choosing

A person who speaks both languages must listen. In this order:

1. The whole sentence from each candidate, English then Hindi. 16 kHz files, `out/<engine>/` in the work folder:
   - `piper/en_vctk-p248_sentence.wav`, `piper/hi_rohan_sentence.wav`
   - `indictts/en_female_sentence.wav`, `indictts/hi_female_sentence.wav` (and `male`)
   - `kokoro/en_hf_alpha-engb_sentence.wav`, `kokoro/hi_hf_alpha_sentence.wav` (and `hf_beta`, `hm_omega`, `hm_psi`)
2. The single words: `…_word.wav` beside each. Is "ninety-nine" three clear syllables? Is "निन्यानवे" right?
3. The joined versions, `out/concat/joined/<voice>_A_whole.wav`, `_B_isolated.wav`, `_C_carrier.wav` (section 8.2). `A` is how it should flow; `C` is what the device would actually play.
4. Then the same files through a small speaker with shop noise playing.

Questions to answer: Does it sound like someone a shopkeeper would believe? Is "paise" said "pie-say"? Do the English and Hindi voices sit together? Is there hiss between words?

---

## 8. Making clips that join well

### 8.1 Why separately made words sound choppy

- A word synthesised alone is spoken as a whole sentence: it starts high, falls at the end, and is stretched. Ten of those in a row sound like ten sentences.
- Each clip also has its own loudness, its own silence at each end, and (with Piper's default settings) its own random variation.

### 8.2 A demonstration with numbers

For seven voices, the sentence was built three ways ([`concat_demo.py`](evidence/voice-sources/scripts/concat_demo.py), results in [`concat.tsv`](evidence/voice-sources/results/concat.tsv)):
- **A, whole:** the sentence synthesised in one go.
- **B, isolated:** every word synthesised alone ("fifty."), trimmed, joined.
- **C, carrier:** every word synthesised three times in a list ("fifty, fifty, fifty."), the **middle** one cut out (the last one for the sentence's final word), trimmed, joined with a 10 ms crossfade and a 40 ms gap.

| Voice | A whole | B isolated | C carrier | Pitch of the word clips, B → C |
|---|---|---|---|---|
| Piper `vctk` `p251` | 4.04 s | 9.06 s | 5.06 s | 99–125 Hz → 118–129 Hz (last word 104) |
| Piper `vctk` `p248` | 4.42 s | 6.68 s | 5.58 s | 185–253 Hz → 210–273 Hz (last word 172) |
| Piper `rohan` (Hindi) | 4.93 s | 4.66 s | 4.80 s | 127–162 Hz → pitch not measurable on four short clips |
| Kokoro `hf_alpha` (Hindi) | 4.79 s | 7.97 s | 6.61 s | cut failed on 4 of 9 items |
| Kokoro `hf_alpha` (English) | 4.54 s | 7.92 s | 6.17 s | cut failed on 3 of 9 items |
| Indic-TTS `female` (Hindi) | 5.12 s | 4.88 s | 4.54 s | cut failed on 2 of 9 items |
| Indic-TTS `female` (English) | 6.08 s | 8.27 s | 6.64 s | cut failed on 1 of 9 items |

- With Piper `p251`, isolated words make the sentence more than twice as long as it should be, and each word's pitch sags. Cut from the middle of a list, the words are near the natural length and their pitch stays within 11 Hz, with only the last word falling, which is what a sentence should do.
- **Piper can report where each phoneme falls in the audio** (`include_alignments=True`), so the list was cut exactly at its commas: 9 of 9 items, every voice.
- **Kokoro and Indic-TTS give no such timing through the interfaces used here**, so the cut was made at pauses found in the audio. That failed on 1 to 4 of 9 items per voice, because short words such as "दो" and "one" run into their commas. The failed items fell back to the isolated clip. A forced aligner would be needed to do this reliably.
- Whether C actually sounds better than B has not been heard by anyone.

### 8.3 How to use each candidate

**All sources**
- Make each number inside a carrier, never alone. Two versions of each word: one from the middle of a list (level pitch) and one from the end (falling pitch) for the last word of an announcement.
- Hindi numbers 1–99 are single words, so this is one clip each. "सौ", "हज़ार", "लाख", "करोड़", "रुपये", "पैसे" need the middle version; "रुपये" and "पैसे" also need the end version.
- Trim each clip to the speech (threshold relative to the clip, not fixed), keep 10 ms either side, fade 5 ms in and out so there is no click.
- Level all clips together, peaks near −3 dBFS, then high-pass at about 80 Hz.
- On the device, play clips back to back with a short fixed gap (the demo used 40 ms). A crossfade needs both clips in memory at once; a gap does not.
- Keep whole phrases ("Payment received", "Late payment received", "Payment failed") as single clips made in one go.
- Check the result as joined sentences, not clip by clip: build twenty real amounts and listen.

**Piper**
- Set `noise_scale` and `noise_w_scale` to 0 for a repeatable build. This also removes the random pitch and timing differences between clips. It may make the voice flatter: listen.
- Keep `length_scale` the same for every clip.
- Cut with the phoneme alignments (`batch_piper.py` writes the comma positions).
- Fix English pronunciations with raw phonemes, which Piper accepts in double square brackets: https://github.com/OHF-voice/piper1-gpl/blob/main/docs/CLI.md
  - "paise": espeak-ng gives /peɪz/. Use `[[ pˈaɪseɪ ]]`, or spell it "pysay" (which espeak-ng reads as /pˈaɪseɪ/).
  - "lakh": espeak-ng gives /læk/. "laakh" gives /lɑːk/.
  - "crore": espeak-ng gives /krɔː/ with no final r. Give the phonemes directly.
  - These were checked on espeak-ng's phoneme output only; nobody has heard the result.
- Avoid `p251` and `p376` unless a noise gate is added (section 5.2).

**Kokoro**
- Output is already repeatable. Keep `speed` fixed and use one voice.
- Its maker warns it is weak on very short text, so carriers matter more here, not less.
- `kokoro-onnx` accepts phonemes directly (`is_phonemes=True`) for the same three English words.
- To cut reliably, add a forced aligner or cut by hand; pause detection alone failed on a third of the items.

**AI4Bharat Indic-TTS**
- Output is already repeatable. Trim hard: about 0.5 s of silence trails every clip.
- It reads characters, not phonemes, so pronunciation is fixed by respelling only. The Hindi model drops the danda "।" ("Character '।' not found in the vocabulary. Discarding it."): end Hindi sentences with a full stop.
- Cutting has the same limit as Kokoro.

**A human speaker**
- Read the numbers as counting lists in one session, then cut by hand or with a forced aligner. Record every list twice.

---

## 9. Recommendation

**Use now, as the first real voice pack (after listening):**
- **English: Piper `en_GB-vctk-medium`, speaker `p248`.** Reasons: the only Indian-accented English voice whose licence chain was confirmed at the primary source end to end; exact word cuts from its alignments; 77 MB; builds in seconds.
- **Hindi: AI4Bharat Indic-TTS v1, speaker `female`.** Reasons: its recordings are the only Hindi set found with a CC BY 4.0 listing from the dataset's author; a recogniser recovered every word of its sentence; output is repeatable; no GPL tool in the path.
- Both are women with Indian voices, from two different engines, so the two languages will not sound like one person.

**If one voice across both languages matters more:** try Indic-TTS `female` for English as well (listen to `indictts/en_female_sentence.wav` against `piper/en_vctk-p248_sentence.wav`). It costs the unverified licence of the IIT Madras English recordings. Or Kokoro `hf_alpha` for both, which costs an unnamed Hindi training set and a voice its maker grades "C".

**Aim for:** a human recording under a signed release (section 6). It ends the licence question, gives one voice in both languages, and is the only way to get "पैसे" and "paise" said the way a shopkeeper says them.

**Whatever is chosen, the repository needs an attribution file** beside the clips, saying they are synthetic speech and naming:
- for `p248`: the CSTR VCTK Corpus 0.92 (Yamagishi, Veaux, MacDonald; University of Edinburgh; CC BY 4.0; https://doi.org/10.7488/ds/2645), the Hi-Fi TTS dataset (Bakhturina, Lavrukhin, Ginsburg, Zhang; CC BY 4.0; https://www.openslr.org/109/), and the Piper voice with its commit;
- for Indic-TTS: AI4Bharat Indic-TTS (MIT), the IndicTTS database of the TTS Consortium at IIT Madras, with the copyright notice quoted in section 3.2 and the CC BY 4.0 listing;
- the build script, model checksums and tool versions.

### Remaining risks

- **Nobody has listened.** The recommendation can be overturned by ten minutes with headphones.
- **Hindi licence.** The Hindi model was trained on the male speaker too, whose CC BY 4.0 listing was not found; and the older IITM licence's clause 2.2 sits badly with open redistribution. A reply from IIT Madras confirming CC BY 4.0 for the whole Hindi and English sets would close this.
- **AIKOSH is a catalogue.** It says CC BY 4.0; the IIT Madras site itself could not be reached to see whether it now says the same.
- **Two voices.** The English and Hindi clips are different speakers.
- **Old software.** The Indic-TTS checkpoints are from 2022. They ran today under `coqui-tts` 0.29.0 with a patched configuration; a future version may stop loading them. Keep the checksummed WAV files as the reference.
- **"paise", "lakh", "crore" in English** are wrong out of the box on every espeak-based voice.
- **Hiss and levels** on the device's own speaker are untested, because no board exists.
- **Law.** Whether a model's output is a derivative of its training recordings is unsettled in India and elsewhere. This document is not legal advice.

---

## 10. Reproduction commands

Run from the repository root. `V` is any empty work folder with about 8 GB free (the Indic-TTS checkpoints unpack to 3.1 GB; do not use a RAM-backed `/tmp` for them).

```sh
V=$HOME/voice-work
S=$PWD/docs/research/evidence/voice-sources/scripts
mkdir -p "$V"/{piper/models,kokoro/models,indictts/models,indictts/cfg,out}

# --- Piper 1.9.2 -----------------------------------------------------------
uv venv --python 3.12 "$V/piper/.venv"
uv pip install --python "$V/piper/.venv/bin/python" "piper-tts[alignment]==1.9.2"
B=https://huggingface.co/rhasspy/piper-voices/resolve/6f75de497640247e030d7607ac2a5fe335b6f8e9
for p in hi/hi_IN/rohan/medium/hi_IN-rohan-medium en/en_GB/vctk/medium/en_GB-vctk-medium \
         en/en_GB/cori/medium/en_GB-cori-medium en/en_GB/alba/medium/en_GB-alba-medium; do
  for e in onnx onnx.json; do curl -sSL -o "$V/piper/models/$(basename $p).$e" "$B/$p.$e"; done
done
"$V/piper/.venv/bin/python" "$S/synth_piper.py" "$V/piper/models" "$V/out/piper"

# --- Kokoro-82M v1.0 through kokoro-onnx 0.6.1 ------------------------------
uv venv --python 3.12 "$V/kokoro/.venv"
uv pip install --python "$V/kokoro/.venv/bin/python" kokoro-onnx==0.6.1 soundfile
K=https://github.com/thewh1teagle/kokoro-onnx/releases/download/model-files-v1.0
curl -sSL -o "$V/kokoro/models/kokoro-v1.0.onnx" "$K/kokoro-v1.0.onnx"
curl -sSL -o "$V/kokoro/models/voices-v1.0.bin"  "$K/voices-v1.0.bin"
"$V/kokoro/.venv/bin/python" "$S/synth_kokoro.py" "$V/kokoro/models" "$V/out/kokoro"

# --- AI4Bharat Indic-TTS v1 through coqui-tts 0.29.0 (CPU build of torch) ---
uv venv --python 3.12 "$V/indictts/.venv"
uv pip install --python "$V/indictts/.venv/bin/python" --index-strategy unsafe-best-match \
   --extra-index-url https://download.pytorch.org/whl/cpu "coqui-tts[codec]==0.29.0" torch torchaudio
R=https://github.com/AI4Bharat/Indic-TTS/releases/download/v1-checkpoints-release
for l in hi en; do curl -sSL -o "$V/indictts/models/$l.zip" "$R/$l.zip"; \
  unzip -q "$V/indictts/models/$l.zip" -d "$V/indictts/models"; done
# The configs name a speakers file at models/v1/<lang>/fastpitch/speakers.pth, which does not exist.
# Write patched copies that point at the real file:
python3 - "$V/indictts" <<'EOF'
import json, sys
from pathlib import Path
base = Path(sys.argv[1])
def fix(o):
    if isinstance(o, dict):
        for k, v in o.items():
            if isinstance(v, str) and v.startswith("models/v1/"): o[k] = str(base / "models" / v[10:])
            else: fix(v)
    elif isinstance(o, list):
        for v in o: fix(v)
for lang in ("hi", "en"):
    for part in ("fastpitch", "hifigan"):
        c = json.load(open(base / "models" / lang / part / "config.json")); fix(c)
        (base / "cfg" / f"{lang}-{part}.json").write_text(json.dumps(c, ensure_ascii=False, indent=1))
EOF
"$V/indictts/.venv/bin/python" "$S/synth_indictts.py" "$V/indictts/models" "$V/out/indictts" "$V/indictts/cfg"

# --- Measurements -----------------------------------------------------------
uv venv --python 3.12 "$V/measure/.venv"
uv pip install --python "$V/measure/.venv/bin/python" faster-whisper numpy soundfile librosa jiwer
"$V/measure/.venv/bin/python" "$S/measure.py"   "$V/out/piper" "$V/out/kokoro" "$V/out/indictts"
"$V/measure/.venv/bin/python" "$S/asr_check.py" "$V/out/piper" "$V/out/kokoro" "$V/out/indictts"

# --- Concatenation demo (section 8.2) ---------------------------------------
mkdir -p "$V/out/concat"
"$V/measure/.venv/bin/python"  "$S/concat_demo.py" plan "$V/out/concat/jobs.tsv"
"$V/piper/.venv/bin/python"    "$S/batch_piper.py"    "$V/piper/models"  "$V/out/concat/jobs.tsv" "$V/out/concat/raw"
"$V/kokoro/.venv/bin/python"   "$S/batch_kokoro.py"   "$V/kokoro/models" "$V/out/concat/jobs.tsv" "$V/out/concat/raw"
"$V/indictts/.venv/bin/python" "$S/batch_indictts.py" "$V/indictts/models" "$V/indictts/cfg" "$V/out/concat/jobs.tsv" "$V/out/concat/raw"
"$V/measure/.venv/bin/python"  "$S/concat_demo.py" build "$V/out/concat/raw" "$V/out/concat/joined"

# --- Check against the recorded results -------------------------------------
(cd "$V" && sha256sum out/kokoro/*.wav out/indictts/*.wav) | diff - <(grep -E "out/(kokoro|indictts)/" docs/research/evidence/voice-sources/results/wav-sha256.txt)
```

- The last line compares only Kokoro and Indic-TTS, whose output repeated byte for byte here. Piper's test clips used its default random settings and will differ on every run. A difference on another machine is not yet known to be an error (section 4).
- The measurement environment is not pinned beyond `faster-whisper`'s resolved version; the exact versions used are in `pip-freeze.txt`.
- Whisper's model (`large-v3-turbo`, about 1.6 GB) downloads on first use.

---

## 11. Everything left UNVERIFIED

- That any of these voices sounds good, natural or trustworthy, in a shop or anywhere else.
- CC BY 4.0 for the IIT Madras **Hindi Male Mono** and **English** recordings (no AIKOSH listing found).
- What the IIT Madras site itself currently states as the IndicTTS licence (the site did not answer; its licence URL was a 404 in the Internet Archive on 4 Feb 2026).
- That the MIT licence of the AI4Bharat Indic-TTS repository covers the released checkpoints.
- Whether the Indic-TTS Hindi and English models use the same speakers.
- What audio Kokoro's Hindi voices were trained on.
- The `jenny_dioco` Piper voice's licence ("See URL", not read).
- "CC V1" as the licence of the GLOBE dataset on the Indic Parler-TTS card; Indic Parler-TTS's speed on a CPU and whether it repeats.
- Supertonic 3's and Chatterbox's training data; their quality in Hindi; Chatterbox's speed on a CPU.
- That Coqui, the company, has closed and sells no commercial XTTS licence.
- For Amazon Polly, Google Cloud Text-to-Speech and Azure AI Speech: current prices, current Hindi and Indian English voices, and whether generated clips may be published under an open licence. For Azure, any right in the output at all.
- Byte-identical output on a different machine or library version.
- That the phoneme and respelling fixes for "paise", "lakh" and "crore" sound right.
- That clips cut from a list (version C) sound better than isolated clips (version B).
- The size of a finished pack (3.5 MB is an estimate).

---

## 12. Sources

Read 25 Dec 2026 unless a date is given.

- Piper voice catalogue and model cards: https://huggingface.co/rhasspy/piper-voices (commit `6f75de497640247e030d7607ac2a5fe335b6f8e9`)
- Piper program: https://github.com/OHF-voice/piper1-gpl, https://pypi.org/project/piper-tts/, https://github.com/rhasspy/piper
- CSTR VCTK Corpus 0.92: https://datashare.ed.ac.uk/handle/10283/3443
- Hi-Fi TTS: https://www.openslr.org/109/
- IITM IndicTTS licence, archived 16 Mar 2025: http://web.archive.org/web/20250316100552/https://www.iitm.ac.in/donlab/indictts/downloads/license.pdf
- IITM licence, archived 19 Oct 2016: http://web.archive.org/web/20161019121724/http://www.iitm.ac.in:80/donlab/tts/downloads/license.pdf
- AIKOSH, Hindi Female Mono: https://aikosh.indiaai.gov.in/home/datasets/details/hindi_female_mono_indictts_phase3.html
- Hugging Face mirror of the Hindi set: https://huggingface.co/datasets/SPRINGLab/IndicTTS-Hindi
- AI4Bharat Indic-TTS: https://github.com/AI4Bharat/Indic-TTS, https://arxiv.org/abs/2211.09536
- AI4Bharat Indic Parler-TTS: https://huggingface.co/ai4bharat/indic-parler-tts
- AI4Bharat IndicF5: https://huggingface.co/ai4bharat/IndicF5
- Kokoro-82M: https://huggingface.co/hexgrad/Kokoro-82M, https://huggingface.co/hexgrad/Kokoro-82M/blob/main/VOICES.md, https://github.com/thewh1teagle/kokoro-onnx
- Coqui XTTS-v2 licence: https://huggingface.co/coqui/XTTS-v2/blob/main/LICENSE.txt
- Meta MMS-TTS: https://huggingface.co/facebook/mms-tts-hin, https://huggingface.co/facebook/mms-tts-eng
- espeak-ng: https://github.com/espeak-ng/espeak-ng
- GPL FAQ: https://www.gnu.org/licenses/gpl-faq.html#WhatCaseIsOutputGPL (Internet Archive copy of 15 Dec 2026)
- Supertonic 3: https://huggingface.co/Supertone/supertonic-3
- Chatterbox: https://huggingface.co/ResembleAI/chatterbox
- Amazon Polly FAQ: https://aws.amazon.com/polly/faqs/
- Google Cloud Text-to-Speech: https://docs.cloud.google.com/text-to-speech/quotas
- Azure AI Speech FAQ: https://learn.microsoft.com/en-us/azure/ai-services/speech-service/faq-tts
- Creative Commons: https://creativecommons.org/licenses/by/4.0/, https://creativecommons.org/publicdomain/zero/1.0/

[pc-vctk]: https://huggingface.co/rhasspy/piper-voices/blob/main/en/en_GB/vctk/medium/MODEL_CARD
[pc-rohan]: https://huggingface.co/rhasspy/piper-voices/blob/main/hi/hi_IN/rohan/medium/MODEL_CARD
[pc-pratham]: https://huggingface.co/rhasspy/piper-voices/blob/main/hi/hi_IN/pratham/medium/MODEL_CARD
[vctk]: https://datashare.ed.ac.uk/handle/10283/3443
[hifi]: https://www.openslr.org/109/
[ai4b-repo]: https://github.com/AI4Bharat/Indic-TTS
[kokoro]: https://huggingface.co/hexgrad/Kokoro-82M
[kokoro-voices]: https://huggingface.co/hexgrad/Kokoro-82M/blob/main/VOICES.md
[parler]: https://huggingface.co/ai4bharat/indic-parler-tts
[indicf5]: https://huggingface.co/ai4bharat/IndicF5
[xtts]: https://huggingface.co/coqui/XTTS-v2/blob/main/LICENSE.txt
[mms-hin]: https://huggingface.co/facebook/mms-tts-hin
[mms-eng]: https://huggingface.co/facebook/mms-tts-eng
[espeak]: https://github.com/espeak-ng/espeak-ng
[supertonic]: https://huggingface.co/Supertone/supertonic-3
[chatterbox]: https://huggingface.co/ResembleAI/chatterbox
[polly]: https://aws.amazon.com/polly/faqs/
[gtts]: https://docs.cloud.google.com/text-to-speech/quotas
[azure]: https://learn.microsoft.com/en-us/azure/ai-services/speech-service/faq-tts
