#pragma once
// Offline render of a Project (ours; standard C++20). v0: the reference path - one thread, block by block, the same
// arithmetic the real-time graph will use (docs/engine/PLAN.md part 2 puts it on a multi-threaded graph).
#include "maxengine/Project.h"
#include "maxengine/Wav.h"

namespace maxengine
{
    struct RenderOptions { int blockSize = 512; };
    // stereo, project.sampleRate, round (length * sampleRate) frames; throws std::runtime_error (a missing source ...)
    Audio render (const Project&, const RenderOptions& = {});

    // how far `test` is from `reference`: the residual's RMS and peak in dB re full scale, and under the reference's RMS
    struct NullResult { double residualRmsDb = -400, residualPeakDb = -400, referenceRmsDb = -400, underReferenceDb = 0; long long frames = 0; bool sameLength = true; };
    NullResult nullTest (const Audio& reference, const Audio& test);
}
