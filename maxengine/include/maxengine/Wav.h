#pragma once
// WAV files in and out (ours; standard C++20): PCM 16 / 24 / 32 and 32-bit float, any channel count, read whole.
#include <string>
#include <vector>

namespace maxengine
{
    struct Audio
    {
        double sampleRate = 0;
        std::vector<std::vector<float>> ch;         // ch[channel][sample]
        size_t frames() const { return ch.empty() ? 0 : ch[0].size(); }
        int channels() const { return (int) ch.size(); }
    };

    // throw std::runtime_error with the reason
    Audio readWav (const std::string& path);
    void writeWavFloat (const std::string& path, const Audio&);      // 32-bit float
}
