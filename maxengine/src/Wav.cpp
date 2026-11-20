#include "maxengine/Wav.h"
#include <cstdint>
#include <cstring>
#include <fstream>
#include <stdexcept>

namespace maxengine
{
    namespace
    {
        template <typename T> T rd (const unsigned char* p) { T v; std::memcpy (&v, p, sizeof (T)); return v; }      // (little-endian hosts)
        template <typename T> void wr (std::ofstream& f, T v) { f.write ((const char*) &v, sizeof (T)); }
    }

    Audio readWav (const std::string& path)
    {
        std::ifstream f (path, std::ios::binary);
        if (! f) throw std::runtime_error ("cannot open " + path);
        std::vector<unsigned char> d ((std::istreambuf_iterator<char> (f)), std::istreambuf_iterator<char>());
        if (d.size() < 12 || std::memcmp (d.data(), "RIFF", 4) != 0 || std::memcmp (d.data() + 8, "WAVE", 4) != 0)
            throw std::runtime_error (path + " is not a WAV file");
        Audio a;
        int format = 0, channels = 0, bits = 0;
        size_t pos = 12;
        while (pos + 8 <= d.size())
        {
            const auto size = (size_t) rd<uint32_t> (d.data() + pos + 4);
            const unsigned char* body = d.data() + pos + 8;
            const size_t have = std::min (size, d.size() - pos - 8);
            if (std::memcmp (d.data() + pos, "fmt ", 4) == 0 && have >= 16)
            {
                format = rd<uint16_t> (body); channels = rd<uint16_t> (body + 2);
                a.sampleRate = rd<uint32_t> (body + 4); bits = rd<uint16_t> (body + 14);
                if (format == 0xfffe && have >= 26) format = rd<uint16_t> (body + 24);      // WAVE_FORMAT_EXTENSIBLE: the sub-format
            }
            else if (std::memcmp (d.data() + pos, "data", 4) == 0)
            {
                if (channels <= 0 || bits <= 0) throw std::runtime_error (path + ": the data comes before the format");
                const size_t bytes = (size_t) bits / 8, n = have / (bytes * (size_t) channels);
                a.ch.assign ((size_t) channels, std::vector<float> (n));
                for (size_t i = 0; i < n; ++i)
                    for (int c = 0; c < channels; ++c)
                    {
                        const unsigned char* p = body + (i * (size_t) channels + (size_t) c) * bytes;
                        float v = 0;
                        if (format == 3 && bits == 32) v = rd<float> (p);
                        else if (format == 1 && bits == 16) v = (float) rd<int16_t> (p) / 32768.0f;
                        else if (format == 1 && bits == 24) v = (float) ((int32_t) ((uint32_t) p[0] << 8 | (uint32_t) p[1] << 16 | (uint32_t) p[2] << 24) >> 8) / 8388608.0f;
                        else if (format == 1 && bits == 32) v = (float) ((double) rd<int32_t> (p) / 2147483648.0);
                        else throw std::runtime_error (path + ": a WAV format we do not read (format " + std::to_string (format) + ", " + std::to_string (bits) + " bit)");
                        a.ch[(size_t) c][i] = v;
                    }
                return a;
            }
            pos += 8 + size + (size & 1);
        }
        throw std::runtime_error (path + ": no audio data");
    }

    void writeWavFloat (const std::string& path, const Audio& a)
    {
        std::ofstream f (path, std::ios::binary);
        if (! f) throw std::runtime_error ("cannot write " + path);
        const uint32_t channels = (uint32_t) a.channels(), n = (uint32_t) a.frames(), bytes = n * channels * 4;
        f.write ("RIFF", 4); wr<uint32_t> (f, 36 + bytes); f.write ("WAVEfmt ", 8);
        wr<uint32_t> (f, 16); wr<uint16_t> (f, 3); wr<uint16_t> (f, (uint16_t) channels);
        wr<uint32_t> (f, (uint32_t) a.sampleRate); wr<uint32_t> (f, (uint32_t) a.sampleRate * channels * 4);
        wr<uint16_t> (f, (uint16_t) (channels * 4)); wr<uint16_t> (f, 32);
        f.write ("data", 4); wr<uint32_t> (f, bytes);
        std::vector<float> row (channels);
        for (uint32_t i = 0; i < n; ++i)
        {
            for (uint32_t c = 0; c < channels; ++c) row[c] = a.ch[c][i];
            f.write ((const char*) row.data(), (std::streamsize) (channels * 4));
        }
    }
}
