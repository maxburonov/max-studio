#pragma once
// included from Main.cpp (after JobProgress.h)

//==============================================================================
// Plugin Lab: measures any installed effect plugin the way a hardware unit is measured, so Max Studio's own plugins can
// be tuned against it. For the plugin's default state and for every step of its mode / type / colour switches it
// records: an impulse (both sides, then left only), a log sine sweep (frequency response and distortion), a short
// noise burst and a voice - as 48 kHz float WAVs - plus the plugin's parameter list. Nothing is changed in any project.
//
// Started by a request file on the Max Studio drive (Plugin Lab/request.txt: one plugin name per line), which is
// renamed to request.done when the lab has run; results go to Plugin Lab/<plugin>/<setting>/.
namespace PluginLab
{
    inline File labFolder()
    {
        if (auto o = SystemStats::getEnvironmentVariable ("MAXSTUDIO_LAB", {}); o.isNotEmpty()) return File (o);   // (the self-test)
        File drive ("/Volumes/T9/Max Studio/Plugin Lab");
        return drive.getParentDirectory().isDirectory() ? drive : Settings::appDataDir().getChildFile ("Plugin Lab");
    }

    inline void writeWav (const File& f, const AudioBuffer<float>& b, double sr)
    {
        f.deleteFile();
        WavAudioFormat wav;
        if (std::unique_ptr<AudioFormatWriter> w (wav.createWriterFor (new FileOutputStream (f), sr, (unsigned int) b.getNumChannels(), 32, {}, 0)); w != nullptr)
            w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
    }

    // a playing transport at 120 BPM, 4/4: tempo-synced plugins (delays, rhythmic effects) need one, some stay silent without
    struct PlayHead : AudioPlayHead
    {
        int64 pos = 0; double sr = 48000.0;
        Optional<PositionInfo> getPosition() const override
        {
            PositionInfo i;
            i.setBpm (120.0); i.setTimeSignature (TimeSignature { 4, 4 });
            i.setTimeInSamples (pos); i.setTimeInSeconds ((double) pos / sr);
            const double ppq = (double) pos / sr * 2.0;
            i.setPpqPosition (ppq); i.setPpqPositionOfLastBarStart (std::floor (ppq / 4.0) * 4.0);
            i.setIsPlaying (true);
            return i;
        }
    };

    // run a stereo signal through the plugin, block by block, and return what came out (input + a tail)
    // paced: in real time (a block every block-length): DSP-card plugins only work as they would while a song plays
    inline bool paced = false;
    inline AudioBuffer<float> run (AudioPluginInstance& p, const AudioBuffer<float>& in, int tailSamples, int block)
    {
        const double sr = p.getSampleRate() > 0 ? p.getSampleRate() : 48000.0;
        double due = Time::getMillisecondCounterHiRes();
        static PlayHead head;           // one transport for the whole lab (it keeps running, like a song)
        head.sr = p.getSampleRate() > 0 ? p.getSampleRate() : 48000.0;
        p.setPlayHead (&head);
        const int total = in.getNumSamples() + tailSamples;
        const int chans = jmax (2, jmax (p.getTotalNumInputChannels(), p.getTotalNumOutputChannels()));
        AudioBuffer<float> out (2, total);
        AudioBuffer<float> work (chans, block);
        MidiBuffer midi;
        for (int pos = 0; pos < total; pos += block)
        {
            const int n = jmin (block, total - pos);
            work.clear();
            for (int c = 0; c < 2; ++c)
                if (pos < in.getNumSamples())
                    work.copyFrom (c, 0, in, c, pos, jmin (n, in.getNumSamples() - pos));
            AudioBuffer<float> view (work.getArrayOfWritePointers(), chans, n);
            p.processBlock (view, midi);
            head.pos += n;
            if (paced)
            {
                due += 1000.0 * n / sr;
                const double wait = due - Time::getMillisecondCounterHiRes();
                if (wait > 1.0) Thread::sleep ((int) wait);
            }
            midi.clear();
            for (int c = 0; c < 2; ++c) out.copyFrom (c, pos, view, jmin (c, chans - 1), 0, n);
        }
        return out;
    }

    inline String safeName (const String& s) { return File::createLegalFileName (s).replaceCharacter (' ', '_').substring (0, 60); }

    // the parameter that sets dry / wet, and a separate dry level if there is one
    inline void makeFullyWet (AudioPluginInstance& p, StringArray& notes)
    {
        for (auto* prm : p.getParameters())
        {
            const auto n = prm->getName (64).toLowerCase();
            // (only a dry/wet control: an "Amount" or "Blend" is often the effect's strength, and 100 % of it
            // measured a setting nobody uses - those stay at the plugin's default unless asked for)
            if (n.contains ("mix") || n.contains ("dry/wet") || n.contains ("wet/dry") || n == "wet" || n.contains ("wet level"))
            {
                if (n.contains ("mod") || n.contains ("er ") || n.contains ("early")) continue;
                prm->setValueNotifyingHost (1.0f);
                // a mix that goes past 100 % (one maker's 200 % = more wet than wet) is set to 100 %
                if (prm->getCurrentValueAsText().retainCharacters ("0123456789.").getDoubleValue() > 100.5)
                    for (int k = 400; k >= 0; --k)
                    {
                        const float v = (float) k / 400.0f;
                        if (prm->getText (v, 64).retainCharacters ("0123456789.").getDoubleValue() <= 100.05) { prm->setValueNotifyingHost (v); break; }
                    }
                notes.add ("set " + prm->getName (64) + " = " + prm->getCurrentValueAsText() + " (fully wet)");
            }
            else if (n == "dry" || n.contains ("dry level") || n.contains ("dry gain"))
            {
                prm->setValueNotifyingHost (0.0f);
                notes.add ("set " + prm->getName (64) + " = " + prm->getCurrentValueAsText() + " (no dry)");
            }
        }
    }

    // the switches worth stepping through: modes, types, algorithms, colours, characters
    inline Array<AudioProcessorParameter*> modeSwitches (AudioPluginInstance& p)
    {
        Array<AudioProcessorParameter*> out;
        for (auto* prm : p.getParameters())
        {
            const auto n = prm->getName (64).toLowerCase();
            const int steps = prm->getNumSteps();
            const bool named = n.contains ("mode") || n.contains ("type") || n.contains ("algo") || n.contains ("color") || n.contains ("colour")
                            || n.contains ("character") || n.contains ("model") || n.contains ("room") || n.contains ("space")
                            || n.contains ("ratio") || n.contains ("style") || n.contains ("circuit") || n.contains ("flavo") || n.contains ("voice")
                            || n.contains ("vintage") || n.contains ("machine") || n.contains ("speed") || n.contains ("module") || n.contains ("unit");
            if (named && steps >= 2 && steps <= 40 && ! n.contains ("mix")) out.add (prm);
        }
        return out;
    }

    struct Signals
    {
        double sr = 48000.0;
        AudioBuffer<float> impulse, impulseLeft, sweep, burst, voice, levels, attRel;
        Signals (double rate, const File& voiceFile) : sr (rate)
        {
            impulse.setSize (2, 1); impulse.setSample (0, 0, 0.5f); impulse.setSample (1, 0, 0.5f);
            impulseLeft.setSize (2, 1); impulseLeft.clear(); impulseLeft.setSample (0, 0, 0.5f);
            // log sweep 20 Hz .. 20 kHz, 8 s, -12 dBFS (Farina), with 10 ms fades
            const int n = (int) (8.0 * sr);
            sweep.setSize (2, n);
            const double f1 = 20.0, f2 = 20000.0, T = 8.0, L = T / std::log (f2 / f1);
            for (int i = 0; i < n; ++i)
            {
                const double t = i / sr;
                double v = 0.25 * std::sin (MathConstants<double>::twoPi * f1 * L * (std::exp (t / L) - 1.0));
                const double fade = jmin (1.0, jmin (t / 0.01, (T - t) / 0.01));
                v *= jmax (0.0, fade);
                sweep.setSample (0, i, (float) v); sweep.setSample (1, i, (float) v);
            }
            // static curve: 1 kHz tone, -48 .. 0 dBFS in 3 dB steps of 400 ms (the last 100 ms of each step is the settled level)
            auto tone = [&] (AudioBuffer<float>& b, int start, int len, double db)
            {
                const double a = std::pow (10.0, db / 20.0);
                for (int i = 0; i < len; ++i)
                {
                    const float v = (float) (a * std::sin (MathConstants<double>::twoPi * 1000.0 * (start + i) / sr));
                    b.setSample (0, start + i, v); b.setSample (1, start + i, v);
                }
            };
            const int step = (int) (0.4 * sr);
            levels.setSize (2, 17 * step); levels.clear();
            for (int k = 0; k < 17; ++k) tone (levels, k * step, step, -48.0 + 3.0 * k);
            // attack / release: -30 dBFS for 1 s, a 20 dB jump to -10 for 1 s, back to -30 for 2 s
            attRel.setSize (2, (int) (4 * sr)); attRel.clear();
            tone (attRel, 0, (int) sr, -30.0); tone (attRel, (int) sr, (int) sr, -10.0); tone (attRel, (int) (2 * sr), (int) (2 * sr), -30.0);
            Random rnd (1);
            burst.setSize (2, (int) (0.3 * sr));
            for (int i = 0; i < burst.getNumSamples(); ++i) { const float v = (rnd.nextFloat() - 0.5f) * 0.5f; burst.setSample (0, i, v); burst.setSample (1, i, v); }
            AudioFormatManager fm; fm.registerBasicFormats();
            if (std::unique_ptr<AudioFormatReader> rd (fm.createReaderFor (voiceFile)); rd != nullptr)
            {
                const int len = (int) jmin ((int64) (rd->sampleRate * 8), rd->lengthInSamples);
                AudioBuffer<float> v (2, len); rd->read (&v, 0, len, 0, true, true);
                if (std::abs (rd->sampleRate - sr) < 1.0) voice = v;
                else
                {
                    // simple resample (linear) to the lab rate
                    const double k = rd->sampleRate / sr;
                    voice.setSize (2, (int) (len / k));
                    for (int c = 0; c < 2; ++c)
                        for (int i = 0; i < voice.getNumSamples(); ++i)
                        {
                            const double x = i * k; const int i0 = (int) x; const float f = (float) (x - i0);
                            const float a = v.getSample (c, jmin (i0, len - 1)), b = v.getSample (c, jmin (i0 + 1, len - 1));
                            voice.setSample (c, i, a + (b - a) * f);
                        }
                }
            }
        }
    };

    // measure one plugin: its default, then each step of each mode switch (others at default)
    // what a request line may add: "Name | threshold=-10 dB, makeup=0 | step=attack,release,ratio"
    //   name=value  : a parameter (found by part of its name) set by its shown value (or 0..1 with a trailing n: "mix=1n"), for every setting
    //   step=a,b    : step through these switches too (one at a time, the others as set)
    //   sweep=Name:v1;v2;v3 : one setting per value of a knob (shown value, or 0..1 with a trailing n), the others as set
    //   asis        : keep the plugin's own dry / wet (no "fully wet") - how it sounds when it is just put on a track
    //   sweepall    : every parameter on its own (switches: every step; knobs: 0, .25, .5, .75, 1), the others at default
    //   realtime    : run in real time (a plugin that gives silence when rendered faster than real time)
    //   extra       : also run every Plugin Lab/_extra/*.wav (identification signals) -> x_<name>.wav in each setting's folder
    //   presets     : the plugin's own factory presets: every one's parameter values to presets.txt (name, every parameter as
    //                 shown and 0..1), and each one measured like a setting ("preset - <name>")  (build 7)
    struct Options { std::vector<std::pair<String, String>> sets; StringArray steps; std::vector<std::pair<String, StringArray>> sweeps; bool asIs = false, sweepAll = false, extra = false, realtime = false, presets = false; };
    inline Options parseOptions (const StringArray& parts)
    {
        Options o;
        for (int i = 1; i < parts.size(); ++i)
            for (auto item : StringArray::fromTokens (parts[i], ",", ""))
            {
                item = item.trim();
                if (item.equalsIgnoreCase ("asis")) { o.asIs = true; continue; }
                if (item.equalsIgnoreCase ("sweepall")) { o.sweepAll = true; continue; }
                if (item.equalsIgnoreCase ("extra")) { o.extra = true; continue; }
                if (item.equalsIgnoreCase ("realtime")) { o.realtime = true; continue; }
                if (item.equalsIgnoreCase ("presets")) { o.presets = true; continue; }
                if (item.startsWithIgnoreCase ("sweep="))
                {
                    const auto body = item.fromFirstOccurrenceOf ("=", false, false);
                    o.sweeps.push_back ({ body.upToFirstOccurrenceOf (":", false, false).trim().toLowerCase(),
                                          StringArray::fromTokens (body.fromFirstOccurrenceOf (":", false, false), ";", "") });
                    continue;
                }
                if (item.startsWithIgnoreCase ("step=")) { for (auto st : StringArray::fromTokens (item.fromFirstOccurrenceOf ("=", false, false), ",;", "")) o.steps.add (st.trim().toLowerCase()); }
                else if (item.contains ("=")) o.sets.push_back ({ item.upToFirstOccurrenceOf ("=", false, false).trim().toLowerCase(), item.fromFirstOccurrenceOf ("=", false, false).trim() });
                else if (o.steps.size() > 0) o.steps.add (item.toLowerCase());          // (step=a,b,c split by the comma above)
            }
        return o;
    }
    // "threshold" finds "Thresh", "make up" finds "Makeup": either name inside the other, spaces and case ignored
    inline bool nameMatches (const String& paramName, const String& key)
    {
        auto a = paramName.toLowerCase().removeCharacters (" -_"), b = key.toLowerCase().removeCharacters (" -_");
        return a.isNotEmpty() && b.isNotEmpty() && (a.contains (b) || b.contains (a));
    }
    // the parameter a request names: an exact name first ("Release" must not take "Auto Release"), else one containing it
    inline AudioProcessorParameter* paramFor (AudioProcessor& p, const String& key)
    {
        const auto k = key.toLowerCase().removeCharacters (" -_");
        for (auto* prm : p.getParameters()) if (prm->getName (64).toLowerCase().removeCharacters (" -_") == k) return prm;
        for (auto* prm : p.getParameters()) if (nameMatches (prm->getName (64), key)) return prm;
        return nullptr;
    }
    // a parameter to the value it should show: the normalised value whose text is closest (or n = normalised)
    inline String setByText (AudioProcessorParameter& prm, const String& want)
    {
        if (want.endsWithIgnoreCase ("n")) { prm.setValueNotifyingHost (jlimit (0.0f, 1.0f, want.dropLastCharacters (1).getFloatValue())); return prm.getCurrentValueAsText(); }
        const double target = want.retainCharacters ("0123456789.-").getDoubleValue();
        float best = prm.getValue(); double bestErr = 1e30;
        const int n = prm.getNumSteps() > 1 && prm.getNumSteps() < 400 ? prm.getNumSteps() : 400;
        for (int i = 0; i < n; ++i)
        {
            const float v = n > 1 ? (float) i / (float) (n - 1) : 0.0f;
            const auto t = prm.getText (v, 64);
            const double x = t.retainCharacters ("0123456789.-").getDoubleValue();
            const double err = t.containsIgnoreCase (want) ? -1.0 : std::abs (x - target);
            if (err < bestErr) { bestErr = err; best = v; }
        }
        prm.setValueNotifyingHost (best);
        return prm.getCurrentValueAsText();
    }

    inline String measure (te::Engine& engine, const PluginDescription& desc, const File& voiceFile, std::function<void (float, const String&)> progress,
                           const Options& opt = {})
    {
        const bool dspCard = desc.name.startsWith ("UAD ") && ! desc.name.startsWith ("UADx");
        double sr = 48000.0; const int block = 512;
        if (dspCard)
            if (auto* dev = engine.getDeviceManager().deviceManager.getCurrentAudioDevice(); dev != nullptr && dev->getCurrentSampleRate() > 0)
                sr = dev->getCurrentSampleRate();          // the card runs at the interface's rate: the plugin must too
        String err;
        auto inst = engine.getPluginManager().pluginFormatManager.createPluginInstance (desc, sr, block, err);
        if (inst == nullptr) return "could not open " + desc.name + " (" + desc.pluginFormatName + ", " + desc.fileOrIdentifier + "): " + err;
        inst->enableAllBuses();
        AudioProcessor::BusesLayout lay;
        lay.inputBuses.add (AudioChannelSet::stereo()); lay.outputBuses.add (AudioChannelSet::stereo());
        inst->setBusesLayout (lay);
        // offline (exact, every block waited for), except DSP-card plugins: those are run in real time
        paced = dspCard || opt.realtime;        // realtime: a plugin that stays silent offline (some do, in a trial)
        inst->setNonRealtime (! paced);
        inst->setRateAndBufferSizeDetails (sr, block);
        inst->prepareToPlay (sr, block);
        MemoryBlock defaultState; inst->getStateInformation (defaultState);

        auto dir = labFolder().getChildFile (safeName (desc.name));
        dir.createDirectory();
        StringArray info;
        info.add (desc.name + "  " + desc.manufacturerName + "  " + desc.pluginFormatName + "  " + desc.version);
        info.add ("latency " + String (inst->getLatencySamples()) + " samples at " + String (sr / 1000.0, 1) + " kHz");
        info.add ("parameters:");
        for (auto* prm : inst->getParameters())
            info.add ("  " + prm->getName (64) + " = " + prm->getCurrentValueAsText() + "  (steps " + String (prm->getNumSteps()) + ", default " + String (prm->getDefaultValue(), 3) + ")");
        Signals sig (sr, voiceFile);

        struct Config { String name; AudioProcessorParameter* prm = nullptr; int step = -1; std::vector<std::pair<AudioProcessorParameter*, float>> set;
                        String value; };       // with prm and step -1: a sweep value
        std::vector<Config> configs { { "default" } };
        // dynamics: the default often does not compress at all (threshold at the top): measure it driven, too
        {
            std::vector<std::pair<AudioProcessorParameter*, float>> mid, hard;
            for (auto* prm : inst->getParameters())
            {
                const auto n = prm->getName (64).toLowerCase();
                if (n.contains ("thresh"))                                  { mid.push_back ({ prm, 0.35f }); hard.push_back ({ prm, 0.1f }); }
                else if (n.contains ("peak red"))                           { mid.push_back ({ prm, 0.55f }); hard.push_back ({ prm, 0.8f }); }
                else if (n == "input" || n == "input gain" || n == "in")    { mid.push_back ({ prm, 0.65f }); hard.push_back ({ prm, 0.85f }); }
            }
            if (! mid.empty()) { configs.push_back ({ "driven", nullptr, -1, mid }); configs.push_back ({ "driven hard", nullptr, -1, hard }); }
        }
        auto switches = modeSwitches (*inst);
        if (! opt.steps.isEmpty())
        {
            // asked for: these switches (any step count up to 40), first
            Array<AudioProcessorParameter*> asked;
            for (auto& want : opt.steps)
                for (auto* prm : inst->getParameters())
                    if (nameMatches (prm->getName (64), want) && prm->getNumSteps() >= 2 && prm->getNumSteps() <= 40) { asked.addIfNotAlreadyThere (prm); break; }
            for (auto* prm : switches) if (! asked.contains (prm)) asked.add (prm);
            switches = asked;
            if (! opt.sets.empty()) configs.resize (1);        // set by hand: no automatic "driven" (the request says how hard)
        }
        for (auto* prm : switches)
        {
            const int steps = prm->getNumSteps();
            for (int s = 0; s < steps; ++s) configs.push_back ({ prm->getName (40), prm, s });
        }
        // asked-for sweeps of knobs come right after the default
        {
            std::vector<Config> sw;
            for (auto& [key, values] : opt.sweeps)
                if (auto* prm = paramFor (*inst, key))
                    for (auto v : values) if (v.trim().isNotEmpty()) sw.push_back ({ prm->getName (40), prm, -1, {}, v.trim() });
            if (opt.sweepAll)
                for (auto* prm : inst->getParameters())
                {
                    const auto n = prm->getName (64).toLowerCase();
                    if (n.contains ("bypass") || n.contains ("power") || n.startsWith ("midi") || n.contains ("program") || n.contains ("meter")
                        || n.contains ("audition") || n.contains (" pan") || n.endsWith ("pan") || n.contains ("ui ") || n.contains ("zoom")) continue;
                    if (! prm->isAutomatable()) continue;
                    bool asked = false;
                    for (auto& [key, values] : opt.sweeps) if (paramFor (*inst, key) == prm) asked = true;
                    if (asked) continue;
                    const int steps = prm->getNumSteps();
                    if (steps >= 2 && steps <= 12)
                        for (int k = 0; k < steps; ++k) sw.push_back ({ prm->getName (40), prm, -1, {}, String ((float) k / (float) (steps - 1), 4) + "n" });
                    else
                        for (auto v : { "0n", "0.25n", "0.5n", "0.75n", "1n" }) sw.push_back ({ prm->getName (40), prm, -1, {}, v });
                }
            if (! sw.empty()) { configs.resize (1); configs.insert (configs.begin() + 1, sw.begin(), sw.end()); }
        }
        const bool asked = ! opt.sweeps.empty() || opt.sweepAll || opt.presets;
        const size_t cap = asked ? 400u : 16u;
        if (configs.size() > cap) configs.resize (cap);        // a plugin with many switches: the first settings
        // (real time is slow: a DSP-card plugin gets few automatic settings - but everything that was asked for, build 7)
        if (dspCard && ! asked && configs.size() > (opt.steps.isEmpty() ? 6u : 16u)) configs.resize (opt.steps.isEmpty() ? 6 : 16);
        // the factory presets: their values written down, each measured as a setting
        if (opt.presets && inst->getNumPrograms() > 1)
        {
            StringArray lines;
            lines.add (desc.name + ": " + String (inst->getNumPrograms()) + " presets (every parameter: shown value | 0..1)");
            MemoryBlock before; inst->getStateInformation (before);
            for (int pi = 0; pi < inst->getNumPrograms(); ++pi)
            {
                inst->setCurrentProgram (pi);
                { AudioBuffer<float> one (2, block); one.clear(); MidiBuffer mb; inst->processBlock (one, mb); }
                const auto pname = inst->getProgramName (pi).trim();
                lines.add ("");
                lines.add ("[" + String (pi) + "] " + pname);
                Config c { "preset - " + (pname.isNotEmpty() ? pname : String (pi)) };
                for (auto* prm : inst->getParameters())
                {
                    lines.add ("  " + prm->getName (64) + " = " + prm->getCurrentValueAsText() + " | " + String (prm->getValue(), 5));
                    if (prm->isAutomatable()) c.set.push_back ({ prm, prm->getValue() });
                }
                configs.push_back (c);
            }
            inst->setStateInformation (before.getData(), (int) before.getSize());
            dir.getChildFile ("presets.txt").replaceWithText (lines.joinIntoString ("\n"));
        }
        int done = 0;
        AudioBuffer<float> firstVoice;
        // every setting on a fresh instance: some plugins keep the last setting's values through setStateInformation
        // (Gem Dopamine, 2026-11-07: the renders of a sweep were found shifted against their settings - two settings
        // that should be the same came out -3 dB apart, two that should differ came out the same)
        auto freshInstance = [&]() -> std::unique_ptr<AudioPluginInstance>
        {
            String e2;
            auto f = engine.getPluginManager().pluginFormatManager.createPluginInstance (desc, sr, block, e2);
            if (f == nullptr) return {};
            f->enableAllBuses(); f->setBusesLayout (lay);
            f->setNonRealtime (! paced); f->setRateAndBufferSizeDetails (sr, block); f->prepareToPlay (sr, block);
            return f;
        };
        // only one instance alive at a time: with the first one still open, every new instance of Gem Dopamine came
        // out wrong (+8 dB, correlation 0.48 with the input - measured 2026-11-07), so the settings keep parameter
        // indices and the first instance is closed before the settings are measured
        struct Idx { int prm = -1; std::vector<std::pair<int, float>> set; };
        std::vector<Idx> idx;
        configs.push_back ({ "default again" });               // the repeat check: must come out as the first
        for (auto& c : configs)
        {
            Idx x; x.prm = c.prm != nullptr ? c.prm->getParameterIndex() : -1;
            for (auto& [prm, v] : c.set) x.set.push_back ({ prm->getParameterIndex(), v });
            idx.push_back (x);
        }
        for (auto& c : configs) { c.prm = nullptr; c.set.clear(); }
        inst->releaseResources();
        inst.reset();
        auto at = [] (AudioPluginInstance& p, int i) -> AudioProcessorParameter* { return i >= 0 && i < p.getParameters().size() ? p.getParameters()[i] : nullptr; };
        std::set<String> foldersMade;
        for (size_t ci = 0; ci < configs.size(); ++ci)
        {
            auto& c = configs[ci];
            auto fresh = freshInstance();
            if (fresh == nullptr) { info.add ("could not open a fresh instance for " + c.name); continue; }
            AudioPluginInstance* cur = fresh.get();
            auto* cprm = at (*cur, idx[ci].prm);
            const bool again = c.name == "default again";
            StringArray notes;
            if (! opt.asIs) makeFullyWet (*cur, notes);
            else notes.add ("dry / wet as the plugin has them (asis)");
            for (auto& [key, val] : opt.sets)
                if (auto* prm = paramFor (*cur, key)) notes.add ("set " + prm->getName (64) + " = " + setByText (*prm, val) + " (asked)");
            String folderName = again ? "default again" : idx[ci].set.empty() ? "default" : c.name;
            for (auto& [pi, v] : idx[ci].set) if (auto* prm = at (*cur, pi)) { prm->setValueNotifyingHost (v); notes.add ("set " + prm->getName (64) + " = " + prm->getCurrentValueAsText() + " (driven)"); }
            if (cprm != nullptr && c.step < 0)
            {
                notes.add ("set " + cprm->getName (64) + " = " + setByText (*cprm, c.value) + " (sweep)");
                folderName = c.name + " - " + cprm->getCurrentValueAsText();
            }
            else if (cprm != nullptr)
            {
                const float v = cprm->getNumSteps() > 1 ? (float) c.step / (float) (cprm->getNumSteps() - 1) : 0.0f;
                cprm->setValueNotifyingHost (v);
                folderName = c.name + " - " + cprm->getCurrentValueAsText();
                notes.add ("set " + cprm->getName (64) + " = " + cprm->getCurrentValueAsText());
            }
            // the values are handed over with the audio: one silent block before anything is measured
            { AudioBuffer<float> one (2, block); one.clear(); run (*cur, one, 0, block); }
            if (progress) progress ((float) done / (float) configs.size(), desc.name + ": " + folderName);
            if (opt.asIs) folderName = "asis " + folderName;
            // settings asked for on the request line name the folder too (so combinations never overwrite the plain ones)
            if (! opt.sets.empty())
            {
                StringArray kv; for (auto& [k, v] : opt.sets) kv.add (k + "=" + v);
                folderName = "[" + kv.joinIntoString (" ") + "] " + folderName;
            }
            auto out = dir.getChildFile (safeName (folderName));
            // (2026-12-24) a long request line: the names are cut to the same 60 letters - numbered, so none is written over
            if (! foldersMade.insert (out.getFileName()).second)
                for (int k = 2;; ++k)
                {
                    const auto s = safeName (folderName).substring (0, 55) + "_" + String (k);
                    if (foldersMade.insert (s).second) { out = dir.getChildFile (s); break; }
                }
            out.createDirectory();
            cur->reset();
            AudioBuffer<float> silence (2, (int) sr); silence.clear();
            run (*cur, silence, 0, block);                                  // let it settle
            if (! paced)                                                     // (in real time: the long reverb tails are skipped)
            {
                writeWav (out.getChildFile ("ir.wav"), run (*cur, sig.impulse, (int) (sr * 12), block), sr);
                cur->reset(); run (*cur, silence, 0, block);
                writeWav (out.getChildFile ("ir_left.wav"), run (*cur, sig.impulseLeft, (int) (sr * 6), block), sr);
                cur->reset(); run (*cur, silence, 0, block);
            }
            writeWav (out.getChildFile ("sweep.wav"), run (*cur, sig.sweep, (int) (sr * 8), block), sr);
            cur->reset(); run (*cur, silence, 0, block);
            if (! paced) { writeWav (out.getChildFile ("burst.wav"), run (*cur, sig.burst, (int) (sr * 8), block), sr); cur->reset(); run (*cur, silence, 0, block); }
            writeWav (out.getChildFile ("levels.wav"), run (*cur, sig.levels, (int) (sr * 2), block), sr);
            cur->reset(); run (*cur, silence, 0, block);
            writeWav (out.getChildFile ("attrel.wav"), run (*cur, sig.attRel, (int) (sr * 1), block), sr);
            if (sig.voice.getNumSamples() > 0)
            {
                cur->reset(); run (*cur, silence, 0, block);
                auto v = run (*cur, sig.voice, (int) (sr * 5), block);
                writeWav (out.getChildFile ("voice.wav"), v, sr);
                if (folderName == "default" || folderName == "asis default") firstVoice = v;
                if (again && firstVoice.getNumSamples() == v.getNumSamples())
                {
                    double e = 0, d = 0;
                    for (int i = 0; i < v.getNumSamples(); ++i) { const double a = firstVoice.getSample (0, i), b2 = v.getSample (0, i); e += (a - b2) * (a - b2); d += a * a; }
                    info.add ("repeat check (default measured again at the end): " + String (10.0 * std::log10 (e / jmax (1e-30, d) + 1e-30), 1) + " dB");
                }
            }
            // identification signals (request option "extra"): each file in _extra, 1 s of tail, the plugin reset before each
            if (opt.extra)
                for (auto& f : labFolder().getChildFile ("_extra").findChildFiles (File::findFiles, false, "*.wav"))
                {
                    AudioFormatManager fm; fm.registerBasicFormats();
                    std::unique_ptr<AudioFormatReader> rd (fm.createReaderFor (f));
                    if (rd == nullptr || std::abs (rd->sampleRate - sr) > 1.0) continue;
                    AudioBuffer<float> in (2, (int) rd->lengthInSamples); rd->read (&in, 0, (int) rd->lengthInSamples, 0, true, true);
                    cur->reset(); run (*cur, silence, 0, block);
                    writeWav (out.getChildFile ("x_" + f.getFileName()), run (*cur, in, (int) sr, block), sr);
                }
            notes.add ("latency " + String (cur->getLatencySamples()));
            out.getChildFile ("settings.txt").replaceWithText (notes.joinIntoString ("\n"));
            ++done;
            fresh->releaseResources();
        }
        dir.getChildFile ("plugin.txt").replaceWithText (info.joinIntoString ("\n"));
        if (std::abs (sr - 48000.0) > 1.0) writeWav (dir.getChildFile ("sweep_ref.wav"), sig.sweep, sr);   // (another rate: its own reference sweep)
        // the test signals themselves, once (for the analysis)
        auto sigDir = labFolder().getChildFile ("_signals"); sigDir.createDirectory();
        if (! sigDir.getChildFile ("sweep.wav").existsAsFile()) writeWav (sigDir.getChildFile ("sweep.wav"), sig.sweep, sr);
        if (! sigDir.getChildFile ("levels.wav").existsAsFile()) writeWav (sigDir.getChildFile ("levels.wav"), sig.levels, sr);
        if (! sigDir.getChildFile ("attrel.wav").existsAsFile()) writeWav (sigDir.getChildFile ("attrel.wav"), sig.attRel, sr);
        if (! sigDir.getChildFile ("voice.wav").existsAsFile() && sig.voice.getNumSamples() > 0) writeWav (sigDir.getChildFile ("voice.wav"), sig.voice, sr);
        return desc.name + ": " + String ((int) configs.size()) + " settings measured";
    }

    // find a plugin by (part of) its name: the known list first (VST3 before AU), else the plugin file itself
    inline std::optional<PluginDescription> find (te::Engine& engine, const String& name, const String& onlyFormat = {})
    {
        std::optional<PluginDescription> best;
        auto score = [&] (const PluginDescription& d)        // exact name > starts with > contains; VST3 > AU
        {
            int s = (d.name.equalsIgnoreCase (name) || File (d.fileOrIdentifier).getFileNameWithoutExtension().equalsIgnoreCase (name)) ? 30 : d.name.startsWithIgnoreCase (name) ? 20 : 10;
            return s + (d.pluginFormatName == "VST3" ? 1 : 0);
        };
        // only a format this build can open (the known list may still hold VST2 / AAX entries of the same plugin)
        auto openable = [&] (const PluginDescription& d)
        {
            for (auto* fmt : engine.getPluginManager().pluginFormatManager.getFormats()) if (fmt->getName() == d.pluginFormatName) return true;
            return false;
        };
        for (auto& d : engine.getPluginManager().knownPluginList.getTypes())
            if ((d.name.containsIgnoreCase (name) || File (d.fileOrIdentifier).getFileNameWithoutExtension().equalsIgnoreCase (name)) && ! d.isInstrument && openable (d)
                && (onlyFormat.isEmpty() || d.pluginFormatName == onlyFormat))
                if (! best || score (d) > score (*best)) best = d;
        if (best) return best;
        // not scanned yet: open the plugin file itself (VST3 folder first, then Audio Units)
        const std::pair<const char*, const char*> places[] = { { "VST3", "/Library/Audio/Plug-Ins/VST3|*.vst3" },
                                                               { "AudioUnit", "/Library/Audio/Plug-Ins/Components|*.component" } };
        for (auto& pl : places)
            for (auto* fmt : engine.getPluginManager().pluginFormatManager.getFormats())
            {
                if (fmt->getName() != pl.first || (onlyFormat.isNotEmpty() && onlyFormat != pl.first)) continue;
                auto parts = StringArray::fromTokens (pl.second, "|", "");
                Array<File> hits;
                for (auto& f : File (parts[0]).findChildFiles (File::findFilesAndDirectories, false, parts[1]))
                    if (f.getFileNameWithoutExtension().containsIgnoreCase (name)) hits.add (f);
                std::sort (hits.begin(), hits.end(), [&] (const File& a, const File& b)
                           { return a.getFileNameWithoutExtension().length() < b.getFileNameWithoutExtension().length(); });
                for (auto& f : hits)
                {
                    OwnedArray<PluginDescription> found;
                    if (fmt->getName() == "AudioUnit")
                    {
                        // an AU is identified by its component ids, not the bundle path: ask the format for every AU, match the bundle
                        for (auto& id : fmt->searchPathsForPlugins ({}, false, false))
                            if (fmt->getNameOfPluginFromIdentifier (id).containsIgnoreCase (name)) fmt->findAllTypesForFile (found, id);
                    }
                    else fmt->findAllTypesForFile (found, f.getFullPathName());
                    for (auto* d : found) if (! d->isInstrument) return *d;
                }
            }
        return {};
    }

    // the request file: run it (on the message thread, with a progress panel), then mark it done
    inline void runRequestIfAny (te::Engine& engine, const File& voiceFile, std::function<void (const String&)> status)
    {
        auto req = labFolder().getChildFile ("request.txt");
        if (! req.existsAsFile()) return;
        StringArray names; names.addLines (req.loadFileAsString()); names.trim(); names.removeEmptyStrings();
        for (auto& n : names) if (n.startsWith ("#")) n = {};                                        // comments
        names.removeEmptyStrings();
        if (names.contains ("ALL", true))                                                            // every effect plugin
        {
            names.clear();
            for (auto& d : engine.getPluginManager().knownPluginList.getTypes())
                if (! d.isInstrument && d.pluginFormatName == "VST3") names.addIfNotAlreadyThere (d.name);
            for (auto& d : engine.getPluginManager().knownPluginList.getTypes())
                if (! d.isInstrument && d.pluginFormatName == "AudioUnit") names.addIfNotAlreadyThere (d.name);
            for (auto& n : names) if (labFolder().getChildFile (safeName (n)).getChildFile ("plugin.txt").existsAsFile()) n = {};   // done already
            names.removeEmptyStrings();
        }
        req.moveFileTo (labFolder().getChildFile ("request.done"));
        StringArray log;
        // (2026-12-26, tools-59) what this run has to do; gone when it is done, so a helper that closed in the middle is seen
        const auto running = labFolder().getChildFile ("running.txt");
        running.replaceWithText (names.joinIntoString ("\n")); labFolder().getChildFile ("report.txt").replaceWithText ({});
        Jobs::Scoped job ("Plugin Lab", "measuring " + String (names.size()) + " plugins");
        for (int i = 0; i < names.size(); ++i)
        {
            const auto parts = StringArray::fromTokens (names[i], "|", "");
            const auto opt = parseOptions (parts);
            auto d = find (engine, parts[0].trim());
            if (! d) { log.add (parts[0].trim() + ": not found"); continue; }
            auto result = measure (engine, *d, voiceFile, [&] (float p, const String& what)
            {
                job.set (((float) i + p) / (float) names.size(), what);
            }, opt);
            // a VST3 that will not open (SSL autoBUS, 2026-11-08: "Unable to load VST-3 plug-in file"): its Audio Unit
            if (result.startsWith ("could not open") && d->pluginFormatName == "VST3")
                if (auto au = find (engine, parts[0].trim(), "AudioUnit"))
                    result = result + " -> AU: " + measure (engine, *au, voiceFile, [&] (float p, const String& what)
                    {
                        job.set (((float) i + p) / (float) names.size(), what);
                    }, opt);
            log.add (result);
            // written after every plugin: if one plugin crashes the app, the finished ones are kept
            labFolder().getChildFile ("report.txt").replaceWithText (log.joinIntoString ("\n"));
        }
        labFolder().getChildFile ("report.txt").replaceWithText (Time::getCurrentTime().toString (true, true) + "\n" + log.joinIntoString ("\n"));
        running.deleteFile();
        if (status) status ("Plugin Lab: " + log.joinIntoString (" | "));
    }

    // the lab runs in a second, windowless Max Studio process ("--plugin-lab"), so the open project keeps playing and the
    // window never freezes; a plugin that crashes takes only the helper down. Max Studio looks for a request every 5 s.
    struct Background : Timer
    {
        std::unique_ptr<ChildProcess> child;
        std::function<void (const String&)> status;
        void timerCallback() override
        {
            if (child != nullptr)
            {
                if (child->isRunning()) return;
                child.reset();
                auto linesOf = [] (const char* name) { auto l = StringArray::fromLines (labFolder().getChildFile (name).loadFileAsString()); l.removeEmptyStrings(); return l; };
                const int done = linesOf ("report.txt").size();
                const auto running = labFolder().getChildFile ("running.txt");
                const auto asked = linesOf ("running.txt");
                if (running.existsAsFile())
                {
                    running.deleteFile();
                    if (status) status ("Plugin Lab stopped at \"" + asked[jlimit (0, jmax (0, asked.size() - 1), done)].upToFirstOccurrenceOf ("|", false, false).trim() + "\" (the plug-in closed the helper): "
                                        + String (done) + " of " + String (asked.size()) + " measured (Plugin Lab/report.txt)");
                }
                else if (status) status ("Plugin Lab finished: " + String (jmax (0, done - 1)) + " plugins (Plugin Lab/report.txt)");          // (the first line is the date)
            }
            // a request written for a newer build (it uses options an older one does not know) waits as request.after-build-N.txt
            {
                // (-4: also names folders by the settings asked for; -5: the "extra" signals; -6: exact parameter names first,
                // "realtime"; -7: "presets", and DSP-card plugins measured in full when sweeps are asked; an older build must not take these)
                for (auto name : { "request.after-build-4.txt", "request.after-build-5.txt", "request.after-build-6.txt", "request.after-build-7.txt" })
                {
                    auto later = labFolder().getChildFile (name);
                    if (later.existsAsFile() && ! labFolder().getChildFile ("request.txt").existsAsFile()) later.moveFileTo (labFolder().getChildFile ("request.txt"));
                }
            }
            if (! labFolder().getChildFile ("request.txt").existsAsFile()) return;
            child = std::make_unique<ChildProcess>();
            const auto exe = File::getSpecialLocation (File::currentExecutableFile).getFullPathName();
            if (! child->start (StringArray { exe, "--plugin-lab" }, 0)) { child.reset(); return; }
            if (status) status (String (CharPointer_UTF8 ("Plugin Lab: measuring in the background\xe2\x80\xa6")));
        }
    };
}
