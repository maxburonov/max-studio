# Max Voice fit tools (324)
- `eqfit.py` — measured complex response of the reference's default chain from the sweep (Plugin Lab run 1); a parametric
  IIR fit was tried and failed (the reference is mixed-phase, rms error 7 dB), so the tone stage is a measured FIR.
- `firgen.py` — writes `src/MaxVoiceData.inc` (4096 taps, peak at 256, 0 dB at 1 kHz, from the −18 dBFS sweep).
- `mvraw.cpp` — raw f32 stereo through `maxdsp::MaxVoice` (latency removed): `mvraw sr intensity [17 CompModel params]`.
- `compopt_mv.py` — `compfit/compopt.py` with two fixes: `LAT=<samples>` sets the reference latency (a 1 kHz tone
  cannot be aligned by correlation), and the level-step reference is taken from `levels.wav` whatever files exist.
  Run with a `compraw` wrapper that calls `mvraw <sr> 50 ...`; reference latency 10462 (impulse peak of the sweep).
Result (default chain): levels −20.0 dB, sweep −18 dBFS −16.1 dB, attrel −8.1 dB under the reference render,
level steps 0.85 dB rms. Vocal (learnt chain, not modelled yet): −5.6 dB (−7.6 dB level-matched), without our plug-in +2.3 dB.
