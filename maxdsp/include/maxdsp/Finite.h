#pragma once
// (2026-12-26, c8-3) one bad sample from a broken plug-in in front stayed in the filters for good. Before the work: what is
// not a number, or louder than any sound (1e15), counts as silence. After it: is the output still good (if not, reset)?
#include <algorithm>
#include <cmath>

namespace maxdsp
{
    inline void silenceBadSamples (float* const* ch, int numChannels, int numSamples)
    {
        for (int c = 0; c < numChannels; ++c)
            if (ch[c] != nullptr) for (int i = 0; i < numSamples; ++i) if (! (std::abs (ch[c][i]) < 1.0e15f)) ch[c][i] = 0.0f;
    }
    // false: the output was bad and is silent now; the caller resets itself
    inline bool goodOrSilent (float* const* ch, int numChannels, int numSamples)
    {
        bool good = true;
        for (int c = 0; c < numChannels && good; ++c) if (ch[c] != nullptr) for (int i = 0; i < numSamples; ++i) if (! std::isfinite (ch[c][i])) { good = false; break; }
        if (! good) for (int c = 0; c < numChannels; ++c) if (ch[c] != nullptr) std::fill (ch[c], ch[c] + numSamples, 0.0f);
        return good;
    }
}
