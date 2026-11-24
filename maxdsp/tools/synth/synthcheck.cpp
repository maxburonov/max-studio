// Max Synth quality gate and level calibration. For every factory sound: render a typical phrase, measure, and judge.
#include <algorithm>
//   synthcheck [--trims out.inc] [--wav dir]
// Checks (all measured, none assumed): finite, no clipping above the soft limiter, DC, silence, loudness (RMS of the held part),
// harshness (energy 6-16 kHz against the whole), the tail (the sound must die after release), level spread across the bank.
#include "maxdsp/SynthPresets.h"
#include <cmath>
#include <complex>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
using namespace maxdsp::synth;

static void fft (std::vector<std::complex<double>>& a)
{
    const int n = (int) a.size();
    for (int i = 1, j = 0; i < n; ++i) { int bit = n >> 1; for (; j & bit; bit >>= 1) j ^= bit; j ^= bit; if (i < j) std::swap (a[(size_t) i], a[(size_t) j]); }
    for (int len = 2; len <= n; len <<= 1) { const double ang = -2.0 * 3.14159265358979 / len; std::complex<double> wl (std::cos (ang), std::sin (ang));
        for (int i = 0; i < n; i += len) { std::complex<double> w (1, 0); for (int k = 0; k < len / 2; ++k) { auto u = a[(size_t) (i + k)], v = a[(size_t) (i + k + len / 2)] * w; a[(size_t) (i + k)] = u + v; a[(size_t) (i + k + len / 2)] = u - v; w *= wl; } } }
}
static void writeWav (const std::string& path, const std::vector<float>& l, const std::vector<float>& r, int sr)
{
    FILE* f = std::fopen (path.c_str(), "wb"); if (!f) return; const int n = (int) l.size(); const int bytes = n * 4;
    auto w32 = [&] (uint32_t v) { std::fwrite (&v, 4, 1, f); }; auto w16 = [&] (uint16_t v) { std::fwrite (&v, 2, 1, f); };
    std::fwrite ("RIFF", 1, 4, f); w32 (36 + bytes); std::fwrite ("WAVEfmt ", 1, 8, f); w32 (16); w16 (1); w16 (2); w32 (sr); w32 (sr * 4); w16 (4); w16 (16); std::fwrite ("data", 1, 4, f); w32 (bytes);
    for (int i = 0; i < n; ++i) { for (float x : { l[(size_t) i], r[(size_t) i] }) { const int16_t s = (int16_t) std::lround (std::max (-1.0f, std::min (1.0f, x)) * 32767.0f); std::fwrite (&s, 2, 1, f); } }
    std::fclose (f);
}

struct Result { bool perc; double peak, rms, dc, hf, tail, centroid; bool fin, silent; };

static Result run (const Preset& pr, float master, int sr, std::vector<float>* oL, std::vector<float>* oR)
{
    Engine e; e.prepare (sr, 512); Patch p = pr.patch; p.master = master; e.setPatch (p); e.setTempo (118);
    const bool mono = p.mode != 0 || p.voices <= 1; const bool low = pr.category == "Bass"; const bool high = pr.category == "Flutes" || pr.category == "Leads";
    std::vector<int> notes = mono ? std::vector<int> { low ? 41 : (high ? 72 : 60) } : (pr.category == "Stabs" || pr.category == "Keys" || pr.category == "Pads" || pr.category == "Strings" || pr.category == "Brass" || pr.category == "Choir & Vox" || pr.category == "Atmos & FX") ? std::vector<int> { 48, 55, 60, 64, 67 } : std::vector<int> { 60 };
    if (p.arp.on) notes = { 48, 55 };
    const int hold = (int) (3.0 * sr), tail = (int) (5.0 * sr), total = hold + tail;
    std::vector<float> L ((size_t) total), R ((size_t) total);
    for (int n : notes) e.noteOn (n, 0.85f);
    for (int i = 0; i < total; i += 512) { if (i >= hold && i - 512 < hold) for (int n : notes) e.noteOff (n); e.process (L.data() + i, R.data() + i, std::min (512, total - i)); }
    Result r {}; r.fin = true;
    for (int i = 0; i < total; ++i) { if (!std::isfinite (L[(size_t) i]) || !std::isfinite (R[(size_t) i])) r.fin = false; r.peak = std::max ({ r.peak, (double) std::fabs (L[(size_t) i]), (double) std::fabs (R[(size_t) i]) }); }
    // RMS of the loudest 1 s window of the held part
    const bool perc = !p.arp.on && p.amp.s < 0.35f && p.amp.d < 2.5f;     // a short sound is judged on its loudest 0.3 s
    double best = 0; const int w = perc ? (int) (0.3 * sr) : sr; for (int s = 0; s + w <= hold; s += sr / 20) { double a = 0; for (int i = s; i < s + w; ++i) a += 0.5 * (L[(size_t) i] * L[(size_t) i] + R[(size_t) i] * R[(size_t) i]); best = std::max (best, a / w); }
    r.rms = std::sqrt (best);
    double dc = 0; for (int i = hold / 2; i < hold; ++i) dc += 0.5 * (L[(size_t) i] + R[(size_t) i]); r.dc = dc / (hold / 2);
    double t = 0; for (int i = total - sr / 2; i < total; ++i) t += 0.5 * (L[(size_t) i] * L[(size_t) i] + R[(size_t) i] * R[(size_t) i]); r.tail = std::sqrt (t / (sr / 2));
    r.silent = r.rms < 1e-3; r.perc = perc;
    const int n = 16384; std::vector<std::complex<double>> a ((size_t) n); const int start = (int) (1.0 * sr);
    for (int i = 0; i < n; ++i) a[(size_t) i] = (0.5 * (L[(size_t) (start + i)] + R[(size_t) (start + i)])) * (0.5 - 0.5 * std::cos (2 * 3.14159265 * i / n));
    fft (a); double tot = 0, hi = 0, cen = 0, cw = 0;
    for (int k = 1; k < n / 2; ++k) { const double f = k * (double) sr / n, m = std::norm (a[(size_t) k]); tot += m; cen += f * m; cw += m; if (f >= 6000 && f <= 16000) hi += m; }
    r.hf = 10.0 * std::log10 ((hi + 1e-20) / (tot + 1e-20)); r.centroid = cen / std::max (1e-20, cw);
    if (oL) { *oL = L; *oR = R; } return r;
}

int main (int argc, char** argv)
{
    std::string trimsPath, wavDir; for (int i = 1; i < argc; ++i) { if (!std::strcmp (argv[i], "--trims") && i + 1 < argc) trimsPath = argv[++i]; else if (!std::strcmp (argv[i], "--wav") && i + 1 < argc) wavDir = argv[++i]; }
    const int sr = 48000; auto bank = factoryPresets(); const double target = std::pow (10.0, -19.0 / 20.0), targetPerc = std::pow (10.0, -16.0 / 20.0);
    std::ofstream trims; if (!trimsPath.empty()) trims.open (trimsPath);
    int bad = 0; std::printf ("%-24s %-12s %6s %6s %7s %6s %7s %8s  %s\n", "sound", "category", "peak", "rmsdB", "hf dB", "dc", "tail", "centroid", "verdict");
    for (auto& pr : bank)
    {
        auto r0 = run (pr, 0.7f, sr, nullptr, nullptr);
        float m = r0.rms > 1e-6 ? (float) (0.7 * (r0.perc ? targetPerc : target) / r0.rms) : 0.7f; m = std::min (2.6f, std::max (0.12f, m));
        std::vector<float> L, R; auto r = run (pr, m, sr, nullptr, nullptr);
        for (int it = 0; it < 6; ++it)      // the loudness target, but never past a peak of 0.88 (the soft limiter must stay a safety, not a sound)
        {
            const double want = (r.perc ? targetPerc : target) / r.rms, lim = (r.peak > 0.95 ? 0.6 : 0.88) / std::max (1e-6, r.peak);   // in the limiter the peak no longer tells the level: step well back
            const double k = std::min (want, lim); if (std::fabs (k - 1.0) < 0.01) break;
            m = (float) std::min (8.0, std::max (0.1, m * k)); r = run (pr, m, sr, nullptr, nullptr);
        }
        if (!wavDir.empty()) r = run (pr, m, sr, &L, &R);
        std::string why;
        if (!r.fin) why += "NaN ";
        if (r.silent) why += "silent ";
        if (r.peak > 0.985) why += "clip ";
        if (std::fabs (r.dc) > 0.004) why += "dc ";
        // limits follow the measured share above 6 kHz of commercial previews (docs/synth/mixfit.md: leads -10, plucks -19, pads -29 dB), kept a little under them
        const double hfLim = pr.category == "Leads" ? -11.5 : pr.category == "Flutes" ? -16.0 : (pr.category == "Plucks" || pr.category == "Stabs" || pr.category == "Arp & Seq") ? -19.5 : -22.0; if (r.hf > hfLim && pr.category != "Drums" && (pr.patch.a.on || pr.patch.b.on)) why += "harsh ";   // a hat is meant to live above 6 kHz
        if (r.tail > 0.002) why += "no-decay ";
        { const double dB = 20 * std::log10 (r.rms / (r.perc ? targetPerc : target)); if (dB > 2.0 || (dB < -2.0 && r.peak < 0.8)) why += "level "; }
        bad += !why.empty();
        std::printf ("%-24s %-12s %6.3f %6.1f %7.1f %6.4f %7.4f %8.0f  %s\n", pr.name.c_str(), pr.category.c_str(), r.peak, 20 * std::log10 (r.rms + 1e-12), r.hf, r.dc, r.tail, r.centroid, why.empty() ? "ok" : why.c_str());
        if (trims) { char b[64]; std::snprintf (b, sizeof b, "%.4f", m); trims << "    { \"" << pr.name << "\", " << b << "f },\n"; }
        if (!wavDir.empty()) { std::string n = pr.name; for (auto& c : n) if (c == ' ') c = '_'; writeWav (wavDir + "/" + n + ".wav", L, R, sr); }
    }
    std::printf ("\n%d sounds, %d flagged\n", (int) bank.size(), bad);
    return bad ? 1 : 0;
}
