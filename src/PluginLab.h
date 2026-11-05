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
    inline AudioBuffer<float> run (AudioPluginInstance& p, const AudioBuffer<float>& in, int tailSamples, int block)
    {
        static PlayHead head;           // one transport for the whole lab (it keeps running, like a song)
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
            if (n.contains ("mix") || n.contains ("dry/wet") || n.contains ("wet/dry") || n == "wet" || n.contains ("blend") || n.contains ("amount"))
            {
                if (n.contains ("mod") || n.contains ("er ") || n.contains ("early")) continue;
                prm->setValueNotifyingHost (1.0f);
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
    inline String measure (te::Engine& engine, const PluginDescription& desc, const File& voiceFile, std::function<void (float, const String&)> progress)
    {
        const double sr = 48000.0; const int block = 512;
        String err;
        auto inst = engine.getPluginManager().pluginFormatManager.createPluginInstance (desc, sr, block, err);
        if (inst == nullptr) return "could not open " + desc.name + ": " + err;
        inst->enableAllBuses();
        AudioProcessor::BusesLayout lay;
        lay.inputBuses.add (AudioChannelSet::stereo()); lay.outputBuses.add (AudioChannelSet::stereo());
        inst->setBusesLayout (lay);
        inst->setNonRealtime (true);                    // offline: exact, every block waited for
        inst->setRateAndBufferSizeDetails (sr, block);
        inst->prepareToPlay (sr, block);
        MemoryBlock defaultState; inst->getStateInformation (defaultState);

        auto dir = labFolder().getChildFile (safeName (desc.name));
        dir.createDirectory();
        StringArray info;
        info.add (desc.name + "  " + desc.manufacturerName + "  " + desc.pluginFormatName + "  " + desc.version);
        info.add ("latency " + String (inst->getLatencySamples()) + " samples at 48 kHz");
        info.add ("parameters:");
        for (auto* prm : inst->getParameters())
            info.add ("  " + prm->getName (64) + " = " + prm->getCurrentValueAsText() + "  (steps " + String (prm->getNumSteps()) + ", default " + String (prm->getDefaultValue(), 3) + ")");
        Signals sig (sr, voiceFile);

        struct Config { String name; AudioProcessorParameter* prm = nullptr; int step = -1; };
        std::vector<Config> configs { { "default" } };
        for (auto* prm : modeSwitches (*inst))
        {
            const int steps = prm->getNumSteps();
            for (int s = 0; s < steps; ++s) configs.push_back ({ prm->getName (40), prm, s });
        }
        if (configs.size() > 16) configs.resize (16);          // a plugin with many switches: the first 16 settings
        int done = 0;
        for (auto& c : configs)
        {
            inst->setStateInformation (defaultState.getData(), (int) defaultState.getSize());
            StringArray notes;
            makeFullyWet (*inst, notes);
            String folderName = "default";
            if (c.prm != nullptr)
            {
                const float v = c.prm->getNumSteps() > 1 ? (float) c.step / (float) (c.prm->getNumSteps() - 1) : 0.0f;
                c.prm->setValueNotifyingHost (v);
                folderName = c.name + " - " + c.prm->getCurrentValueAsText();
                notes.add ("set " + c.prm->getName (64) + " = " + c.prm->getCurrentValueAsText());
            }
            if (progress) progress ((float) done / (float) configs.size(), desc.name + ": " + folderName);
            auto out = dir.getChildFile (safeName (folderName));
            out.createDirectory();
            inst->reset();
            AudioBuffer<float> silence (2, (int) sr); silence.clear();
            run (*inst, silence, 0, block);                                  // let it settle
            writeWav (out.getChildFile ("ir.wav"), run (*inst, sig.impulse, (int) (sr * 12), block), sr);
            inst->reset(); run (*inst, silence, 0, block);
            writeWav (out.getChildFile ("ir_left.wav"), run (*inst, sig.impulseLeft, (int) (sr * 6), block), sr);
            inst->reset(); run (*inst, silence, 0, block);
            writeWav (out.getChildFile ("sweep.wav"), run (*inst, sig.sweep, (int) (sr * 8), block), sr);
            inst->reset(); run (*inst, silence, 0, block);
            writeWav (out.getChildFile ("burst.wav"), run (*inst, sig.burst, (int) (sr * 8), block), sr);
            inst->reset(); run (*inst, silence, 0, block);
            writeWav (out.getChildFile ("levels.wav"), run (*inst, sig.levels, (int) (sr * 2), block), sr);
            inst->reset(); run (*inst, silence, 0, block);
            writeWav (out.getChildFile ("attrel.wav"), run (*inst, sig.attRel, (int) (sr * 1), block), sr);
            if (sig.voice.getNumSamples() > 0)
            {
                inst->reset(); run (*inst, silence, 0, block);
                writeWav (out.getChildFile ("voice.wav"), run (*inst, sig.voice, (int) (sr * 5), block), sr);
            }
            notes.add ("latency " + String (inst->getLatencySamples()));
            out.getChildFile ("settings.txt").replaceWithText (notes.joinIntoString ("\n"));
            ++done;
        }
        inst->releaseResources();
        dir.getChildFile ("plugin.txt").replaceWithText (info.joinIntoString ("\n"));
        // the test signals themselves, once (for the analysis)
        auto sigDir = labFolder().getChildFile ("_signals"); sigDir.createDirectory();
        if (! sigDir.getChildFile ("sweep.wav").existsAsFile()) writeWav (sigDir.getChildFile ("sweep.wav"), sig.sweep, sr);
        if (! sigDir.getChildFile ("levels.wav").existsAsFile()) writeWav (sigDir.getChildFile ("levels.wav"), sig.levels, sr);
        if (! sigDir.getChildFile ("attrel.wav").existsAsFile()) writeWav (sigDir.getChildFile ("attrel.wav"), sig.attRel, sr);
        if (! sigDir.getChildFile ("voice.wav").existsAsFile() && sig.voice.getNumSamples() > 0) writeWav (sigDir.getChildFile ("voice.wav"), sig.voice, sr);
        return desc.name + ": " + String ((int) configs.size()) + " settings measured";
    }

    // find a plugin by (part of) its name: the known list first (VST3 before AU), else the plugin file itself
    inline std::optional<PluginDescription> find (te::Engine& engine, const String& name)
    {
        std::optional<PluginDescription> best;
        auto score = [&] (const PluginDescription& d)        // exact name > starts with > contains; VST3 > AU
        {
            int s = (d.name.equalsIgnoreCase (name) || File (d.fileOrIdentifier).getFileNameWithoutExtension().equalsIgnoreCase (name)) ? 30 : d.name.startsWithIgnoreCase (name) ? 20 : 10;
            return s + (d.pluginFormatName == "VST3" ? 1 : 0);
        };
        for (auto& d : engine.getPluginManager().knownPluginList.getTypes())
            if ((d.name.containsIgnoreCase (name) || File (d.fileOrIdentifier).getFileNameWithoutExtension().equalsIgnoreCase (name)) && ! d.isInstrument)
                if (! best || score (d) > score (*best)) best = d;
        if (best) return best;
        // not scanned yet: open the plugin file itself (VST3 folder first, then Audio Units)
        const std::pair<const char*, const char*> places[] = { { "VST3", "/Library/Audio/Plug-Ins/VST3|*.vst3" },
                                                               { "AudioUnit", "/Library/Audio/Plug-Ins/Components|*.component" } };
        for (auto& pl : places)
            for (auto* fmt : engine.getPluginManager().pluginFormatManager.getFormats())
            {
                if (fmt->getName() != pl.first) continue;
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
        Jobs::Scoped job ("Plugin Lab", "measuring " + String (names.size()) + " plugins");
        for (int i = 0; i < names.size(); ++i)
        {
            auto d = find (engine, names[i]);
            if (! d) { log.add (names[i] + ": not found"); continue; }
            log.add (measure (engine, *d, voiceFile, [&] (float p, const String& what)
            {
                job.set (((float) i + p) / (float) names.size(), what);
            }));
            // written after every plugin: if one plugin crashes the app, the finished ones are kept
            labFolder().getChildFile ("report.txt").replaceWithText (log.joinIntoString ("\n"));
        }
        labFolder().getChildFile ("report.txt").replaceWithText (Time::getCurrentTime().toString (true, true) + "\n" + log.joinIntoString ("\n"));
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
                auto rep = labFolder().getChildFile ("report.txt");
                if (status) status ("Plugin Lab finished: " + String (StringArray::fromLines (rep.loadFileAsString()).size()) + " plugins (Plugin Lab/report.txt)");
            }
            if (! labFolder().getChildFile ("request.txt").existsAsFile()) return;
            child = std::make_unique<ChildProcess>();
            const auto exe = File::getSpecialLocation (File::currentExecutableFile).getFullPathName();
            if (! child->start (StringArray { exe, "--plugin-lab" }, 0)) { child.reset(); return; }
            if (status) status ("Plugin Lab: measuring in the background...");
        }
    };
}
