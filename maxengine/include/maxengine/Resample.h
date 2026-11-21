#pragma once
// A file at another sample rate, played at the project's (ours; standard C++20).
// The conversion is a windowed-sinc interpolation worked out from the file's own frame positions - every output frame
// from the input frames around its exact place - so what comes out does not depend on how the file is read in
// pieces, and it runs where the file is read (the loader), never on the audio thread.
// The kernel: a sinc under a Kaiser window (beta 12), 32 zero-crossings each side, the cut-off at 0.94 of the lower
// rate's half (the top 6 % is the filter's slope). Measured in tests/test_resample.cpp.
#include "maxengine/Source.h"
#include <vector>

namespace maxengine
{
    // `in` as if it had been recorded at `toRate`; when its rate is already that, `in` itself comes back
    std::unique_ptr<FileReader> resampled (std::unique_ptr<FileReader> in, double toRate);
}
