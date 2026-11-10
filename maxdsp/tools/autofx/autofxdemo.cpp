// autofxdemo: a vocal (wav) through Auto FX, the dry vocal and the throws mixed into one stereo wav, and a list of
// what was put where. usage: autofxdemo in.wav out.wav bpm [startSec lenSec] [seed]
#include "maxdsp/AutoFx.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <fstream>
#include <vector>
#include <string>
#include <algorithm>
struct Wav { int sr=0, ch=0, bits=0; std::vector<float> l, r; };
static bool readWav (const char* p, Wav& w)
{
    std::ifstream f (p, std::ios::binary); if (!f) return false;
    std::vector<char> d ((std::istreambuf_iterator<char> (f)), {});
    size_t pos = 12; const char* data = nullptr; size_t len = 0;
    while (pos + 8 <= d.size()) { uint32_t n; memcpy (&n, &d[pos+4], 4);
        if (!memcmp (&d[pos], "fmt ", 4)) { uint16_t c, b; uint32_t s; memcpy (&c, &d[pos+10], 2); memcpy (&s, &d[pos+12], 4); memcpy (&b, &d[pos+22], 2); w.ch=c; w.sr=s; w.bits=b; }
        if (!memcmp (&d[pos], "data", 4)) { data = &d[pos+8]; len = std::min ((size_t) n, d.size()-pos-8); break; }
        pos += 8 + n + (n & 1); }
    if (!data) return false;
    int bps = w.bits/8; size_t frames = len / (bps*w.ch); w.l.resize (frames); w.r.resize (frames);
    for (size_t i = 0; i < frames; ++i) for (int c = 0; c < std::min (2, w.ch); ++c) {
        const unsigned char* q = (const unsigned char*) data + (i*w.ch + c)*bps; double v;
        if (bps == 2) v = (int16_t) (q[0] | q[1]<<8) / 32768.0; else if (bps == 3) { int32_t x = q[0] | q[1]<<8 | q[2]<<16; if (x & 0x800000) x |= ~0xffffff; v = x / 8388608.0; }
        else { float fl; memcpy (&fl, q, 4); v = w.bits == 32 ? fl : 0; }
        (c == 0 ? w.l : w.r)[i] = (float) v; }
    if (w.ch == 1) w.r = w.l;
    return true;
}
static void writeWav (const char* p, const Wav& w)
{
    FILE* f = fopen (p, "wb"); uint32_t n = (uint32_t) w.l.size(), dl = n*4; uint16_t ch=2,b=16,fmt=1,al=4; uint32_t sr=w.sr, br=sr*4, sz=36+dl, fl=16;
    fwrite ("RIFF",1,4,f); fwrite (&sz,4,1,f); fwrite ("WAVEfmt ",1,8,f); fwrite (&fl,4,1,f); fwrite (&fmt,2,1,f); fwrite (&ch,2,1,f); fwrite (&sr,4,1,f); fwrite (&br,4,1,f); fwrite (&al,2,1,f); fwrite (&b,2,1,f); fwrite ("data",1,4,f); fwrite (&dl,4,1,f);
    for (uint32_t i = 0; i < n; ++i) { int16_t a = (int16_t) std::lround (std::max (-1.f, std::min (1.f, w.l[i])) * 32767), c = (int16_t) std::lround (std::max (-1.f, std::min (1.f, w.r[i])) * 32767); fwrite (&a,2,1,f); fwrite (&c,2,1,f); }
    fclose (f);
}

int main (int argc, char** argv)
{
    if (argc < 4) { printf ("autofxdemo in.wav out.wav bpm [startSec lenSec] [seed]\n"); return 1; }
    Wav w; if (! readWav (argv[1], w)) { printf ("cannot read\n"); return 1; }
    const double bpm = atof (argv[3]);
    const double st = argc > 5 ? atof (argv[4]) : 0.0, ln = argc > 5 ? atof (argv[5]) : 1e9;
    const size_t a = (size_t) std::min ((double) w.l.size(), st * w.sr), b = (size_t) std::min ((double) w.l.size(), (st + ln) * w.sr);
    std::vector<float> mono (b - a);
    for (size_t i = a; i < b; ++i) mono[i - a] = 0.5f * (w.l[i] + w.r[i]);
    namespace af = maxdsp::autofx;
    auto ph = af::findPhrases (mono.data(), mono.size(), w.sr);
    af::Settings s; if (argc > 6) s.seed = (uint32_t) atoi (argv[6]);
    if (const char* st = getenv ("AFX_STYLE")) s.style = (af::Style) atoi (st);
    // AFX_ONLY="15,16,0": only these kinds on; AFX_WASH / AFX_PUMP: their densities
    if (const char* o = getenv ("AFX_ONLY")) { for (int k = 0; k < af::numKinds; ++k) s.on[k] = false; std::string q = o; size_t a = 0; while (a < q.size()) { s.on[atoi (q.c_str() + a)] = true; a = q.find (',', a); if (a == std::string::npos) break; ++a; } }
    if (const char* v = getenv ("AFX_WASH")) s.washDensity = atof (v);
    if (const char* v = getenv ("AFX_PUMP")) s.pumpDensity = atof (v);
    // the song's own settings (a known key and tempo): AFX_KEY="tonic,minor" (0 = C), densities, variety, levels
    if (const char* v = getenv ("AFX_KEY")) { s.keyTonic = atoi (v); const char* c = strchr (v, ','); s.keyMinor = c && atoi (c + 1) != 0; }
    if (const char* v = getenv ("AFX_DENS")) s.density = atof (v);
    if (const char* v = getenv ("AFX_UNDER")) s.underDensity = atof (v);
    if (const char* v = getenv ("AFX_START")) s.startDensity = atof (v);
    if (const char* v = getenv ("AFX_FILL")) s.fillDensity = atof (v);
    if (const char* v = getenv ("AFX_VARIETY")) s.variety = atoi (v);
    if (const char* v = getenv ("AFX_UVARIETY")) s.underVariety = atoi (v);
    if (const char* v = getenv ("AFX_LEVEL")) s.levelDb = atof (v);
    if (const char* v = getenv ("AFX_ULEVEL")) s.underLevelDb = atof (v);   // 0 auto, 1 energetic, 2 classic, 3 manual
    const int bpb = getenv ("AFX_BPB") ? atoi (getenv ("AFX_BPB")) : 4;
    const double first = getenv ("AFX_FIRST") ? atof (getenv ("AFX_FIRST")) : 0.0;   // where beat 0 (a bar line) is
    auto tm = af::TempoMap::constant (bpm, first, bpb);
    auto ev = af::generate (mono.data(), mono.size(), w.sr, ph, tm, s);
    Wav o; o.sr = w.sr; o.l.assign (mono.begin(), mono.end()); o.r = o.l;
    // the dry vocal a little to the front: -1 dB, the throws as made
    for (auto& v : o.l) v *= 0.89f;
    for (auto& v : o.r) v *= 0.89f;
    Wav fx; fx.sr = w.sr; fx.l.assign (o.l.size(), 0.f); fx.r = fx.l;   // the FX alone (out.wav -> out_fx.wav)
    for (auto& e : ev)
    {
        const size_t at = (size_t) (e.start * w.sr);
        if (at + e.left.size() > o.l.size()) { o.l.resize (at + e.left.size(), 0.f); o.r.resize (at + e.left.size(), 0.f); }
        if (at + e.left.size() > fx.l.size()) { fx.l.resize (at + e.left.size(), 0.f); fx.r.resize (at + e.left.size(), 0.f); }
        for (size_t i = 0; i < e.left.size(); ++i) { o.l[at + i] += e.left[i]; o.r[at + i] += e.right[i]; fx.l[at + i] += e.left[i]; fx.r[at + i] += e.right[i]; }
        printf ("%7.2f s  phrase %2d  %s\n", e.start, e.phrase, e.label.c_str());
    }
    float pk = 0; for (size_t i = 0; i < o.l.size(); ++i) pk = std::max (pk, std::max (std::abs (o.l[i]), std::abs (o.r[i])));
    if (pk > 0.97f) { const float g = 0.97f / pk; for (auto& v : o.l) v *= g; for (auto& v : o.r) v *= g; }
    writeWav (argv[2], o);
    { std::string q = argv[2]; const auto d = q.rfind ('.'); q = q.substr (0, d) + "_fx.wav"; writeWav (q.c_str(), fx); }
    printf ("%zu phrases, %zu events, %.1f s\n", ph.size(), ev.size(), o.l.size() / (double) w.sr);
}
