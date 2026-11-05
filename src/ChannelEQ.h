#pragma once
#include "Common.h"

//==============================================================================
// Max Studio Channel EQ: 8 bands - High Pass (6 / 12 / 24 / 48 dB/oct), Low Shelf, 4 Bells, High Shelf, Low Pass -
// and an output gain. Minimum-phase IIR (no latency), coefficients in double, parameter moves glide in 32-sample
// steps (no zipper noise on automation). A band whose gain is 0 dB costs nothing.
namespace ChannelEQ
{
    enum Kind { highPass, lowShelf, bell, highShelf, lowPass };
    constexpr int numBands = 8;
    inline Kind kindOf (int band) { const Kind k[] = { highPass, lowShelf, bell, bell, bell, bell, highShelf, lowPass }; return k[jlimit (0, 7, band)]; }
    inline const char* bandName (int band)
    {
        const char* n[] = { "High Pass", "Low Shelf", "Bell 1", "Bell 2", "Bell 3", "Bell 4", "High Shelf", "Low Pass" };
        return n[jlimit (0, 7, band)];
    }

    struct BandParams
    {
        bool on = true;
        float freq = 1000.0f, gainDb = 0.0f, q = 0.71f;
        int slope = 1;                         // HP / LP: 0 = 6, 1 = 12, 2 = 24, 3 = 48 dB/oct
        bool operator== (const BandParams& o) const { return on == o.on && freq == o.freq && gainDb == o.gainDb && q == o.q && slope == o.slope; }
    };

    inline BandParams defaults (int band)
    {
        BandParams b;
        switch (band)
        {
            case 0: b.on = false; b.freq = 30.0f;    b.q = 0.71f; b.slope = 2; break;
            case 1:               b.freq = 80.0f;    b.q = 0.71f; break;
            case 2:               b.freq = 200.0f;   b.q = 1.0f;  break;
            case 3:               b.freq = 600.0f;   b.q = 1.0f;  break;
            case 4:               b.freq = 2000.0f;  b.q = 1.0f;  break;
            case 5:               b.freq = 5000.0f;  b.q = 1.0f;  break;
            case 6:               b.freq = 10000.0f; b.q = 0.71f; break;
            default: b.on = false; b.freq = 18000.0f; b.q = 0.71f; b.slope = 2; break;
        }
        return b;
    }

    // a biquad section (RBJ cookbook), normalised a0 = 1
    struct Coeffs { double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0; };

    inline std::complex<double> responseOf (const Coeffs& c, double w)
    {
        const std::complex<double> z1 = std::polar (1.0, -w), z2 = std::polar (1.0, -2.0 * w);
        return (c.b0 + c.b1 * z1 + c.b2 * z2) / (1.0 + c.a1 * z1 + c.a2 * z2);
    }

    // the sections one band needs (up to 4: a 48 dB/oct filter); an empty list = the band does nothing
    inline int sectionsFor (int band, const BandParams& p, double sr, Coeffs* out)
    {
        if (! p.on) return 0;
        const auto kind = kindOf (band);
        const double f = jlimit (10.0, sr * 0.49, (double) p.freq);
        const double w0 = MathConstants<double>::twoPi * f / sr, cw = std::cos (w0), sw = std::sin (w0);
        const double A = std::pow (10.0, p.gainDb / 40.0);
        auto set = [] (Coeffs& c, double b0, double b1, double b2, double a0, double a1, double a2)
        {
            c.b0 = b0 / a0; c.b1 = b1 / a0; c.b2 = b2 / a0; c.a1 = a1 / a0; c.a2 = a2 / a0;
        };
        auto pass = [&] (Coeffs& c, double q, bool high)
        {
            const double alpha = sw / (2.0 * q);
            if (high) set (c, (1 + cw) / 2, -(1 + cw), (1 + cw) / 2, 1 + alpha, -2 * cw, 1 - alpha);
            else      set (c, (1 - cw) / 2, 1 - cw, (1 - cw) / 2, 1 + alpha, -2 * cw, 1 - alpha);
        };
        auto firstOrder = [&] (Coeffs& c, bool high)
        {
            const double k = std::tan (w0 / 2.0);
            if (high) set (c, 1.0, -1.0, 0.0, 1.0 + k, k - 1.0, 0.0);
            else      set (c, k, k, 0.0, 1.0 + k, k - 1.0, 0.0);
        };
        switch (kind)
        {
            case highPass:
            case lowPass:
            {
                const bool high = kind == highPass;
                const double qk = (double) p.q / 0.7071;          // the user's Q shapes the last (resonant) section
                switch (jlimit (0, 3, p.slope))
                {
                    case 0: firstOrder (out[0], high); return 1;
                    case 1: pass (out[0], (double) p.q, high); return 1;
                    case 2: pass (out[0], 0.5412, high); pass (out[1], 1.3066 * qk, high); return 2;
                    default:
                        pass (out[0], 0.5098, high); pass (out[1], 0.6013, high); pass (out[2], 0.9000, high); pass (out[3], 2.5629 * qk, high);
                        return 4;
                }
            }
            case bell:
            {
                if (std::abs (p.gainDb) < 0.01f) return 0;
                const double alpha = sw / (2.0 * jmax (0.05, (double) p.q));
                set (out[0], 1 + alpha * A, -2 * cw, 1 - alpha * A, 1 + alpha / A, -2 * cw, 1 - alpha / A);
                return 1;
            }
            case lowShelf:
            case highShelf:
            {
                if (std::abs (p.gainDb) < 0.01f) return 0;
                const double alpha = sw / (2.0 * jmax (0.05, (double) p.q));
                const double sa = 2.0 * std::sqrt (A) * alpha;
                if (kind == lowShelf)
                    set (out[0], A * ((A + 1) - (A - 1) * cw + sa), 2 * A * ((A - 1) - (A + 1) * cw), A * ((A + 1) - (A - 1) * cw - sa),
                                 (A + 1) + (A - 1) * cw + sa, -2 * ((A - 1) + (A + 1) * cw), (A + 1) + (A - 1) * cw - sa);
                else
                    set (out[0], A * ((A + 1) + (A - 1) * cw + sa), -2 * A * ((A - 1) + (A + 1) * cw), A * ((A + 1) + (A - 1) * cw - sa),
                                 (A + 1) - (A - 1) * cw + sa, 2 * ((A - 1) - (A + 1) * cw), (A + 1) - (A - 1) * cw - sa);
                return 1;
            }
        }
        return 0;
    }

    // the curve the editor draws: gain in dB at a frequency, for one band or (band < 0) all of them
    inline double magnitudeDb (const std::array<BandParams, numBands>& bands, double freq, double sr, int onlyBand = -1)
    {
        const double w = MathConstants<double>::twoPi * jlimit (1.0, sr * 0.5, freq) / sr;
        std::complex<double> h (1.0, 0.0);
        Coeffs c[4];
        for (int b = 0; b < numBands; ++b)
        {
            if (onlyBand >= 0 && b != onlyBand) continue;
            const int n = sectionsFor (b, bands[(size_t) b], sr, c);
            for (int i = 0; i < n; ++i) h *= responseOf (c[i], w);
        }
        return 20.0 * std::log10 (jmax (1.0e-9, std::abs (h)));
    }

    //==========================================================================
    // the audio part, on its own (the plugin and the self-test use it)
    struct Core
    {
        void prepare (double sampleRate) { sr = sampleRate; reset(); current = target; dirty = true; }
        void reset() { for (auto& b : state) for (auto& s : b) s = {}; }
        void setBand (int b, const BandParams& p) { target[(size_t) b] = p; }
        void setOutputDb (float db) { outTarget = db; }
        const std::array<BandParams, numBands>& targets() const { return target; }

        void process (float* const* ch, int numChannels, int numSamples)
        {
            numChannels = jmin (2, numChannels);
            for (int start = 0; start < numSamples; start += chunk)
            {
                const int n = jmin (chunk, numSamples - start);
                glide();
                for (int c = 0; c < numChannels; ++c)
                {
                    auto* d = ch[c] + start;
                    for (int s = 0; s < numSections; ++s)
                    {
                        const auto& k = sec[s];
                        auto& z = state[(size_t) c][(size_t) s];
                        for (int i = 0; i < n; ++i)
                        {
                            const double x = d[i];
                            const double y = k.b0 * x + z.z1;
                            z.z1 = k.b1 * x - k.a1 * y + z.z2;
                            z.z2 = k.b2 * x - k.a2 * y;
                            d[i] = (float) y;
                        }
                    }
                    if (std::abs (outGain - 1.0f) > 1.0e-6f || std::abs (outGain - lastOutGain) > 1.0e-6f)
                    {
                        const float g0 = lastOutGain, step = (outGain - lastOutGain) / (float) n;
                        for (int i = 0; i < n; ++i) d[i] *= g0 + step * (float) i;
                    }
                }
                lastOutGain = outGain;
            }
            // denormals: the states die down to exactly nothing in silence
            for (auto& b : state) for (auto& z : b) { if (std::abs (z.z1) < 1.0e-20) z.z1 = 0; if (std::abs (z.z2) < 1.0e-20) z.z2 = 0; }
        }

        int activeSections() const { return numSections; }

    private:
        static constexpr int chunk = 32, maxSections = 4 * numBands;
        struct Z { double z1 = 0, z2 = 0; };
        double sr = 44100.0;
        std::array<BandParams, numBands> target, current;
        float outTarget = 0.0f, outDb = 0.0f, outGain = 1.0f, lastOutGain = 1.0f;
        Coeffs sec[maxSections];
        int numSections = 0;
        std::array<std::array<Z, maxSections>, 2> state {};
        int sectionBand[maxSections] {};
        int sectionCount[numBands] {};
        bool dirty = true;

        // the parameters move towards their targets (frequency on a log scale), the sections are rebuilt while
        // anything is still moving; a band that changes how many sections it has starts its states afresh
        void glide()
        {
            constexpr float k = 0.35f;     // per 32 samples: ~90 % of the way in 5 steps (~3.6 ms at 44.1 kHz)
            bool moving = dirty;
            for (int b = 0; b < numBands; ++b)
            {
                auto& c = current[(size_t) b];
                const auto& t = target[(size_t) b];
                if (c == t) continue;
                moving = true;
                if (c.on != t.on || c.slope != t.slope) { c = t; continue; }
                auto approach = [k] (float& v, float to, float eps) { v += (to - v) * k; if (std::abs (to - v) < eps) v = to; };
                float lf = std::log (c.freq);
                approach (lf, std::log (t.freq), 1.0e-4f);
                c.freq = std::abs (lf - std::log (t.freq)) < 1.0e-4f ? t.freq : std::exp (lf);
                approach (c.gainDb, t.gainDb, 0.005f);
                approach (c.q, t.q, 0.0005f);
            }
            if (outDb != outTarget) { outDb += (outTarget - outDb) * k; if (std::abs (outTarget - outDb) < 0.005f) outDb = outTarget; }
            outGain = (float) Decibels::decibelsToGain ((double) outDb, -120.0);
            if (! moving) return;
            dirty = false;
            int n = 0;
            for (int b = 0; b < numBands; ++b)
            {
                Coeffs c[4];
                const int m = sectionsFor (b, current[(size_t) b], sr, c);
                if (m != sectionCount[b])
                {
                    // the layout changed: clear this band's states (they would not fit the new sections)
                    sectionCount[b] = m;
                    for (auto& chs : state) for (int s = n; s < maxSections; ++s) chs[(size_t) s] = {};
                }
                for (int i = 0; i < m && n < maxSections; ++i) { sec[n] = c[i]; sectionBand[n] = b; ++n; }
            }
            numSections = n;
        }
    };
}

//==============================================================================
class ChannelEQPlugin : public te::Plugin
{
public:
    static const char* getPluginName() { return "Channel EQ"; }
    static const char* xmlTypeName;

    ChannelEQPlugin (te::PluginCreationInfo info) : Plugin (info)
    {
        auto um = getUndoManager();
        const NormalisableRange<float> freqRange (20.0f, 20000.0f, [] (float a, float b, float v) { return a * std::pow (b / a, v); },
                                                  [] (float a, float b, float v) { return std::log (v / a) / std::log (b / a); });
        const NormalisableRange<float> qRange (0.1f, 12.0f, [] (float a, float b, float v) { return a * std::pow (b / a, v); },
                                               [] (float a, float b, float v) { return std::log (v / a) / std::log (b / a); });
        auto hz = [] (float v) { return v >= 1000.0f ? String (v / 1000.0f, v >= 10000.0f ? 1 : 2) + " kHz" : String (roundToInt (v)) + " Hz"; };
        auto db = [] (float v) { return (v > 0 ? "+" : "") + String (v, 1) + " dB"; };
        auto num = [] (const String& s) { return s.retainCharacters ("0123456789.-").getFloatValue(); };
        auto hzIn = [] (const String& s) { auto v = s.retainCharacters ("0123456789.").getFloatValue(); return s.containsIgnoreCase ("k") ? v * 1000.0f : v; };
        for (int b = 0; b < ChannelEQ::numBands; ++b)
        {
            const auto d = ChannelEQ::defaults (b);
            const String id ("b" + String (b)), nm (ChannelEQ::bandName (b));
            auto& v = values[(size_t) b];
            v.on.referTo (state, id + "on", um, d.on ? 1.0f : 0.0f);
            v.freq.referTo (state, id + "freq", um, d.freq);
            v.gain.referTo (state, id + "gain", um, 0.0f);
            v.q.referTo (state, id + "q", um, d.q);
            v.slope.referTo (state, id + "slope", um, (float) d.slope);
            auto& p = params[(size_t) b];
            p.on = addParam (id + "on", nm + " On", { 0.0f, 1.0f, 1.0f }, [] (float x) { return x > 0.5f ? String ("On") : String ("Off"); }, [] (const String& s) { return s.containsIgnoreCase ("on") ? 1.0f : 0.0f; });
            p.freq = addParam (id + "freq", nm + " Frequency", freqRange, hz, hzIn);
            const auto kind = ChannelEQ::kindOf (b);
            if (kind != ChannelEQ::highPass && kind != ChannelEQ::lowPass)
                p.gain = addParam (id + "gain", nm + " Gain", { -24.0f, 24.0f }, db, num);
            p.q = addParam (id + "q", nm + " Q", qRange, [] (float x) { return String (x, 2); }, num);
            if (kind == ChannelEQ::highPass || kind == ChannelEQ::lowPass)
                p.slope = addParam (id + "slope", nm + " Slope", { 0.0f, 3.0f, 1.0f },
                                    [] (float x) { const char* s[] = { "6 dB/Oct", "12 dB/Oct", "24 dB/Oct", "48 dB/Oct" }; return String (s[jlimit (0, 3, roundToInt (x))]); },
                                    [] (const String& s) { auto v = s.getIntValue(); return v >= 48 ? 3.0f : v >= 24 ? 2.0f : v >= 12 ? 1.0f : 0.0f; });
            p.on->attachToCurrentValue (v.on);
            p.freq->attachToCurrentValue (v.freq);
            if (p.gain) p.gain->attachToCurrentValue (v.gain);
            p.q->attachToCurrentValue (v.q);
            if (p.slope) p.slope->attachToCurrentValue (v.slope);
        }
        outputValue.referTo (state, "outputGain", um, 0.0f);
        outputParam = addParam ("outputGain", "Output Gain", { -24.0f, 24.0f }, db, num);
        outputParam->attachToCurrentValue (outputValue);
    }

    ~ChannelEQPlugin() override
    {
        notifyListenersOfDeletion();
        for (auto p : getAutomatableParameters()) p->detachFromCurrentValue();
    }

    String getName() const override                     { return getPluginName(); }
    String getPluginType() override                     { return xmlTypeName; }
    String getShortName (int) override                  { return "EQ"; }
    String getSelectableDescription() override          { return getName(); }
    BusLayout getBusses() const override                { return BusLayout::singlePassThrough(); }
    bool needsConstantBufferSize() override             { return false; }

    void initialise (const te::PluginInitialisationInfo& info) override
    {
        sampleRate = info.sampleRate;
        pull();
        core.prepare (info.sampleRate);
    }
    void deinitialise() override {}
    void reset() override { core.reset(); }

    // the band as it is now (automation included)
    ChannelEQ::BandParams band (int b) const
    {
        const auto& p = params[(size_t) b];
        ChannelEQ::BandParams x;
        x.on = p.on->getCurrentValue() > 0.5f;
        x.freq = p.freq->getCurrentValue();
        x.gainDb = p.gain != nullptr ? p.gain->getCurrentValue() : 0.0f;
        x.q = p.q->getCurrentValue();
        x.slope = p.slope != nullptr ? roundToInt (p.slope->getCurrentValue()) : 1;
        return x;
    }
    std::array<ChannelEQ::BandParams, ChannelEQ::numBands> bands() const
    {
        std::array<ChannelEQ::BandParams, ChannelEQ::numBands> a;
        for (int b = 0; b < ChannelEQ::numBands; ++b) a[(size_t) b] = band (b);
        return a;
    }

    void applyToBuffer (const te::PluginRenderContext& rc) override
    {
        if (rc.destBuffer == nullptr || ! isEnabled()) return;
        pull();
        auto& buf = *rc.destBuffer;
        const int nch = jmin (2, buf.getNumChannels());
        float* chans[2] = { buf.getWritePointer (0, rc.bufferStartSample),
                            nch > 1 ? buf.getWritePointer (1, rc.bufferStartSample) : nullptr };
        const int mode = analyzerWanted.load() && ! rc.isRendering ? analyzerMode.load() : 0;
        if (mode == 2) feed (chans, nch, rc.bufferNumSamples);          // pre
        core.process (chans, nch, rc.bufferNumSamples);
        if (mode == 1) feed (chans, nch, rc.bufferNumSamples);          // post
    }

    // the editor's analyzer: a mono copy of the audio (only while an editor is open), read on the message thread
    std::atomic<bool> analyzerWanted { false };
    std::atomic<int> analyzerMode { 1 };            // 0 off, 1 post (after the EQ), 2 pre
    AbstractFifo fifo { 1 << 15 };
    std::vector<float> fifoData = std::vector<float> ((size_t) (1 << 15));
    int readAnalyzer (float* dest, int max)
    {
        int got = 0;
        fifo.read (jmin (max, fifo.getNumReady())).forEach ([&] (int i) { dest[got++] = fifoData[(size_t) i]; });
        return got;
    }

    std::unique_ptr<EditorComponent> createEditor() override;

    void restorePluginStateFromValueTree (const ValueTree& v) override
    {
        for (auto& x : values) te::copyPropertiesToCachedValues (v, x.on, x.freq, x.gain, x.q, x.slope);
        te::copyPropertiesToCachedValues (v, outputValue);
        for (auto p : getAutomatableParameters()) p->updateFromAttachedValue();
    }

    double getSampleRate() const { return sampleRate; }

    struct Values { CachedValue<float> on, freq, gain, q, slope; };
    struct Params { te::AutomatableParameter::Ptr on, freq, gain, q, slope; };
    std::array<Values, ChannelEQ::numBands> values;
    std::array<Params, ChannelEQ::numBands> params;
    CachedValue<float> outputValue;
    te::AutomatableParameter::Ptr outputParam;

private:
    ChannelEQ::Core core;
    double sampleRate = 44100.0;

    void feed (float* const* ch, int nch, int n)
    {
        n = jmin (n, fifo.getFreeSpace());
        int k = 0;
        fifo.write (n).forEach ([&] (int i)
        {
            fifoData[(size_t) i] = nch > 1 ? 0.5f * (ch[0][k] + ch[1][k]) : ch[0][k];
            ++k;
        });
    }

    void pull()
    {
        for (int b = 0; b < ChannelEQ::numBands; ++b) core.setBand (b, band (b));
        core.setOutputDb (outputParam->getCurrentValue());
    }

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ChannelEQPlugin)
};
inline const char* ChannelEQPlugin::xmlTypeName = "MaxChannelEQ";

//==============================================================================
// The Channel EQ window: the bands' on / off switches on top, a big graph (drag a point: left / right = frequency,
// up / down = gain, wheel or Option-drag = Q; double-click = band on / off), an analyzer behind the curve, and each
// band's numbers below (drag up / down, double-click = default)
class ChannelEQEditor : public te::Plugin::EditorComponent, private Timer
{
public:
    explicit ChannelEQEditor (ChannelEQPlugin& p) : plugin (p)
    {
        plugin.analyzerWanted = true;
        plugin.analyzerMode = jlimit (0, 2, (int) plugin.state.getProperty ("analyzerMode", 1));
        setSize (880, 440);
        constrainer.setMinimumSize (640, 340);
        startTimerHz (30);
    }
    ~ChannelEQEditor() override { plugin.analyzerWanted = false; }

    bool allowWindowResizing() override                         { return true; }
    ComponentBoundsConstrainer* getBoundsConstrainer() override { return &constrainer; }

    static Colour bandColour (int b)
    {
        const uint32 c[] = { 0xffe0485a, 0xffe8843a, 0xffe2bd2a, 0xff3cc864, 0xff1fd3ae, 0xff20a8e0, 0xff8a63ec, 0xffd94fd6 };
        return Colour (c[jlimit (0, 7, b)]);
    }

    void resized() override
    {
        auto r = getLocalBounds();
        header = r.removeFromTop (38);
        strip = r.removeFromBottom (78);
        graph = r.reduced (10, 6);
        // the band columns: the same x for the switch on top and the numbers below
        auto hb = header.reduced (10, 6);
        outputCell = hb.removeFromRight (110);
        hb.removeFromRight (8);
        analyzerButton = hb.removeFromRight (104);
        hb.removeFromRight (12);
        cols.clear();
        const int w = hb.getWidth() / ChannelEQ::numBands;
        for (int b = 0; b < ChannelEQ::numBands; ++b) cols.add (hb.removeFromLeft (w));
        // the numbers: each band's column spans the window like the graph
        auto sb = strip.reduced (10, 6);
        stripCols.clear();
        const int sw = sb.getWidth() / ChannelEQ::numBands;
        for (int b = 0; b < ChannelEQ::numBands; ++b) stripCols.add (sb.removeFromLeft (sw).reduced (3, 0));
    }

    void paint (Graphics& g) override
    {
        const auto& c = P();
        g.fillAll (Colour (0xff1d1d1d));
        const auto bands = plugin.bands();
        const double sr = plugin.getSampleRate() > 0 ? plugin.getSampleRate() : 48000.0;

        // ---- header: band switches (a filled pill in the band's colour when on), analyzer, output gain
        for (int b = 0; b < ChannelEQ::numBands; ++b)
        {
            auto r = cols[b].reduced (3, 0).toFloat();
            const bool on = bands[(size_t) b].on;
            const bool hot = b == selected;
            g.setColour (on ? bandColour (b).withAlpha (hot ? 0.95f : 0.75f) : Colour (0xff333333));
            g.fillRoundedRectangle (r, 6.0f);
            if (hot) { g.setColour (Colours::white.withAlpha (0.85f)); g.drawRoundedRectangle (UI::crisp (r), 6.0f, 1.0f); }
            drawBandSymbol (g, b, r.removeFromLeft (r.getHeight() + 4).reduced (6.0f, 5.0f), on ? Colours::white : c.text3);
            g.setColour (on ? Colours::white : c.text3);
            g.setFont (FontOptions (UI::fs (11.0f), Font::bold));
            g.drawText (shortName (b), r.withTrimmedRight (4), Justification::centredLeft, true);
        }
        {
            auto r = analyzerButton.toFloat();
            const int m = plugin.analyzerMode.load();
            g.setColour (m > 0 ? Colour (0xff444444) : Colour (0xff2c2c2c)); g.fillRoundedRectangle (r, r.getHeight() * 0.5f);
            g.setColour (m > 0 ? c.text : c.text3); g.setFont (FontOptions (UI::fs (11.0f)));
            const char* t[] = { "Analyzer Off", "Analyzer: Post", "Analyzer: Pre" };
            g.drawText (t[jlimit (0, 2, m)], r, Justification::centred);
        }
        drawValueCell (g, outputCell, "OUTPUT", plugin.outputParam.get());

        // ---- graph
        auto gr = graph.toFloat();
        g.setColour (Colour (0xff121212)); g.fillRoundedRectangle (gr, 8.0f);
        {
            Graphics::ScopedSaveState ss (g);
            g.reduceClipRegion (graph);
            // grid: frequencies and dB lines
            g.setFont (FontOptions (UI::fs (10.0f)));
            for (double f : { 20.0, 50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0, 20000.0 })
            {
                auto x = (float) freqToX (f);
                g.setColour (Colours::white.withAlpha (f == 100.0 || f == 1000.0 || f == 10000.0 ? 0.10f : 0.05f));
                g.fillRect (x, gr.getY(), 1.0f, gr.getHeight());
                g.setColour (c.text3);
                g.drawText (f >= 1000.0 ? String ((int) (f / 1000.0)) + "k" : String ((int) f), Rectangle<float> (x + 3, gr.getBottom() - 15, 30, 12), Justification::centredLeft);
            }
            for (int d = -range; d <= range; d += 6)
            {
                auto y = (float) dbToY (d);
                g.setColour (Colours::white.withAlpha (d == 0 ? 0.16f : 0.05f));
                g.fillRect (gr.getX(), y, gr.getWidth(), 1.0f);
                if (d != -range && d != range)
                {
                    g.setColour (c.text3);
                    g.drawText ((d > 0 ? "+" : "") + String (d), Rectangle<float> (gr.getRight() - 34, y - 12, 30, 11), Justification::centredRight);
                }
            }
            // analyzer behind everything
            if (plugin.analyzerMode.load() > 0 && ! spectrum.empty())
            {
                Path sp;
                const int n = (int) spectrum.size();
                sp.startNewSubPath (gr.getX(), gr.getBottom());
                for (int i = 0; i < n; ++i)
                {
                    const float x = gr.getX() + gr.getWidth() * (float) i / (float) (n - 1);
                    const float y = gr.getBottom() - gr.getHeight() * jlimit (0.0f, 1.0f, (spectrum[(size_t) i] + 84.0f) / 84.0f);
                    sp.lineTo (x, y);
                }
                sp.lineTo (gr.getRight(), gr.getBottom());
                sp.closeSubPath();
                g.setColour (Colours::white.withAlpha (0.10f)); g.fillPath (sp);
                g.setColour (Colours::white.withAlpha (0.22f)); g.strokePath (sp, PathStrokeType (1.0f));
            }
            // the selected band's own curve, filled in its colour
            const int steps = jmax (64, (int) gr.getWidth() / 2);
            auto curve = [&] (int only)
            {
                Path p;
                for (int i = 0; i <= steps; ++i)
                {
                    const double x = gr.getX() + gr.getWidth() * i / steps;
                    const double y = dbToY (ChannelEQ::magnitudeDb (bands, xToFreq (x), sr, only));
                    if (i == 0) p.startNewSubPath ((float) x, (float) y); else p.lineTo ((float) x, (float) y);
                }
                return p;
            };
            if (selected >= 0 && bands[(size_t) selected].on)
            {
                auto p = curve (selected);
                auto fill = p;
                fill.lineTo (gr.getRight(), (float) dbToY (0)); fill.lineTo (gr.getX(), (float) dbToY (0)); fill.closeSubPath();
                g.setColour (bandColour (selected).withAlpha (0.18f)); g.fillPath (fill);
                g.setColour (bandColour (selected).withAlpha (0.75f)); g.strokePath (p, PathStrokeType (1.2f));
            }
            // the whole EQ: a light line with a soft fill to 0 dB
            {
                auto p = curve (-1);
                auto fill = p;
                fill.lineTo (gr.getRight(), (float) dbToY (0)); fill.lineTo (gr.getX(), (float) dbToY (0)); fill.closeSubPath();
                g.setColour (Colour (0xffeaeaea).withAlpha (0.07f)); g.fillPath (fill);
                g.setColour (Colour (0xfff0f0f0)); g.strokePath (p, PathStrokeType (2.0f, PathStrokeType::curved, PathStrokeType::rounded));
            }
            // the points
            for (int b = 0; b < ChannelEQ::numBands; ++b)
            {
                auto pt = handleOf (b, bands);
                const bool on = bands[(size_t) b].on;
                const float rad = b == selected ? 8.0f : 6.5f;
                auto col = bandColour (b);
                g.setColour (on ? col : col.withSaturation (0.15f).withAlpha (0.55f));
                g.fillEllipse (Rectangle<float> (rad * 2, rad * 2).withCentre (pt));
                g.setColour (b == selected ? Colours::white : Colours::black.withAlpha (0.45f));
                g.drawEllipse (Rectangle<float> (rad * 2, rad * 2).withCentre (pt), b == selected ? 1.6f : 1.0f);
                g.setColour (Colours::black.withAlpha (on ? 0.75f : 0.5f)); g.setFont (FontOptions (UI::fs (9.0f), Font::bold));
                g.drawText (String (b + 1), Rectangle<float> (rad * 2, rad * 2).withCentre (pt), Justification::centred);
            }
        }

        // ---- the bands' numbers
        g.setColour (Colour (0xff262626)); g.fillRect (strip);
        g.setColour (Colours::black.withAlpha (0.5f)); g.fillRect (strip.withHeight (1));
        for (int b = 0; b < ChannelEQ::numBands; ++b)
        {
            auto r = stripCols[b];
            const auto& pr = plugin.params[(size_t) b];
            const bool on = bands[(size_t) b].on;
            auto rowH = (r.getHeight() - 8) / 3;
            r.removeFromTop (4);
            auto alpha = on ? 1.0f : 0.45f;
            drawValueLine (g, r.removeFromTop (rowH), pr.freq.get(), alpha, b == selected ? bandColour (b) : Colour());
            drawValueLine (g, r.removeFromTop (rowH), pr.gain != nullptr ? pr.gain.get() : pr.slope.get(), alpha, {});
            drawValueLine (g, r.removeFromTop (rowH), pr.q.get(), alpha, {});
            if (b > 0) { g.setColour (Colours::white.withAlpha (0.05f)); g.fillRect (stripCols[b].getX() - 3, strip.getY() + 8, 1, strip.getHeight() - 16); }
        }
    }

    //==========================================================================
    void mouseDown (const MouseEvent& e) override
    {
        drag = {};
        auto pos = e.position;
        for (int b = 0; b < ChannelEQ::numBands; ++b)
            if (cols[b].contains (e.getPosition()))
            {
                selected = b;
                auto& prm = *plugin.params[(size_t) b].on;
                beginEdit ("Channel EQ Band On / Off");
                prm.setParameter (prm.getCurrentValue() > 0.5f ? 0.0f : 1.0f, sendNotification);
                repaint(); return;
            }
        if (analyzerButton.contains (e.getPosition()))
        {
            const int m = (plugin.analyzerMode.load() + 1) % 3;
            plugin.analyzerMode = m;
            plugin.state.setProperty ("analyzerMode", m, nullptr);
            spectrum.clear();
            repaint(); return;
        }
        if (auto* prm = valueParamAt (e.getPosition()))
        {
            beginEdit ("Channel EQ");
            drag.param = prm; drag.startNorm = prm->getCurrentNormalisedValue(); drag.startY = pos.y;
            prm->parameterChangeGestureBegin();
            return;
        }
        if (graph.contains (e.getPosition()))
        {
            const auto bands = plugin.bands();
            int best = -1; float bestD = 16.0f;
            for (int b = 0; b < ChannelEQ::numBands; ++b)
            {
                auto d = handleOf (b, bands).getDistanceFrom (pos);
                if (d < bestD) { bestD = d; best = b; }
            }
            selected = best;
            if (best >= 0)
            {
                beginEdit ("Channel EQ");
                drag.band = best;
                drag.qMode = e.mods.isAltDown();
                drag.startY = pos.y;
                drag.startNorm = plugin.params[(size_t) best].q->getCurrentNormalisedValue();
                auto& pr = plugin.params[(size_t) best];
                if (! bands[(size_t) best].on) pr.on->setParameter (1.0f, sendNotification);    // dragging a band switches it on
                for (auto* x : { pr.freq.get(), pr.gain.get(), pr.q.get() }) if (x) x->parameterChangeGestureBegin();
            }
            repaint();
        }
    }

    void mouseDrag (const MouseEvent& e) override
    {
        const float fine = e.mods.isShiftDown() ? 0.2f : 1.0f;
        if (drag.param != nullptr)
        {
            drag.param->setNormalisedParameter (jlimit (0.0f, 1.0f, drag.startNorm + (drag.startY - e.position.y) * 0.005f * fine), sendNotification);
            repaint(); return;
        }
        if (drag.band < 0) return;
        auto& pr = plugin.params[(size_t) drag.band];
        if (drag.qMode)
        {
            pr.q->setNormalisedParameter (jlimit (0.0f, 1.0f, drag.startNorm + (drag.startY - e.position.y) * 0.004f * fine), sendNotification);
        }
        else
        {
            pr.freq->setParameter ((float) jlimit (20.0, 20000.0, xToFreq (jlimit ((float) graph.getX(), (float) graph.getRight(), e.position.x))), sendNotification);
            if (pr.gain != nullptr) pr.gain->setParameter ((float) jlimit (-24.0, 24.0, yToDb (e.position.y)), sendNotification);
        }
        repaint();
    }

    void mouseUp (const MouseEvent&) override
    {
        if (drag.param != nullptr) drag.param->parameterChangeGestureEnd();
        if (drag.band >= 0)
        {
            auto& pr = plugin.params[(size_t) drag.band];
            for (auto* x : { pr.freq.get(), pr.gain.get(), pr.q.get() }) if (x) x->parameterChangeGestureEnd();
        }
        drag = {};
    }

    void mouseDoubleClick (const MouseEvent& e) override
    {
        if (auto* prm = valueParamAt (e.getPosition()))
        {
            beginEdit ("Channel EQ Default");
            if (auto d = prm->getDefaultValue()) prm->setParameter (*d, sendNotification);
            repaint(); return;
        }
        if (graph.contains (e.getPosition()) && selected >= 0)
        {
            auto& prm = *plugin.params[(size_t) selected].on;
            beginEdit ("Channel EQ Band On / Off");
            prm.setParameter (prm.getCurrentValue() > 0.5f ? 0.0f : 1.0f, sendNotification);
            repaint();
        }
    }

    void mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w) override
    {
        te::AutomatableParameter* prm = valueParamAt (e.getPosition());
        if (prm == nullptr && graph.contains (e.getPosition()) && selected >= 0) prm = plugin.params[(size_t) selected].q.get();
        if (prm == nullptr) return;
        const float step = (w.deltaY != 0 ? w.deltaY : -w.deltaX) * (e.mods.isShiftDown() ? 0.02f : 0.08f);
        prm->setNormalisedParameter (jlimit (0.0f, 1.0f, prm->getCurrentNormalisedValue() + step), sendNotification);
        repaint();
    }

    // for the self-test / screenshots
    int selected = 3;

private:
    ChannelEQPlugin& plugin;
    ComponentBoundsConstrainer constrainer;
    Rectangle<int> header, graph, strip, analyzerButton, outputCell;
    Array<Rectangle<int>> cols, stripCols;
    static constexpr int range = 24;
    struct Drag { int band = -1; bool qMode = false; float startY = 0, startNorm = 0; te::AutomatableParameter* param = nullptr; } drag;
    int64 lastHash = 0;

    // analyzer
    static constexpr int fftOrder = 12, fftSize = 1 << fftOrder;
    dsp::FFT fft { fftOrder };
    std::vector<float> ring = std::vector<float> ((size_t) fftSize, 0.0f);
    int ringPos = 0, fresh = 0;
    std::vector<float> spectrum;      // one value (dBFS) per display column

    void beginEdit (const String& what) { plugin.edit.getUndoManager().beginNewTransaction (what); }

    String shortName (int b) const
    {
        const char* n[] = { "Cut", "Low", "Bell", "Bell", "Bell", "Bell", "High", "Cut" };
        return n[jlimit (0, 7, b)];
    }

    double freqToX (double f) const { auto gr = graph.toDouble(); return gr.getX() + gr.getWidth() * std::log (f / 20.0) / std::log (1000.0); }
    double xToFreq (double x) const { auto gr = graph.toDouble(); return 20.0 * std::pow (1000.0, (x - gr.getX()) / gr.getWidth()); }
    double dbToY (double d) const { auto gr = graph.toDouble().reduced (0, 14); return gr.getCentreY() - d / range * gr.getHeight() * 0.5; }
    double yToDb (double y) const { auto gr = graph.toDouble().reduced (0, 14); return (gr.getCentreY() - y) / (gr.getHeight() * 0.5) * range; }

    Point<float> handleOf (int b, const std::array<ChannelEQ::BandParams, ChannelEQ::numBands>& bands) const
    {
        const auto& p = bands[(size_t) b];
        const auto k = ChannelEQ::kindOf (b);
        // cut filters: the point sits on their own curve at the cutoff (about -3 dB)
        const double db = (k == ChannelEQ::highPass || k == ChannelEQ::lowPass)
                              ? (p.on ? ChannelEQ::magnitudeDb (bands, p.freq, plugin.getSampleRate() > 0 ? plugin.getSampleRate() : 48000.0, b) : 0.0)
                              : p.gainDb;
        return { (float) freqToX (p.freq), (float) dbToY (db) };
    }

    te::AutomatableParameter* valueParamAt (Point<int> pos)
    {
        if (outputCell.contains (pos)) return plugin.outputParam.get();
        for (int b = 0; b < ChannelEQ::numBands; ++b)
        {
            auto r = stripCols[b];
            if (! r.contains (pos)) continue;
            auto rowH = (r.getHeight() - 8) / 3;
            r.removeFromTop (4);
            const auto& pr = plugin.params[(size_t) b];
            if (r.removeFromTop (rowH).contains (pos)) { selected = b; return pr.freq.get(); }
            if (r.removeFromTop (rowH).contains (pos)) { selected = b; return pr.gain != nullptr ? pr.gain.get() : pr.slope.get(); }
            selected = b; return pr.q.get();
        }
        return nullptr;
    }

    void drawValueLine (Graphics& g, Rectangle<int> r, te::AutomatableParameter* prm, float alpha, Colour mark)
    {
        if (prm == nullptr) return;
        auto rr = r.reduced (0, 1).toFloat();
        if (! mark.isTransparent()) { g.setColour (mark.withAlpha (0.16f)); g.fillRoundedRectangle (rr, 4.0f); }
        g.setColour (P().text.withAlpha (alpha)); g.setFont (FontOptions (UI::fs (11.5f)));
        g.drawText (prm->getCurrentValueAsString(), rr, Justification::centred, true);
    }

    void drawValueCell (Graphics& g, Rectangle<int> r, const String& label, te::AutomatableParameter* prm)
    {
        auto rr = r.toFloat();
        g.setColour (Colour (0xff2c2c2c)); g.fillRoundedRectangle (rr, rr.getHeight() * 0.5f);
        g.setColour (P().text3); g.setFont (FontOptions (UI::fs (8.5f), Font::bold));
        g.drawText (label, rr.reduced (10, 0), Justification::centredLeft);
        g.setColour (P().text); g.setFont (FontOptions (UI::fs (11.5f)));
        if (prm) g.drawText (prm->getCurrentValueAsString(), rr.reduced (10, 0), Justification::centredRight);
    }

    void drawBandSymbol (Graphics& g, int b, Rectangle<float> r, Colour ink)
    {
        Path p;
        const auto k = ChannelEQ::kindOf (b);
        const float x0 = r.getX(), x1 = r.getRight(), y0 = r.getY(), y1 = r.getBottom(), ym = r.getCentreY();
        switch (k)
        {
            case ChannelEQ::highPass:  p.startNewSubPath (x0, y1); p.quadraticTo (x0 + r.getWidth() * 0.35f, ym - 1, x0 + r.getWidth() * 0.55f, ym - 2); p.lineTo (x1, ym - 2); break;
            case ChannelEQ::lowPass:   p.startNewSubPath (x0, ym - 2); p.lineTo (x0 + r.getWidth() * 0.45f, ym - 2); p.quadraticTo (x0 + r.getWidth() * 0.65f, ym - 1, x1, y1); break;
            case ChannelEQ::lowShelf:  p.startNewSubPath (x0, y0 + 2); p.lineTo (x0 + r.getWidth() * 0.3f, y0 + 2); p.cubicTo (x0 + r.getWidth() * 0.5f, y0 + 2, x0 + r.getWidth() * 0.5f, ym + 2, x0 + r.getWidth() * 0.7f, ym + 2); p.lineTo (x1, ym + 2); break;
            case ChannelEQ::highShelf: p.startNewSubPath (x0, ym + 2); p.lineTo (x0 + r.getWidth() * 0.3f, ym + 2); p.cubicTo (x0 + r.getWidth() * 0.5f, ym + 2, x0 + r.getWidth() * 0.5f, y0 + 2, x0 + r.getWidth() * 0.7f, y0 + 2); p.lineTo (x1, y0 + 2); break;
            case ChannelEQ::bell:      p.startNewSubPath (x0, ym + 3); p.cubicTo (x0 + r.getWidth() * 0.35f, ym + 3, x0 + r.getWidth() * 0.4f, y0, r.getCentreX(), y0); p.cubicTo (x0 + r.getWidth() * 0.6f, y0, x0 + r.getWidth() * 0.65f, ym + 3, x1, ym + 3); break;
        }
        g.setColour (ink); g.strokePath (p, PathStrokeType (1.5f, PathStrokeType::curved, PathStrokeType::rounded));
    }

    void timerCallback() override
    {
        // repaint when a value moved (automation, another window, undo) or the analyzer has new audio
        int64 h = plugin.analyzerMode.load();
        for (auto p : plugin.getAutomatableParameters()) h = h * 31 + (int64) (p->getCurrentValue() * 1000.0f);
        bool changed = h != lastHash;
        lastHash = h;
        if (plugin.analyzerMode.load() > 0 && updateSpectrum()) changed = true;
        if (changed) repaint();
    }

    bool updateSpectrum()
    {
        float tmp[4096];
        int total = 0;
        for (;;)
        {
            const int got = plugin.readAnalyzer (tmp, 4096);
            if (got <= 0) break;
            for (int i = 0; i < got; ++i) { ring[(size_t) ringPos] = tmp[i]; ringPos = (ringPos + 1) % fftSize; }
            total += got;
        }
        const int cols = jmax (32, graph.getWidth() / 3);
        if ((int) spectrum.size() != cols) spectrum.assign ((size_t) cols, -120.0f);
        if (total == 0)
        {
            // nothing new (stopped): the curve falls away
            bool any = false;
            for (auto& v : spectrum) { v = jmax (-120.0f, v - 1.5f); any = any || v > -100.0f; }
            return any;
        }
        std::vector<float> buf ((size_t) fftSize * 2, 0.0f);
        for (int i = 0; i < fftSize; ++i)
        {
            const float w = 0.5f - 0.5f * std::cos (MathConstants<float>::twoPi * (float) i / (float) (fftSize - 1));
            buf[(size_t) i] = ring[(size_t) ((ringPos + i) % fftSize)] * w;
        }
        fft.performFrequencyOnlyForwardTransform (buf.data());
        const double sr = plugin.getSampleRate() > 0 ? plugin.getSampleRate() : 48000.0;
        const float norm = 2.0f / (fftSize * 0.5f);
        for (int c = 0; c < cols; ++c)
        {
            const double f0 = 20.0 * std::pow (1000.0, (double) c / cols), f1 = 20.0 * std::pow (1000.0, (double) (c + 1) / cols);
            int b0 = jlimit (1, fftSize / 2 - 1, (int) std::floor (f0 / sr * fftSize)), b1 = jlimit (b0, fftSize / 2 - 1, (int) std::ceil (f1 / sr * fftSize));
            float m = 0; for (int b = b0; b <= b1; ++b) m = jmax (m, buf[(size_t) b]);
            // pink-ish tilt (+3 dB/oct) so a full mix looks level, as on a real analyzer
            const float db = Decibels::gainToDecibels (m * norm, -120.0f) + 3.0f * (float) std::log2 (jmax (20.0, f0) / 1000.0);
            auto& v = spectrum[(size_t) c];
            v = db > v ? v + (db - v) * 0.6f : jmax (db, v - 1.2f);
        }
        return true;
    }
};

inline std::unique_ptr<te::Plugin::EditorComponent> ChannelEQPlugin::createEditor() { return std::make_unique<ChannelEQEditor> (*this); }
