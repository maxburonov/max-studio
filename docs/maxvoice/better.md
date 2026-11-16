# Max Voice — "better than the reference", measured (user 2026-11-16 23:16 / 23:17)

The user: Max Voice does not have to give back Instinct; it must give an even better result. Instinct is the baseline.
"Better" is decided by numbers on the same voices (run 3: 19 vocals, 30 s each, default settings), measured on the
processed vocal itself — `maxdsp/tools/maxvoice/lab4/quality.py`, baseline `baseline.py` / `baseline.json`
(Instinct's first 1.5 s are left out of both: it passes them unprocessed).

| criterion | what is measured | input (19 voices) | Instinct | Max Voice target |
|---|---|---|---|---|
| level the same for every voice | output loudness, spread across voices | −23.0 LUFS, sd 6.5 | −18.1 LUFS, **sd 6.6** (worst −38.5) | sd ≤ 1 LU at the chosen level |
| even, but alive | loudness range (3 s blocks, p95 − p10) | 4.3 LU | 2.2 LU (sd 1.0) | 3–5 LU, no voice under 2.5 |
| no ringing resonance | strongest narrow peak over the 1-octave average, 200 Hz–8 kHz | 13.9 dB | 12.1 dB (worst 15.5) | lower than Instinct on every voice |
| no harsh "s" | how far the sibilant moments stand over the normal tone, 4.5–10 kHz | 50.2 dB | 38.3 dB (worst 46.7) | lower than Instinct, without dulling the normal tone |
| clean lows | energy under 80 Hz | −33.5 dB | −46.5 dB (worst −32.6) | ≤ −45 dB on every voice |
| one finished tone | spread of the 1/3-octave tone across voices (level-matched) | 6.91 dB rms | 6.30 dB rms | clearly under Instinct (≤ 4 dB) |
| starts at once | unprocessed start | — | first ≈ 1.2 s dry | processed from the first sample |
| latency | | — | 10 454 samples (218 ms) | ≤ 1 / 4 of that |
| knobs that act | Drive, Air, Width, Delay / Reverb Mix, Smooth Depth, Delay Time | — | ignored (follow Intensity) | every knob shown does what it says |
| repeatable | same input, same output | — | reverb random per setting | the same render every time |

What Instinct does that is kept (measured, `lab4.md`): the learnt low cut (pitch-based), the trim-driven compressor,
the EQ shapes, the reverb / delay characters (RT60 per mode / decay), the doubler width. What is ours: whole-take
learning (not the first 8 s), loudness levelling to a target, real dynamic resonance and sibilance control, a
deterministic space.

## Prototype chain, measured (2026-11-16 23:xx) — `tools/maxvoice/lab4/mvb.cpp`, `evalb.py`
Chain (all learnt from the whole take, minimum phase, **no latency**): level trim to −21.2 LUFS → learnt low cut
(`VoiceEq`) → tone match (9 octave bells towards the measured target, iterated for overlap) → resonances (`VoiceResonances`,
up to 5 cuts, learnt after the tone match, 800 Hz – 8 kHz) → compressor (`voicelearn::compress (0)`) → air shelf +5 dB at
5 kHz → de-esser (`VoiceDeEsser`, Linkwitz-Riley split at 4.5 kHz, acts over the voice's own normal ratio) → output to −18 LUFS.

| criterion (19 voices) | Instinct | ours | |
|---|---|---|---|
| output loudness spread | sd 6.6 LU (worst −38.5) | **sd 0.1 LU** (−18.0) | better |
| loudness range | 2.2 LU | **3.2 LU** (min 1.5) | better (one voice under 2.5) |
| strongest resonance (800 Hz – 8 kHz) | 3.9 dB (worst 5.4) | **3.1 dB** (worst 4.7) | lower on 17 / 19 |
| "s" peaks re loudness | −31.7 dB (worst −28.3) | **−35.6 dB** (worst −33.3) | lower on 19 / 19 |
| normal top (not dulled) | −25.0 dB | −24.9 dB | the same |
| under 80 Hz | −46.5 dB (worst −32.6) | −47.2 dB (worst −37.8) | lower on 13 / 19, worst better |
| tone spread across voices | 6.30 dB | **5.42 dB** | better |
| latency | 218 ms | **0** | |

Metric fixes on the way (applied to both, baseline re-measured): the sibilance number is now two — how loud the "s" gets
(99th percentile of the 4.5–10 kHz band in 10 ms frames, re loudness) and the normal tone's top (median ratio) — the
first form (p98 − median of one ratio) rewarded dulling the normal tone. Resonance is read on a 1/12-octave grid
(the 3 Hz form counted the sung note's harmonics) and from 800 Hz (below it, the peaks are the most-sung notes).
Left: one voice's loudness range 1.5 LU (too even); the lows of the deepest voices; Width / Space; wiring into Max Voice.

## In Max Voice (0.1.37)
`maxdsp::MaxVoice` is now this chain (stage 3): `learnTake` learns it all from the whole take (level, low cut from the
pYIN pitch, tone match, resonances, de-esser normal, output level); the plug-in's "Learn whole song" calls it on a copy
and keeps the result in the state (`learnt`). The real class run on the 19 voices (`mvc.cpp`, `evalc.py`) gives the same
numbers as the prototype table above. With pYIN's pitch over the whole take (as in the plug-in) the low-cut rule is
2.5 → 4.6 Hz rms (max 15 Hz) against the reference's own choices — kept. TAME is a built module now (the learnt cuts and
the de-esser's reduction). Tests: maxdsp 96 cases pass (the stage-1 FIR / level-step tests replaced by: every voice to
−18 LUFS after learning, the learnt values through the project text, tone / dynamics off = the input unchanged).
