// Max Match (376) on files, to try the fit on real audio before the plug-in has a window:
//   maxmatch_tool <reference vocal.wav> <our vocal.wav> <result.wav>
// reference: the vocal of a finished song (a separated stem or an a cappella), mono or stereo. Our vocal: the raw take.
// Prints the three portraits (reference / our vocal / our vocal through the fitted chain), the notes and the settings;
// writes the whole take through the chain as a stereo 32-bit float WAV.
#include "maxdsp/MaxMatch.h"
#include "maxdsp/vocal/WavIO.h"
#include <cstdint>
#include <cstdio>
#include <cstring>

using namespace maxdsp;

static bool readStereo (const char* path, std::vector<float>& L, std::vector<float>& R, double& rate, bool& stereo)
{
    vocal::Signal a, b; std::string err;
    if (! vocal::readWav (path, a, 0, &err)) { std::fprintf (stderr, "%s: %s\n", path, err.c_str()); return false; }
    stereo = vocal::readWav (path, b, 1, nullptr) && b.samples.size() == a.samples.size();
    L = a.samples; R = stereo ? b.samples : a.samples; rate = a.sampleRate; return true;
}

static bool writeStereo (const char* path, const std::vector<float>& L, const std::vector<float>& R, double rate)
{
    std::FILE* f = std::fopen (path, "wb"); if (f == nullptr) return false;
    const uint32_t n = (uint32_t) L.size(), data = n * 8, sr = (uint32_t) rate, riff = 36 + data, fmtLen = 16, byteRate = sr * 8;
    const uint16_t fmt = 3, ch = 2, align = 8, bits = 32;
    std::fwrite ("RIFF", 1, 4, f); std::fwrite (&riff, 4, 1, f); std::fwrite ("WAVEfmt ", 1, 8, f); std::fwrite (&fmtLen, 4, 1, f);
    std::fwrite (&fmt, 2, 1, f); std::fwrite (&ch, 2, 1, f); std::fwrite (&sr, 4, 1, f); std::fwrite (&byteRate, 4, 1, f); std::fwrite (&align, 2, 1, f); std::fwrite (&bits, 2, 1, f);
    std::fwrite ("data", 1, 4, f); std::fwrite (&data, 4, 1, f);
    for (uint32_t i = 0; i < n; ++i) { const float s[2] = { L[i], R[i] }; std::fwrite (s, 4, 2, f); }
    return std::fclose (f) == 0;
}

int main (int argc, char** argv)
{
    if (argc < 4) { std::fprintf (stderr, "usage: maxmatch_tool <reference vocal.wav> <our vocal.wav> <result.wav>\n"); return 2; }
    std::vector<float> rL, rR, vL, vR; double rRate = 0, vRate = 0; bool rStereo = false, vStereo = false;
    if (! readStereo (argv[1], rL, rR, rRate, rStereo) || ! readStereo (argv[2], vL, vR, vRate, vStereo)) return 1;
    const auto target = VoicePortrait::measure (rL.data(), rStereo ? rR.data() : nullptr, (int) rL.size(), rRate);
    if (! target.valid) { std::fprintf (stderr, "the reference has too little singing to measure\n"); return 1; }
    int last = -1;
    const auto f = MaxMatch::fit (vL.data(), vStereo ? vR.data() : nullptr, (int) vL.size(), vRate, target,
                                  [&] (double p) { const int pc = (int) (p * 100); if (pc / 10 != last / 10) { std::fprintf (stderr, "%d%% ", pc); last = pc; } return true; });
    std::fprintf (stderr, "\n");
    if (! f.settings.valid) { for (auto& n : f.notes) std::printf ("%s\n", n.c_str()); std::fprintf (stderr, "no fit\n"); return 1; }
    const auto &t = f.target, &b = f.before, &a = f.after;
    std::printf ("part                 reference    ours   result\n");
    std::printf ("tone difference, dB          0 %7.2f  %7.2f   (rms, 100 Hz - 12 kHz, against the reference)\n", f.toneBeforeDb, f.toneAfterDb);
    std::printf ("level spread, dB       %7.2f %7.2f  %7.2f\n", t.spreadDb, b.spreadDb, a.spreadDb);
    std::printf ("fast peaks, dB         %7.2f %7.2f  %7.2f\n", t.peakDb, b.peakDb, a.peakDb);
    std::printf ("s, dB                  %7.2f %7.2f  %7.2f\n", t.sibilanceDb, b.sibilanceDb, a.sibilanceDb);
    std::printf ("tail level, dB         %7.2f %7.2f  %7.2f   (phrase ends: %d / %d / %d)\n", t.tailDb, b.tailDb, a.tailDb, t.ends, b.ends, a.ends);
    std::printf ("tail decay, s          %7.2f %7.2f  %7.2f\n", t.decaySec, b.decaySec, a.decaySec);
    std::printf ("repeat, ms             %7.1f %7.1f  %7.1f\n", t.echoMs, b.echoMs, a.echoMs);
    std::printf ("repeat level, dB       %7.2f %7.2f  %7.2f\n", t.echoDb, b.echoDb, a.echoDb);
    std::printf ("width (side/mid), dB   %7.1f %7.1f  %7.1f\n", t.widthDb, b.widthDb, a.widthDb);
    std::printf ("loudness, LUFS         %7.2f %7.2f  %7.2f\n", t.loudnessLufs, b.loudnessLufs, a.loudnessLufs);
    for (auto& n : f.notes) std::printf ("note: %s\n", n.c_str());
    std::printf ("settings: %s\n", f.settings.toText().c_str());
    MaxMatch m; m.prepare (vRate); m.set (f.settings);
    float* ch[2] = { vL.data(), vR.data() }; const int n = (int) vL.size();
    for (int i = 0; i < n; i += 4096) { const int k = std::min (4096, n - i); m.process (ch, 2, k); ch[0] += k; ch[1] += k; }
    if (! writeStereo (argv[3], vL, vR, vRate)) { std::fprintf (stderr, "cannot write %s\n", argv[3]); return 1; }
    return 0;
}
