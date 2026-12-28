#pragma once
#include "Common.h"

//==============================================================================
// EBU R128 / ITU-R BS.1770 loudness meter for the master bus.
// Audio thread: K-weighting + 100 ms block energies (lock-free FIFO), true peak and
// correlation. Message thread: momentary / short-term / integrated / LRA.
class LoudnessMeter
{
public:
    static LoudnessMeter& get() { static LoudnessMeter m; return m; }

    //==============================================================================
    // audio thread
    void prepare (double newRate)
    {
        if (newRate == sampleRate) return;
        sampleRate = newRate;
        designFilters();
        blockLen = jmax (1, (int) std::round (sampleRate * 0.1));
        blockPos = 0; blockSum = 0;
        for (auto& f : st) f = {};
    }

    void process (const float* l, const float* r, int n)
    {
        if (sampleRate <= 0) return;
        float tp = truePeakRun.load (std::memory_order_relaxed);
        const float held = paused.load (std::memory_order_relaxed) ? tp : -1.0f;      // (2026-12-26, c4-10: the song's true peak stands still too)
        float tpc[2] = { tpCh[0].load (std::memory_order_relaxed), tpCh[1].load (std::memory_order_relaxed) };
        for (int i = 0; i < n; ++i)
        {
            float x[2] = { l[i], r != nullptr ? r[i] : l[i] };
            double e = 0, ky[2] {};
            for (int ch = 0; ch < 2; ++ch)
            {
                auto y = st[ch].run (x[ch], c1, c2);
                ky[ch] = y;
                e += y * y;

                // true peak: 4x oversampling with the ITU-R BS.1770-4 48-tap polyphase filter (2026-11-14, review AE6: the
                // cubic interpolation read up to 1.13 dB low at fs/4; this one is within 0.11 dB of a 32x reference,
                // sines 1-20 kHz x 33 phases, scratchpad tp_bs1770.py)
                auto& h = hist[ch];
                for (int k = 0; k < 11; ++k) h[k] = h[k + 1];
                h[11] = x[ch];
                tp = jmax (tp, std::abs (x[ch]));
                for (int p = 0; p < 4; ++p)
                {
                    float v = 0.0f;
                    for (int k = 0; k < 12; ++k) v += tpCoeffs[p][k] * h[11 - k];
                    v = std::abs (v);
                    tp = jmax (tp, v);
                    tpc[ch] = jmax (tpc[ch], v);
                }
                tpc[ch] = jmax (tpc[ch], std::abs (x[ch]));
            }
            blockSum += e;
            // the same signal folded to mono (and played on both speakers), K-weighted
            auto m = 0.5 * (ky[0] + ky[1]);
            blockMono += 2.0 * m * m;
            sumLR += (double) x[0] * x[1]; sumLL += (double) x[0] * x[0]; sumRR += (double) x[1] * x[1];

            if (++blockPos >= blockLen)
            {
                pushBlock ((float) (blockSum / blockLen), (float) (blockMono / blockLen));
                blockMono = 0;
                auto denom = std::sqrt (sumLL * sumRR);
                correlation.store (denom > 1e-12 ? (float) (sumLR / denom) : 0.0f, std::memory_order_relaxed);
                sumLR = sumLL = sumRR = 0;
                blockPos = 0; blockSum = 0;
            }
        }
        truePeakRun.store (held >= 0.0f ? held : tp, std::memory_order_relaxed);
        tpCh[0].store (tpc[0], std::memory_order_relaxed);
        tpCh[1].store (tpc[1], std::memory_order_relaxed);
    }

    // highest true peak per channel since the last call (for the L / R bars), linear
    std::pair<float, float> takeChannelPeaks() { return { tpCh[0].exchange (0.0f), tpCh[1].exchange (0.0f) }; }

    //==============================================================================
    // message thread: pull new blocks and update the numbers (call ~10x/second)
    void update()
    {
        float tmp[512];
        int n = 0;
        {
            int s1, n1, s2, n2;
            fifo.prepareToRead (fifo.getNumReady() & ~1, s1, n1, s2, n2);      // (stereo, mono) pairs
            for (int i = 0; i < n1 && n < 512; ++i) tmp[n++] = buffer[(size_t) (s1 + i)];
            for (int i = 0; i < n2 && n < 512; ++i) tmp[n++] = buffer[(size_t) (s2 + i)];
            fifo.finishedRead (n1 + n2);
        }
        if (n < 2) { idleTicks++; return; }
        idleTicks = 0;
        for (int i = 0; i + 1 < n; i += 2)
        {
            blocks.push_back (tmp[i]);
            monoBlocks.push_back (tmp[i + 1]);
            if (blocks.size() > 30) blocks.erase (blocks.begin());
            if (monoBlocks.size() > 30) monoBlocks.erase (monoBlocks.begin());
            // momentary (400 ms) + short-term (3 s) from the 100 ms blocks
            momentary = toLufs (mean (4));
            shortTerm = toLufs (mean (30));
            {
                double ms = 0, mm = 0;
                for (size_t k = 0; k < blocks.size(); ++k) { ms += blocks[k]; mm += monoBlocks[jmin (k, monoBlocks.size() - 1)]; }
                downmixDeviation = ms > 1.0e-10 ? (float) (10.0 * std::log10 (jmax (1.0e-12, mm) / ms)) : 0.0f;
            }
            if (! paused)
            {
                if (blocks.size() >= 4) addGating (mean (4));                   // 400 ms gating blocks, 75 % overlap
                if (blocks.size() >= 30) addShortTerm (shortTerm);
                maxMomentary = jmax (maxMomentary, momentary);
                if (blocks.size() >= 30) maxShortTerm = jmax (maxShortTerm, shortTerm);
                seconds += 0.1;
            }
            history.push_back (blocks.size() >= 30 ? shortTerm : momentary);
            if (history.size() > 300) history.erase (history.begin());
        }
        integrated = computeIntegrated();
        lra = computeLRA();
        truePeakDb = Decibels::gainToDecibels (truePeakRun.load(), -100.0f);
    }

    void reset()
    {
        gating.clear(); shortHistory.clear(); history.clear(); blocks.clear(); monoBlocks.clear();
        absSum = 0; absCount = 0; lraSum = 0; lraCount = 0;
        integrated = lra = -100.0f; momentary = shortTerm = -100.0f; seconds = 0;
        maxMomentary = maxShortTerm = -100.0f;
        truePeakRun.store (0.0f);
    }

    float momentary = -100, shortTerm = -100, integrated = -100, lra = -100, truePeakDb = -100;
    float maxMomentary = -100, maxShortTerm = -100;
    float downmixDeviation = 0;          // loudness of the mono fold-down minus the stereo loudness (LU)
    std::atomic<bool> paused { false };  // the integration (I, LRA, maxima, true peak, time) stands still
    double seconds = 0;
    std::vector<float> history;            // last 30 s of short-term values (10 / s)
    float getCorrelation() const { return correlation.load(); }
    bool isIdle() const { return idleTicks > 5; }

    static float toLufs (double meanSquare) { return meanSquare <= 1e-12 ? -100.0f : (float) (-0.691 + 10.0 * std::log10 (meanSquare)); }

    //==============================================================================
    // offline: integrated loudness of a whole file (for reference level matching)
    // (2026-12-26, app-13) oneChannel: a mono file counts as ONE channel, as BS.1770 and the streaming services have it (3 LU less); else as it
    // is heard here, on both speakers (level match against the mix)
    static float measureFile (AudioFormatReader& reader, bool oneChannel = false)
    {
        LoudnessMeter m;
        m.prepare (reader.sampleRate);
        const int chunk = 8192;
        const std::vector<float> none (oneChannel ? (size_t) chunk : 0, 0.0f);
        AudioBuffer<float> buf ((int) jmax (1u, reader.numChannels), chunk);
        for (int64 pos = 0; pos < reader.lengthInSamples; pos += chunk)
        {
            auto num = (int) std::min<int64> ((int64) chunk, reader.lengthInSamples - pos);
            reader.read (&buf, 0, num, pos, true, true);
            m.process (buf.getReadPointer (0), buf.getNumChannels() > 1 ? buf.getReadPointer (1) : oneChannel ? none.data() : nullptr, num);
            m.update();
        }
        m.update();
        return m.integrated;
    }

    // offline: integrated loudness and true peak (dBTP) of a buffer (one channel = played on both speakers, as the
    // file check above reads it)
    static void measureBuffer (const AudioBuffer<float>& b, double rate, float& lufs, float& truePeak, bool oneChannel = false)
    {
        const std::vector<float> none (oneChannel ? (size_t) 8192 : 0, 0.0f);
        LoudnessMeter m;
        m.prepare (rate);
        const int chunk = 8192, len = b.getNumSamples();
        for (int pos = 0; pos < len; pos += chunk)
        {
            const int num = jmin (chunk, len - pos);
            m.process (b.getReadPointer (0, pos), b.getNumChannels() > 1 ? b.getReadPointer (1, pos) : oneChannel ? none.data() : nullptr, num);
            m.update();
        }
        m.update();
        lufs = m.integrated; truePeak = m.truePeakDb;
    }

private:
    struct Biquad { double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0; };
    struct Stage
    {
        double z1a = 0, z2a = 0, z1b = 0, z2b = 0;
        double run (double x, const Biquad& f1, const Biquad& f2)
        {
            auto y1 = f1.b0 * x + z1a; z1a = f1.b1 * x - f1.a1 * y1 + z2a; z2a = f1.b2 * x - f1.a2 * y1;
            auto y2 = f2.b0 * y1 + z1b; z1b = f2.b1 * y1 - f2.a1 * y2 + z2b; z2b = f2.b2 * y1 - f2.a2 * y2;
            return y2;
        }
    };

    double sampleRate = 0;
    Biquad c1, c2;
    Stage st[2];
    float hist[2][12] {};
    static constexpr float tpCoeffs[4][12] = {
        { 0.0017089843750f, 0.0109863281250f, -0.0196533203125f, 0.0332031250000f, -0.0594482421875f, 0.1373291015625f, 0.9721679687500f, -0.1022949218750f, 0.0476074218750f, -0.0266113281250f, 0.0148925781250f, -0.0083007812500f },
        { -0.0291748046875f, 0.0292968750000f, -0.0517578125000f, 0.0891113281250f, -0.1665039062500f, 0.4650878906250f, 0.7797851562500f, -0.2003173828125f, 0.1015625000000f, -0.0582275390625f, 0.0330810546875f, -0.0189208984375f },
        { -0.0189208984375f, 0.0330810546875f, -0.0582275390625f, 0.1015625000000f, -0.2003173828125f, 0.7797851562500f, 0.4650878906250f, -0.1665039062500f, 0.0891113281250f, -0.0517578125000f, 0.0292968750000f, -0.0291748046875f },
        { -0.0083007812500f, 0.0148925781250f, -0.0266113281250f, 0.0476074218750f, -0.1022949218750f, 0.9721679687500f, 0.1373291015625f, -0.0594482421875f, 0.0332031250000f, -0.0196533203125f, 0.0109863281250f, 0.0017089843750f } };
    int blockLen = 4800, blockPos = 0;
    double blockSum = 0, blockMono = 0, sumLR = 0, sumLL = 0, sumRR = 0;
    std::atomic<float> truePeakRun { 0.0f }, correlation { 0.0f };
    std::atomic<float> tpCh[2] { { 0.0f }, { 0.0f } };

    AbstractFifo fifo { 1024 };
    std::array<float, 1024> buffer {};
    std::vector<float> blocks;             // last 30 blocks (mean square)
    std::vector<float> monoBlocks;         // the same for the mono fold-down
    std::vector<float> gating;             // 400 ms block energies for integrated
    std::vector<float> shortHistory;       // short-term values for LRA
    int idleTicks = 0;

    void pushBlock (float ms, float mono)
    {
        if (fifo.getFreeSpace() < 2) return;
        int s1, n1, s2, n2;
        fifo.prepareToWrite (2, s1, n1, s2, n2);
        float v[2] = { ms, mono };
        int k = 0;
        for (int i = 0; i < n1; ++i) buffer[(size_t) (s1 + i)] = v[k++];
        for (int i = 0; i < n2; ++i) buffer[(size_t) (s2 + i)] = v[k++];
        fifo.finishedWrite (n1 + n2);
    }

    double mean (size_t n) const
    {
        if (blocks.empty()) return 0;
        n = jmin (n, blocks.size());
        double s = 0;
        for (size_t i = blocks.size() - n; i < blocks.size(); ++i) s += blocks[i];
        return s / (double) n;
    }

    // (291) Integrated and LRA are worked out from the whole programme since the meter was reset, ~10 times a second
    // while playing. They went through every block with a log10 / pow each, and sorted the short-term history
    // each time: 3.2 ms an update after 60 minutes, growing all the time (hook "loudperf"). The same gates and
    // percentiles now come from lists kept in order as they grow and running sums: no logs, no sorting.
    // gating: the 400 ms block energies, ascending; shortHistory: the short-term values (LUFS), ascending
    double absSum = 0, lraSum = 0;      // the blocks / short-term values over the absolute gate (-70 LUFS)
    int absCount = 0, lraCount = 0;

    void addGating (float e)
    {
        gating.insert (std::upper_bound (gating.begin(), gating.end(), e), e);
        if (toLufs (e) > -70.0f) { absSum += e; ++absCount; }
    }
    void addShortTerm (float l)
    {
        shortHistory.insert (std::upper_bound (shortHistory.begin(), shortHistory.end(), l), l);
        if (l > -70.0f) { lraSum += std::pow (10.0, (l + 0.691) / 10.0); ++lraCount; }
    }

    float computeIntegrated() const
    {
        if (absCount == 0) return -100.0f;
        auto rel = toLufs (absSum / absCount) - 10.0f;
        // toLufs rises with the energy: the blocks over both gates are the end of the ordered list
        const float gate = jmax (-70.0f, rel);
        auto first = std::partition_point (gating.begin(), gating.end(), [gate] (float e) { return ! (toLufs (e) > gate); });
        double s2 = 0; int c2n = 0;
        for (auto it = first; it != gating.end(); ++it) { s2 += *it; ++c2n; }
        return c2n == 0 ? -100.0f : toLufs (s2 / c2n);
    }

    float computeLRA() const
    {
        if (lraCount < 10) return -100.0f;
        auto rel = toLufs (lraSum / lraCount) - 20.0f;
        // the values over both gates, in order: the end of the ordered list
        const float gate = jmax (-70.0f, rel);
        const auto k = (size_t) (std::upper_bound (shortHistory.begin(), shortHistory.end(), gate) - shortHistory.begin());
        const size_t m = shortHistory.size() - k;
        if (m < 10) return -100.0f;
        auto p = [&] (double q) { return shortHistory[k + (size_t) jlimit (0, (int) m - 1, (int) std::round (q * (double) (m - 1)))]; };
        return p (0.95) - p (0.10);
    }

    void designFilters()
    {
        // BS.1770 pre-filter (high shelf) + RLB high-pass, for any sample rate
        {
            double f0 = 1681.974450955533, G = 3.999843853973347, Q = 0.7071752369554196;
            auto K = std::tan (MathConstants<double>::pi * f0 / sampleRate);
            auto Vh = std::pow (10.0, G / 20.0), Vb = std::pow (Vh, 0.4996667741545416);
            auto a0 = 1.0 + K / Q + K * K;
            c1.b0 = (Vh + Vb * K / Q + K * K) / a0;
            c1.b1 = 2.0 * (K * K - Vh) / a0;
            c1.b2 = (Vh - Vb * K / Q + K * K) / a0;
            c1.a1 = 2.0 * (K * K - 1.0) / a0;
            c1.a2 = (1.0 - K / Q + K * K) / a0;
        }
        {
            double f0 = 38.13547087602444, Q = 0.5003270373238773;
            auto K = std::tan (MathConstants<double>::pi * f0 / sampleRate);
            auto a0 = 1.0 + K / Q + K * K;
            c2.b0 = 1.0; c2.b1 = -2.0; c2.b2 = 1.0;
            c2.a1 = 2.0 * (K * K - 1.0) / a0;
            c2.a2 = (1.0 - K / Q + K * K) / a0;
        }
    }
};

//==============================================================================
// Phase / stereo scope for the master strip: goniometer points (Mid up, Side across),
// correlation (-1 out of phase ... +1 mono), stereo width and L/R balance.
// The audio thread pushes L/R pairs into a lock-free ring; the UI reads them.
class PhaseScope
{
public:
    static PhaseScope& get() { static PhaseScope s; return s; }
    static constexpr int numPoints = 768;

    void push (const float* l, const float* r, int n)
    {
        if (r == nullptr) r = l;
        int s1, n1, s2, n2;
        fifo.prepareToWrite (n, s1, n1, s2, n2);
        for (int i = 0; i < n1; ++i) { ringL[(size_t) (s1 + i)] = l[i]; ringR[(size_t) (s1 + i)] = r[i]; }
        for (int i = 0; i < n2; ++i) { ringL[(size_t) (s2 + i)] = l[n1 + i]; ringR[(size_t) (s2 + i)] = r[n1 + i]; }
        fifo.finishedWrite (n1 + n2);
    }

    void update()
    {
        int ready = fifo.getNumReady();
        double sLL = 0, sRR = 0, sLR = 0, sM = 0, sS = 0;
        int count = 0;
        if (ready > 0)
        {
            int s1, n1, s2, n2;
            fifo.prepareToRead (ready, s1, n1, s2, n2);
            auto take = [&] (int start, int num)
            {
                for (int i = 0; i < num; ++i)
                {
                    auto L = ringL[(size_t) (start + i)], R = ringR[(size_t) (start + i)];
                    sLL += L * L; sRR += R * R; sLR += L * R;
                    auto m = 0.5f * (L + R), sd = 0.5f * (L - R);
                    sM += m * m; sS += sd * sd; ++count;
                    if ((count & 1) == 0) { px[(size_t) head] = (L - R) * 0.7071f; py[(size_t) head] = (L + R) * 0.7071f; head = (head + 1) % numPoints; }
                }
            };
            take (s1, n1); take (s2, n2);
            fifo.finishedRead (n1 + n2);
        }
        if (count > 0 && sLL + sRR > 1.0e-9)
        {
            auto corr = (float) (sLR / std::sqrt (jmax (1.0e-12, sLL * sRR)));
            correlation += (corr - correlation) * 0.25f;
            auto w = (float) (sS / jmax (1.0e-12, sM + sS));                // 0 mono, 0.5 wide, 1 all side
            width += (jlimit (0.0f, 1.0f, w * 2.0f) - width) * 0.2f;
            auto bal = (float) (10.0 * std::log10 (jmax (1.0e-12, sRR) / jmax (1.0e-12, sLL)));   // + = right louder
            balance += (jlimit (-12.0f, 12.0f, bal) - balance) * 0.2f;
            // auto-gain so quiet mixes still fill the scope (fast up, slow down)
            float pk = 0;
            for (int i = 0; i < numPoints; ++i) pk = jmax (pk, std::abs (px[(size_t) i]), std::abs (py[(size_t) i]));
            gain = pk > gain ? pk : gain * 0.97f + pk * 0.03f;
            idle = 0;
        }
        else if (++idle > 6)
        {
            for (int i = 0; i < numPoints; ++i) { px[(size_t) i] *= 0.6f; py[(size_t) i] *= 0.6f; }
            correlation += (0.0f - correlation) * 0.1f;
            width *= 0.9f; balance *= 0.9f;
        }
    }

    std::array<float, numPoints> px {}, py {};
    int head = 0, idle = 100;
    float correlation = 0, width = 0, balance = 0, gain = 0.1f;
    bool isIdle() const { return idle > 6; }

private:
    AbstractFifo fifo { 16384 };
    std::array<float, 16384> ringL {}, ringR {};
};

//==============================================================================
// 1/3-octave spectrum analyzer for the master strip (25 Hz … 20 kHz, 30 bands).
// Audio thread pushes a mono sum into a lock-free ring; the UI runs the FFT.
class SpectrumAnalyzer
{
public:
    static SpectrumAnalyzer& get() { static SpectrumAnalyzer s; return s; }
    static constexpr int order = 12, size = 1 << order, numBands = 30;

    void prepare (double sr) { sampleRate = sr; }

    void push (const float* l, const float* r, int n)
    {
        int s1, n1, s2, n2;
        fifo.prepareToWrite (n, s1, n1, s2, n2);
        for (int i = 0; i < n1; ++i) ring[(size_t) (s1 + i)] = r ? 0.5f * (l[i] + r[i]) : l[i];
        for (int i = 0; i < n2; ++i) ring[(size_t) (s2 + i)] = r ? 0.5f * (l[n1 + i] + r[n1 + i]) : l[n1 + i];
        fifo.finishedWrite (n1 + n2);
    }

    // call from the UI timer; returns true when new values are ready
    bool update()
    {
        int ready = fifo.getNumReady();
        if (ready > 0)
        {
            int s1, n1, s2, n2;
            fifo.prepareToRead (ready, s1, n1, s2, n2);
            auto take = [&] (int start, int num)
            {
                for (int i = 0; i < num; ++i) { window[(size_t) writePos] = ring[(size_t) (start + i)]; writePos = (writePos + 1) % size; }
            };
            take (s1, n1); take (s2, n2);
            fifo.finishedRead (n1 + n2);
            fresh += ready;
        }
        bool active = fresh > 0;
        if (fresh >= size / 4 || (active && fresh > 0))
        {
            fresh = 0;
            for (int i = 0; i < size; ++i)
                fftData[(size_t) i] = window[(size_t) ((writePos + i) % size)] * hann[(size_t) i];
            std::fill (fftData.begin() + size, fftData.end(), 0.0f);
            fft.performFrequencyOnlyForwardTransform (fftData.data());
            computeBands (true);
            silentTicks = 0;
        }
        else if (++silentTicks > 2)
            computeBands (false);       // let the bars fall when nothing plays
        return true;
    }

    float level[numBands] {}, peak[numBands] {};
    static float centre (int b) { return 25.0f * std::pow (2.0f, b / 3.0f); }   // 25 Hz … 20 kHz

    static String label (int b)
    {
        const char* l[] = { "25","31","40","50","63","80","100","125","160","200","250","315","400","500","630",
                            "800","1k","1k25","1k6","2k","2k5","3k15","4k","5k","6k3","8k","10k","12k5","16k","20k" };
        return l[b];
    }

private:
    double sampleRate = 48000.0;
    AbstractFifo fifo { 32768 };
    std::array<float, 32768> ring {};
    std::array<float, size> window {};
    std::array<float, size * 2> fftData {};
    std::array<float, size> hann {};
    juce::dsp::FFT fft { order };
    int writePos = 0, fresh = 0, silentTicks = 0;
    double peakTime[numBands] {};

public:
    // (one for the master is get(); a plugin window can keep its own)
    SpectrumAnalyzer()
    {
        for (int i = 0; i < numBands; ++i) { level[i] = -100.0f; peak[i] = -100.0f; }
        for (int i = 0; i < size; ++i) hann[(size_t) i] = 0.5f - 0.5f * std::cos (MathConstants<float>::twoPi * i / (size - 1));
    }

private:
    void computeBands (bool haveData)
    {
        auto now = Time::getMillisecondCounterHiRes();
        const float norm = 2.0f / (size * 0.5f);       // hann coherent gain ≈ 0.5
        for (int b = 0; b < numBands; ++b)
        {
            float db = -100.0f;
            if (haveData)
            {
                auto lo = centre (b) / std::pow (2.0f, 1.0f / 6.0f), hi = centre (b) * std::pow (2.0f, 1.0f / 6.0f);
                auto bin0 = jmax (1, (int) std::floor (lo * size / sampleRate));
                auto bin1 = jmin (size / 2 - 1, jmax (bin0, (int) std::ceil (hi * size / sampleRate)));
                double e = 0;
                for (int k = bin0; k <= bin1; ++k) { auto m = fftData[(size_t) k] * norm; e += (double) m * m; }
                db = (float) (10.0 * std::log10 (e + 1e-12));
            }
            // ballistics: quick rise, smooth fall
            level[b] = db > level[b] ? db : jmax (-100.0f, level[b] - 1.6f);
            if (level[b] >= peak[b]) { peak[b] = level[b]; peakTime[b] = now; }
            else if (now - peakTime[b] > 900.0) peak[b] = jmax (-100.0f, peak[b] - 0.8f);
        }
    }
};

//==============================================================================
// Draws the analyzer (used small in the master strip and full-screen on double-click)
inline void drawSpectrumFrom (Graphics& g, Rectangle<int> area, bool large, SpectrumAnalyzer& sa, int labelEvery = 0)
{
    auto& c = P();
    auto labels = area.removeFromBottom (large ? 20 : 11);
    auto scale = large ? area.removeFromLeft (34) : Rectangle<int>();
    auto r = area.toFloat();
    const float topDb = 0.0f, bottomDb = large ? -72.0f : -60.0f;
    auto toY = [&] (float db) { return r.getBottom() - jlimit (0.0f, 1.0f, (db - bottomDb) / (topDb - bottomDb)) * r.getHeight(); };

    for (float d = -6.0f; d > bottomDb; d -= (large ? 6.0f : 10.0f))
    {
        g.setColour (Colours::white.withAlpha (std::fmod (-d, 12.0f) < 0.1f ? 0.09f : 0.05f));
        g.fillRect (r.getX(), toY (d), r.getWidth(), 1.0f);
        if (large)
        {
            g.setColour (c.text3); g.setFont (FontOptions (UI::fs (10.0f)));
            g.drawText (String ((int) d), scale.withY ((int) toY (d) - 6).withHeight (12).withTrimmedRight (6), Justification::centredRight);
        }
    }

    const int n = SpectrumAnalyzer::numBands;
    auto bw = r.getWidth() / (float) n;
    // soft, modern palette: mint -> sky -> lavender -> rose, matched to the level (not the band)
    ColourGradient grad (UI::vivid (Colour (0xff86dcc6)), r.getX(), r.getBottom(), UI::vivid (Colour (0xffeea3c4)), r.getX(), r.getY(), false);
    grad.addColour (0.40, UI::vivid (Colour (0xff86b4f2)));
    grad.addColour (0.70, UI::vivid (Colour (0xffb2a4f4)));
    const float radius = large ? 3.0f : 1.5f;
    for (int b = 0; b < n; ++b)
    {
        auto x = r.getX() + b * bw + (large ? 2.5f : 0.6f);
        auto w = jmax (1.5f, bw - (large ? 5.0f : 1.6f));
        // faint track behind every band
        g.setColour (Colours::white.withAlpha (0.035f));
        g.fillRoundedRectangle (x, r.getY(), w, r.getHeight(), radius);
        auto top = toY (sa.level[b]);
        if (top < r.getBottom() - 0.5f)
        {
            auto bar = Rectangle<float> (x, top, w, r.getBottom() - top);
            g.setGradientFill (grad);
            g.fillRoundedRectangle (bar, radius);                  // solid bar (no glow around it)
            g.setOpacity (1.0f);
            g.setColour (Colours::white.withAlpha (0.22f));         // light top edge
            g.fillRoundedRectangle (bar.withHeight (jmin (bar.getHeight(), large ? 2.0f : 1.0f)), radius);
        }
        if (sa.peak[b] > bottomDb)
        {
            g.setColour (Colour (0xfff4e6c1).withAlpha (0.9f));
            g.fillRoundedRectangle (x, toY (sa.peak[b]) - 1.0f, w, large ? 2.0f : 1.2f, 1.0f);
            if (large && w > 26.0f)
            {
                g.setColour (c.text2); g.setFont (FontOptions (UI::fs (9.5f)));
                g.drawText (UI::whole (sa.peak[b]), Rectangle<float> (x, toY (sa.peak[b]) - 14.0f, w, 11.0f), Justification::centred);
            }
        }
    }

    g.setColour (c.text3); g.setFont (FontOptions (UI::fs (large ? 11.0f : 9.5f)));
    for (int b = 0; b < n; b += (labelEvery > 0 ? labelEvery : (large ? 1 : 3)))
        g.drawText (SpectrumAnalyzer::label (b), Rectangle<float> (r.getX() + b * bw - 14.0f, (float) labels.getY() + (large ? 4.0f : 0.0f), bw + 28.0f, large ? 14.0f : 10.0f), Justification::centred, false);
}

inline void drawSpectrum (Graphics& g, Rectangle<int> area, bool large) { drawSpectrumFrom (g, area, large, SpectrumAnalyzer::get()); }

//==============================================================================
// Full-screen analyzer (double-click the small one; double-click or Esc closes)
class SpectrumWindow : public DocumentWindow, private Timer, private DeletedAtShutdown
{
public:
    static void show()
    {
        auto*& w = instance();            // (2026-12-26, dsp-35: freed by JUCE before it shuts down, not by the program's end after it)
        if (w == nullptr) w = new SpectrumWindow();
        w->setVisible (true);
        w->toFront (true);
    }

    SpectrumWindow() : DocumentWindow ("Spectrum", P().bg0, DocumentWindow::closeButton | DocumentWindow::maximiseButton, true)
    {
        setUsingNativeTitleBar (true);
        setContentOwned (new View(), false);
        setResizable (true, true);
        auto* d = Desktop::getInstance().getDisplays().getPrimaryDisplay();
        setBounds (d != nullptr ? d->userArea : Rectangle<int> (0, 0, 1400, 900));
        startTimerHz (30);
    }

    ~SpectrumWindow() override { stopTimer(); instance() = nullptr; }
    void closeButtonPressed() override { setVisible (false); }

private:
    static SpectrumWindow*& instance() { static SpectrumWindow* w = nullptr; return w; }
    struct View : public Component
    {
        View() { setWantsKeyboardFocus (true); }
        void paint (Graphics& g) override
        {
            g.fillAll (Colour (0xff161616));
            auto r = getLocalBounds().reduced (24);
            auto head = r.removeFromTop (34);
            g.setColour (P().text); g.setFont (FontOptions (UI::fs (18.0f), Font::bold));
            g.drawText ("Master spectrum", head, Justification::centredLeft);
            auto& lm = LoudnessMeter::get();
            g.setColour (P().text2); g.setFont (FontOptions (UI::fs (13.0f)));
            const String none (CharPointer_UTF8 ("\xe2\x88\x92\xe2\x88\x9e"));
            g.drawText ("Short-term " + (lm.shortTerm > -70 ? String (lm.shortTerm, 1) : none) + " LUFS     Integrated "
                        + (lm.integrated > -70 ? String (lm.integrated, 1) : none) + " LUFS     True peak "
                        + (lm.truePeakDb > -70 ? String (lm.truePeakDb, 1) : none) + " dBTP     (double-click or Esc to close)",
                        head, Justification::centredRight);
            r.removeFromTop (10);
            drawSpectrum (g, r, true);
        }
        void mouseDoubleClick (const MouseEvent&) override { if (auto* w = findParentComponentOfClass<DocumentWindow>()) w->setVisible (false); }
        bool keyPressed (const KeyPress& k) override
        {
            if (k.isKeyCode (KeyPress::escapeKey)) { if (auto* w = findParentComponentOfClass<DocumentWindow>()) w->setVisible (false); return true; }
            return false;
        }
    };

    void timerCallback() override
    {
        if (! isVisible()) return;
        // keep the data flowing even if the master strip is hidden
        LoudnessMeter::get().update();
        SpectrumAnalyzer::get().update();
        if (isShowing()) repaint();       // (review DS4: not while minimised / behind another space)
    }
};
