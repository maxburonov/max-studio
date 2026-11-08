# Max Glow vs Gem Dopamine: the null test and the fit

Data: the Plugin Lab folder on the T9 drive (`_signals/*.wav` = what went in, `Gem_Dopamine/<setting>/*.wav` = what came
out; Dopamine's latency is 32 samples at 48 kHz, found by full cross-correlation on every signal).

    g++ -O2 -std=c++20 -I../../dsp/include glowraw.cpp ../../dsp/src/Enhancer.cpp -o glowraw
    python3 null.py <params>      # residual of each signal, dB under the Dopamine render, and how much of its effect is left
    python3 opt.py <seed> <iters> # random search of the parameters, the vocal counted twice
    python3 resid.py <p,p,...>    # the residual per frequency band
    python3 lti.py <p,p,...>      # how much a fixed EQ could still remove (what is left is dynamic)

`null.py` / `opt.py` read the staged files from `/mnt/user-data/uploads/Max Studio/Plugin Lab/` (change `P` for another place).
Parameter order: lift depth knee air b0 b1 b2 b3 xLow xMid xAir speed warmth attackMs releaseMs outDb t0..t3 d0..d3.
