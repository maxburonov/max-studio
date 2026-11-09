# Third-party parts in Max Studio

Shown nowhere in the app's windows (user, 2026-11-09 10:56: "the names of these programs need not be seen"); listed
here because their licences ask for it. Ship this folder's NOTICE / LICENSE files with every copy of the app.

| Part | What it does in Max Studio | Licence |
|---|---|---|
| Basic Pitch note model (Spotify), `nmp.onnx`, 230 KB inside the app | Audio to MIDI: melody and chords | Apache-2.0 - `LICENSE_basic_pitch_Apache-2.0.txt`, `NOTICE_basic_pitch.txt` |
| HT-Demucs (Meta), ONNX export by hi-ogawa/demucs-onnx, downloaded once | Stem Splitter: drums, bass, other, vocals | MIT |
| JUCE, Tracktion Engine | the app | see their own licences |
| ONNX Runtime (Microsoft) | runs the models | MIT |
| pocketfft | FFTs | BSD-3 (`src/pocketfft_LICENSE.md`) |

Our own code (not taken from these projects): the note decoding, drums by bands, velocities from the audio, the octave
"re-strike" filter (`src/Neural.h`, `src/AudioToMidi.h`). The note decoding follows the steps of Basic Pitch's
`note_creation.py` (Apache-2.0).
