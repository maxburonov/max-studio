#pragma once
// Offline render of a Project (ours; standard C++20): the Player run block by block into memory - the same code that
// plays in real time, so a render is what was heard.
#include "maxengine/Project.h"
#include "maxengine/Source.h"
#include "maxengine/Wav.h"

namespace maxengine
{
    struct RenderOptions { int blockSize = 512; int threads = 0; ProcessorFactory factory; ReaderFactory readers;
        // frames played before the project's start and thrown away (the song not running yet): processors with a
        // life of their own - a reverb's modulation, a look-ahead - are then where today's engine has them at the
        // start of its renders (it runs 0.5 s, rounded up to whole blocks, first)
        long long preRollFrames = 0; };      // threads: workers beside the calling thread
    // stereo, project.sampleRate, round (length * sampleRate) frames; throws std::runtime_error (a missing source ...)
    Audio render (const Project&, const RenderOptions& = {});

    // how far `test` is from `reference`: the residual's RMS and peak in dB re full scale, and under the reference's RMS
    struct NullResult { double residualRmsDb = -400, residualPeakDb = -400, referenceRmsDb = -400, underReferenceDb = 0; long long frames = 0; bool sameLength = true; };
    NullResult nullTest (const Audio& reference, const Audio& test, long long skipFrames = 0);      // skipFrames: not counted at the start
    // the audio below `cutoffHz` (a 127-tap windowed sinc, no delay): for a null test of the band two engines agree to
    // play - today's engine turns the top of the band down in every clip (measured in the app, 2026-11-22)
    Audio lowPassed (const Audio&, double cutoffHz);
}
