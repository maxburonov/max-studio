# Max Studio: what stands between us and a first sale (TODO 345)

Audit of 2026-11-25 (version 0.1.97; Max Synth removed in 0.1.99, so the Max Synth drum kits can no longer regenerate the bundled WAVs in A7 - those would come from the bundled originals or new recordings). Only what was read in this repository is stated as fact; anything else is marked.
Licence details of the parts: `docs/THIRD_PARTY.md`. Nothing here is legal advice - the points marked LAWYER need one.

## A. Blockers (do not sell before these are closed)

| # | Problem | Why | Who | Way out |
|---|---|---|---|---|
| 1 | JUCE and Tracktion Engine are GPL / AGPL unless licensed | the sold app is closed source (`tracktion_engine/LICENSE.md`, `modules/juce/LICENSE.md`) | **you** (purchase) | buy both commercial licences, tier by company revenue; prices not verified (the pages I could open did not list current ones - check engine.tracktion.com and juce.com). Or Max Engine replaces Tracktion first (TODO 344-354, long) |
| 2 | SoundTouch (LGPL) is compiled into the app and one stretch mode needs it ("Beats / transients": `src/Session.h`, `src/Dialogs.h`) | LGPL asks that the buyer can relink the library; it sits inside Tracktion's static build | me | replace that mode by Signalsmith (MIT, already in) plus a transient-keeping pass, measured on the user's drum loops, **then compile SoundTouch out** (`TRACKTION_ENABLE_TIMESTRETCH_SOUNDTOUCH=0`). Needs listening |
| 3b | Demucs weights and the ONNX export (the Stem Splitter's only model after Kim goes) | Demucs code is MIT, but its README is silent on the weights, and `hi-ogawa/demucs-onnx` shows no licence file (checked 2026-11-25) | you + me | ask Meta / the exporter in writing; fallback: our own export of the original weights, or another open separator with a clear licence |
| 3 | `Kim_Vocal_2.onnx` (UVR MDX-Net vocal model) downloaded by the app - its licence is not confirmed | no licence text found for the model | me + you | confirm the licence with its author in writing, or drop it and take the vocal stem from HT-Demucs (MIT, already used by the Stem Splitter); I measure the difference first |
| 4 | Rack modules carry the reference products' own names (TODO 305; CLAUDE.md exception "for now") | trademark risk the moment the app leaves this machine | me + you | you pick our own names (I propose a list per family), I rename in the UI, rack faces and presets |
| 5 | Product names "Max Studio / Max Voice / Max Synth ..." | "Max" is also the name of another music-software product; I did not search trademark registers | **you** + LAWYER | a trademark search before printing anything; keep the name list in one file so a rename is one change |
| 6 | Max AI "Claude - signed in" starts the buyer's own Claude Code program (`src/MaxAI.h`) | selling an app that drives a consumer subscription may break Anthropic's terms - not checked by me | **decided by you 2026-11-25: both stay (typed API key, or Claude login from a Settings button)**; the terms question stays open | before the sale ask Anthropic (or read their current terms) whether an app may start the buyer's own Claude Code; if not, the API key route is the only one |
| 7 | Bundled one-shots (`resources/Kick.wav ... Bass808.wav`, 8 files) have no recorded source | all eight are 48 kHz mono with the identical peak (29162), which looks synthesised, but nothing in the repository says so | **you** | confirm they are ours (made by us); if not, I regenerate all eight from the Max Synth drum engine (the kits of 0.1.97) |
| 8 | No signing, notarisation, installer, licence keys, updates | macOS will block an unsigned download | **you** (account) + me (scripts) | Apple Developer ID (paid yearly membership) -> I write the sign + notarise + `.pkg` / `.dmg` script and run it on your Mac; licence keys and updates after that |

## B. Things I can do now without you

1. Licence notices: a "Licences" text file inside the app bundle and the zip (from `docs/THIRD_PARTY.md` plus the licence texts), including Airwindows' text. **Next.**
2. Soundtouch replacement (A2) and the Kim model measurement (A3) - the measuring part.
3. Name list in one file; first batch of own names for the rack modules (A4, A5).
4. Factory samples regenerated (A7) if you say they are not ours.
5. Crash and stability pass: read `perf.log` / crash reports from your Mac (TODO 288, 294, 317), then fix.
6. The CPU work (TODO 301: not processing idle tracks, render-ahead): the measured gap to the reference DAW is 9.2 % vs 2.5 % stopped and 14.9 % vs 9.6 % playing.

## C. Only you can do

- Buy / decide the JUCE and Tracktion licences (A1) and the Apple Developer account (A8).
- Trademark search and the legal texts: end-user licence, privacy statement (Max AI and the model downloads send data out), refund terms (LAWYER).
- Choose the sale channel and price (own site, a store, a reseller) - it decides the licence-key and update design.
- Try each new build on your Mac and tell me what is wrong (332, 334, 337, 340, 347, 348, 352, 353 are waiting).

## D. Proposed order

1. Licence notices file (B1) - today.
2. A3 and A2 measurements, then replacements (one build each, version +1).
3. Names (A4 + A5) with you.
4. Signing and installer script (A8) when the account exists.
5. Stability and CPU rounds on the Mac builds.
6. Licences bought (A1), the sold build cut with Max AI = API key only.
