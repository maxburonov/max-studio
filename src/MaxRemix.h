#pragma once
// included from Plugins.h
#include "MaxLook.h"
#include "maxdsp/Finite.h"

//==============================================================================
// Max Remix FX: the performance effects of a DJ / groovebox in one window, all in time with the song.
//   XY filter : X = cutoff (20 Hz - 20 kHz), Y = resonance; Low-pass / High-pass / Band-pass; works while touched
//               (or always with Hold).
//   Gate      : 16 steps at 1/16 (or 1/8, 1/32), click the steps.
//   Pads      : Reverse (the last beat backwards), Scratch, Tape Stop, Repeat 1/8 (a slice again and again),
//               Downsample (sample rate and bits down), Wobble (tape wow). Held = on, Shift-click = stays on;
//               MIDI notes C1 - G1 play them too (Reverse, Scratch, Tape Stop, Repeat, Downsample, Wobble, Gate, Filter).
// Nothing pressed = the sound passes untouched. Every switch is automatable, so drops can be written into the song.
namespace RemixFX
{
    enum Pad { reverse, scratch, tapeStop, repeat, downsample, wobble, numPads };
    inline const char* padName (int p)
    {
        static const char* n[] = { "Reverse", "Scratch", "Tape Stop", "Repeat 1/8", "Downsample", "Wobble" };
        return n[jlimit (0, numPads - 1, p)];
    }
    enum FilterMode { lowPass, highPass, bandPass };

    struct Settings
    {
        bool filterOn = false, gateOn = false;
        std::array<bool, numPads> pads {};
        float x = 0.5f, y = 0.2f, mix = 1.0f;
        int filterMode = lowPass, gateSteps = 0xB59B, gateRate = 1, sync = 1;     // gate 0 = 1/8, 1 = 1/16, 2 = 1/32; sync 0 = 1/2, 1 = 1/4, 2 = 1/8
    };

    inline float cutoffOf (float x) { return 20.0f * std::pow (1000.0f, jlimit (0.0f, 1.0f, x)); }
    inline float qOf (float y) { return 0.6f + 11.4f * jlimit (0.0f, 1.0f, y) * jlimit (0.0f, 1.0f, y); }

    // the effect itself (plain DSP, tested in the self-test)
    class Core
    {
    public:
        void prepare (double sampleRate)
        {
            sr = sampleRate;
            ringLen = (int) (sr * 8.0);
            for (auto& r : ring) r.assign ((size_t) ringLen, 0.0f);
            for (auto& k : kept) k.assign ((size_t) ringLen, 0.0f);
            wobbleLen = (int) (sr * 0.05) + 4;
            for (auto& w : wob) w.assign ((size_t) wobbleLen, 0.0f);
            reset();
        }
        void reset()
        {
            for (auto& r : ring) std::fill (r.begin(), r.end(), 0.0f);
            for (auto& w : wob) std::fill (w.begin(), w.end(), 0.0f);
            write = 0; wobWrite = 0; freeBeat = 0;
            for (auto& s : svf) s = {};
            for (auto& a : amt) a = 0.0f;
            filterAmt = gateAmt = 0.0f; source = -1; srcPhase = 0; heldL = heldR = 0; holdCount = 0;
        }
        void set (const Settings& s) { st = s; }
        void restartSource() { source = -1; for (int p : { reverse, scratch, tapeStop, repeat }) amt[(size_t) p] = 0.0f; }

        // beat = the song position (in beats) of the first sample, or < 0 when stopped (then it runs freely)
        void process (float* const* ch, int nch, int n, double bpm, double beat)
        {
            if (ringLen == 0 || n <= 0) return;
            bpm = jlimit (30.0, 300.0, bpm);
            const double spb = sr * 60.0 / bpm;            // samples per beat
            const double perSample = 1.0 / spb;
            if (beat < 0) beat = freeBeat;
            freeBeat = beat + n * perSample;

            const float ramp = (float) (1.0 / (0.004 * sr));
            const double syncBeats = st.sync == 0 ? 2.0 : st.sync == 1 ? 1.0 : 0.5;
            const double gateBeats = st.gateRate == 0 ? 0.5 : st.gateRate == 1 ? 0.25 : 0.125;
            float* L = ch[0]; float* R = nch > 1 ? ch[1] : nullptr;

            // the source pads take turns: Tape Stop > Scratch > Reverse > Repeat
            int want = st.pads[tapeStop] ? tapeStop : st.pads[scratch] ? scratch : st.pads[reverse] ? reverse : st.pads[repeat] ? repeat : -1;
            wantSrc = want;
            if (want != source && want >= 0)          // (let go: the old one fades out first, below)
            {
                source = want; srcPhase = 0; anchor = write; speed = 1.0;
                readPos = (double) (write - (source == tapeStop ? 2 : 0));      // (tape stop moves before it reads: not past what is written)
                sliceLen = jmax (64, (int) (spb * (source == repeat ? 0.5 : syncBeats)));
            }

            for (int i = 0; i < n; ++i)
            {
                const float inL = L[i], inR = R != nullptr ? R[i] : inL;
                ring[0][(size_t) write] = inL; ring[1][(size_t) write] = inR;

                float wl = inL, wr = inR;
                // --- source
                for (int p = 0; p < 4; ++p)
                {
                    const int pad = p == 0 ? reverse : p == 1 ? scratch : p == 2 ? tapeStop : repeat;
                    const float target = source == pad && wantSrc == pad ? 1.0f : 0.0f;
                    amt[(size_t) pad] += jlimit (-ramp, ramp, target - amt[(size_t) pad]);
                }
                if (source >= 0 && wantSrc < 0 && amt[(size_t) source] <= 0.0f) source = -1;
                if (source >= 0)
                {
                    float sl = 0, sr2 = 0;
                    if (source == reverse)
                    {
                        // read backwards from the moment it was pressed; every slice starts again from now
                        const int k = srcPhase % sliceLen;
                        if (k == 0) anchor = write;
                        readAt (anchor - k, sl, sr2);
                        const float edge = jmin (1.0f, jmin ((float) k, (float) (sliceLen - k)) / (float) (0.003 * sr));
                        sl *= edge; sr2 *= edge;
                    }
                    else if (source == repeat)
                    {
                        const int k = srcPhase % sliceLen;
                        // (2026-12-24) the slice is kept in its own buffer as it is played the first time: the ring comes
                        // round after 8 s and the pad changed to other audio
                        if (srcPhase < sliceLen && k < ringLen) { readAt (anchor - sliceLen + k, sl, sr2); kept[0][(size_t) k] = sl; kept[1][(size_t) k] = sr2; }
                        else { sl = kept[0][(size_t) (k % ringLen)]; sr2 = kept[1][(size_t) (k % ringLen)]; }
                        const float edge = jmin (1.0f, jmin ((float) k, (float) (sliceLen - k)) / (float) (0.002 * sr));
                        sl *= edge; sr2 *= edge;
                    }
                    else if (source == scratch)
                    {
                        // back and forth around the moment it was pressed (a hand on the record)
                        const double t = srcPhase / (double) sliceLen;
                        const double v = std::sin (MathConstants<double>::twoPi * t * 2.0) * 1.6;
                        readPos = jlimit ((double) (anchor - ringLen + 4), (double) anchor, readPos + v);
                        // (2026-12-26, c6-6) the piece under the hand is kept (kept[k] = k samples before the press) while the ring still has it: after
                        // 8 s the ring had come round and the pad changed to other audio. The hand goes back a quarter of the slice at most
                        if (srcPhase < jmin (sliceLen, ringLen)) { readAt (anchor - srcPhase, kept[0][(size_t) srcPhase], kept[1][(size_t) srcPhase]); readFrac (readPos, sl, sr2); }
                        else
                        {
                            const double d = jlimit (0.0, (double) (jmin (sliceLen, ringLen) - 2), (double) anchor - readPos);
                            const int k = (int) d; const float f = (float) (d - k);
                            sl = kept[0][(size_t) k] + (kept[0][(size_t) k + 1] - kept[0][(size_t) k]) * f;
                            sr2 = kept[1][(size_t) k] + (kept[1][(size_t) k + 1] - kept[1][(size_t) k]) * f;
                        }
                    }
                    else if (source == tapeStop)
                    {
                        // the speed falls to nothing over the sync length (read from the moment it was pressed)
                        speed = jmax (0.0, 1.0 - srcPhase / (double) sliceLen);
                        readPos += speed;
                        readFrac (readPos, sl, sr2);
                        const float g = (float) jmin (1.0, speed * 4.0);
                        sl *= g; sr2 *= g;
                    }
                    ++srcPhase;
                    const float a = amt[(size_t) source];
                    wl = wl + (sl - wl) * a; wr = wr + (sr2 - wr) * a;
                }

                // --- downsample: hold every few samples, 8 bits
                {
                    amt[downsample] += jlimit (-ramp, ramp, (st.pads[downsample] ? 1.0f : 0.0f) - amt[downsample]);
                    if (amt[downsample] > 0.0f)
                    {
                        const int hold = jmax (2, (int) (sr / 5500.0));
                        if (holdCount++ % hold == 0) { heldL = std::round (wl * 127.0f) / 127.0f; heldR = std::round (wr * 127.0f) / 127.0f; }
                        wl += (heldL - wl) * amt[downsample]; wr += (heldR - wr) * amt[downsample];
                    }
                }
                // --- wobble: a delay swinging a few ms (pitch going up and down), at the sync rate
                {
                    amt[wobble] += jlimit (-ramp, ramp, (st.pads[wobble] ? 1.0f : 0.0f) - amt[wobble]);
                    wob[0][(size_t) wobWrite] = wl; wob[1][(size_t) wobWrite] = wr;
                    if (amt[wobble] > 0.0f)
                    {
                        const double ph = std::fmod (beat + i * perSample, syncBeats) / syncBeats;
                        const double d = (0.002 + 0.006 * (0.5 + 0.5 * std::sin (MathConstants<double>::twoPi * ph))) * sr * amt[wobble];
                        double rp = wobWrite - d; while (rp < 0) rp += wobbleLen;
                        const int i0 = (int) rp, i1 = (i0 + 1) % wobbleLen; const float f = (float) (rp - i0);
                        const float dl = wob[0][(size_t) i0] + (wob[0][(size_t) i1] - wob[0][(size_t) i0]) * f;
                        const float dr = wob[1][(size_t) i0] + (wob[1][(size_t) i1] - wob[1][(size_t) i0]) * f;
                        wl += (dl - wl) * amt[wobble]; wr += (dr - wr) * amt[wobble];
                    }
                    if (++wobWrite >= wobbleLen) wobWrite = 0;
                }
                // --- filter (state variable, the coefficients every 16 samples)
                filterAmt += jlimit (-ramp, ramp, (st.filterOn ? 1.0f : 0.0f) - filterAmt);
                if (filterAmt > 0.0f)
                {
                    if ((i & 15) == 0)
                    {
                        const float fc = jlimit (20.0f, (float) (sr * 0.45), cutoffOf (st.x));
                        gC = std::tan (MathConstants<float>::pi * fc / (float) sr);
                        kC = 1.0f / qOf (st.y);
                    }
                    float outs[2]; const float ins[2] = { wl, wr };
                    for (int c = 0; c < 2; ++c)
                    {
                        auto& s = svf[(size_t) c];
                        const float a1 = 1.0f / (1.0f + gC * (gC + kC)), a2 = gC * a1, a3 = gC * a2;
                        const float v3 = ins[c] - s.ic2;
                        const float v1 = a1 * s.ic1 + a2 * v3;
                        const float v2 = s.ic2 + a2 * s.ic1 + a3 * v3;
                        s.ic1 = 2.0f * v1 - s.ic1; s.ic2 = 2.0f * v2 - s.ic2;
                        const float lp = v2, bp = v1, hp = ins[c] - kC * v1 - v2;
                        outs[c] = st.filterMode == lowPass ? lp : st.filterMode == highPass ? hp : bp * kC * 1.4f;
                    }
                    wl += (outs[0] - wl) * filterAmt; wr += (outs[1] - wr) * filterAmt;
                }
                else { svf[0] = {}; svf[1] = {}; }
                // --- gate
                gateAmt += jlimit (-ramp, ramp, (st.gateOn ? 1.0f : 0.0f) - gateAmt);
                if (gateAmt > 0.0f)
                {
                    const double pos = (beat + i * perSample) / gateBeats;
                    const int step = (int) std::floor (pos) & 15;
                    const double frac = pos - std::floor (pos);
                    const bool open = ((st.gateSteps >> step) & 1) != 0 && frac < 0.85;
                    gateLevel += ((open ? 1.0f : 0.0f) - gateLevel) * 0.02f;
                    const float g = 1.0f - gateAmt * (1.0f - gateLevel);
                    wl *= g; wr *= g;
                }

                L[i] = inL + (wl - inL) * st.mix;
                if (R != nullptr) R[i] = inR + (wr - inR) * st.mix;
                if (++write >= ringLen) write = 0;
            }
        }

        bool idle() const { return source < 0 && filterAmt == 0.0f && gateAmt == 0.0f && amt[downsample] == 0.0f && amt[wobble] == 0.0f; }
        float tapeSpeed() const { return source == tapeStop ? (float) speed : 1.0f; }

    private:
        void readAt (int idx, float& l, float& r) const
        {
            idx %= ringLen; if (idx < 0) idx += ringLen;
            l = ring[0][(size_t) idx]; r = ring[1][(size_t) idx];
        }
        void readFrac (double pos, float& l, float& r) const
        {
            const double fl = std::floor (pos);
            float l0, r0, l1, r1;
            readAt ((int) fl, l0, r0); readAt ((int) fl + 1, l1, r1);
            const float f = (float) (pos - fl);
            l = l0 + (l1 - l0) * f; r = r0 + (r1 - r0) * f;
        }

        struct Svf { float ic1 = 0, ic2 = 0; };
        double sr = 48000.0, freeBeat = 0, readPos = 0, speed = 1.0;
        Settings st;
        std::array<std::vector<float>, 2> ring, wob, kept;
        int ringLen = 0, write = 0, wobbleLen = 0, wobWrite = 0;
        int wantSrc = -1, source = -1, srcPhase = 0, anchor = 0, sliceLen = 1, holdCount = 0;
        float heldL = 0, heldR = 0, filterAmt = 0, gateAmt = 0, gateLevel = 1.0f, gC = 0.1f, kC = 1.0f;
        std::array<float, numPads> amt {};
        std::array<Svf, 2> svf;
    };
}

//==============================================================================
class MaxRemixPlugin : public te::Plugin
{
public:
    static const char* getPluginName() { return "Max Remix FX"; }
    static const char* xmlTypeName;

    MaxRemixPlugin (te::PluginCreationInfo info) : Plugin (info)
    {
        auto um = getUndoManager();
        // (2026-12-26, dsp-5) a typed value is read as it is shown
        auto toCut = [] (const String& s) { return std::log (jlimit (20.0f, 20000.0f, MaxType::hertz (s)) / 20.0f) / std::log (1000.0f); };
        auto toRes = [] (const String& s) { return std::sqrt (jlimit (0.0f, 1.0f, (MaxType::number (s) - 0.6f) / 11.4f)); };
        auto toSwitch = [] (const String& s) { return s.trim().equalsIgnoreCase ("on") || MaxType::number (s) >= 0.5f ? 1.0f : 0.0f; };
        auto onOff = [] (float v) { return v >= 0.5f ? String ("On") : String ("Off"); };
        auto add = [&] (te::AutomatableParameter::Ptr& p, CachedValue<float>& v, const char* id, const char* name, NormalisableRange<float> r, float def,
                        std::function<String (float)> toS, std::function<float (const String&)> num)
        {
            v.referTo (state, id, um, def);
            p = addParam (id, name, r, toS, num);
            p->attachToCurrentValue (v);
        };
        add (xP, xV, "x", "Cutoff", { 0.0f, 1.0f }, 0.75f, [] (float v) { auto f = RemixFX::cutoffOf (v); return f >= 1000 ? String (f / 1000.0f, 1) + " kHz" : String (roundToInt (f)) + " Hz"; }, toCut);
        add (yP, yV, "y", "Resonance", { 0.0f, 1.0f }, 0.25f, [] (float v) { return String (RemixFX::qOf (v), 1); }, toRes);
        add (mixP, mixV, "mix", "Mix", { 0.0f, 1.0f }, 1.0f, [] (float v) { return String (roundToInt (v * 100.0f)) + " %"; }, MaxType::percent);
        add (filterP, filterV, "filterOn", "Filter", { 0.0f, 1.0f, 1.0f }, 0.0f, onOff, toSwitch);
        add (gateP, gateV, "gateOn", "Gate", { 0.0f, 1.0f, 1.0f }, 0.0f, onOff, toSwitch);
        static const char* ids[] = { "reverse", "scratch", "tapeStop", "repeat", "downsample", "wobble" };
        for (int i = 0; i < RemixFX::numPads; ++i)
            add (padP[(size_t) i], padV[(size_t) i], ids[i], RemixFX::padName (i), { 0.0f, 1.0f, 1.0f }, 0.0f, onOff, toSwitch);
        filterModeV.referTo (state, "filterMode", um, 0);
        gateStepsV.referTo (state, "gateSteps", um, 0xB59B);
        gateRateV.referTo (state, "gateRate", um, 1);
        syncV.referTo (state, "sync", um, 1);
        holdV.referTo (state, "hold", um, false);
        refreshInts();
    }
    ~MaxRemixPlugin() override
    {
        notifyListenersOfDeletion();
        for (auto p : getAutomatableParameters()) p->detachFromCurrentValue();
    }

    String getName() const override                     { return getPluginName(); }
    String getPluginType() override                     { return xmlTypeName; }
    String getShortName (int) override                  { return "Remix"; }
    String getSelectableDescription() override          { return getName(); }
    BusLayout getBusses() const override                { return BusLayout::singlePassThrough(); }
    int getNumOutputChannelsGivenInputs (int numInputs) override { return jlimit (1, 2, numInputs); }
    bool needsConstantBufferSize() override             { return false; }
    bool takesMidiInput() override                      { return true; }

    void initialise (const te::PluginInitialisationInfo& info) override { core.prepare (info.sampleRate); }
    void deinitialise() override {}
    void reset() override { core.reset(); midiHeld = 0; }

    void applyToBuffer (const te::PluginRenderContext& rc) override
    {
        // MIDI notes C1 - G1 hold the pads (36 Reverse ... 41 Wobble, 42 Gate, 43 Filter); read while bypassed too, so a
        // pad never stays held
        if (rc.bufferForMidiMessages != nullptr)
        {
            if (rc.bufferForMidiMessages->isAllNotesOff) midiHeld = 0;
            for (auto& m : *rc.bufferForMidiMessages)
            {
                if (m.isAllNotesOff() || m.isAllSoundOff()) midiHeld = 0;
                else if (m.isNoteOnOrOff() && m.getNoteNumber() >= 36 && m.getNoteNumber() <= 43)
                {
                    const int b = m.getNoteNumber() - 36;
                    if (m.isNoteOn()) midiHeld |= (1 << b); else midiHeld &= ~(1 << b);
                }
            }
        }
        if (rc.destBuffer == nullptr || ! isEnabled()) return;
        ScopedNoDenormals noDenormals;
        // the song jumped or started: a held Reverse / Tape Stop... starts again from here
        {
            const double t0s = rc.editTime.getStart().inSeconds();
            if (rc.isPlaying != wasPlaying || std::abs (t0s - lastEnd) > 0.002) core.restartSource();
            wasPlaying = rc.isPlaying; lastEnd = rc.editTime.getEnd().inSeconds();
        }
        core.set (settings());
        auto& buf = *rc.destBuffer;
        const int nch = jmin (2, buf.getNumChannels());
        if (nch <= 0) return;
        float* ch[2] = { buf.getWritePointer (0, rc.bufferStartSample), nch > 1 ? buf.getWritePointer (1, rc.bufferStartSample) : nullptr };
        double bpm = 120.0, beat = -1.0;
        const auto t0 = rc.editTime.getStart();
        bpm = edit.tempoSequence.getInternalSequence().getBpmAt (t0);        // (app9-1: the finished sequence only, no waiting on the audio thread)
        if (rc.isPlaying) beat = beatAt (t0);
        maxdsp::silenceBadSamples (ch, nch, rc.bufferNumSamples);            // (2026-12-26, app6-1)
        core.process (ch, nch, rc.bufferNumSamples, bpm, beat);
        if (! maxdsp::goodOrSilent (ch, nch, rc.bufferNumSamples)) core.reset();
    }

    // (2026-12-26, dsp-4) in quarters, as the tempo counts: the engine's beat is an eighth in 6/8, so Gate and Wobble ran at the wrong
    // rate and jumped at every block. An instance of a project saved before keeps what it had
    double beatAt (te::TimePosition t) const
    {
        auto& ts = edit.tempoSequence.getInternalSequence(); const double b = ts.toBeats (t).inBeats();
        return quarters.load() ? b * 4.0 / jmax (1, ts.getTimeSignatureAt (t).denominator) : b;
    }
    void restorePluginStateFromValueTree (const ValueTree& v) override
    {
        te::copyPropertiesToCachedValues (v, xV, yV, mixV, filterV, gateV);
        for (auto& p : padV) te::copyPropertiesToCachedValues (v, p);
        te::copyPropertiesToCachedValues (v, filterModeV, gateStepsV, gateRateV, syncV, holdV);
        for (auto p : getAutomatableParameters()) p->updateFromAttachedValue();
        refreshInts();
    }

    RemixFX::Settings settings() const
    {
        RemixFX::Settings s;
        const int mh = midiHeld.load();
        s.x = xP->getCurrentValue(); s.y = yP->getCurrentValue(); s.mix = mixP->getCurrentValue();
        s.filterOn = filterP->getCurrentValue() >= 0.5f || livePress[RemixFX::numPads + 1] || (mh & (1 << 7)) != 0;
        s.gateOn = gateP->getCurrentValue() >= 0.5f || livePress[RemixFX::numPads] || (mh & (1 << 6)) != 0;
        for (int i = 0; i < RemixFX::numPads; ++i)
            s.pads[(size_t) i] = padP[(size_t) i]->getCurrentValue() >= 0.5f || livePress[(size_t) i] || (mh & (1 << i)) != 0;
        s.filterMode = jlimit (0, 2, aFilterMode.load());
        s.gateSteps = aGateSteps.load(); s.gateRate = jlimit (0, 2, aGateRate.load()); s.sync = jlimit (0, 2, aSync.load());
        return s;
    }

    // presets: what a performance starts from
    struct Preset { const char* name; int filterMode; float x, y; bool filter, gate; int steps, gateRate, sync; std::array<bool, RemixFX::numPads> pads; };
    static const std::vector<Preset>& presets()
    {
        static const std::vector<Preset> p {
            { "Clean",       0, 0.75f, 0.25f, false, false, 0xB59B, 1, 1, {} },
            { "Lo-fi Drop",  0, 0.48f, 0.35f, true,  false, 0xB59B, 1, 1, { false, false, false, false, true, true } },
            { "Build-up",    1, 0.35f, 0.55f, true,  true,  0xFFFF, 2, 1, {} },
            { "Half-time",   0, 0.62f, 0.20f, true,  true,  0x3333, 1, 0, {} },
            { "Stutter",     0, 0.75f, 0.25f, false, false, 0xB59B, 1, 1, { false, false, false, true, false, false } },
            { "Radio",       2, 0.55f, 0.45f, true,  false, 0xB59B, 1, 1, { false, false, false, false, true, false } },
            { "Choppy Gate", 0, 0.75f, 0.25f, false, true,  0x5555, 1, 1, {} },
        };
        return p;
    }
    void loadPreset (int i)
    {
        const auto& ps = presets();
        if (i < 0 || i >= (int) ps.size()) return;
        const auto& p = ps[(size_t) i];
        MaxUndo::begin (*this, String ("Max Remix FX Preset: ") + p.name);
        holdV = p.filter; mixP->setParameter (1.0f, sendNotification);      // (dsp-19: a preset is the whole sound)
        filterModeV = p.filterMode; gateStepsV = p.steps; gateRateV = p.gateRate; syncV = p.sync;
        xP->setParameter (p.x, sendNotification); yP->setParameter (p.y, sendNotification);
        filterP->setParameter (p.filter ? 1.0f : 0.0f, sendNotification);
        gateP->setParameter (p.gate ? 1.0f : 0.0f, sendNotification);
        for (int k = 0; k < RemixFX::numPads; ++k) padP[(size_t) k]->setParameter (p.pads[(size_t) k] ? 1.0f : 0.0f, sendNotification);
        state.setProperty ("presetName", p.name, getUndoManager());
        MaxPresets::mark (*this);
    }

    std::unique_ptr<EditorComponent> createEditor() override;

    te::AutomatableParameter::Ptr xP, yP, mixP, filterP, gateP;
    std::array<te::AutomatableParameter::Ptr, RemixFX::numPads> padP;
    CachedValue<float> xV, yV, mixV, filterV, gateV;
    std::array<CachedValue<float>, RemixFX::numPads> padV;
    CachedValue<int> filterModeV, gateStepsV, gateRateV, syncV;
    CachedValue<bool> holdV;
    // held in the window right now (pads, then Gate, then the XY pad): not saved, not automation
    std::array<std::atomic<bool>, RemixFX::numPads + 2> livePress {};
    std::atomic<int> midiHeld { 0 };
    std::atomic<int> aFilterMode { 0 }, aGateSteps { 0xB59B }, aGateRate { 1 }, aSync { 1 }; std::atomic<bool> quarters { true };     // (what the audio thread reads)
    void refreshInts()
    {
        aFilterMode = (int) state.getProperty ("filterMode", 0); aGateSteps = (int) state.getProperty ("gateSteps", 0xB59B);
        quarters = MaxState::fixed (state);
        aGateRate = (int) state.getProperty ("gateRate", 1); aSync = (int) state.getProperty ("sync", 1);
    }
    void valueTreePropertyChanged (ValueTree& v, const Identifier& id) override
    {
        te::Plugin::valueTreePropertyChanged (v, id);
        if (v == state) refreshInts();
    }
    RemixFX::Core& getCore() { return core; }

private:
    RemixFX::Core core;
    bool wasPlaying = false; double lastEnd = -1.0;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MaxRemixPlugin)
};
inline const char* MaxRemixPlugin::xmlTypeName = "MaxRemixFX";

//==============================================================================
class MaxRemixEditor : public te::Plugin::EditorComponent, private Timer
{
public:
    explicit MaxRemixEditor (MaxRemixPlugin& p) : plugin (p)
    {
        setSize (1000, 640);
        constrainer.setMinimumSize (880, 560);
        startTimerHz (30);
    }
    ~MaxRemixEditor() override { endPress(); for (auto& l : plugin.livePress) l = false; }
    bool allowWindowResizing() override                         { return true; }
    ComponentBoundsConstrainer* getBoundsConstrainer() override { return &constrainer; }
    static Colour accent() { return Colour (0xffff4fa3); }

    void resized() override
    {
        auto r = getLocalBounds().toFloat();
        top = r.removeFromTop (52.0f);
        auto t = top.reduced (18.0f, 11.0f);
        prevB = t.removeFromLeft (28.0f); t.removeFromLeft (8.0f);
        presetB = t.removeFromLeft (190.0f); t.removeFromLeft (8.0f);
        nextB = t.removeFromLeft (28.0f);
        powerB = t.removeFromRight (28.0f); t.removeFromRight (8.0f);
        redoB = t.removeFromRight (28.0f); t.removeFromRight (8.0f);
        undoB = t.removeFromRight (28.0f); t.removeFromRight (8.0f);
        abB = t.removeFromRight (54.0f);
        auto body = r.reduced (18.0f);
        auto bottom = body.removeFromBottom (54.0f); body.removeFromBottom (14.0f);
        auto left = body.removeFromLeft (body.getWidth() * 0.47f); body.removeFromLeft (18.0f);
        xy = left;
        modeB = Rectangle<float> (xy.getX() + 14.0f, xy.getY() + 14.0f, 124.0f, 28.0f);
        holdB = Rectangle<float> (xy.getRight() - 100.0f, xy.getY() + 14.0f, 86.0f, 28.0f);
        auto bl = bottom.removeFromLeft (left.getWidth()); bottom.removeFromLeft (18.0f);
        syncB = bl.removeFromLeft (110.0f).reduced (0.0f, 8.0f); bl.removeFromLeft (16.0f);
        mixBar = bl.reduced (0.0f, 8.0f);
        hint = bottom;
        gate = body.removeFromTop (body.getHeight() * 0.33f); body.removeFromTop (16.0f);
        gateTitle = Rectangle<float> (gate.getX() + 14.0f, gate.getY() + 12.0f, 86.0f, 24.0f);
        rateB = Rectangle<float> (gate.getRight() - 74.0f, gate.getY() + 12.0f, 60.0f, 24.0f);
        auto steps = gate.reduced (14.0f).withTrimmedTop (34.0f);
        for (int i = 0; i < 16; ++i)
        {
            const float w = steps.getWidth() / 16.0f;
            stepR[(size_t) i] = Rectangle<float> (steps.getX() + i * w, steps.getY(), w, steps.getHeight()).reduced (3.0f, 0.0f);
        }
        const float pw = (body.getWidth() - 24.0f) / 3.0f, ph = (body.getHeight() - 12.0f) / 2.0f;
        for (int i = 0; i < RemixFX::numPads; ++i)
            padR[(size_t) i] = Rectangle<float> (body.getX() + (i % 3) * (pw + 12.0f), body.getY() + (i / 3) * (ph + 12.0f), pw, ph);
    }

    void paint (Graphics& g) override
    {
        using namespace MaxLook;
        g.fillAll (bg);
        const auto ac = accent();
        g.setColour (line); g.fillRect (top.getX(), top.getBottom() - 1.0f, top.getWidth(), 1.0f);
        iconButton (g, prevB, Icon::prev, false, ac, 0.0f);
        iconButton (g, nextB, Icon::next, false, ac, 0.0f);
        cardFill (g, presetB, 8.0f, card2);
        g.setColour (text); g.setFont (FontOptions (UI::fs (13.0f), Font::bold));
        g.drawText (MaxPresets::shown (plugin, plugin.state.getProperty ("presetName", "Clean").toString()), presetB.reduced (12.0f, 0.0f), Justification::centredLeft, true);
        g.setColour (text); g.setFont (caps (14.0f, 0.12f));
        g.drawText ("MAX REMIX FX", top, Justification::centred);
        MaxUndo::buttons (g, plugin, undoB, redoB, ac);
        MaxAB::key (g, plugin, abB);
        iconButton (g, powerB, Icon::power, plugin.isEnabled(), ac, 0.0f);
        const auto s = plugin.settings();

        // XY pad
        cardFill (g, xy, 16.0f, Colour (0xff0b0b0e));
        g.setColour (Colours::white.withAlpha (0.035f));
        for (int i = 1; i < 8; ++i)
        {
            g.fillRect (xy.getX() + xy.getWidth() * i / 8.0f, xy.getY(), 1.0f, xy.getHeight());
            g.fillRect (xy.getX(), xy.getY() + xy.getHeight() * i / 8.0f, xy.getWidth(), 1.0f);
        }
        const Point<float> dot (xy.getX() + xy.getWidth() * s.x, xy.getBottom() - xy.getHeight() * s.y);
        const bool fOn = s.filterOn;
        g.setColour (ac.withAlpha (fOn ? 0.6f : 0.25f));
        {
            Path h; h.startNewSubPath (xy.getX(), dot.y); h.lineTo (xy.getRight(), dot.y);
            Path v; v.startNewSubPath (dot.x, xy.getY()); v.lineTo (dot.x, xy.getBottom());
            const float dash[] = { 5.0f, 5.0f };
            for (auto* p : { &h, &v }) { Path d; PathStrokeType (1.0f).createDashedStroke (d, *p, dash, 2); g.fillPath (d); }
        }
        if (fOn)
        {
            ColourGradient glow (ac.withAlpha (0.45f), dot.x, dot.y, ac.withAlpha (0.0f), dot.x + 90.0f, dot.y, true);
            g.setGradientFill (glow); g.fillEllipse (dot.x - 90.0f, dot.y - 90.0f, 180.0f, 180.0f);
        }
        g.setColour (fOn ? ac : ac.withAlpha (0.5f)); g.fillEllipse (dot.x - 16.0f, dot.y - 16.0f, 32.0f, 32.0f);
        g.setColour (Colours::white); g.fillEllipse (dot.x - 6.0f, dot.y - 6.0f, 12.0f, 12.0f);
        g.setColour (dim); g.setFont (caps (10.0f));
        g.drawText ("CUTOFF  " + plugin.xP->getCurrentValueAsString(), xy.withTrimmedBottom (10.0f), Justification::centredBottom);
        g.saveState(); g.addTransform (AffineTransform::rotation (-MathConstants<float>::halfPi, xy.getX() + 22.0f, xy.getCentreY()));
        g.drawText ("RESONANCE  " + plugin.yP->getCurrentValueAsString(), Rectangle<float> (xy.getX() + 22.0f - 120.0f, xy.getCentreY() - 8.0f, 240.0f, 16.0f), Justification::centred);
        g.restoreState();
        static const char* modes[] = { "Low-pass", "High-pass", "Band-pass" };
        cardFill (g, modeB, 14.0f, card2);
        g.setColour (text); g.setFont (FontOptions (UI::fs (12.5f), Font::bold));
        g.drawText (String (modes[s.filterMode]) + String (CharPointer_UTF8 (" \xe2\x96\xbe")), modeB, Justification::centred);
        const bool hold = plugin.filterP->getCurrentValue() >= 0.5f;          // (2026-12-26, tools-58: the filter that stays on - a preset's too)
        cardFill (g, holdB, 14.0f, hold ? ac.withAlpha (0.35f) : card2);
        g.setColour (hold ? Colours::white : dim);
        g.drawText ("Hold", holdB, Justification::centred);

        // gate
        cardFill (g, gate, 16.0f, card);
        cardFill (g, gateTitle, 12.0f, s.gateOn ? ac.withAlpha (0.35f) : card2);
        g.setColour (s.gateOn ? Colours::white : dim); g.setFont (caps (10.5f));
        g.drawText ("GATE", gateTitle, Justification::centred);
        g.setColour (text); g.setFont (FontOptions (UI::fs (13.0f), Font::bold));
        g.drawText (plugin.gateRateV.get() == 0 ? "1/8" : plugin.gateRateV.get() == 2 ? "1/32" : "1/16", rateB, Justification::centredRight);
        for (int i = 0; i < 16; ++i)
        {
            const bool on = ((s.gateSteps >> i) & 1) != 0;
            g.setColour (on ? (s.gateOn ? ac : ac.withAlpha (0.45f)) : card2);
            g.fillRoundedRectangle (stepR[(size_t) i], 6.0f);
            if (i == playStep && s.gateOn) { g.setColour (Colours::white.withAlpha (0.8f)); g.drawRoundedRectangle (stepR[(size_t) i], 6.0f, 1.5f); }
        }

        // pads
        for (int i = 0; i < RemixFX::numPads; ++i)
        {
            auto b = padR[(size_t) i];
            const bool on = s.pads[(size_t) i];
            cardFill (g, b, 16.0f, on ? Colour (0xff4a2440) : card);
            if (on) { g.setColour (ac); g.drawRoundedRectangle (b.reduced (0.75f), 16.0f, 1.5f); }
            auto ic = b.withTrimmedBottom (b.getHeight() * 0.32f).getCentre();
            g.setColour (on ? Colours::white : Colour (0xffc8ccd6));
            drawPadIcon (g, i, ic, jmin (b.getWidth(), b.getHeight()) * 0.065f);
            g.setColour (on ? Colours::white : dim); g.setFont (caps (11.0f));
            String nm = String (RemixFX::padName (i)).toUpperCase();
            if (i == RemixFX::tapeStop && on && plugin.getCore().tapeSpeed() < 0.999f) nm << "  " << String (roundToInt (plugin.getCore().tapeSpeed() * 100.0f)) << "%";
            g.drawText (nm, b.withTop (b.getBottom() - b.getHeight() * 0.36f), Justification::centred);
        }

        // bottom
        cardFill (g, syncB, 12.0f, card2);
        g.setColour (text); g.setFont (FontOptions (UI::fs (12.5f), Font::bold));
        g.drawText ("Sync " + String (plugin.syncV.get() == 0 ? "1/2" : plugin.syncV.get() == 2 ? "1/8" : "1/4"), syncB, Justification::centred);
        g.setColour (dim); g.setFont (caps (10.0f));
        g.drawText ("MIX  " + plugin.mixP->getCurrentValueAsString(), mixBar.withHeight (14.0f), Justification::centredLeft);
        auto bar = mixBar.withTrimmedTop (20.0f).withSizeKeepingCentre (mixBar.getWidth(), 8.0f);
        g.setColour (card2); g.fillRoundedRectangle (bar, 4.0f);
        g.setColour (ac); g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * s.mix), 4.0f);
        g.setColour (dim); g.setFont (FontOptions (UI::fs (11.5f)));       // (2026-12-26, design-29) short enough not to be squeezed, readable grey
        g.drawFittedText ("Hold a pad to play it (mouse, touch or MIDI C1-G1). Shift-click: it stays on.\n"
                          "With automation writing on, what you play is recorded.", hint.reduced (4.0f, 0.0f).toNearestInt(), Justification::centredLeft, 2);
    }

    static void drawPadIcon (Graphics& g, int i, Point<float> c, float u)
    {
        switch (i)
        {
            case RemixFX::reverse: { Path p; p.addTriangle (c.x + 2 * u, c.y - 2 * u, c.x + 2 * u, c.y + 2 * u, c.x - 2 * u, c.y); g.fillPath (p); break; }
            case RemixFX::scratch: g.drawEllipse (c.x - 2 * u, c.y - 2 * u, 4 * u, 4 * u, 0.35f * u); g.fillEllipse (c.x - 0.7f * u, c.y - 0.7f * u, 1.4f * u, 1.4f * u); break;
            case RemixFX::tapeStop: g.fillRect (c.x - 1.6f * u, c.y - 1.6f * u, 3.2f * u, 3.2f * u); break;
            case RemixFX::repeat:
            {
                Path p; p.addCentredArc (c.x, c.y, 1.8f * u, 1.8f * u, 0.0f, 0.5f, MathConstants<float>::twoPi - 0.2f, true);
                g.strokePath (p, PathStrokeType (0.4f * u));
                Path a; a.addTriangle (c.x + 0.6f * u, c.y - 2.6f * u, c.x + 0.6f * u, c.y - 1.0f * u, c.x + 1.9f * u, c.y - 1.8f * u); g.fillPath (a);
                break;
            }
            case RemixFX::downsample:
                for (int y = 0; y < 4; ++y) for (int x = 0; x < 4; ++x) g.fillRect (c.x - 2 * u + x * u + 0.1f * u, c.y - 2 * u + y * u + 0.1f * u, 0.8f * u, 0.8f * u);
                break;
            case RemixFX::wobble:
            {
                Path p;
                for (int k = 0; k <= 24; ++k) { const float x = c.x - 2 * u + k * u / 6.0f, y = c.y - std::sin (k / 24.0f * MathConstants<float>::twoPi) * 1.4f * u; if (k == 0) p.startNewSubPath (x, y); else p.lineTo (x, y); }
                g.strokePath (p, PathStrokeType (0.4f * u, PathStrokeType::curved, PathStrokeType::rounded));
                break;
            }
            default: break;
        }
    }

    void mouseDown (const MouseEvent& e) override
    {
        auto p = e.position;
        if (undoB.contains (p)) { MaxUndo::run (plugin, false); repaint(); return; }
        if (redoB.contains (p)) { MaxUndo::run (plugin, true); repaint(); return; }
        if (powerB.contains (p)) { plugin.setEnabled (! plugin.isEnabled()); repaint(); return; }
        if (abB.contains (p)) { MaxAB::flip (plugin); repaint(); return; }
        // (2026-12-26, dsp-19) Cmd-click: type the value (the left edge of the pad: the resonance)
        if (e.mods.isCommandDown() && ! e.mods.isPopupMenu())
        {
            if (mixBar.contains (p)) { MaxType::open (*this, plugin, plugin.mixP, p, "Max Remix FX: mix"); return; }
            if (xy.contains (p) && ! modeB.contains (p) && ! holdB.contains (p))
            { const bool res = p.x < xy.getX() + 44.0f; MaxType::open (*this, plugin, res ? plugin.yP : plugin.xP, p, res ? "Max Remix FX: resonance" : "Max Remix FX: cutoff"); return; }
        }
        MaxUndo::begin (plugin, "Max Remix FX");        // (2026-12-26, plugins-12: its moves were part of whatever was done before)
        if (prevB.contains (p) || nextB.contains (p))
        {
            const int n = (int) MaxRemixPlugin::presets().size();
            int cur = 0; for (int i = 0; i < n; ++i) if (plugin.state.getProperty ("presetName").toString() == MaxRemixPlugin::presets()[(size_t) i].name) cur = i;
            plugin.loadPreset ((cur + (nextB.contains (p) ? 1 : n - 1)) % n); repaint(); return;
        }
        if (presetB.contains (p))
        {
            PopupMenu m;
            for (int i = 0; i < (int) MaxRemixPlugin::presets().size(); ++i)
                m.addItem (MaxRemixPlugin::presets()[(size_t) i].name, true, plugin.state.getProperty ("presetUser").toString().isEmpty() && plugin.state.getProperty ("presetName", "Clean").toString() == MaxRemixPlugin::presets()[(size_t) i].name,
                           [this, i] { plugin.loadPreset (i); repaint(); });
            MaxPresets::addTo (m, plugin, *this);
            m.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withTargetScreenArea (localAreaToGlobal (presetB.toNearestInt())));
            return;
        }
        if (modeB.contains (p))
        {
            PopupMenu m; const char* modes[] = { "Low-pass", "High-pass", "Band-pass" };
            for (int i = 0; i < 3; ++i) m.addItem (modes[i], true, plugin.filterModeV.get() == i, [this, i] { plugin.filterModeV = i; repaint(); });
            m.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withTargetScreenArea (localAreaToGlobal (modeB.toNearestInt())));
            return;
        }
        if (holdB.contains (p))
        {
            const bool on = plugin.filterP->getCurrentValue() < 0.5f;
            plugin.holdV = on;
            stepTo (*plugin.filterP, on);
            repaint(); return;
        }
        if (xy.contains (p))
        {
            dragXY = true;
            plugin.xP->parameterChangeGestureBegin(); plugin.yP->parameterChangeGestureBegin();
            plugin.livePress[RemixFX::numPads + 1] = true;
            if (plugin.filterP->getCurrentValue() < 0.5f) recordPress (plugin.filterP);
            mouseDrag (e); return;
        }
        if (gateTitle.contains (p))
        {
            if (e.mods.isShiftDown()) { plugin.gateP->parameterChangeGestureBegin(); stepTo (*plugin.gateP, plugin.gateP->getCurrentValue() < 0.5f); plugin.gateP->parameterChangeGestureEnd(); }
            else { plugin.livePress[RemixFX::numPads] = true; held = 100; if (plugin.gateP->getCurrentValue() < 0.5f) recordPress (plugin.gateP); }
            repaint(); return;
        }
        if (rateB.contains (p)) { plugin.gateRateV = (plugin.gateRateV.get() + 1) % 3; repaint(); return; }
        for (int i = 0; i < 16; ++i)
            if (stepR[(size_t) i].contains (p)) { plugin.gateStepsV = plugin.gateStepsV.get() ^ (1 << i); repaint(); return; }
        for (int i = 0; i < RemixFX::numPads; ++i)
            if (padR[(size_t) i].contains (p))
            {
                auto& pp = plugin.padP[(size_t) i];
                if (e.mods.isShiftDown()) { pp->parameterChangeGestureBegin(); stepTo (*pp, pp->getCurrentValue() < 0.5f); pp->parameterChangeGestureEnd(); }
                else { plugin.livePress[(size_t) i] = true; held = i; if (pp->getCurrentValue() < 0.5f) recordPress (pp); }
                repaint(); return;
            }
        if (syncB.contains (p)) { plugin.syncV = (plugin.syncV.get() + 1) % 3; repaint(); return; }
        if (mixBar.contains (p)) { dragMix = true; plugin.mixP->parameterChangeGestureBegin(); mouseDrag (e); }
    }
    // (2026-12-26, dsp-19) the wheel: over the pad the cutoff (Option: the resonance), over MIX the mix; Shift = fine
    void mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w) override
    {
        if (w.isInertial) return;                                    // (2026-12-26, c7-6: the same way round as everywhere, not by momentum)
        const float d = Wheel::turn (w) * (e.mods.isShiftDown() ? 0.02f : 0.12f);
        auto prm = mixBar.contains (e.position) ? plugin.mixP : ! xy.contains (e.position) ? nullptr : e.mods.isAltDown() ? plugin.yP : plugin.xP;
        if (prm == nullptr || d == 0.0f) return;
        MaxWheel::step (plugin, prm.get(), "Max Remix FX: " + prm->getParameterName().toLowerCase());
        prm->setParameter (jlimit (0.0f, 1.0f, prm->getCurrentValue() + d), sendNotification); repaint();
    }
    void mouseDrag (const MouseEvent& e) override
    {
        auto p = e.position;
        if (dragXY)
        {
            plugin.xP->setParameter (jlimit (0.0f, 1.0f, (p.x - xy.getX()) / xy.getWidth()), sendNotification);
            plugin.yP->setParameter (jlimit (0.0f, 1.0f, (xy.getBottom() - p.y) / xy.getHeight()), sendNotification);
            repaint();
        }
        if (dragMix) { plugin.mixP->setParameter (jlimit (0.0f, 1.0f, (p.x - mixBar.getX()) / mixBar.getWidth()), sendNotification); repaint(); }
    }
    // (2026-12-26, tools-69) an on / off value as a step: the recorded points are joined by lines, so the old value is written again just
    // before the new one (else a pad let go would have ended half way back)
    static void stepTo (te::AutomatableParameter& p, bool on)
    {
        p.setParameter (on ? 0.01f : 0.99f, sendNotification);
        p.setParameter (on ? 1.0f : 0.0f, sendNotification);
    }
    // a held pad goes into the automation while it is being written and the song runs; else it is only heard
    void recordPress (te::AutomatableParameter::Ptr p)
    {
        if (! plugin.edit.getTransport().isPlaying() || ! plugin.edit.getAutomationRecordManager().isWritingAutomation()) return;
        recorded = p;
        p->parameterChangeGestureBegin(); stepTo (*p, true);
    }
    void endPress()
    {
        if (auto p = std::exchange (recorded, nullptr)) { stepTo (*p, false); p->parameterChangeGestureEnd(); }
    }
    void mouseUp (const MouseEvent&) override
    {
        endPress();
        if (dragXY) { plugin.xP->parameterChangeGestureEnd(); plugin.yP->parameterChangeGestureEnd(); plugin.livePress[RemixFX::numPads + 1] = false; }
        if (dragMix) plugin.mixP->parameterChangeGestureEnd();
        dragXY = dragMix = false;
        if (held == 100) plugin.livePress[RemixFX::numPads] = false;
        else if (held >= 0) plugin.livePress[(size_t) held] = false;
        held = -1;
        repaint();
    }
    void timerCallback() override
    {
        // the gate's running step
        auto& tr = plugin.edit.getTransport();
        const double beat = plugin.beatAt (tr.getPosition());
        const double gb = plugin.gateRateV.get() == 0 ? 0.5 : plugin.gateRateV.get() == 2 ? 0.125 : 0.25;
        const int st = tr.isPlaying() ? ((int) std::floor (beat / gb) & 15) : -1;
        if (st != playStep) { playStep = st; repaint (gate.toNearestInt()); }
        // (2026-12-26, tools-45) what changed from outside: automation, Undo, MIDI, a preset
        const auto s = plugin.settings();
        const auto nm = MaxPresets::shown (plugin, plugin.state.getProperty ("presetName", "Clean").toString()) + plugin.state.getProperty ("abSlot", 0).toString() + (plugin.isEnabled() ? "" : "-");
        const bool same = s.filterOn == seen.filterOn && s.gateOn == seen.gateOn && s.pads == seen.pads && s.x == seen.x && s.y == seen.y && s.mix == seen.mix
                       && s.filterMode == seen.filterMode && s.gateSteps == seen.gateSteps && s.gateRate == seen.gateRate && s.sync == seen.sync && nm == seenName;
        if (! same) { seen = s; seenName = nm; }
        if (! same || s.pads[RemixFX::tapeStop]) repaint();
    }
    MaxUndo::Watch undoWatch;

private:
    RemixFX::Settings seen; String seenName;
    te::AutomatableParameter::Ptr recorded;          // the held pad that is being written
    MaxRemixPlugin& plugin;
    ComponentBoundsConstrainer constrainer;
    Rectangle<float> top, prevB, nextB, presetB, abB, undoB, redoB, powerB, xy, modeB, holdB, gate, gateTitle, rateB, syncB, mixBar, hint;
    std::array<Rectangle<float>, 16> stepR;
    std::array<Rectangle<float>, RemixFX::numPads> padR;
    bool dragXY = false, dragMix = false;
    int held = -1, playStep = -1;
};
inline std::unique_ptr<te::Plugin::EditorComponent> MaxRemixPlugin::createEditor() { return std::make_unique<MaxRemixEditor> (*this); }
