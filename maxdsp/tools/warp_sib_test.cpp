// (2026-12-23) a vocal through the warp reader's own steps (a restart at every marker), to hear / measure what S and SH become.
// usage: warp_sib_test in.wav out.wav markers.txt fadeMs   (markers: "source warped" seconds per line; fadeMs 0 = the old hard cut)
// built by warp_sib_test.sh once with the old and once with the new stretcher code
#define main harness_main
#include "stretch_harness.cpp"
#undef main

struct Reader            // = TimeStretchReader
{
    Reader (const std::vector<std::vector<float>>& s, int sr) : src (s), nch ((int) s.size()), st (sr, 256, nch, true) { fifo.resize ((size_t) nch); }
    void setSpeed (double r) { speed = r; st.setSpeedAndPitch ((float) (1.0 / r), 0.0f); }
    void setPosition (long long t)
    {
        st.reset(); st.setSpeedAndPitch ((float) (1.0 / speed), 0.0f); for (auto& f : fifo) f.clear();
        const long long back = std::max (0LL, t - st.getLatencySamples()); in = back;
        long long drop = st.getPrimeDiscard ((int) (t - back));
        while (drop > 0) { feed(); auto n = std::min<long long> (drop, (long long) fifo[0].size()); for (auto& f : fifo) f.erase (f.begin(), f.begin() + n); drop -= n; }
    }
    void feed()
    {
        const int need = st.getFramesNeeded();
        std::vector<std::vector<float>> ib ((size_t) nch, std::vector<float> ((size_t) need)), ob ((size_t) nch, std::vector<float> (256));
        std::vector<const float*> ip; std::vector<float*> op;
        for (int c = 0; c < nch; ++c) { for (int i = 0; i < need; ++i) if (in + i >= 0 && in + i < (long long) src[(size_t) c].size()) ib[(size_t) c][(size_t) i] = src[(size_t) c][(size_t) (in + i)]; ip.push_back (ib[(size_t) c].data()); op.push_back (ob[(size_t) c].data()); }
        in += need; const int got = st.processData (ip.data(), need, op.data());
        for (int c = 0; c < nch; ++c) fifo[(size_t) c].insert (fifo[(size_t) c].end(), ob[(size_t) c].begin(), ob[(size_t) c].begin() + got);
    }
    std::vector<std::vector<float>> read (long long n)
    {
        while ((long long) fifo[0].size() < n) feed();
        std::vector<std::vector<float>> o;
        for (auto& f : fifo) { o.emplace_back (f.begin(), f.begin() + n); f.erase (f.begin(), f.begin() + n); }
        return o;
    }
    const std::vector<std::vector<float>>& src; int nch; SoloistStretcher st; std::vector<std::vector<float>> fifo; long long in = 0; double speed = 1.0;
};

int main (int argc, char** argv)
{
    if (argc < 5) return 1;
    std::vector<std::vector<float>> in; int sr = 0; if (! readWav (argv[1], in, sr)) return 1;
    auto m = readMarkers (argv[3]); const long long F = std::lround (std::atof (argv[4]) * 0.001 * sr);
    Reader r (in, sr); std::vector<std::vector<float>> out (in.size());
    auto put = [&] (const std::vector<std::vector<float>>& p) { for (size_t c = 0; c < p.size(); ++c) out[c].insert (out[c].end(), p[c].begin(), p[c].end()); };
    auto S = [&] (double t) { return std::llround (t * sr); };
    for (size_t i = 0; i + 1 < m.size(); ++i)
    {
        const double sp = (m[i + 1].first - m[i].first) / (m[i + 1].second - m[i].second);
        long long len = S (m[i + 1].second) - S (m[i].second);
        const long long f = i == 0 ? 0 : F;
        if (f > 0)
        {
            auto a = r.read (f); r.setSpeed (sp); r.setPosition (S (m[i].first) - std::llround (f * sp)); auto b = r.read (f);
            double ab = 0, aa = 0, bb = 0; for (long long k = 0; k < f; ++k) { ab += a[0][k] * b[0][k]; aa += a[0][k] * a[0][k]; bb += b[0][k] * b[0][k]; }
            const double c0 = aa * bb > 1e-18 ? std::clamp (ab / std::sqrt (aa * bb), 0.0, 1.0) : 1.0;
            for (size_t c = 0; c < a.size(); ++c) for (long long k = 0; k < f; ++k)
            { const double w = 0.5 - 0.5 * std::cos (M_PI * (k + 0.5) / f), u = 1 - w; a[c][(size_t) k] = (float) ((a[c][(size_t) k] * u + b[c][(size_t) k] * w) / std::sqrt (w * w + u * u + 2 * c0 * w * u)); }
            put (a);
        }
        else { r.setSpeed (sp); r.setPosition (S (m[i].first)); }
        if (i + 2 < m.size()) len -= F;
        put (r.read (len));
    }
    writeWav (argv[2], out, sr); return 0;
}
