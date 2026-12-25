#pragma once
// included from Plugins.h (the master Monitor plugin feeds both)

//==============================================================================
// High-resolution master spectrum: 16384-point FFT (about 3 Hz per bin at 48 kHz), read out on a
// smooth logarithmic scale of 1024 points from 20 Hz to 20 kHz, so every frequency in between is
// visible (not only 100 / 200 / 300 Hz bands). Used by the big analyzer window and by the phone.
class HQSpectrum
{
public:
    static HQSpectrum& get() { static HQSpectrum s; return s; }
    static constexpr int order = 14, size = 1 << order, points = 1024;
    static constexpr float fMin = 20.0f, fMax = 20000.0f;

    std::atomic<int> users { 0 };      // nothing is pushed while nobody looks (saves the audio thread)

    void prepare (double sr) { sampleRate = sr; }

    void push (const float* l, const float* r, int n)
    {
        if (users.load() <= 0) return;
        int s1, n1, s2, n2;
        fifo.prepareToWrite (n, s1, n1, s2, n2);
        for (int i = 0; i < n1; ++i) ring[(size_t) (s1 + i)] = r ? 0.5f * (l[i] + r[i]) : l[i];
        for (int i = 0; i < n2; ++i) ring[(size_t) (s2 + i)] = r ? 0.5f * (l[n1 + i] + r[n1 + i]) : l[n1 + i];
        fifo.finishedWrite (n1 + n2);
    }

    static float freqAt (float i) { return fMin * std::pow (fMax / fMin, i / (float) (points - 1)); }
    static float indexOf (float hz) { return (float) (points - 1) * std::log (jmax (fMin, hz) / fMin) / std::log (fMax / fMin); }

    // drains the incoming audio and refreshes db[] / hold[]; safe to call from several threads
    // (each caller gets a copy of the latest curve)
    int update (std::vector<float>& outDb, std::vector<float>& outHold)
    {
        const std::scoped_lock sl (lock);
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
        auto now = Time::getMillisecondCounterHiRes();
        auto dt = jlimit (0.0, 0.2, (now - lastTime) / 1000.0);
        lastTime = now;
        if (fresh >= size / 16)
        {
            fresh = 0;
            for (int i = 0; i < size; ++i)
                fftData[(size_t) i] = window[(size_t) ((writePos + i) % size)] * hann[(size_t) i];
            std::fill (fftData.begin() + size, fftData.end(), 0.0f);
            fft.performFrequencyOnlyForwardTransform (fftData.data());
            const float norm = 2.0f / (size * 0.5f);         // a full-scale sine reads 0 dB
            const float binHz = (float) sampleRate / (float) size;
            for (int p = 0; p < points; ++p)
            {
                // the loudest bin inside this point's share of the scale (interpolated when the point is
                // narrower than one bin, so the low end is smooth, not stepped)
                auto f0 = freqAt ((float) p - 0.5f), f1 = freqAt ((float) p + 0.5f);
                auto b0 = f0 / binHz, b1 = f1 / binHz;
                float m = 0;
                if (b1 - b0 < 1.0f)
                {
                    auto bc = freqAt ((float) p) / binHz;
                    auto k = jlimit (1, size / 2 - 2, (int) bc);
                    auto t = bc - (float) k;
                    m = fftData[(size_t) k] * (1.0f - t) + fftData[(size_t) k + 1] * t;
                }
                else
                    for (int k = jmax (1, (int) b0); k <= jmin (size / 2 - 1, (int) b1); ++k) m = jmax (m, fftData[(size_t) k]);
                auto d = 20.0f * std::log10 (m * norm + 1.0e-7f);
                // ballistics: quick rise, smooth fall (about 24 dB per second)
                level[(size_t) p] = d > level[(size_t) p] ? d : jmax (d, level[(size_t) p] - (float) (24.0 * dt * 4.0));
            }
            findPeaks (binHz, norm);
            ++frame;
        }
        else if (fresh == 0 && dt > 0)
            for (auto& v : level) v = jmax (-120.0f, v - (float) (24.0 * dt));          // silence: let it fall
        for (int p = 0; p < points; ++p)
        {
            if (level[(size_t) p] >= hold[(size_t) p]) { hold[(size_t) p] = level[(size_t) p]; holdTime[(size_t) p] = now; }
            else if (now - holdTime[(size_t) p] > 2000.0) hold[(size_t) p] = jmax (-120.0f, hold[(size_t) p] - (float) (12.0 * dt));
        }
        outDb.assign (level.begin(), level.end());
        outHold.assign (hold.begin(), hold.end());
        return frame;
    }

    double getSampleRate() const { return sampleRate; }

    // the three strongest peaks of the last frame, at least a third of an octave apart, with their exact
    // frequency (interpolated between FFT bins, so 440 Hz reads 440.0, not the nearest point of the scale)
    struct Peak { float hz = 0, db = -120; };
    std::array<Peak, 3> getPeaks() { const std::scoped_lock sl (lock); return peaks; }

    static String noteName (float hz)
    {
        static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        auto midi = 69.0f + 12.0f * std::log2 (jmax (1.0f, hz) / 440.0f);
        auto n = (int) std::lround (midi);
        auto cents = (int) std::lround ((midi - (float) n) * 100.0f);
        return String (names[((n % 12) + 12) % 12]) + String (n / 12 - 5 + Prefs::middleC()) + (cents == 0 ? String() : (cents > 0 ? " +" : " ") + String (cents) + "c");
    }

private:
    std::array<Peak, 3> peaks {};

    void findPeaks (float binHz, float norm)
    {
        std::vector<int> cand;
        for (int p = 2; p < points - 2; ++p)
        {
            auto v = level[(size_t) p];
            if (v > level[(size_t) p - 1] && v >= level[(size_t) p + 1] && v > -100.0f) cand.push_back (p);
        }
        std::sort (cand.begin(), cand.end(), [this] (int a, int b) { return level[(size_t) a] > level[(size_t) b]; });
        int n = 0;
        std::array<Peak, 3> out {};
        for (auto p : cand)
        {
            // the real top among the bins around this point, then a parabola through the top three bins
            auto k0 = (int) std::lround (freqAt ((float) p) / binHz);
            int best = -1; float bestM = 0;
            for (int k = jmax (2, k0 - 4); k <= jmin (size / 2 - 3, k0 + 4); ++k)
                if (fftData[(size_t) k] > bestM) { bestM = fftData[(size_t) k]; best = k; }
            if (best < 0) continue;
            auto lg = [&] (int k) { return 20.0f * std::log10 (fftData[(size_t) k] * norm + 1.0e-9f); };
            auto a = lg (best - 1), b = lg (best), c = lg (best + 1);
            auto den = a - 2.0f * b + c;
            auto d = std::abs (den) > 1.0e-6f ? 0.5f * (a - c) / den : 0.0f;
            Peak pk { ((float) best + d) * binHz, b - 0.25f * (a - c) * d };
            bool far = true;
            for (int j = 0; j < n; ++j) if (std::abs (std::log2 (pk.hz / out[(size_t) j].hz)) < 1.0f / 3.0f) far = false;
            if (! far) continue;
            out[(size_t) n++] = pk;
            if (n == 3) break;
        }
        peaks = out;
    }

    HQSpectrum()
    {
        level.fill (-120.0f); hold.fill (-120.0f); holdTime.fill (0.0);
        for (int i = 0; i < size; ++i) hann[(size_t) i] = 0.5f - 0.5f * std::cos (MathConstants<float>::twoPi * i / (size - 1));
    }
    std::mutex lock;
    double sampleRate = 48000.0, lastTime = 0;
    AbstractFifo fifo { 65536 };
    std::array<float, 65536> ring {};
    std::array<float, size> window {}, hann {};
    std::array<float, size * 2> fftData {};
    std::array<float, points> level {}, hold {};
    std::array<double, points> holdTime {};
    juce::dsp::FFT fft { order };
    int writePos = 0, fresh = 0, frame = 0;
};

//==============================================================================
// The master mix for listeners on the network (16-bit stereo, the device's sample rate).
// The audio thread only copies into a ring; the stream server reads it on its own thread.
class AudioTap
{
public:
    static AudioTap& get() { static AudioTap t; return t; }
    std::atomic<int> listeners { 0 };
    std::atomic<double> sampleRate { 48000.0 };

    void push (const float* l, const float* r, int n)
    {
        if (listeners.load() <= 0) return;
        int s1, n1, s2, n2;
        fifo.prepareToWrite (n, s1, n1, s2, n2);
        auto put = [&] (int dst, int src, int num)
        {
            for (int i = 0; i < num; ++i)
            {
                auto a = l[src + i], b = r != nullptr ? r[src + i] : a;
                data[(size_t) (dst + i) * 2]     = (int16) jlimit (-32767, 32767, (int) (a * 32767.0f));
                data[(size_t) (dst + i) * 2 + 1] = (int16) jlimit (-32767, 32767, (int) (b * 32767.0f));
            }
        };
        put (s1, 0, n1); put (s2, n1, n2);
        fifo.finishedWrite (n1 + n2);
    }

    // takes up to maxFrames frames (interleaved L R) for one reader; returns how many
    int read (std::vector<int16>& out, int maxFrames)
    {
        const std::scoped_lock sl (lock);
        int ready = jmin (fifo.getNumReady(), maxFrames);
        out.resize ((size_t) ready * 2);
        if (ready <= 0) return 0;
        int s1, n1, s2, n2;
        fifo.prepareToRead (ready, s1, n1, s2, n2);
        std::memcpy (out.data(), data.data() + s1 * 2, (size_t) n1 * 2 * sizeof (int16));
        if (n2 > 0) std::memcpy (out.data() + n1 * 2, data.data() + s2 * 2, (size_t) n2 * 2 * sizeof (int16));
        fifo.finishedRead (n1 + n2);
        return ready;
    }

    // drops what is waiting, from the reading side (a reset of the whole FIFO raced the audio thread's writes)
    void clear() { const std::scoped_lock sl (lock); fifo.finishedRead (fifo.getNumReady()); }

private:
    AudioTap() = default;
    std::mutex lock;
    static constexpr int capacity = 96000 * 2;      // 2 s at 96 kHz
    AbstractFifo fifo { capacity };
    std::array<int16, (size_t) capacity * 2> data {};
};

//==============================================================================
// Per-channel level of the master (sample peak and RMS), for the L / R meters of the dashboard
class LevelTap
{
public:
    static LevelTap& get() { static LevelTap t; return t; }
    std::atomic<int> users { 0 };

    void push (const float* l, const float* r, int n)
    {
        if (users.load() <= 0) return;
        const float* ch[2] = { l, r != nullptr ? r : l };
        for (int c = 0; c < 2; ++c)
        {
            float pk = 0; double sq = 0;
            for (int i = 0; i < n; ++i) { auto v = std::abs (ch[c][i]); pk = jmax (pk, v); sq += (double) v * v; }
            // (read-modify-write as one step each: take() on the message thread may run between them)
            for (float cur = peak[c].load(); pk > cur && ! peak[c].compare_exchange_weak (cur, pk);) {}
            sumSq[c].fetch_add (sq);
        }
        count.fetch_add (n);
    }

    // message thread: peak since last time, mean square since last time
    void take (float pk[2], double ms[2])
    {
        auto n = jmax (1, count.exchange (0));
        for (int c = 0; c < 2; ++c) { pk[c] = peak[c].exchange (0.0f); ms[c] = sumSq[c].exchange (0.0) / n; }
    }

private:
    std::atomic<float> peak[2] { { 0.0f }, { 0.0f } };
    std::atomic<double> sumSq[2] { { 0.0 }, { 0.0 } };
    std::atomic<int> count { 0 };
};

