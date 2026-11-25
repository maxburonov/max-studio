# Third-party parts in Max Studio

Shown nowhere in the app's windows (user, 2026-11-09 10:56: "the names of these programs need not be seen"); listed
here because their licences ask for it. Ship this folder's NOTICE / LICENSE files with every copy of the app.

Re-checked 2026-11-25 for the sale (TODO 345). "Seen" = the licence text or the source headers were read in this
repository; "upstream" = taken from the project's own statement, text not in the repository (to be confirmed).

## In the app

| Part | What it does in Max Studio | Licence | Status |
|---|---|---|---|
| JUCE 8 (`tracktion_engine/modules/juce`) | the app framework, plug-in hosting | AGPLv3 or the commercial JUCE 8 licence | seen. **A sold app needs the commercial licence (or the whole app under AGPLv3)** |
| Tracktion Engine | the audio engine | GPLv3 or Tracktion's commercial licence | seen (`tracktion_engine/LICENSE.md`). **Needs the commercial licence for a closed, sold app**, or our own engine first (TODO 344-354) |
| Signalsmith Stretch (inside Tracktion) | time-stretch modes | MIT | seen (`3rd_party/signalsmith-stretch/LICENSE.txt`) |
| SoundTouch (inside Tracktion) | the "Beats / transients" stretch mode (`src/Session.h`, `src/Dialogs.h`) | LGPL (source headers) | seen. Used on purpose, so it cannot just be removed - see docs/SALE_READINESS.md |
| Airwindows (inside Tracktion) | Tracktion's own helper effects | MIT (upstream) | licence text is not in the folder - add it to the shipped notices |
| ARA SDK (`ara_sdk/`, Celemony) | ARA hosting (Melodyne etc.) | Apache-2.0 | seen (`ara_sdk/NOTICE.txt`); it also bundles cpp-base64 (zlib) |
| VST3 SDK (inside JUCE, Steinberg) | VST3 hosting | MIT (2025 text) | seen (`.../VST3_SDK/LICENSE.txt`). Steinberg's usage guidelines for the VST name apply |
| LAME 4.0 (`third_party/lame-4.0`) | MP3 export | LGPL-2 | seen. Built as its own shared library next to the app (CMake), which is what the LGPL asks for; MP3 decoder left out |
| nlohmann/json (`third_party/nlohmann`) | JSON | MIT | seen |
| pocketfft | FFTs | BSD-3 (`src/pocketfft_LICENSE.md`) | seen |
| ONNX Runtime (Microsoft) | runs the models | MIT | upstream; ship its ThirdPartyNotices with the app |
| Basic Pitch note model (Spotify), `nmp.onnx`, 230 KB inside the app | Audio to MIDI: melody and chords | Apache-2.0 - `LICENSE_basic_pitch_Apache-2.0.txt`, `NOTICE_basic_pitch.txt` | seen |

## Downloaded by the app on first use (not inside the installer)

| Model | Where from | Licence | Status |
|---|---|---|---|
| HT-Demucs (Meta), ONNX export by hi-ogawa/demucs-onnx | GitHub release | Demucs code: MIT (its README, read 2026-11-25). **The README says nothing about the pretrained weights, and the export repository shows no licence file** | **to confirm in writing (Meta's weights; the exporter's terms) before a sale; own hosting of the files does not change that** |
| RMVPE (the RVC project's pitch model) | Hugging Face `lj1995/VoiceConversionWebUI` | MIT | upstream |
| UVR MDX-Net `Kim_Vocal_2.onnx` | GitHub `TRvlvr/model_repo` | **not confirmed** | **blocker for a sale until the licence is confirmed in writing, or the model is replaced** (`src/NeuralModels.h`) |

## Tests only (never shipped)

Catch2 (BSL-1.0, `third_party/catch2`).

Our own code (not taken from these projects): the note decoding, drums by bands, velocities from the audio, the octave
"re-strike" filter (`src/Neural.h`, `src/AudioToMidi.h`). The note decoding follows the steps of Basic Pitch's
`note_creation.py` (Apache-2.0).
