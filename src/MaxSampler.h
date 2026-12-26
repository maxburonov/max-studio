#pragma once
// included from Plugins.h
#include "MaxLook.h"

//==============================================================================
// Max Sampler: one sound played from the keys, up to four layers (A - D) of it.
//   Modes    : Classic (every key plays it as it is, held = plays), One-shot (plays to the end), Slice (the sound cut in
//              16 from C1 upwards), Chromatic (the keys play it higher / lower from its root note).
//   Play     : Speed, Tune, Fine, Pan, the amp envelope (Attack, Decay, Sustain, Release), Filter, Gain - per layer.
//   Motion   : a wobble in time with the song (rate 1/1 - 1/16) on the pitch, the filter and the pan.
//   Trim     : Start / End (also dragged on the waveform), fade in and out.
//   Below    : Root (from the file's name: "Pad C3.wav"), Loop, Reverse, Sync to tempo (a loop's BPM from its name
//              follows the song), Glide, Voices. Drop a sound on the window (or Load) to fill the selected layer.
namespace MaxSamp
{
    enum Mode { classic, oneShot, slice, chromatic, numModes };
    inline const char* modeName (int m) { static const char* n[] = { "Classic", "One-shot", "Slice", "Chromatic" }; return n[jlimit (0, numModes - 1, m)]; }
    constexpr int numLayers = 4;

    struct Layer
    {
        float start = 0, end = 1, speed = 1, tune = 0, fine = 0, pan = 0;
        float attack = 2, decay = 300, sustainDb = 0, release = 200, cutoff = 1, gainDb = 0, fadeIn = 0, fadeOut = 0;
        int root = 60; bool loop = false, reverse = false, sync = false, on = true;
        double fileBpm = 0;
        int cuts = 0; std::array<float, 64> cut {};      // (2026-12-26, midi-46) Slice at the hits: where they are (0..1 of the file); 0 = sixteen equal parts
        // slice k between start and end, false = there is none
        bool sliceAt (int k, double& a, double& b) const
        {
            if (k < 0) return false;
            if (cuts <= 0)
            {
                if (k >= 16) return false;
                const double w = (end - start) / 16.0; a = start + k * w; b = a + w;
                return true;
            }
            int n = 0;
            for (int i = 0; i < cuts; ++i)
            {
                if (cut[(size_t) i] < start - 1.0e-5f || cut[(size_t) i] >= end) continue;
                if (n++ != k) continue;
                a = cut[(size_t) i]; b = i + 1 < cuts && cut[(size_t) i + 1] < end ? cut[(size_t) i + 1] : end;
                return b > a;
            }
            return false;
        }
    };
    struct Settings
    {
        std::array<Layer, numLayers> layers;
        int mode = chromatic, voices = 8, motionRate = 2;          // rate 0 = 1/1 ... 4 = 1/16
        float glideMs = 0, motionPitch = 0, motionCut = 0, motionPan = 0;
        double bpm = 120.0;
        bool pedalWheel = true;      // (2026-12-26, midi-28) sustain pedal and pitch wheel; off in samplers made before that day, so old songs sound as they did
        bool sliceFade = true;       // (2026-12-26, c7-13) Slice with Loop on has its Fade Out too; off in samplers made before (maxVersion under 3)
        bool softSteal = true;       // (2026-12-26, app3-12) a voice taken over fades out in 3 ms; off in samplers made before
    };

    // (2026-12-26, midi-27) a loop's tempo from its audio, found in the background (set by the main window); 0 = none
    using TempoFinder = std::function<void (const File&, std::function<void (double)>)>;
    inline TempoFinder& tempoFinder() { static TempoFinder f; return f; }
    // (midi-46) the hits of a file, in seconds, found in the background (set by the main window)
    using HitFinder = std::function<void (const File&, std::function<void (const std::vector<double>&)>)>;
    inline HitFinder& hitFinder() { static HitFinder f; return f; }

    // a loaded sound (shared with the audio thread)
    struct Sound
    {
        bool cut = false;             // longer than two minutes: only its beginning is here
        AudioBuffer<float> data;
        double sampleRate = 44100.0;
        File file;
        std::vector<float> peaks;     // max |x| in 1024 bins, for the window
    };
    using SoundPtr = std::shared_ptr<const Sound>;

    inline SoundPtr load (const File& f)
    {
        AudioFormatManager fm; fm.registerBasicFormats();
        std::unique_ptr<AudioFormatReader> r (fm.createReaderFor (f));
        if (r == nullptr || r->lengthInSamples <= 0) return {};
        const int len = (int) std::min<int64> (r->lengthInSamples, (int64) (r->sampleRate * 120.0));   // up to two minutes
        auto s = std::make_shared<Sound>();
        s->data.setSize (2, len);
        r->read (&s->data, 0, len, 0, true, true);
        if (r->numChannels == 1) s->data.copyFrom (1, 0, s->data, 0, 0, len);
        s->sampleRate = r->sampleRate; s->file = f; s->cut = len < r->lengthInSamples;
        s->peaks.assign (1024, 0.0f);
        for (int i = 0; i < len; ++i)
        {
            auto& p = s->peaks[(size_t) jmin (1023, (int) ((int64) i * 1024 / len))];
            p = jmax (p, std::abs (s->data.getSample (0, i)), std::abs (s->data.getSample (1, i)));
        }
        return s;
    }

    // "Pad C3", "Bass_F#2", "Lead Eb3" -> the MIDI note (C3 = 60); -1 if the name has none
    inline int rootInName (const String& name)
    {
        static const char* nm[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        auto words = StringArray::fromTokens (name.toUpperCase().replaceCharacters ("_-.()", "     "), " ", {});
        for (int i = words.size(); --i >= 0;)
        {
            // (2026-12-26, midi-33) flats too: "Bb2", "Eb3"
            for (auto [flat, pc] : { std::pair<const char*, int> { "DB", 1 }, { "EB", 3 }, { "GB", 6 }, { "AB", 8 }, { "BB", 10 } })
                if (words[i].startsWith (flat))
                    if (auto oct = words[i].substring (2); oct.isNotEmpty() && oct.length() <= 2 && oct.containsOnly ("0123456789-")) return jlimit (0, 127, (oct.getIntValue() + 2) * 12 + pc);
            for (int pc = 11; pc >= 0; --pc)
                if (words[i].startsWith (nm[pc]))
                {
                    auto oct = words[i].substring ((int) strlen (nm[pc]));
                    if (oct.isNotEmpty() && oct.length() <= 2 && oct.containsOnly ("0123456789-")) return jlimit (0, 127, (oct.getIntValue() + 2) * 12 + pc);
                }
        }
        return -1;
    }
    inline int rootFromName (const String& name) { const int r = rootInName (name); return r >= 0 ? r : 60; }
    inline double bpmFromName (const String& name)
    {
        auto words = StringArray::fromTokens (name.toLowerCase().replaceCharacters ("_-.()", "     "), " ", {});
        for (int i = 0; i < words.size(); ++i)
        {
            auto w = words[i];
            if (w.endsWith ("bpm") && w.dropLastCharacters (3).containsOnly ("0123456789.") && w.length() > 3) return w.dropLastCharacters (3).getDoubleValue();
            if (w == "bpm" && i > 0 && words[i - 1].containsOnly ("0123456789.")) return words[i - 1].getDoubleValue();
        }
        return 0;
    }

    //==========================================================================
    class Engine
    {
    public:
        void prepare (double sampleRate) { sr = sampleRate; for (auto& v : voices) v = {}; for (auto& v : fading) v = {}; }
        void setSound (int layer, SoundPtr s) { std::atomic_store (&sounds[(size_t) layer], std::move (s)); }
        SoundPtr sound (int layer) const { return std::atomic_load (&sounds[(size_t) layer]); }
        void set (const Settings& s) { st = s; }

        void noteOn (int note, float vel)
        {
            int made = 0;
            for (int l = 0; l < numLayers; ++l)
            {
                auto snd = sound (l);
                const auto& L = st.layers[(size_t) l];
                if (snd == nullptr || ! L.on) continue;
                const int len = snd->data.getNumSamples();
                double a = L.start * len, b = jmax (a + 32.0, (double) L.end * len);
                if (st.mode == slice)
                {
                    if (L.cuts <= 0)
                    {
                        const int k = note - 36;
                        if (k < 0 || k >= 16) continue;
                        const double w = (b - a) / 16.0; a += k * w; b = a + w;
                    }
                    else
                    {
                        double sa = 0, sb = 0;
                        if (! L.sliceAt (note - 36, sa, sb)) continue;
                        a = sa * len; b = jmax (a + 32.0, jmin ((double) len, sb * len));
                    }
                }
                // one voice (mono): a held note glides to the new one instead of starting again
                if (st.voices == 1)
                    if (auto* held = heldVoice (l); held != nullptr && st.glideMs > 0 && st.mode == chromatic)
                    {
                        held->note = note; held->vel = vel; held->held = false; held->age = ++ageCounter;
                        ++made; continue;
                    }
                auto* v = freeVoice (l);
                if (v == nullptr) continue;
                double glideFrom = -1;
                if (st.voices == 1 && st.glideMs > 0 && lastNote >= 0) glideFrom = lastNote;
                *v = {};
                v->active = true; v->layer = l; v->note = note; v->vel = vel; v->sound = snd;
                v->a = a; v->b = b; v->pos = L.reverse ? b - 1 : a; v->age = ++ageCounter;
                v->pitchNote = glideFrom >= 0 ? glideFrom : note;
                ++made;
            }
            if (made > 0) lastNote = note;
        }
        void noteOff (int note)
        {
            for (auto& v : voices)
                if (v.active && v.note == note && ! v.released && st.mode != oneShot) { if (pedal) v.held = true; else v.released = true; }
        }
        void allOff() { pedal = false; bend = 0; for (auto& v : voices) if (v.active) v.released = true; }
        // (2026-12-26, midi-28) the sustain pedal holds the notes that are let go until it is up; the pitch wheel, in semitones
        void setPedal (bool down)
        {
            pedal = down;
            if (! down) for (auto& v : voices) if (v.active && v.held) { v.held = false; v.released = true; }
        }
        void setBend (double semitones) { bend = semitones; }

        // adds into out (2 channels), n samples; beat = the song position or < 0 when stopped
        void render (float* l, float* r, int n, double beat)
        {
            if (beat < 0) beat = freeBeat;
            freeBeat = beat + n * st.bpm / 60.0 / sr;
            const double rateBeats = std::pow (0.5, st.motionRate) * 4.0;      // 1/1 = 4 beats ... 1/16 = 0.25
            const double glideCoef = st.glideMs > 0 ? 1.0 - std::exp (-1.0 / (st.glideMs * 0.001 * sr)) : 1.0;
            for (auto* bank : { &voices, &fading })
            for (auto& v : *bank)
            {
                if (! v.active) continue;
                const auto& L = st.layers[(size_t) v.layer];
                const auto& d = v.sound->data;
                const float* s0 = d.getReadPointer (0); const float* s1 = d.getReadPointer (1);
                const int len = d.getNumSamples();
                double speed = L.speed;
                const bool loops = L.loop && st.mode != slice && st.mode != oneShot;       // (2026-12-26, midi-26) a one-shot with Loop on never ended
                if (L.sync && L.fileBpm > 0) speed *= st.bpm / L.fileBpm;
                const double ratio = v.sound->sampleRate / sr;
                const float att = jmax (1.0f, L.attack * 0.001f * (float) sr), dec = jmax (1.0f, L.decay * 0.001f * (float) sr), rel = jmax (1.0f, L.release * 0.001f * (float) sr);
                const float sus = Decibels::decibelsToGain (L.sustainDb, -60.0f);
                const float gain = Decibels::decibelsToGain (L.gainDb) * (0.25f + 0.75f * v.vel);
                for (int i = 0; i < n; ++i)
                {
                    // motion: one LFO in time with the song
                    const double ph = std::fmod (beat + i * st.bpm / 60.0 / sr, rateBeats) / rateBeats;
                    const float lfo = (float) std::sin (MathConstants<double>::twoPi * ph);
                    v.pitchNote += (v.note - v.pitchNote) * glideCoef;
                    double semis = L.tune + L.fine * 0.01 + lfo * st.motionPitch + bend;
                    if (st.mode == chromatic) semis += v.pitchNote - L.root;
                    const double inc = ratio * speed * std::pow (2.0, semis / 12.0);
                    // the sound (linear interpolation)
                    const int i0 = jlimit (0, len - 1, (int) v.pos), i1 = jmin (len - 1, i0 + 1);
                    const float f = (float) (v.pos - std::floor (v.pos));
                    float xl = s0[i0] + (s0[i1] - s0[i0]) * f, xr = s1[i0] + (s1[i1] - s1[i0]) * f;
                    // fades at the trim points
                    const double fromA = (v.pos - v.a) / v.sound->sampleRate * 1000.0, toB = (v.b - v.pos) / v.sound->sampleRate * 1000.0;
                    float fade = 1.0f;
                    if (L.fadeIn > 0 && fromA < L.fadeIn) fade *= (float) (fromA / L.fadeIn);
                    if (L.fadeOut > 0 && toB < L.fadeOut && ! (st.sliceFade ? loops : L.loop && st.mode != oneShot)) fade *= (float) (toB / L.fadeOut);
                    // envelope
                    if (v.released) { v.env -= v.relStep > 0 ? v.relStep : (v.relStep = jmax (1.0e-6f, v.env / rel)); if (v.env <= 0) { v.active = false; break; } }
                    else if (v.stage == 0) { v.env += 1.0f / att; if (v.env >= 1.0f) { v.env = 1.0f; v.stage = 1; } }
                    else if (v.stage == 1) { v.env += (sus - v.env) / dec * 3.0f; if (std::abs (v.env - sus) < 1.0e-4f) v.stage = 2; }
                    // filter (one pole low-pass, a little colour; 1 = open)
                    const float cut = jlimit (0.0f, 1.0f, L.cutoff + lfo * st.motionCut * 0.5f);
                    if (cut < 0.999f)
                    {
                        const float fc = 30.0f * std::pow (600.0f, cut);
                        const float k = 1.0f - std::exp (-MathConstants<float>::twoPi * fc / (float) sr);
                        v.z1l += (xl - v.z1l) * k; v.z2l += (v.z1l - v.z2l) * k; xl = v.z2l;
                        v.z1r += (xr - v.z1r) * k; v.z2r += (v.z1r - v.z2r) * k; xr = v.z2r;
                    }
                    const float pan = jlimit (-1.0f, 1.0f, L.pan + lfo * st.motionPan);
                    const float g = v.env * gain * fade;
                    l[i] += xl * g * jmin (1.0f, 1.0f - pan);
                    r[i] += xr * g * jmin (1.0f, 1.0f + pan);
                    // move
                    v.pos += L.reverse ? -inc : inc;
                    if (! L.reverse && v.pos >= v.b) { if (loops) v.pos = v.a + (v.pos - v.b); else { v.active = false; break; } }
                    if (L.reverse && v.pos < v.a) { if (loops) v.pos = v.b - (v.a - v.pos); else { v.active = false; break; } }
                }
                if (! v.active) v.sound = nullptr;
            }
            // what the window shows (it never reads the voices themselves)
            int count = 0;
            for (int l = 0; l < numLayers; ++l)
            {
                float ph = -1.0f; uint32 newest = 0;
                for (auto& v : voices)
                    if (v.active && v.layer == l && v.sound != nullptr && v.age >= newest) { newest = v.age; ph = (float) (v.pos / v.sound->data.getNumSamples()); }
                playheads[(size_t) l] = ph;
            }
            for (auto& v : voices) count += v.active ? 1 : 0;
            activeCount = count;
        }

        int activeVoices() const { return activeCount.load(); }
        // where layer `l` plays now (0..1 of the sound), or -1 (safe from any thread)
        float playhead (int l) const { return playheads[(size_t) jlimit (0, numLayers - 1, l)].load(); }

    private:
        struct Voice
        {
            bool active = false, released = false, held = false;       // (held: let go, but the pedal is down)
            int layer = 0, note = 60, stage = 0; float vel = 1, env = 0, relStep = 0;
            double pos = 0, a = 0, b = 0, pitchNote = 60; uint32 age = 0;
            float z1l = 0, z2l = 0, z1r = 0, z2r = 0;
            SoundPtr sound;
        };
        Voice* heldVoice (int layer)
        {
            Voice* best = nullptr;
            for (auto& v : voices) if (v.active && ! v.released && v.layer == layer && (best == nullptr || v.age > best->age)) best = &v;
            return best;
        }
        // a free voice for a layer; at the Voices limit (per layer) the oldest of that layer is taken over
        Voice* freeVoice (int layer)
        {
            const int limit = jlimit (1, 16, st.voices);
            int used = 0; Voice* oldest = nullptr; Voice* oldestAny = nullptr; Voice* free = nullptr;
            for (auto& v : voices)
            {
                if (v.active)
                {
                    if (oldestAny == nullptr || v.age < oldestAny->age) oldestAny = &v;
                    if (v.layer == layer) { ++used; if (oldest == nullptr || v.age < oldest->age) oldest = &v; }
                }
                else if (free == nullptr) free = &v;
            }
            Voice* take = used >= limit ? oldest : (free != nullptr ? free : oldestAny);
            if (take != nullptr && take->active)
            {
                // (2026-12-26, app3-12) the note before stopped in one sample, a loud click with an 808: it goes on beside the new one for 3 ms
                if (st.softSteal && take->sound != nullptr && take->env > 0.0f)
                {
                    auto* f = &fading[0];
                    for (auto& v : fading) { if (! v.active) { f = &v; break; } if (v.env < f->env) f = &v; }
                    *f = *take;
                    f->released = true; f->relStep = jmax (1.0e-6f, f->env / (0.003f * (float) sr));
                }
                take->sound = nullptr; take->active = false;
            }
            return take;
        }
        double sr = 48000.0, freeBeat = 0, bend = 0;
        bool pedal = false;
        Settings st;
        std::array<Voice, 16> voices, fading;       // (fading: voices taken over, on their way out)
        std::array<std::atomic<float>, numLayers> playheads { -1.0f, -1.0f, -1.0f, -1.0f };
        std::atomic<int> activeCount { 0 };
        std::array<SoundPtr, numLayers> sounds;
        uint32 ageCounter = 0; int lastNote = -1;
    };
}

//==============================================================================
class MaxSamplerPlugin : public te::Plugin
{
public:
    static const char* getPluginName() { return "Max Sampler"; }
    static const char* xmlTypeName;

    MaxSamplerPlugin (te::PluginCreationInfo info) : Plugin (info)
    {
        auto um = getUndoManager();
        if (info.isNewPlugin) state.setProperty ("pedalWheel", true, nullptr);       // (midi-28: only samplers made from now on)
        if (info.isNewPlugin) state.setProperty ("softSteal", true, nullptr);        // (app3-12: the same)
        volV.referTo (state, "volume", um, 0.0f);
        volume = addParam ("volume", "Volume", { -40.0f, 12.0f }, [] (float v) { return (v > 0 ? "+" : "") + String (v, 1) + " dB"; },
                           [] (const String& s) { return s.retainCharacters ("0123456789.-").getFloatValue(); });
        volume->attachToCurrentValue (volV);
        modeV.referTo (state, "mode", um, (int) MaxSamp::chromatic);
        voicesV.referTo (state, "voices", um, 8);
        glideV.referTo (state, "glide", um, 0.0f);
        mRateV.referTo (state, "motionRate", um, 2);
        mPitchV.referTo (state, "motionPitch", um, 0.0f);
        mCutV.referTo (state, "motionCut", um, 0.0f);
        mPanV.referTo (state, "motionPan", um, 0.0f);
        for (int i = 0; i < MaxSamp::numLayers; ++i) loadLayer (i);
        refreshSnapshot();
    }
    ~MaxSamplerPlugin() override
    {
        notifyListenersOfDeletion();
        for (auto p : getAutomatableParameters()) p->detachFromCurrentValue();
    }

    String getName() const override                     { return getPluginName(); }
    String getPluginType() override                     { return xmlTypeName; }
    String getShortName (int) override                  { return "Sampler"; }
    String getSelectableDescription() override          { return getName(); }
    bool isSynth() override                             { return true; }
    bool takesMidiInput() override                      { return true; }
    bool takesAudioInput() override                     { return false; }
    bool producesAudioWhenNoAudioInput() override       { return true; }
    int getNumOutputChannelsGivenInputs (int) override  { return 2; }
    BusLayout getBusses() const override                { return BusLayout::singleStereoInOut(); }
    bool needsConstantBufferSize() override             { return false; }

    void initialise (const te::PluginInitialisationInfo& info) override
    {
        engine.prepare (info.sampleRate); gainNow = -1.0f;
        monoR.assign ((size_t) jmax (8192, info.blockSizeSamples * 4), 0.0f);
    }
    void deinitialise() override {}
    void reset() override { engine.allOff(); }

    void applyToBuffer (const te::PluginRenderContext& rc) override
    {
        if (rc.destBuffer == nullptr) return;
        auto& buf = *rc.destBuffer;
        te::clearChannels (buf, 0, -1, rc.bufferStartSample, rc.bufferNumSamples);
        if (! isEnabled())
        {
            // bypassed: nothing sounds, and no note stays held for when it is switched on again
            engine.allOff();
            return;
        }
        if (buf.getNumChannels() < 1) return;
        ScopedNoDenormals noDenormals;
        MaxSamp::Settings s;
        { const SpinLock::ScopedLockType sl (snapLock); s = snapshot; }
        s.bpm = edit.tempoSequence.getInternalSequence().getBpmAt (rc.editTime.getStart());
        engine.set (s);
        // (2026-12-26, code-9) in quarters, as the tempo counts: the engine's beat is an eighth in 6/8 (Motion jumped at every block). A
        // sampler of a project saved before keeps what it had
        auto& ts = edit.tempoSequence.getInternalSequence();        // (app9-1: the finished sequence only, no waiting on the audio thread)
        const double beat = rc.isPlaying ? ts.toBeats (rc.editTime.getStart()).inBeats() * (quarters.load() ? 4.0 / jmax (1, ts.getTimeSignatureAt (rc.editTime.getStart()).denominator) : 1.0) : -1.0;
        float* l = buf.getWritePointer (0, rc.bufferStartSample);
        const bool mono = buf.getNumChannels() < 2;
        if (mono && (int) monoR.size() < rc.bufferNumSamples) return;          // (sized in initialise)
        if (mono) std::fill (monoR.begin(), monoR.begin() + rc.bufferNumSamples, 0.0f);
        float* r = mono ? monoR.data() : buf.getWritePointer (1, rc.bufferStartSample);
        int done = 0;
        auto renderTo = [&] (int upTo)
        {
            upTo = jlimit (done, rc.bufferNumSamples, upTo);
            if (upTo > done) engine.render (l + done, r + done, upTo - done, beat < 0 ? -1.0 : beat + done * s.bpm / 60.0 / sampleRate);
            done = upTo;
        };
        if (rc.bufferForMidiMessages != nullptr)
        {
            if (rc.bufferForMidiMessages->isAllNotesOff) engine.allOff();
            for (auto& m : *rc.bufferForMidiMessages)
            {
                renderTo (roundToInt (m.getTimeStamp() * sampleRate));
                if (m.isNoteOn()) { engine.noteOn (m.getNoteNumber(), m.getFloatVelocity()); lastPlayed = m.getNoteNumber(); }
                else if (m.isNoteOff()) engine.noteOff (m.getNoteNumber());
                else if (m.isAllNotesOff() || m.isAllSoundOff()) engine.allOff();
                else if (s.pedalWheel && m.isSustainPedalOn()) engine.setPedal (true);
                else if (s.pedalWheel && m.isSustainPedalOff()) engine.setPedal (false);
                else if (s.pedalWheel && m.isPitchWheel()) engine.setBend ((m.getPitchWheelValue() - 8192) / 8192.0 * 2.0);
            }
        }
        renderTo (rc.bufferNumSamples);
        const float g = Decibels::decibelsToGain (volume->getCurrentValue());
        // (2026-12-26, app6-7) it moves over the block, it stepped; a project from before with a drawn curve on Volume keeps what it had
        const float from = gainNow < 0.0f || ! (sound4.load() || ! volume->isAutomationActive()) ? g : gainNow; gainNow = g;
        if (from != g) for (int c = 0; c < jmin (2, buf.getNumChannels()); ++c) buf.applyGainRamp (c, rc.bufferStartSample, rc.bufferNumSamples, from, g);
        else if (std::abs (g - 1.0f) > 1.0e-6f) for (int c = 0; c < jmin (2, buf.getNumChannels()); ++c) buf.applyGain (c, rc.bufferStartSample, rc.bufferNumSamples, g);
        if (mono) for (int i = 0; i < rc.bufferNumSamples; ++i) l[i] = (l[i] + r[i]) * 0.5f;     // (a mono track: both sides once)
    }

    void restorePluginStateFromValueTree (const ValueTree& v) override
    {
        te::copyPropertiesToCachedValues (v, volV, glideV, mPitchV, mCutV, mPanV);
        te::copyPropertiesToCachedValues (v, modeV, voicesV, mRateV);
        for (auto prop : layerProps()) for (int i = 0; i < MaxSamp::numLayers; ++i)
        {
            if (v.hasProperty (key (i, prop))) state.setProperty (key (i, prop), v[key (i, prop)], nullptr);
            else state.removeProperty (key (i, prop), nullptr);
        }
        for (auto p : getAutomatableParameters()) p->updateFromAttachedValue();
        for (int i = 0; i < MaxSamp::numLayers; ++i) loadLayer (i);
        refreshSnapshot();
    }

    // the audio thread reads a copy of the settings, made here when the state changes (never the state itself)
    void valueTreePropertyChanged (ValueTree& v, const Identifier& id) override
    {
        te::Plugin::valueTreePropertyChanged (v, id);
        if (v != state) return;
        for (int i = 0; i < MaxSamp::numLayers; ++i)
            if (id == key (i, "file")) loadLayer (i);           // (undo / redo of a loaded sound)
        refreshSnapshot();
    }
    std::atomic<bool> quarters { true }, sound4 { true };
    float gainNow = -1.0f;        // (audio thread) the volume the last block ended with; < 0: none yet
    void refreshSnapshot()
    {
        quarters = MaxState::fixed (state); sound4 = MaxState::version (state) >= 4;
        auto s = settings();
        const SpinLock::ScopedLockType sl (snapLock);
        snapshot = s;
    }

    // a layer's settings live in the state as "l0_start", "l2_tune" ...
    static StringArray layerProps() { return { "file", "start", "end", "speed", "tune", "fine", "pan", "attack", "decay", "sustain", "release", "cutoff", "gain", "fadeIn", "fadeOut", "root", "loop", "reverse", "sync", "on", "bpm", "cuts" }; }
    static Identifier key (int layer, const String& prop) { return Identifier ("l" + String (layer) + "_" + prop); }
    var get (int layer, const String& prop, var def) const { return state.getProperty (key (layer, prop), def); }
    void setValue (int layer, const String& prop, var v) { state.setProperty (key (layer, prop), v, getUndoManager()); }

    MaxSamp::Settings settings() const
    {
        MaxSamp::Settings s;
        // (straight from the state: when the listener runs, the CachedValues may not have their new value yet)
        s.mode = jlimit (0, MaxSamp::numModes - 1, (int) state.getProperty ("mode", (int) MaxSamp::chromatic));
        s.pedalWheel = (bool) state.getProperty ("pedalWheel", false); s.sliceFade = MaxState::version (state) >= 3;
        s.softSteal = (bool) state.getProperty ("softSteal", false);
        s.voices = jlimit (1, 16, (int) state.getProperty ("voices", 8));
        s.glideMs = (float) state.getProperty ("glide", 0.0f); s.motionRate = jlimit (0, 4, (int) state.getProperty ("motionRate", 2));
        s.motionPitch = (float) state.getProperty ("motionPitch", 0.0f); s.motionCut = (float) state.getProperty ("motionCut", 0.0f); s.motionPan = (float) state.getProperty ("motionPan", 0.0f);
        for (int i = 0; i < MaxSamp::numLayers; ++i)
        {
            auto& L = s.layers[(size_t) i];
            L.start = (float) get (i, "start", 0.0f); L.end = (float) get (i, "end", 1.0f);
            L.speed = (float) get (i, "speed", 1.0f); L.tune = (float) get (i, "tune", 0.0f); L.fine = (float) get (i, "fine", 0.0f);
            L.pan = (float) get (i, "pan", 0.0f); L.attack = (float) get (i, "attack", 2.0f); L.decay = (float) get (i, "decay", 300.0f);
            L.sustainDb = (float) get (i, "sustain", 0.0f); L.release = (float) get (i, "release", 200.0f); L.cutoff = (float) get (i, "cutoff", 1.0f);
            L.gainDb = (float) get (i, "gain", 0.0f); L.fadeIn = (float) get (i, "fadeIn", 0.0f); L.fadeOut = (float) get (i, "fadeOut", 0.0f);
            L.root = (int) get (i, "root", 60); L.loop = (bool) get (i, "loop", false); L.reverse = (bool) get (i, "reverse", false);
            L.sync = (bool) get (i, "sync", false); L.on = (bool) get (i, "on", true);
            L.fileBpm = MaxSamp::bpmFromName (File (get (i, "file", String()).toString()).getFileNameWithoutExtension());
            if (L.fileBpm <= 0) L.fileBpm = (double) get (i, "bpm", 0.0);          // (midi-27: found in the audio)
            if (const auto c = get (i, "cuts", String()).toString(); c.isNotEmpty())
                for (auto& t : StringArray::fromTokens (c, " ", {}))
                    if (L.cuts < (int) L.cut.size()) L.cut[(size_t) L.cuts++] = jlimit (0.0f, 1.0f, t.getFloatValue());
        }
        return s;
    }

    // a sound into a layer (from the window, a drop or a track made from the Browser)
    bool setSoundFile (int layer, const File& f)
    {
        auto snd = MaxSamp::load (f);
        if (snd == nullptr) return false;
        keep.push_back (snd);
        engine.setSound (layer, snd);                                 // (before the property: its listener then sees it loaded)
        for (auto* p : { "bpm", "cuts" }) state.removeProperty (key (layer, p), getUndoManager());  // (the other sound's)
        setValue (layer, "file", f.getFullPathName());
        setValue (layer, "root", MaxSamp::rootFromName (f.getFileNameWithoutExtension()));
        setValue (layer, "start", 0.0f); setValue (layer, "end", 1.0f); setValue (layer, "on", true);
        pruneKept();
        refreshSnapshot();
        return true;
    }
    MaxSamp::SoundPtr sound (int layer) const { return engine.sound (layer); }
    MaxSamp::Engine& getEngine() { return engine; }

    std::unique_ptr<EditorComponent> createEditor() override;

    te::AutomatableParameter::Ptr volume;
    CachedValue<float> volV, glideV, mPitchV, mCutV, mPanV;
    CachedValue<int> modeV, voicesV, mRateV;
    std::atomic<int> lastPlayed { -1 };

private:
    // sounds nobody uses any more (not a layer, not a playing voice) are freed here, on the message thread
    void pruneKept()
    {
        std::vector<MaxSamp::SoundPtr> live;
        for (int i = 0; i < MaxSamp::numLayers; ++i) if (auto sp = engine.sound (i)) live.push_back (sp);
        keep.erase (std::remove_if (keep.begin(), keep.end(), [&] (const MaxSamp::SoundPtr& k)
        {
            return std::find (live.begin(), live.end(), k) == live.end() && k.use_count() <= 1;
        }), keep.end());
    }
    void loadLayer (int i)
    {
        auto path = get (i, "file", String()).toString();
        if (path.isEmpty()) { engine.setSound (i, {}); return; }
        auto cur = engine.sound (i);
        if (cur != nullptr && cur->file.getFullPathName() == path) return;
        auto snd = MaxSamp::load (File (path));
        if (snd != nullptr) keep.push_back (snd);
        engine.setSound (i, snd);
        pruneKept();
    }
    MaxSamp::Engine engine;
    SpinLock snapLock;
    std::vector<float> monoR;
    MaxSamp::Settings snapshot;
    std::vector<MaxSamp::SoundPtr> keep;        // (a replaced sound is freed here, never on the audio thread)
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MaxSamplerPlugin)
};
inline const char* MaxSamplerPlugin::xmlTypeName = "MaxSampler";

//==============================================================================
class MaxSamplerEditor : public te::Plugin::EditorComponent, public FileDragAndDropTarget, public DragAndDropTarget, private Timer
{
public:
    explicit MaxSamplerEditor (MaxSamplerPlugin& p) : plugin (p)
    {
        setSize (1000, 640);
        constrainer.setMinimumSize (900, 580);
        startTimerHz (30);
    }
    bool allowWindowResizing() override                         { return true; }
    ComponentBoundsConstrainer* getBoundsConstrainer() override { return &constrainer; }
    static Colour accent() { return Colour (0xff2fd6b4); }

    struct Knob { String prop, label; float lo, hi, def; bool global = false; std::function<String (float)> text; };
    std::vector<Knob> knobsForTab() const
    {
        auto ms = [] (float v) { return v >= 1000 ? String (v / 1000.0f, 2) + " s" : String (roundToInt (v)) + " ms"; };
        if (tab == 0) return {
            { "speed", "SPEED", 0.25f, 4.0f, 1.0f, false, [] (float v) { return String (v, 2) + String (CharPointer_UTF8 ("\xc3\x97")); } },
            { "tune", "TUNE", -24.0f, 24.0f, 0.0f, false, [] (float v) { return String (roundToInt (v)) + " st"; } },
            { "fine", "FINE", -100.0f, 100.0f, 0.0f, false, [] (float v) { return String (roundToInt (v)) + " ct"; } },
            { "pan", "PAN", -1.0f, 1.0f, 0.0f, false, [] (float v) { return std::abs (v) < 0.01f ? String ("C") : String (roundToInt (std::abs (v) * 100)) + (v < 0 ? "L" : "R"); } },
            { "attack", "ATTACK", 0.0f, 2000.0f, 2.0f, false, ms },
            { "decay", "DECAY", 1.0f, 4000.0f, 300.0f, false, ms },
            { "sustain", "SUSTAIN", -60.0f, 0.0f, 0.0f, false, [] (float v) { return String (v, 1) + " dB"; } },
            { "release", "RELEASE", 1.0f, 6000.0f, 200.0f, false, ms },
            { "cutoff", "FILTER", 0.0f, 1.0f, 1.0f, false, [] (float v) { if (v >= 0.999f) return String ("Open"); auto f = 30.0f * std::pow (600.0f, v); return f >= 1000 ? String (f / 1000.0f, 1) + " kHz" : String (roundToInt (f)) + " Hz"; } },
            { "gain", "GAIN", -24.0f, 12.0f, 0.0f, false, [] (float v) { return (v > 0 ? "+" : "") + String (v, 1) + " dB"; } } };
        if (tab == 1) return {
            { "motionRate", "RATE", 0.0f, 4.0f, 2.0f, true, [] (float v) { static const char* r[] = { "1/1", "1/2", "1/4", "1/8", "1/16" }; return String (r[jlimit (0, 4, roundToInt (v))]); } },
            { "motionPitch", "PITCH", 0.0f, 2.0f, 0.0f, true, [] (float v) { return String (v, 2) + " st"; } },
            { "motionCut", "FILTER", 0.0f, 1.0f, 0.0f, true, [] (float v) { return String (roundToInt (v * 100)) + " %"; } },
            { "motionPan", "PAN", 0.0f, 1.0f, 0.0f, true, [] (float v) { return String (roundToInt (v * 100)) + " %"; } } };
        return {
            { "start", "START", 0.0f, 1.0f, 0.0f, false, [this] (float v) { return secondsText (v); } },
            { "end", "END", 0.0f, 1.0f, 1.0f, false, [this] (float v) { return secondsText (v); } },
            { "fadeIn", "FADE IN", 0.0f, 1000.0f, 0.0f, false, ms },
            { "fadeOut", "FADE OUT", 0.0f, 2000.0f, 0.0f, false, ms } };
    }
    String secondsText (float frac) const
    {
        auto s = plugin.sound (layer);
        if (s == nullptr) return String (roundToInt (frac * 100)) + " %";
        return String (frac * s->data.getNumSamples() / s->sampleRate, 2) + " s";
    }
    float valueOf (const Knob& k) const
    {
        if (k.global) return (float) plugin.state.getProperty (k.prop, k.def);
        return (float) plugin.get (layer, k.prop, k.def);
    }
    void setKnob (const Knob& k, float v)
    {
        v = jlimit (k.lo, k.hi, v);
        // (2026-12-26, midi-2) whole semitones / cents, as the text says (a sound tuned before keeps its value until the knob is moved)
        if (k.prop == "motionRate" || k.prop == "tune" || k.prop == "fine") v = (float) roundToInt (v);
        if (k.global) plugin.state.setProperty (k.prop, k.prop == "motionRate" ? var ((int) v) : var (v), plugin.getUndoManager());
        else plugin.setValue (layer, k.prop, v);
    }

    void resized() override
    {
        auto r = getLocalBounds().toFloat();
        top = r.removeFromTop (52.0f);
        auto t = top.reduced (18.0f, 11.0f);
        loadB = t.removeFromLeft (120.0f); t.removeFromLeft (8.0f);
        playB = t.removeFromLeft (64.0f); t.removeFromLeft (8.0f);
        presetB = t.removeFromLeft (140.0f);
        powerB = t.removeFromRight (28.0f); t.removeFromRight (8.0f);
        redoB = t.removeFromRight (28.0f); t.removeFromRight (8.0f);
        undoB = t.removeFromRight (28.0f); t.removeFromRight (8.0f);
        abB = t.removeFromRight (54.0f);
        auto body = r.reduced (18.0f);
        auto row = body.removeFromTop (34.0f); body.removeFromTop (14.0f);
        tabR.clear(); layerR.clear(); modeR.clear();
        for (int i = 0; i < 3; ++i) { tabR.push_back (row.removeFromLeft (96.0f)); row.removeFromLeft (8.0f); }
        row.removeFromLeft (24.0f);
        for (int i = 0; i < MaxSamp::numLayers; ++i) { layerR.push_back (row.removeFromLeft (40.0f)); row.removeFromLeft (6.0f); }
        for (int i = MaxSamp::numModes; --i >= 0;)
        {
            auto w = (float) GlyphArrangement::getStringWidthInt (FontOptions (UI::fs (13.0f)), MaxSamp::modeName (i)) + 18.0f;
            modeR.insert (modeR.begin(), row.removeFromRight (w));
        }
        auto bottom = body.removeFromBottom (52.0f); body.removeFromBottom (14.0f);
        knobsArea = body.removeFromBottom (130.0f); body.removeFromBottom (12.0f);
        wave = body;
        chips.clear();
        auto b = bottom.reduced (12.0f, 8.0f);
        const float k = jmax (1.0f, (b.getWidth() - 60.0f) / 754.0f);        // (2026-12-26, design-35: the row fills the window's width, as the panels above it)
        for (float w : { 150.0f, 64.0f, 80.0f, 136.0f, 106.0f, 90.0f, 128.0f }) { chips.push_back (b.removeFromLeft (w * k)); b.removeFromLeft (10.0f); }
    }

    void paint (Graphics& g) override
    {
        using namespace MaxLook;
        g.fillAll (bg);
        const auto ac = accent();
        g.setColour (line); g.fillRect (top.getX(), top.getBottom() - 1.0f, top.getWidth(), 1.0f);
        cardFill (g, loadB, 8.0f, card2);
        g.setColour (text); g.setFont (FontOptions (UI::fs (12.5f), Font::bold));
        g.drawText (String (CharPointer_UTF8 ("Load sound\xe2\x80\xa6")), loadB, Justification::centred);
        // (2026-12-26, midi-46) hear it without a keyboard: its root (Slice: the slices one after the other), as long as it is held
        cardFill (g, playB, 8.0f, playNote >= 0 ? ac.withAlpha (0.35f) : card2);
        g.setColour (text); g.drawText (String (CharPointer_UTF8 ("\xe2\x96\xb6 Play")), playB, Justification::centred);
        cardFill (g, presetB, 8.0f, card2); g.setColour (text);          // (2026-12-26, dsp-19) your own presets: every layer with its sound
        g.drawText (MaxPresets::shown (plugin, "Presets"), presetB.reduced (12.0f, 0.0f), Justification::centredLeft, true);
        g.setFont (caps (14.0f, 0.12f)); g.drawText ("MAX SAMPLER", top, Justification::centred);
        MaxUndo::buttons (g, plugin, undoB, redoB, ac);
        MaxAB::key (g, plugin, abB);
        iconButton (g, powerB, Icon::power, plugin.isEnabled(), ac, 0.0f);

        static const char* tabs[] = { "Play", "Motion", "Trim" };
        for (int i = 0; i < 3; ++i)
        {
            cardFill (g, tabR[(size_t) i], 10.0f, i == tab ? ac.withAlpha (0.22f) : card2);
            if (i == tab) { g.setColour (ac.withAlpha (0.6f)); g.drawRoundedRectangle (tabR[(size_t) i].reduced (0.5f), 10.0f, 1.0f); }
            g.setColour (i == tab ? text : dim); g.setFont (FontOptions (UI::fs (13.5f)));
            g.drawText (tabs[i], tabR[(size_t) i], Justification::centred);
        }
        for (int i = 0; i < MaxSamp::numLayers; ++i)
        {
            const bool has = plugin.sound (i) != nullptr, on = (bool) plugin.get (i, "on", true);
            g.setColour (i == layer ? ac : card2); g.fillRoundedRectangle (layerR[(size_t) i], 10.0f);
            g.setColour (i == layer ? Colours::black : (has && on ? text : faint)); g.setFont (FontOptions (UI::fs (14.0f), Font::bold));
            g.drawText (String::charToString ((juce_wchar) ('A' + i)), layerR[(size_t) i], Justification::centred);
            if (has && ! on) { g.setColour (faint); g.drawLine (layerR[(size_t) i].getX() + 8, layerR[(size_t) i].getBottom() - 8, layerR[(size_t) i].getRight() - 8, layerR[(size_t) i].getY() + 8, 1.5f); }
        }
        for (int i = 0; i < MaxSamp::numModes; ++i)
        {
            g.setColour (i == plugin.modeV.get() ? text : faint); g.setFont (FontOptions (UI::fs (13.0f), i == plugin.modeV.get() ? Font::bold : Font::plain));
            g.drawText (MaxSamp::modeName (i), modeR[(size_t) i], Justification::centred);
        }

        // the sound
        cardFill (g, wave, 14.0f, Colour (0xff0b0b0e));
        auto snd = plugin.sound (layer);
        auto inner = wave.reduced (14.0f, 18.0f);
        const float st = (float) plugin.get (layer, "start", 0.0f), en = (float) plugin.get (layer, "end", 1.0f);
        if (snd != nullptr)
        {
            const float xs = inner.getX() + inner.getWidth() * st, xe = inner.getX() + inner.getWidth() * en;
            const int bars = jmax (32, (int) inner.getWidth() / 3);
            for (int i = 0; i < bars; ++i)
            {
                const int a = i * 1024 / bars, b = jmax (a + 1, (i + 1) * 1024 / bars);
                float pk = 0; for (int k = a; k < b; ++k) pk = jmax (pk, snd->peaks[(size_t) k]);
                const float x = inner.getX() + inner.getWidth() * (i + 0.5f) / bars;
                const float h = jmax (1.0f, pk * inner.getHeight() * 0.48f);
                g.setColour (x >= xs && x <= xe ? ac : Colour (0xff3a3d44));
                g.fillRect (x - 1.0f, inner.getCentreY() - h, 2.0f, h * 2.0f);
            }
            // (midi-46) Slice: where the keys from C1 upwards begin
            if (plugin.modeV.get() == MaxSamp::slice)
            {
                const auto s = plugin.settings().layers[(size_t) layer];
                g.setColour (Colours::white.withAlpha (0.45f));
                double sa = 0, sb = 0;
                for (int k = 0; s.sliceAt (k, sa, sb); ++k) g.fillRect (inner.getX() + inner.getWidth() * (float) sa, inner.getY(), 1.0f, inner.getHeight());
            }
            // the amp envelope over the trimmed part
            {
                const auto s = plugin.settings().layers[(size_t) layer];
                const double secs = (en - st) * snd->data.getNumSamples() / snd->sampleRate / jmax (0.01f, s.speed);
                auto xOfMs = [&] (double ms) { return xs + (float) jlimit (0.0, 1.0, ms / 1000.0 / jmax (0.01, secs)) * (xe - xs); };
                const float yTop = inner.getY() + 8.0f, yBot = inner.getBottom();
                const float susY = yBot - (yBot - yTop) * Decibels::decibelsToGain (s.sustainDb, -60.0f);
                Path p;
                p.startNewSubPath (xs, yBot);
                p.lineTo (xOfMs (s.attack), yTop);
                p.lineTo (xOfMs (s.attack + s.decay), susY);
                const float relX = jmax (xOfMs (s.attack + s.decay), xe - (float) jlimit (0.0, 1.0, s.release / 1000.0 / jmax (0.01, secs)) * (xe - xs));
                p.lineTo (relX, susY);
                p.lineTo (xe, yBot);
                g.setColour (Colours::white.withAlpha (0.85f)); g.strokePath (p, PathStrokeType (1.5f));
                g.setColour (text); g.setFont (caps (10.0f));
                // (2026-12-26, design-35: the decay line ran through it) between the START and END signs, over the envelope
                if (xe - xs > 210.0f) g.drawText ("AMP ENVELOPE", Rectangle<float> (xs + 42.0f, wave.getY() + 6.0f, 130.0f, 14.0f), Justification::centredLeft);
            }
            for (auto [x, lab] : { std::pair<float, const char*> { xs, "START" }, { xe, "END" } })
            {
                g.setColour (ac); g.fillRect (x - 1.0f, inner.getY(), 2.0f, inner.getHeight());
                auto tag = Rectangle<float> (x - 32.0f, wave.getY() + 4.0f, 64.0f, 18.0f);
                g.fillRoundedRectangle (tag, 9.0f);
                g.setColour (Colours::black); g.setFont (caps (9.5f)); g.drawText (lab, tag, Justification::centred);
            }
            if (auto ph = plugin.getEngine().playhead (layer); ph >= 0)
            {
                g.setColour (Colours::white); g.fillRect (inner.getX() + inner.getWidth() * ph, inner.getY(), 1.0f, inner.getHeight());
            }
            g.setColour (faint); g.setFont (FontOptions (UI::fs (11.0f)));
            g.drawText (String (snd->data.getNumSamples() / snd->sampleRate, 1) + " s", wave.reduced (14.0f, 4.0f), Justification::bottomRight);
            g.drawText (note.isNotEmpty() ? note : snd->file.getFileName() + (snd->cut ? "  (only the first 2 minutes)" : ""), wave.reduced (14.0f, 4.0f), Justification::bottomLeft);
        }
        else if (const auto gone = plugin.get (layer, "file", String()).toString(); gone.isNotEmpty())
        {
            // (2026-12-26, midi-8) the file is not there: said, not shown as an empty layer
            g.setColour (text); g.setFont (FontOptions (UI::fs (14.0f)));
            g.drawText ("Missing: " + File (gone).getFileName(), wave, Justification::centred);
            g.setColour (dim); g.setFont (FontOptions (UI::fs (11.5f)));
            g.drawText (note.isNotEmpty() ? note : File (gone).getParentDirectory().getFullPathName(), wave.translated (0.0f, 24.0f), Justification::centred, true);
        }
        else
        {
            if (note.isNotEmpty()) { g.setColour (text); g.setFont (FontOptions (UI::fs (11.5f))); g.drawText (note, wave.translated (0.0f, 24.0f), Justification::centred, true); }
            g.setColour (dim); g.setFont (FontOptions (UI::fs (14.0f)));
            g.drawText (String ("Drop a sound here (from the Browser or Finder) for layer ") + String::charToString ((juce_wchar) ('A' + layer)), wave, Justification::centred);
        }
        if (dropHover) { g.setColour (ac.withAlpha (0.15f)); g.fillRoundedRectangle (wave, 14.0f); }

        // knobs
        auto ks = knobsForTab();
        const float kw = jmin (96.0f, knobsArea.getWidth() / jmax (1, (int) ks.size()));
        auto kr = knobsArea.withSizeKeepingCentre (kw * ks.size(), knobsArea.getHeight());
        knobR.clear();
        for (auto& k : ks)
        {
            auto a = kr.removeFromLeft (kw).reduced (12.0f, 0.0f);
            knobR.push_back (a);
            const float v = valueOf (k);
            knob (g, a, k.label, k.text (v), (v - k.lo) / (k.hi - k.lo), ac, snd != nullptr || k.global);
        }

        // chips
        const auto L = plugin.settings().layers[(size_t) layer];
        static const char* nm[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        const bool detected = snd != nullptr && MaxSamp::rootInName (snd->file.getFileNameWithoutExtension()) == L.root;
        const String chipText[] = { "Root " + String (nm[L.root % 12]) + String (L.root / 12 - 5 + Prefs::middleC()) + (detected ? " (from name)" : ""),
                                    "Loop", "Reverse", findingTempo ? String (CharPointer_UTF8 ("Finding tempo\xe2\x80\xa6")) : ! L.sync ? String ("Sync to tempo") : L.fileBpm > 0 ? "Sync " + String (L.fileBpm, 1) + " BPM" : String ("Sync: no tempo"), "Glide " + String (roundToInt (plugin.glideV.get())) + " ms", "Voices " + String (plugin.voicesV.get()),
                                    findingHits ? String (CharPointer_UTF8 ("Finding hits\xe2\x80\xa6")) : L.cuts > 0 ? "Slices: " + String (L.cuts) + " hits" : String ("Slices: 16 equal") };
        const bool canLoop = plugin.modeV.get() != MaxSamp::oneShot && plugin.modeV.get() != MaxSamp::slice;       // (midi-26: these play to their end)
        const bool lit[] = { false, L.loop && canLoop, L.reverse, L.sync && L.fileBpm > 0, plugin.glideV.get() > 0, false, L.cuts > 0 && plugin.modeV.get() == MaxSamp::slice };
        cardFill (g, chips.front().getUnion (chips.back()).expanded (12.0f, 8.0f), 14.0f, card);
        for (size_t i = 0; i < chips.size(); ++i)
        {
            cardFill (g, chips[i], 10.0f, lit[i] ? ac.withAlpha (0.22f) : card2);
            g.setColour (lit[i] ? text : (i == 1 && ! canLoop) || (i == 6 && plugin.modeV.get() != MaxSamp::slice) ? faint : dim); g.setFont (FontOptions (UI::fs (12.5f)));
            g.drawText (chipText[i], chips[i], Justification::centred, true);
        }
    }

    void mouseDown (const MouseEvent& e) override
    {
        if (typing != nullptr) { if (typing->onReturnKey) typing->onReturnKey(); return; }       // (a click beside the number: taken)
        auto p = e.position;
        if (undoB.contains (p)) { MaxUndo::run (plugin, false); repaint(); return; }
        if (redoB.contains (p)) { MaxUndo::run (plugin, true); repaint(); return; }
        if (powerB.contains (p)) { plugin.setEnabled (! plugin.isEnabled()); repaint(); return; }
        if (abB.contains (p)) { MaxAB::flip (plugin); note = {}; repaint(); return; }
        if (presetB.contains (p))
        {
            PopupMenu m; MaxPresets::addTo (m, plugin, *this);
            m.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withTargetScreenArea (localAreaToGlobal (presetB.toNearestInt())));
            return;
        }
        MaxUndo::begin (plugin, "Max Sampler");
        if (loadB.contains (p)) { chooseFile(); return; }
        if (playB.contains (p)) { startPlay(); return; }
        for (int i = 0; i < 3; ++i) if (tabR[(size_t) i].contains (p)) { tab = i; repaint(); return; }
        for (int i = 0; i < MaxSamp::numLayers; ++i)
            if (layerR[(size_t) i].contains (p))
            {
                // (2026-12-26, midi-33: a click on the shown layer switched it off; only a right-click does)
                if (e.mods.isPopupMenu()) { if (plugin.sound (i) != nullptr) MaxUndo::begin (plugin, "Max Sampler: layer on / off"), plugin.setValue (i, "on", ! (bool) plugin.get (i, "on", true)); }
                layer = i; repaint(); return;
            }
        for (int i = 0; i < MaxSamp::numModes; ++i) if (modeR[(size_t) i].contains (p)) { MaxUndo::begin (plugin, "Max Sampler: mode"); plugin.modeV = i; repaint(); return; }
        for (size_t i = 0; i < chips.size(); ++i)
            if (chips[i].contains (p))
            {
                if (i == 0) { rootMenu(); return; }
                if (i == 3 && syncNeedsTempo()) return;
                if (i == 6) { sliceMode(); return; }
                MaxUndo::begin (plugin, "Max Sampler: option");
                if (i == 1) plugin.setValue (layer, "loop", ! (bool) plugin.get (layer, "loop", false));
                if (i == 2) plugin.setValue (layer, "reverse", ! (bool) plugin.get (layer, "reverse", false));
                if (i == 3) plugin.setValue (layer, "sync", ! (bool) plugin.get (layer, "sync", false));
                if (i == 4) { const float steps[] = { 0, 20, 40, 80, 160 }; int k = 0; for (int s = 0; s < 5; ++s) if (std::abs (steps[s] - plugin.glideV.get()) < 1) k = s; plugin.glideV = steps[(k + 1) % 5]; if (plugin.glideV.get() > 0) plugin.voicesV = 1; }
                if (i == 5) { const int vs[] = { 1, 4, 8, 16 }; int k = 2; for (int s = 0; s < 4; ++s) if (vs[s] == plugin.voicesV.get()) k = s; plugin.voicesV = vs[(k + 1) % 4]; }
                repaint(); return;
            }
        // knobs: drag up / down (Shift = fine), double-click = default
        auto ks = knobsForTab();
        for (size_t i = 0; i < knobR.size() && i < ks.size(); ++i)
            if (knobR[i].contains (p))
            {
                // (2026-12-26, midi-46) a double-click on the number under a knob (or a right-click, or a Cmd-click): type it; on the knob: its default
                if (e.mods.isPopupMenu() || e.mods.isCommandDown() || (e.getNumberOfClicks() > 1 && p.y > knobR[i].getY() + knobR[i].getWidth())) { typeValue (ks[i], knobR[i]); return; }
                if (e.getNumberOfClicks() > 1) { MaxUndo::begin (plugin, "Max Sampler: " + ks[i].label.toLowerCase()); setKnob (ks[i], ks[i].def); repaint(); return; }
                dragKnob = (int) i; dragStart = valueOf (ks[i]); MaxUndo::begin (plugin, "Max Sampler: " + ks[i].label.toLowerCase());
                return;
            }
        // the trim handles on the waveform
        auto inner = wave.reduced (14.0f, 18.0f);
        if (wave.contains (p) && plugin.sound (layer) != nullptr)
        {
            const float st = (float) plugin.get (layer, "start", 0.0f), en = (float) plugin.get (layer, "end", 1.0f);
            const float xs = inner.getX() + inner.getWidth() * st, xe = inner.getX() + inner.getWidth() * en;
            dragTrim = std::abs (p.x - xs) < std::abs (p.x - xe) ? 1 : 2;
            MaxUndo::begin (plugin, "Max Sampler: trim");
            mouseDrag (e);
        }
    }
    // (2026-12-26, dsp-19) the wheel turns the knob under the mouse, Shift = fine. The value goes on between the events: tune, fine
    // and rate stop at whole numbers, a slow wheel would never leave one
    void mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w) override
    {
        if (w.isInertial) return;                                    // (2026-12-26, c7-6: the same way round as everywhere, not by momentum)
        const float d = Wheel::turn (w); auto ks = knobsForTab();
        for (size_t i = 0; i < knobR.size() && i < ks.size(); ++i)
            if (knobR[i].contains (e.position) && d != 0.0f)
            {
                const auto& k = ks[i]; const auto now = Time::getMillisecondCounter(); const auto id = k.prop + String (layer);
                if (id != wheelOn || now - wheelAt > 600) wheelV = valueOf (k);
                wheelOn = id; wheelAt = now;
                wheelV = jlimit (k.lo, k.hi, wheelV + d * (e.mods.isShiftDown() ? 0.02f : 0.12f) * (k.hi - k.lo));
                MaxWheel::step (plugin, this, "Max Sampler: " + k.label.toLowerCase());
                setKnob (k, wheelV); repaint(); return;
            }
    }
    String wheelOn; uint32 wheelAt = 0; float wheelV = 0;
    void mouseDrag (const MouseEvent& e) override
    {
        if (dragKnob >= 0)
        {
            auto ks = knobsForTab();
            if (dragKnob >= (int) ks.size()) return;
            auto& k = ks[(size_t) dragKnob];
            const float range = k.hi - k.lo;
            setKnob (k, dragStart + FineDrag::up (e) / 200.0f * range);
            repaint(); return;
        }
        if (dragTrim > 0)
        {
            auto inner = wave.reduced (14.0f, 18.0f);
            const float v = jlimit (0.0f, 1.0f, (e.position.x - inner.getX()) / inner.getWidth());
            if (dragTrim == 1) plugin.setValue (layer, "start", jmin (v, (float) plugin.get (layer, "end", 1.0f) - 0.002f));
            else plugin.setValue (layer, "end", jmax (v, (float) plugin.get (layer, "start", 0.0f) + 0.002f));
            repaint();
        }
    }
    void mouseUp (const MouseEvent&) override { dragKnob = -1; dragTrim = 0; stopPlay(); }
    ~MaxSamplerEditor() override { stopPlay(); }

    // drops: files from the Finder, or sounds from the Browser
    bool isInterestedInFileDrag (const StringArray&) override { return true; }
    void fileDragEnter (const StringArray&, int, int) override { dropHover = true; repaint(); }
    void fileDragExit (const StringArray&) override { dropHover = false; repaint(); }
    void filesDropped (const StringArray& files, int, int) override { dropHover = false; loadAll (files); }
    bool isInterestedInDragSource (const SourceDetails& d) override { return d.description.toString().startsWith ("mediafile:"); }
    void itemDragEnter (const SourceDetails&) override { dropHover = true; repaint(); }
    void itemDragExit (const SourceDetails&) override { dropHover = false; repaint(); }
    void itemDropped (const SourceDetails& d) override
    {
        dropHover = false;
        loadAll (StringArray::fromLines (d.description.toString().fromFirstOccurrenceOf ("mediafile:", false, false)));
    }

private:
    // several sounds: one per layer from the selected one (2026-12-26, midi-33: what could not be loaded is said)
    void loadAll (StringArray paths)
    {
        paths.removeEmptyStrings();
        note = {};
        if (paths.isEmpty()) { repaint(); return; }
        MaxUndo::begin (plugin, paths.size() == 1 ? "Max Sampler: load " + File (paths[0]).getFileName() : String ("Max Sampler: load sounds"));
        StringArray bad; int at = layer, left = 0;
        for (auto& p : paths)
        {
            if (at >= MaxSamp::numLayers) { ++left; continue; }
            if (plugin.setSoundFile (at, File (p))) ++at; else bad.add (File (p).getFileName());
        }
        if (! bad.isEmpty()) note = "Not a sound that can be read: " + bad.joinIntoString (", ");
        else if (left > 0) note = String (left) + " sound(s) left out: the layers are A - D";
        repaint();
    }
    void loadInto (const File& f) { loadAll (StringArray (f.getFullPathName())); }

    // (2026-12-26, midi-27) Sync on for a loop without "bpm" in its name: its tempo is found in the audio first. true = that
    // is under way (or there is none), the switch is not thrown now
    bool syncNeedsTempo()
    {
        if (findingTempo) return true;
        const auto L = plugin.settings().layers[(size_t) layer];
        const auto path = plugin.get (layer, "file", String()).toString();
        if (L.fileBpm > 0 || plugin.sound (layer) == nullptr || ! MaxSamp::tempoFinder()) return false;
        findingTempo = true; note = {}; repaint();
        MaxSamp::tempoFinder() (File (path), [sp = Component::SafePointer<MaxSamplerEditor> (this), path, l = layer] (double bpm)
        {
            if (sp == nullptr) return;
            sp->findingTempo = false;
            if (sp->plugin.get (l, "file", String()).toString() == path)
            {
                if (bpm > 0)
                {
                    MaxUndo::begin (sp->plugin, "Max Sampler: sync to tempo");
                    sp->plugin.setValue (l, "bpm", bpm); sp->plugin.setValue (l, "sync", true);
                }
                else sp->note = "No tempo found in " + File (path).getFileName();
            }
            sp->repaint();
        });
        return true;
    }
    void chooseFile()
    {
        chooser = std::make_unique<FileChooser> ("A sound for layer " + String::charToString ((juce_wchar) ('A' + layer)), File(), "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg;*.m4a;*.caf");
        chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles, [sp = Component::SafePointer<MaxSamplerEditor> (this)] (const FileChooser& fc)
        {
            if (sp != nullptr && fc.getResult().existsAsFile()) sp->loadInto (fc.getResult());
        });
    }
    void rootMenu()
    {
        PopupMenu m;
        static const char* nm[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        const int cur = (int) plugin.get (layer, "root", 60);
        for (int oct = 0; oct <= 6; ++oct)
        {
            PopupMenu o;
            for (int pc = 0; pc < 12; ++pc)
            {
                const int n = (oct + 2) * 12 + pc - 24 + 24;
                o.addItem (String (nm[pc]) + String (n / 12 - 5 + Prefs::middleC()), true, n == cur, [this, n] { MaxUndo::begin (plugin, "Max Sampler: root"); plugin.setValue (layer, "root", n); repaint(); });
            }
            m.addSubMenu ("Octave " + String (oct + 2 - 5 + Prefs::middleC()), o);
        }
        if (plugin.lastPlayed.load() >= 0)
            m.addItem ("The last key played (" + String (nm[plugin.lastPlayed.load() % 12]) + String (plugin.lastPlayed.load() / 12 - 5 + Prefs::middleC()) + ")",
                       [this] { MaxUndo::begin (plugin, "Max Sampler: root"); plugin.setValue (layer, "root", plugin.lastPlayed.load()); repaint(); });
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withTargetScreenArea (localAreaToGlobal (chips[0].toNearestInt())));
    }
    void timerCallback() override
    {
        // (2026-12-26, midi-32) Undo, automation or a change made elsewhere: the window follows
        if (const auto now = (int64) ((uint64) UI::treeHash (plugin.state) * 4) + (MaxPresets::changed (plugin) ? 2 : 0) + (plugin.isEnabled() ? 1 : 0); now != lastSeen) { lastSeen = now; repaint(); }
        if (plugin.getEngine().activeVoices() > 0 || wasPlaying) { wasPlaying = plugin.getEngine().activeVoices() > 0; repaint (wave.toNearestInt()); }
    }
    // ---- (2026-12-26, midi-46)
    Rectangle<float> playB;
    int playNote = -1, nextSlice = 0;
    bool findingHits = false;
    std::unique_ptr<TextEditor> typing;
    void sendNote (const MidiMessage& m)
    {
        if (auto* t = dynamic_cast<te::AudioTrack*> (plugin.getOwnerTrack()))
        {
            plugin.edit.getTransport().ensureContextAllocated();
            t->injectLiveMidiMessage (m, te::MidiMessageArray::notMPE);
        }
    }
    void startPlay()
    {
        stopPlay();
        const auto L = plugin.settings().layers[(size_t) layer];
        playNote = L.root;
        if (plugin.modeV.get() == MaxSamp::slice)
        {
            double a = 0, b = 0;
            if (! L.sliceAt (nextSlice, a, b)) nextSlice = 0;
            playNote = jmin (127, 36 + nextSlice++);
        }
        sendNote (MidiMessage::noteOn (1, playNote, (uint8) 100));
        repaint();
    }
    void stopPlay()
    {
        if (playNote < 0) return;
        sendNote (MidiMessage::noteOff (1, playNote));
        playNote = -1; repaint();
    }
    // the slices: sixteen equal parts, or from hit to hit
    void sliceMode()
    {
        if (findingHits || plugin.sound (layer) == nullptr) return;
        auto& um = plugin.edit.getUndoManager();
        if (plugin.get (layer, "cuts", String()).toString().isNotEmpty())
        {
            MaxUndo::begin (plugin, "Max Sampler: equal slices");
            plugin.state.removeProperty (MaxSamplerPlugin::key (layer, "cuts"), &um);
            repaint(); return;
        }
        if (! MaxSamp::hitFinder()) return;
        findingHits = true; note = {}; repaint();
        const auto path = plugin.get (layer, "file", String()).toString();
        MaxSamp::hitFinder() (File (path), [sp = Component::SafePointer<MaxSamplerEditor> (this), path, l = layer] (const std::vector<double>& hits)
        {
            if (sp == nullptr) return;
            sp->findingHits = false;
            auto snd = sp->plugin.sound (l);
            if (snd != nullptr && sp->plugin.get (l, "file", String()).toString() == path)
            {
                const double secs = snd->data.getNumSamples() / snd->sampleRate;
                StringArray c;
                for (auto h : hits) if (h < secs && c.size() < 64) c.add (String (h / secs, 6));
                if (c.size() < 2) sp->note = "No hits found in " + File (path).getFileName() + ": sixteen equal slices";
                else
                {
                    MaxUndo::begin (sp->plugin, "Max Sampler: slices at the hits");
                    sp->plugin.setValue (l, "cuts", c.joinIntoString (" "));
                    sp->plugin.modeV = (int) MaxSamp::slice;
                }
            }
            sp->repaint();
        });
    }
    // a value typed under a knob ("-3.5", "1.2 s", "800 Hz", "2 kHz", "30L")
    void typeValue (const Knob& k, Rectangle<float> area)
    {
        typing = std::make_unique<TextEditor>();
        addAndMakeVisible (*typing);
        typing->setBounds (area.withTop (area.getY() + area.getWidth()).withHeight (24.0f).toNearestInt());
        typing->setJustification (Justification::centred);
        typing->setText (k.text (valueOf (k)), false); typing->selectAll();
        auto done = [this, k] (bool take)
        {
            if (typing == nullptr) return;
            const auto t = typing->getText().trim();
            if (take && t.containsAnyOf ("0123456789"))
            {
                MaxUndo::begin (plugin, "Max Sampler: " + k.label.toLowerCase());
                setKnob (k, fromText (k, t));
            }
            MessageManager::callAsync ([sp = Component::SafePointer<MaxSamplerEditor> (this)] { if (sp != nullptr) { sp->typing.reset(); sp->repaint(); } });
        };
        typing->onReturnKey = [done] { done (true); };
        typing->onEscapeKey = [done] { done (false); };
        typing->onFocusLost = [done] { done (false); };
        typing->grabKeyboardFocus();
    }
    float fromText (const Knob& k, const String& t) const
    {
        const auto low = t.toLowerCase().replaceCharacter (',', '.');
        const float v = low.retainCharacters ("0123456789.-").getFloatValue();
        if (k.prop == "motionRate") { const float d = low.contains ("/") ? low.fromFirstOccurrenceOf ("/", false, false).getFloatValue() : v; return std::log2 (jmax (1.0f, d)); }
        if (k.prop == "cutoff") return std::log (jlimit (30.0f, 18000.0f, low.contains ("k") ? v * 1000.0f : v) / 30.0f) / std::log (600.0f);
        if (k.prop == "pan") return (low.contains ("l") ? -std::abs (v) : v) / 100.0f;
        if (k.prop == "motionCut" || k.prop == "motionPan") return v / 100.0f;
        if (k.prop == "start" || k.prop == "end")
        {
            auto s = plugin.sound (layer);
            return s == nullptr ? v / 100.0f : v / (float) (s->data.getNumSamples() / s->sampleRate);
        }
        if (k.prop == "attack" || k.prop == "decay" || k.prop == "release" || k.prop == "fadeIn" || k.prop == "fadeOut")
            return low.endsWith ("s") && ! low.endsWith ("ms") ? v * 1000.0f : v;
        return v;
    }

    int64 lastSeen = 0;
    String note;                     // (what the last load or search said)
    bool findingTempo = false;

    MaxSamplerPlugin& plugin;
    ComponentBoundsConstrainer constrainer;
    std::unique_ptr<FileChooser> chooser;
    Rectangle<float> top, loadB, presetB, abB, undoB, redoB, powerB, wave, knobsArea;
    std::vector<Rectangle<float>> tabR, layerR, modeR, knobR, chips;
    int tab = 0, layer = 0, dragKnob = -1, dragTrim = 0;
    float dragStart = 0;
    bool dropHover = false, wasPlaying = false;
};
inline std::unique_ptr<te::Plugin::EditorComponent> MaxSamplerPlugin::createEditor() { return std::make_unique<MaxSamplerEditor> (*this); }
