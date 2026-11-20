#pragma once
// Offline render of a Project (ours; standard C++20): the Player run block by block into memory - the same code that
// plays in real time, so a render is what was heard.
#include "maxengine/Project.h"
#include "maxengine/Source.h"
#include "maxengine/Wav.h"

namespace maxengine
{
    struct RenderOptions { int blockSize = 512; int threads = 0; ProcessorFactory factory; ReaderFactory readers; };      // threads: workers beside the calling thread
    // stereo, project.sampleRate, round (length * sampleRate) frames; throws std::runtime_error (a missing source ...)
    Audio render (const Project&, const RenderOptions& = {});

    // how far `test` is from `reference`: the residual's RMS and peak in dB re full scale, and under the reference's RMS
    struct NullResult { double residualRmsDb = -400, residualPeakDb = -400, referenceRmsDb = -400, underReferenceDb = 0; long long frames = 0; bool sameLength = true; };
    NullResult nullTest (const Audio& reference, const Audio& test, long long skipFrames = 0);      // skipFrames: not counted at the start
}
