#include "maxdsp/Tape.h"
#include "maxdsp/Finite.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace maxdsp
{
    namespace
    {
        #include "TapeData.inc"     // tapeCombos[24], tapeFir[24][4096] (tools/tapefit/gen_data.py)
        constexpr double pi = 3.14159265358979323846;

        // a plain radix-2 complex FFT (sizes are powers of two; no allocation once built)
        struct Fft
        {
            int n = 0; std::vector<int> rev; std::vector<std::complex<float>> tw;
            void init (int size)
            {
                n = size; rev.assign ((size_t) n, 0); tw.resize ((size_t) n / 2);
                int bits = 0; while ((1 << bits) < n) ++bits;
                for (int i = 0; i < n; ++i) { int r = 0; for (int b = 0; b < bits; ++b) if (i & (1 << b)) r |= 1 << (bits - 1 - b); rev[(size_t) i] = r; }
                for (int i = 0; i < n / 2; ++i) tw[(size_t) i] = std::polar (1.0f, (float) (-2.0 * pi * i / n));
            }
            void run (std::complex<float>* a, bool inverse) const
            {
                for (int i = 0; i < n; ++i) if (i < rev[(size_t) i]) std::swap (a[i], a[rev[(size_t) i]]);
                for (int len = 2; len <= n; len <<= 1)
                {
                    const int half = len / 2, step = n / len;
                    for (int i = 0; i < n; i += len)
                        for (int j = 0; j < half; ++j)
                        {
                            std::complex<float> w = tw[(size_t) (j * step)]; if (inverse) w = std::conj (w);
                            const std::complex<float> u = a[i + j], v = a[i + j + half] * w;
                            a[i + j] = u + v; a[i + j + half] = u - v;
                        }
                }
                if (inverse) { const float s = 1.0f / (float) n; for (int i = 0; i < n; ++i) a[i] *= s; }
            }
        };

        struct Shelf { double b0 = 1, b1 = 0, a1 = 0; };
        Shelf shelf (double fc, double boostDb, double fs)
        {
            // analog (1 + B s / wc) / (1 + s / wc), bilinear with prewarping
            fc = std::min (fc, 0.45 * fs);
            const double B = std::pow (10.0, boostDb / 20.0), wc = 2.0 * fs * std::tan (pi * fc / fs), k = 2.0 * fs;
            const double b0 = 1 + B * k / wc, b1 = 1 - B * k / wc, a0 = 1 + k / wc, a1 = 1 - k / wc;
            return { b0 / a0, b1 / a0, a1 / a0 };
        }
    }

    const Tape::Combo& Tape::combo (int index) { return tapeCombos[std::clamp (index, 0, numCombos - 1)]; }

    double Tape::curve (const Combo& c, double u)
    {
        const double v = u + c.a2 * u * u + c.a3 * u * u * u + c.a5 * u * u * u * u * u;
        const double lim = v >= 0 ? c.T : c.T * (1.0 + c.asym);
        return v / std::pow (1.0 + std::pow (std::abs (v / lim), (double) c.n), 1.0 / c.n);
    }

    void Tape::harmonicsAt (const Combo& c, double amp, double& gainDb, double& h2Db, double& h3Db)
    {
        // one period of a sine through the emphasis-free curve (at 1 kHz the shelf is close to flat), DFT bins 1..3
        constexpr int N = 64; double re[4] {}, im[4] {};
        for (int i = 0; i < N; ++i)
        {
            const double ph = 2 * pi * i / N, y = curve (c, amp * std::sin (ph));
            for (int k = 1; k <= 3; ++k) { re[k] += y * std::cos (k * ph); im[k] += y * std::sin (k * ph); }
        }
        const double a1 = std::hypot (re[1], im[1]) * 2 / N, a2 = std::hypot (re[2], im[2]) * 2 / N, a3 = std::hypot (re[3], im[3]) * 2 / N;
        gainDb = 20 * std::log10 (std::max (a1, 1e-12) / std::max (amp, 1e-12));
        h2Db = 20 * std::log10 (std::max (a2, 1e-12) / std::max (a1, 1e-12));
        h3Db = 20 * std::log10 (std::max (a3, 1e-12) / std::max (a1, 1e-12));
    }

    // one chain: emphasis, curve, de-emphasis and the partitioned convolution, two channels
    struct Tape::Engine
    {
        int combo = 0; Combo k {}; Shelf sh;
        double preX[2] {}, preY[2] {}, deX[2] {}, deY[2] {};
        std::vector<float> last[2], out[2];
        std::vector<std::complex<float>> fdl[2];
        std::vector<std::complex<float>> buf;
        int head = 0;
        double sumIn = 0, sumMid = 0;
        void init (int B, int N, int parts)
        {
            for (int c = 0; c < 2; ++c) { last[c].assign ((size_t) B, 0.0f); out[c].assign ((size_t) B, 0.0f); fdl[c].assign ((size_t) parts * (size_t) (N / 2 + 1), {}); }
            buf.assign ((size_t) N, {});
        }
        void clear()
        {
            for (int c = 0; c < 2; ++c) { std::fill (last[c].begin(), last[c].end(), 0.0f); std::fill (out[c].begin(), out[c].end(), 0.0f); std::fill (fdl[c].begin(), fdl[c].end(), std::complex<float> {}); preX[c] = preY[c] = deX[c] = deY[c] = 0; }
            head = 0;
        }
    };

    struct Tape::FftImpl : Fft {};
    Tape::Tape() : fft (std::make_unique<FftImpl>()) { eng[0] = std::make_unique<Engine>(); eng[1] = std::make_unique<Engine>(); }
    Tape::~Tape() = default;

    double Tape::Bp::run (double x)
    {
        const double y = b0 * x + b2 * x2 - a1 * y1 - a2 * y2;
        x2 = x1; x1 = x; y2 = y1; y1 = y; return y * norm;
    }

    double Tape::noise()
    {
        // xorshift32 -> uniform, two of them -> roughly normal (sum of 4 uniforms, unit variance)
        double s = 0;
        for (int i = 0; i < 4; ++i) { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; s += (double) rng / 4294967296.0 - 0.5; }
        return s * std::sqrt (3.0);
    }

    void Tape::prepare (double sampleRate, int maxBlockSize)
    {
        sr = sampleRate; maxBlock = std::max (1, maxBlockSize);
        const double r = sr / 48000.0;
        block = r > 1.5 ? 256 : 128;
        fftSize = 2 * block;
        pre = (int) std::lround (preTaps * r);
        firLen = (int) std::ceil (firLength * r / block) * block;
        numParts = firLen / block;
        fft->init (fftSize);
        scratchX.assign ((size_t) block, 0.0f); scratchY.assign ((size_t) block, 0.0f);
        buildKernels();
        for (auto& e : eng) e->init (block, fftSize, numParts);
        for (int c = 0; c < 2; ++c)
        {
            hist[c].assign ((size_t) firLen + (size_t) block, 0.0f);
            inBuf[c].assign ((size_t) block, 0.0f); outBuf[c].assign ((size_t) block, 0.0f);
            wowLine[c].assign (256, 0.0f);
        }
        wowBase = (int) std::ceil (6 * r);
        latency = block + pre + wowBase;
        for (int c = 0; c < 2; ++c) dryLine[c].assign ((size_t) latency + 1, 0.0f);
        fadeLen = (int) (0.025 * sr);
        // wow / flutter: delay noise in three bands (measured on the reference's 8 s sweep, 1.5 - 12 kHz part:
        // 30 ips 5.7 / 2.4 / 0.56 us rms in 1-4 / 4-10 / 10-40 Hz, 15 ips 8.7 / 3.2 / 0.97 us), at 1/16 of the rate
        const double ctlRate = sr / 16.0, f0[3] = { 2.2, 6.5, 20.0 };
        for (int b = 0; b < 3; ++b)
        {
            auto& p = wowBands[(size_t) b];
            const double w0 = 2 * pi * f0[b] / ctlRate, alpha = std::sin (w0) / (2 * 0.7), a0 = 1 + alpha;
            p = {}; p.b0 = alpha / a0; p.b2 = -alpha / a0; p.a1 = -2 * std::cos (w0) / a0; p.a2 = (1 - alpha) / a0;
            // unit-rms output for unit-variance noise: measured once
            uint32_t keep = rng; double s = 0; const int n = 1 << 17;
            for (int i = 0; i < n; ++i) { const double y = p.run (noise()); if (i > 4096) s += y * y; }
            p.norm = 1.0 / std::sqrt (s / (n - 4097)); p.x1 = p.x2 = p.y1 = p.y2 = 0; rng = keep;
        }
        setKnobs (knobs);
        reset();
    }

    void Tape::buildKernels()
    {
        const double r = sr / 48000.0, cut = std::min (1.0, r);
        const int bins = fftSize / 2 + 1;
        kernels.assign ((size_t) numCombos, {}); resampled.assign ((size_t) numCombos, {});
        std::vector<std::complex<float>> tmp ((size_t) fftSize);
        for (int ci = 0; ci < numCombos; ++ci)
        {
            const Combo& k = tapeCombos[ci];
            auto& h = resampled[(size_t) ci]; h.assign ((size_t) firLen, 0.0f);
            if (std::abs (r - 1.0) < 1e-9)
                for (int i = 0; i < firLength; ++i) h[(size_t) i] = (float) (k.fir[i] * (double) k.firScale);
            else
                for (int nidx = 0; nidx < firLen; ++nidx)
                {
                    // the response at this rate: h'[n] = h_c(n / sr) / sr, h_c band-limited from the 48 kHz taps (windowed sinc)
                    const double t = (nidx - pre) / r + preTaps; const int k0 = (int) std::floor (t);
                    double s = 0;
                    for (int j = k0 - 15; j <= k0 + 16; ++j)
                    {
                        if (j < 0 || j >= firLength) continue;
                        const double x = t - j, wv = 0.42 + 0.5 * std::cos (pi * x / 16.5) + 0.08 * std::cos (2 * pi * x / 16.5);
                        const double sn = std::abs (x) < 1e-9 ? 1.0 : std::sin (pi * cut * x) / (pi * cut * x);
                        s += k.fir[j] * (double) k.firScale * cut * sn * (std::abs (x) < 16.5 ? wv : 0.0);
                    }
                    h[(size_t) nidx] = (float) (s / r);
                }
            auto& K = kernels[(size_t) ci]; K.assign ((size_t) numParts * (size_t) bins, {});
            for (int p = 0; p < numParts; ++p)
            {
                std::fill (tmp.begin(), tmp.end(), std::complex<float> {});
                for (int i = 0; i < block; ++i) tmp[(size_t) i] = h[(size_t) (p * block + i)];
                fft->run (tmp.data(), false);
                std::copy (tmp.begin(), tmp.begin() + bins, K.begin() + (ptrdiff_t) p * bins);
            }
        }
    }

    void Tape::reset()
    {
        for (auto& e : eng) e->clear();
        curCombo = comboIndex (knobs.tape, knobs.speed, knobs.machine, knobs.bias);
        eng[active]->combo = curCombo; eng[active]->k = tapeCombos[curCombo]; eng[active]->sh = shelf (eng[active]->k.fc, eng[active]->k.boostDb, sr);
        fadeLeft = 0;
        for (int c = 0; c < 2; ++c)
        {
            std::fill (hist[c].begin(), hist[c].end(), 0.0f); std::fill (inBuf[c].begin(), inBuf[c].end(), 0.0f); std::fill (outBuf[c].begin(), outBuf[c].end(), 0.0f);
            std::fill (wowLine[c].begin(), wowLine[c].end(), 0.0f); std::fill (dryLine[c].begin(), dryLine[c].end(), 0.0f);
            for (double& v : hissState[c]) v = 0;
        }
        histPos = bufPos = wowPos = dryPos = 0; wowCur = wowStep = 0; wowCtl = 0;
        for (auto& b : wowBands) b.x1 = b.x2 = b.y1 = b.y2 = 0;
        gInS = gIn; gOutS = gOut; gMixS = gMix;
    }

    void Tape::setKnobs (const Knobs& k)
    {
        knobs = k;
        gIn = std::pow (10.0, std::clamp (k.inputDb, -18.0, 18.0) / 20.0);
        gOut = std::pow (10.0, std::clamp (k.outputDb, -18.0, 18.0) / 20.0);
        gMix = std::clamp (k.mix, 0.0, 1.0);
        const bool fast = k.speed == ips30;
        wowRmsUs = fast ? std::array<double, 3> { 5.7, 2.4, 0.56 } : std::array<double, 3> { 8.7, 3.2, 0.97 };
        const int idx = comboIndex (std::clamp (k.tape, 0, 1), std::clamp (k.speed, 0, 1), std::clamp (k.machine, 0, 1), std::clamp (k.bias, 0, 2));
        if (idx != curCombo && ! kernels.empty()) startCombo (idx);
        curCombo = idx;
    }

    void Tape::startCombo (int index)
    {
        if (kernels.empty()) { curCombo = index; return; }
        if (fadeLeft > 0) { active = 1 - active; fadeLeft = 0; }      // a change during a fade: the newer chain takes over at once
        Engine& e = *eng[1 - active];
        e.clear(); e.combo = index; e.k = tapeCombos[index]; e.sh = shelf (e.k.fc, e.k.boostDb, sr);
        // prime it with the last firLen input samples (block by block), so its convolution tail is full
        const int H = (int) hist[0].size(), nb = firLen / block;
        auto& x = scratchX; auto& y = scratchY;
        for (int b = 0; b < nb; ++b)
            for (int c = 0; c < 2; ++c)
            {
                const int start = histPos - (nb - b) * block;
                for (int i = 0; i < block; ++i) x[(size_t) i] = hist[c][(size_t) (((start + i) % H + H) % H)];
                // run the chain for this channel (the head advances after the second channel)
                auto& eng2 = e; const int bins = fftSize / 2 + 1;
                for (int i = 0; i < block; ++i)
                {
                    const double u = x[(size_t) i];
                    const double p = eng2.sh.b0 * u + eng2.sh.b1 * eng2.preX[c] - eng2.sh.a1 * eng2.preY[c]; eng2.preX[c] = u; eng2.preY[c] = p;
                    const double g = curve (eng2.k, p);
                    const double d = (g + eng2.sh.a1 * eng2.deX[c] - eng2.sh.b1 * eng2.deY[c]) / eng2.sh.b0; eng2.deX[c] = g; eng2.deY[c] = d;
                    y[(size_t) i] = (float) d;
                }
                for (int i = 0; i < block; ++i) { eng2.buf[(size_t) i] = eng2.last[c][(size_t) i]; eng2.buf[(size_t) (block + i)] = y[(size_t) i]; }
                std::copy (y.begin(), y.end(), eng2.last[c].begin());
                fft->run (eng2.buf.data(), false);
                std::copy (eng2.buf.begin(), eng2.buf.begin() + bins, eng2.fdl[c].begin() + (ptrdiff_t) eng2.head * bins);
                if (c == 1) eng2.head = (eng2.head + 1) % numParts;
            }
        fadeLeft = fadeLen;
    }

    void Tape::processBlock (int numChannels)
    {
        const int bins = fftSize / 2 + 1, H = (int) hist[0].size();
        double inSq = 0, inPk = 0;
        for (int c = 0; c < 2; ++c)
        {
            const int src = c < numChannels ? c : 0;
            for (int i = 0; i < block; ++i)
            {
                const float v = (float) inBuf[src][(size_t) i];      // (the input gain is in it)
                hist[c][(size_t) ((histPos + i) % H)] = v;
                if (c < numChannels) { inSq += (double) v * v; inPk = std::max (inPk, (double) std::abs (v)); }
            }
        }
        double sumIn = 0, sumMid = 0;
        auto runEngine = [&] (Engine& e)
        {
            for (int c = 0; c < 2; ++c)
            {
                for (int i = 0; i < block; ++i)
                {
                    const double u = hist[c][(size_t) ((histPos + i) % H)];
                    const double p = e.sh.b0 * u + e.sh.b1 * e.preX[c] - e.sh.a1 * e.preY[c]; e.preX[c] = u; e.preY[c] = p;
                    const double g = curve (e.k, p);
                    const double d = (g + e.sh.a1 * e.deX[c] - e.sh.b1 * e.deY[c]) / e.sh.b0; e.deX[c] = g; e.deY[c] = d;
                    e.buf[(size_t) i] = e.last[c][(size_t) i]; e.buf[(size_t) (block + i)] = (float) d;
                    e.last[c][(size_t) i] = (float) d;
                    if (&e == eng[active].get() && c < numChannels) { sumIn += u * u; sumMid += d * d; }
                }
                fft->run (e.buf.data(), false);
                std::copy (e.buf.begin(), e.buf.begin() + bins, e.fdl[c].begin() + (ptrdiff_t) e.head * bins);
                // Y = sum over partitions of X(now - p) * K(p)
                const auto& K = kernels[(size_t) e.combo];
                std::fill (e.buf.begin(), e.buf.end(), std::complex<float> {});
                for (int p = 0; p < numParts; ++p)
                {
                    const int slot = ((e.head - p) % numParts + numParts) % numParts;
                    const std::complex<float>* X = e.fdl[c].data() + (ptrdiff_t) slot * bins;
                    const std::complex<float>* Kp = K.data() + (ptrdiff_t) p * bins;
                    for (int b = 0; b < bins; ++b) e.buf[(size_t) b] += X[b] * Kp[b];
                }
                for (int b = 1; b < fftSize / 2; ++b) e.buf[(size_t) (fftSize - b)] = std::conj (e.buf[(size_t) b]);
                fft->run (e.buf.data(), true);
                for (int i = 0; i < block; ++i) e.out[c][(size_t) i] = e.buf[(size_t) (block + i)].real();
            }
            e.head = (e.head + 1) % numParts;
        };
        runEngine (*eng[active]);
        if (fadeLeft > 0) runEngine (*eng[1 - active]);
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < block; ++i)
            {
                float y = eng[active]->out[c][(size_t) i];
                if (fadeLeft > 0)
                {
                    const float w = 1.0f - (float) std::max (0, fadeLeft - i) / (float) fadeLen;
                    y = y * (1.0f - w) + eng[1 - active]->out[c][(size_t) i] * w;
                }
                outBuf[c][(size_t) i] = y;
            }
        if (fadeLeft > 0) { fadeLeft -= block; if (fadeLeft <= 0) { fadeLeft = 0; active = 1 - active; } }
        histPos = (histPos + block) % H;
        const double n = (double) block * std::min (numChannels, 2);
        inRmsDb.store ((float) (10 * std::log10 (inSq / n + 1e-20))); inPeakDb.store ((float) (20 * std::log10 (inPk + 1e-10)));
        if (sumIn > 1e-12) satDb.store ((float) (10 * std::log10 ((sumMid + 1e-20) / sumIn)));
    }

    void Tape::process (float* const* ch, int numChannels, int numSamples)
    {
        if (kernels.empty()) return;
        numChannels = std::min (numChannels, 2);
        silenceBadSamples (ch, numChannels, numSamples);
        const double sm = 1.0 - std::exp (-1.0 / (0.02 * sr));
        const int W = (int) wowLine[0].size(), D = (int) dryLine[0].size();
        double outSq = 0, outPk = 0;
        const bool hissEnabled = knobs.hiss == Tape::hissOn;
        const double hissAmp = hissEnabled ? std::pow (10.0, (knobs.speed == ips30 ? -70.0 : -66.0) / 20.0) : 0.0;
        for (int i = 0; i < numSamples; ++i)
        {
            gInS += (gIn - gInS) * sm; gOutS += (gOut - gOutS) * sm; gMixS += (gMix - gMixS) * sm;
            // wow: the delay's control points every 16 samples, linear between
            if (wowCtl == 0)
            {
                double us = 0;
                for (int b = 0; b < 3; ++b) us += wowBands[(size_t) b].run (noise()) * wowRmsUs[(size_t) b];
                const double target = std::clamp (us * 1e-6 * sr * std::clamp (knobs.wow, 0.0, 2.0), -(wowBase - 2.0), wowBase - 2.0);
                wowStep = (target - wowCur) / 16.0;
            }
            wowCtl = (wowCtl + 1) & 15; wowCur += wowStep;
            for (int c = 0; c < numChannels; ++c) inBuf[c][(size_t) bufPos] = (float) (ch[c][i] * gInS);     // (2026-12-26, plugins-39: per sample, it stepped per 128)
            for (int c = 0; c < numChannels; ++c)
            {
                // wet: the chain's output (one block late), then the moving delay
                wowLine[c][(size_t) wowPos] = outBuf[c][(size_t) bufPos];
                const double d = wowBase + wowCur, fi = std::floor (d), fr = d - fi;
                auto at = [&] (int k) { return (double) wowLine[c][(size_t) (((wowPos - k) % W + W) % W)]; };
                const int k0 = (int) fi;
                const double ym1 = at (k0 - 1), y0 = at (k0), y1 = at (k0 + 1), y2 = at (k0 + 2);
                const double c1 = 0.5 * (y1 - ym1), c2 = ym1 - 2.5 * y0 + 2 * y1 - 0.5 * y2, c3 = 0.5 * (y2 - ym1) + 1.5 * (y0 - y1);
                double wet = ((c3 * fr + c2) * fr + c1) * fr + y0;
                if (hissEnabled)
                {
                    // our own hiss (not measured: the reference is silent without input): white noise, gently pink
                    double* s = hissState[c]; const double w = noise();
                    s[0] = 0.99765 * s[0] + w * 0.0990460; s[1] = 0.96300 * s[1] + w * 0.2965164; s[2] = 0.57000 * s[2] + w * 1.0526913;
                    wet += hissAmp * 0.25 * (s[0] + s[1] + s[2] + w * 0.1848);
                }
                wet *= gOutS;
                // dry, delayed by the whole latency
                dryLine[c][(size_t) dryPos] = ch[c][i];
                const double dry = dryLine[c][(size_t) (((dryPos - latency) % D + D) % D)];
                const double y = dry + (wet - dry) * gMixS;
                ch[c][i] = (float) y;
                outSq += y * y; outPk = std::max (outPk, std::abs (y));
            }
            wowPos = (wowPos + 1) % W; dryPos = (dryPos + 1) % D;
            if (++bufPos == block) { bufPos = 0; processBlock (numChannels); }
        }
        if (! goodOrSilent (ch, numChannels, numSamples)) { reset(); outSq = outPk = 0; }
        if (numSamples > 0)
        {
            outRmsDb.store ((float) (10 * std::log10 (outSq / (numSamples * std::max (1, numChannels)) + 1e-20)));
            outPeakDb.store ((float) (20 * std::log10 (outPk + 1e-10)));
        }
    }
}
