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
