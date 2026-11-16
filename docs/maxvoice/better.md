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

## Tame: static, dynamic and spectral modes (0.1.38, user 2026-11-16 23:51-23:53) — `evalm.py`, `spt.cpp`
- **Static** (the learnt cuts all the time) and **dynamic** (each learnt band cuts only while it stands over its learnt
  normal level over its octave, up to 2× the learnt depth) — no latency.
- **Spectral** (ours): STFT 1024 / hop 256, sqrt-Hann; per frame the detection power (smoothed ~20 ms) → peak envelope
  (max over ±1/12 octave, at least ±120 Hz: it rides the harmonics) against its own 1-octave average; over 1.5 dB → cut
  1:1 up to 12 dB, 300 Hz – 18 kHz, attack 3 ms / release 80 ms per bin, 5-bin smoothing; the learnt static cuts stay in
  front; the air shelf +2 dB in this mode (the spectral cut takes ~2 dB off the top). Latency 1024 samples (21 ms at 48 k).
  At 0 % it gives the input back to −146 dB.
- A new measure, **resonance moment by moment**: 43 ms frames, the 1/3-octave level on a 1/12-octave grid 1–8 kHz over
  its ±0.75-octave average, each voiced frame's strongest, 90th percentile.

| 19 voices | moment resonance p90 | long-term resonance | normal top | "s" peaks | moment resonance under Instinct |
|---|---|---|---|---|---|
| Instinct | 5.97 dB | 3.86 dB | −25.1 | −31.7 | — |
| static | 6.01 | 3.12 | −24.9 | −35.6 | 8 / 19 |
| dynamic | 6.01 | 3.60 | −24.8 | −35.8 | 8 / 19 |
| **spectral** (default) | **5.33** | **2.77** | −25.8 | −35.5 | **19 / 19** |

## Learning from 15–20 s instead of the whole song (`mvs.cpp`, `evals.py`; 16 full-length vocals, 97–359 s)
| learnt from | output level error (worst) | trim vs whole | long-term resonance |
|---|---|---|---|
| the whole song | 0.1 dB | — | 3.32 |
| the first 15 / 20 s sung | **4.5 / 4.5 dB** (mean +1.2 dB loud) | 3.9 / 3.7 dB rms | 3.81 / 3.88 |
| 15 / 20 s spread over the song (2 s pieces) | 0.6 / 1.3 dB | 1.1 / 0.8 dB rms | 3.67 / 3.74 |
The first 15–20 s are not enough (a song's start is quieter / different); 15–20 s taken across the whole song nearly are.
"Learn whole song" reads the clips from disk (it does not play them), so the whole song costs seconds, not minutes - kept.

## Full, natural, strong (user 2026-11-17 00:58) — `evalf.py`, 0.1.39
| 19 voices | body (150–500 Hz re 1–4 kHz) | peak over loudness (lower = denser) | loudness range | tone changed |
|---|---|---|---|---|
| input | +8.2 dB (sd 6.8) | 12.6 dB | 4.3 LU | — |
| Instinct | +7.3 dB (sd 4.3) | 11.2 dB (worst 12.0) | 2.3 LU | 3.6 dB |
| Max Voice 0.1.38 | +9.5 dB (sd 2.7) | 12.8 dB (worst 15.9) | 3.2 LU | 3.7 dB |
| **Max Voice 0.1.39** (+ peak stage) | **+10.5 dB** (sd 2.6) | **10.8 dB** (worst 12.3) | **2.5 LU** | 3.8 dB |
The peak stage (ours): stereo-linked, soft knee 3 dB, attack 0.3 ms, release 15 ms, ceiling learnt 8 dB over the voice's
own loudness (9 / 10 dB tried: less dense; 7 dB: LRA 2.4). Fuller and denser than the reference with more loudness
range left; the moment resonances still under the reference on 19 / 19 (5.32 vs 5.97 dB), "s" peaks −34.0 vs −31.7.

## Mud ("bubnit") band (user 2026-11-17 01:51, 0.1.41) — `VoiceMud`, `evalmud.py`
Learnt per voice: where its boom sits (150–600 Hz, the strongest 1/3 octave in its boomiest fifth of moments) and its normal
balance of that band against 1–4 kHz (read with the band's own detectors). While the voice goes boomier than its normal by more
than 1 dB, the band (Q 1.2) comes down 1.5:1, up to 8 dB (100 % Tame). Measured, 19 voices, 43 ms voiced frames, 150–600 Hz
over 1–4 kHz: body (median) / how far the boomy moments (p90) stand over the voice's own body:
| | body | boom over body | worst |
|---|---|---|---|
| input | +12.3 dB | 11.85 dB | 18.4 |
| Instinct | +8.8 dB | 10.65 dB | 14.9 |
| Max Voice without the band | +12.5 dB | 11.41 dB | 16.4 |
| **Max Voice 0.1.41** | **+11.8 dB** (fuller) | **10.42 dB** | **14.6** |

## The top, by band (`evalair.py`, dB re loudness, 19 voices)
| | 2–4.5k | 4.5–8k | 8–12k | 12–16k | 16–20k |
|---|---|---|---|---|---|
| input | −25.6 | −30.5 | −29.9 | −38.0 | −52.6 |
| Instinct | −22.5 | −26.6 | −26.4 | −32.5 | −44.6 |
| Max Voice 0.1.41 | −24.1 | −27.9 | −29.3 | −38.9 | −53.2 |
Measured, the top is under the reference's; against the dry voice it adds +2.6 dB at 4.5–8 kHz.

## COLOR (2026-11-17, VoiceColor, 0.1.43)
Method: tools/maxvoice/lab4/evalcol.py + mvcol.cpp - 19 voices x 30 s through the whole chain (learnt, Tame spectral), COLOR
off (drive 0) against each setting. "added" = what COLOR adds (output minus the level-matched off output, dB under it; it
includes the mode's warmth shelf); peak-loud = the highest sample over the integrated loudness (whole 28.5 s, so higher than
the peak stage's PLR above).

| setting      | added  | LUFS   | peak-loud | s peaks | air    | moment res |
|--------------|--------|--------|-----------|---------|--------|------------|
| off          | -      | -18.46 | 14.25     | -33.28  | -25.02 | 5.32       |
| console 20   | -31.7  | -18.36 | 13.76     | -33.31  | -24.99 | 5.34       |
| tube 20 (default) | -25.8 | -18.21 | 13.55 | -33.37  | -25.05 | 5.35       |
| tape 20      | -25.7  | -18.35 | 13.92     | -33.38  | -25.09 | 5.33       |
| console 60   | -20.7  | -18.18 | 12.51     | -33.55  | -24.97 | 5.41       |
| tube 100     | -11.5  | -19.26 | 11.71     | -32.85  | -24.12 | 5.28       |

At the default the voice gets 0.7 dB denser (peaks over loudness) with "s" peaks, air and resonances unchanged (<= 0.1 dB):
the harmonics do not bring harshness back after Tame. The reference's own Saturate Drive did nothing measurable (renders at
Drive 0 / 50 / 100 identical to 20); its harmonics at -12 dBFS (H2 -35, H3 -56) are matched by CONSOLE 20 (-35.1 / -54.8).

## SPACE (2026-11-17, VoiceSpace, 0.1.44)
The reference's reverb is randomised per setting (it cannot be nulled, lab4.md); ours is matched on what can be measured
and made to sit better: echo and reverb high-passed (200 / 250 Hz) and damped, ducked while the voice sings.
Tests (tests/test_voicespace.cpp): wet off = the input (< 1e-7); the echo lands at 375.0 ms (1/8 dotted, 120 BPM) on L,
750.0 ms on R; RT60 at 1 kHz (Schroeder, -5..-25 dB) within 6 % of the Decay set in all 4 rooms at 1 / 1.8 / 3 s; stable
at feedback 100 % / 12 s; duck 100 under a -10 dBFS voice: wet -12.0 dB.
On the Lab's voice.wav (looped to 15 s, then silence; tools/maxvoice/lab4/evalspace.py + mvspace.cpp, ours shifted by the
spectral Tame's 1024 samples). Tail = mid energy 0.3 s after the voice re the voice; wet under the voice = output minus
the output with SPACE off, in the 100 ms blocks where the voice is within 20 dB of its loudest:

| | tail 0.3 s | RT60 | side/mid tail | side/mid singing | wet under the voice |
|---|---|---|---|---|---|
| reference default | -19.8 dB | 3.1 s | -2.3 dB | -21.1 dB | (not separable) |
| ours hall 1.8 s, duck 80 (default) | -20.6 dB | 1.9 s | +0.9 dB | -22.2 dB | -21.7 dB |
| ours hall 1.8 s, duck 0 | -19.4 dB | 1.8 s | +0.3 dB | -13.4 dB | -12.4 dB |
| ours hall 3.1 s, duck 60 | -19.2 dB | 3.4 s | +2.1 dB | -17.9 dB | -18.0 dB |

Default levels (kEchoAutoDb -14, kReverbAutoDb -12 at Intensity 50 %) put the space in the gaps where the reference's is
(-20.6 vs -19.8 dB), as wide; the duck keeps it 9 dB lower under the words than without it, and the decay is shorter
(1.9 vs 3.1 s, the approved design's 1.8 s), so the words are not smeared.
