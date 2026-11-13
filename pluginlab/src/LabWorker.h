#pragma once
// Max Plugin Lab: the measuring helper. The window starts the app again as a separate process for every plugin
// ("--measure job.xml"), for the plugin scan ("--scan") and for a plugin's parameter list ("--info"): a plugin that
// crashes takes only its helper down, the window and the queue go on.
#include "LabCore.h"

#if JUCE_WINDOWS
bool maxlabCaptureWindow (void* handle, int& w, int& h, std::vector<unsigned char>& bgra);
#endif

namespace lab
{
//==============================================================================
// the helper's progress, in a small text file the window reads 4 times a second:
// line 1 fraction, 2 what it is doing, 3 settings done, 4 settings in all, 5 state (running / done / error), 6 summary
struct Progress
{
    File file;
    uint32 last = 0;
    void set (double frac, const String& now, int done, int total, const String& state = "running", const String& summary = {}, bool force = false)
    {
        const auto t = Time::getMillisecondCounter();
        if (! force && state == "running" && t - last < 250) return;
        last = t;
        file.replaceWithText (String (frac, 4) + "\n" + now.replaceCharacter ('\n', ' ') + "\n" + String (done) + "\n" + String (total)
                              + "\n" + state + "\n" + summary.replaceCharacter ('\n', ' ') + "\n");
    }
    struct State { double frac = 0; String now; int done = 0, total = 0; String state, summary; };
    static State read (const File& f)
    {
        State s;
        auto lines = StringArray::fromLines (f.loadFileAsString());
        if (lines.size() < 5) return s;
        s.frac = lines[0].getDoubleValue(); s.now = lines[1]; s.done = lines[2].getIntValue(); s.total = lines[3].getIntValue();
        s.state = lines[4]; s.summary = lines[5];
        return s;
    }
};

inline void writeWav (const File& f, const AudioBuffer<float>& b, double sr)
{
    f.deleteFile();
    WavAudioFormat wav;
    if (std::unique_ptr<AudioFormatWriter> w (wav.createWriterFor (new FileOutputStream (f), sr, (unsigned int) b.getNumChannels(), 32, {}, 0)); w != nullptr)
        w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
}

//==============================================================================
// opening a plugin: stereo in, stereo out, other buses off when the plugin allows it
struct Host
{
    AudioPluginFormatManager formats;
    Host() { addDefaultFormatsToManager (formats); }

    std::unique_ptr<AudioPluginInstance> open (const PluginDescription& d, double sr, int block, bool paced, String& err)
    {
        auto inst = formats.createPluginInstance (d, sr, block, err);
        if (inst == nullptr) return {};
        inst->enableAllBuses();
        auto lay = inst->getBusesLayout();
        for (int i = 0; i < lay.inputBuses.size(); ++i)  lay.inputBuses.getReference (i)  = i == 0 ? AudioChannelSet::stereo() : AudioChannelSet::disabled();
        for (int i = 0; i < lay.outputBuses.size(); ++i) lay.outputBuses.getReference (i) = i == 0 ? AudioChannelSet::stereo() : AudioChannelSet::disabled();
        if (! inst->setBusesLayout (lay))
        {
            AudioProcessor::BusesLayout two;
            two.inputBuses.add (AudioChannelSet::stereo()); two.outputBuses.add (AudioChannelSet::stereo());
            inst->setBusesLayout (two);
        }
        inst->setNonRealtime (! paced);
        inst->setRateAndBufferSizeDetails (sr, block);
        inst->prepareToPlay (sr, block);
        return inst;
    }
};

// a playing transport at 120 BPM, 4/4: tempo-synced plugins need one, some stay silent without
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

// a stereo signal through the plugin, block by block: what came out (input + tail). Paced: a block every block-length
// (DSP-card plugins only work as they would while a song plays)
struct Runner
{
    PlayHead head;
    bool paced = false;
    int block = 512;
    AudioBuffer<float> run (AudioPluginInstance& p, const AudioBuffer<float>& in, int tailSamples)
    {
        const double sr = p.getSampleRate() > 0 ? p.getSampleRate() : 48000.0;
        head.sr = sr;
        p.setPlayHead (&head);
        double due = Time::getMillisecondCounterHiRes();
        const int total = in.getNumSamples() + tailSamples;
        const int chans = jmax (2, jmax (p.getTotalNumInputChannels(), p.getTotalNumOutputChannels()));
        AudioBuffer<float> out (2, total), work (chans, block);
        MidiBuffer midi;
        for (int pos = 0; pos < total; pos += block)
        {
            const int n = jmin (block, total - pos);
            work.clear();
            for (int c = 0; c < 2; ++c)
                if (pos < in.getNumSamples() && c < in.getNumChannels())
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
    void silence (AudioPluginInstance& p, double seconds)
    {
        AudioBuffer<float> s (2, jmax (1, (int) (seconds * (p.getSampleRate() > 0 ? p.getSampleRate() : 48000.0)))); s.clear();
        run (p, s, 0);
    }
};

// the dry / wet control to fully wet, a separate dry level to nothing
inline void makeFullyWet (AudioPluginInstance& p, StringArray& notes)
{
    for (auto* prm : p.getParameters())
    {
        const auto n = prm->getName (64).toLowerCase();
        // (only a dry / wet control: an "Amount" or "Blend" is often the effect's strength)
        if (n.contains ("mix") || n.contains ("dry/wet") || n.contains ("wet/dry") || n == "wet" || n.contains ("wet level"))
        {
            if (n.contains ("mod") || n.contains ("er ") || n.contains ("early")) continue;
            prm->setValueNotifyingHost (1.0f);
            // a mix that goes past 100 % is set to 100 %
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

// a preset chosen: another one first (choosing the one that is already current does nothing in some plugins), audio
// between (a VST3 takes a program change with the audio), then the message loop so the new values reach this side
inline void pumpMessages (int ms)
{
   #if JUCE_MODAL_LOOPS_PERMITTED
    MessageManager::getInstance()->runDispatchLoopUntil (ms);
   #else
    Thread::sleep (ms);
   #endif
}
inline void selectProgram (AudioPluginInstance& p, Runner& runner, int index, int count)
{
    if (count > 1) { p.setCurrentProgram ((index + 1) % count); runner.silence (p, 0.02); pumpMessages (30); }
    p.setCurrentProgram (index);
    runner.silence (p, 0.02);
    pumpMessages (120);
    runner.silence (p, 0.02);
}

inline PluginInfo infoOf (AudioPluginInstance& p)
{
    PluginInfo i;
    i.latency = p.getLatencySamples();
    i.programs = p.getNumPrograms() > 1 ? p.getNumPrograms() : 0;
    for (int k = 0; k < i.programs; ++k) i.programNames.add (p.getProgramName (k).trim());
    for (auto* prm : p.getParameters())
        i.params.push_back ({ prm->getParameterIndex(), prm->getName (64), prm->getNumSteps(), prm->isAutomatable(),
                              prm->getDefaultValue(), prm->getCurrentValueAsText() });
    return i;
}

inline AudioProcessorParameter* paramAt (AudioPluginInstance& p, int i)
{
    return i >= 0 && i < p.getParameters().size() ? p.getParameters()[i] : nullptr;
}

//==============================================================================
// a picture of the plugin's panel: its editor in a window of its own, on top, taken from the screen
struct PanelShooter
{
    struct Holder : Component { void paint (Graphics& g) override { g.fillAll (Colours::black); } };
    AudioPluginInstance& plugin;
    std::unique_ptr<AudioProcessorEditor> editor;
    Holder holder;

    explicit PanelShooter (AudioPluginInstance& p) : plugin (p)
    {
        if (! plugin.hasEditor()) return;
        editor.reset (plugin.createEditorAndMakeActive());
        if (editor == nullptr) return;
        holder.setOpaque (true);
        holder.addAndMakeVisible (*editor);
        holder.setSize (jmax (60, editor->getWidth()), jmax (40, editor->getHeight()));
        holder.addToDesktop (ComponentPeer::windowAppearsOnTaskbar);
        holder.setTopLeftPosition (40, 60);
        holder.setAlwaysOnTop (true);
        holder.setVisible (true);
        holder.toFront (false);
        pump (1800);                      // the first paint of a plugin panel can take a while
    }
    ~PanelShooter()
    {
        if (editor != nullptr) { holder.removeChildComponent (editor.get()); editor.reset(); }
        holder.removeFromDesktop();
    }
    bool ok() const { return editor != nullptr; }

    static void pump (int ms)
    {
       #if JUCE_MODAL_LOOPS_PERMITTED
        MessageManager::getInstance()->runDispatchLoopUntil (ms);
       #else
        Thread::sleep (ms);
       #endif
    }

    bool shoot (const File& png, int waitMs = 600)
    {
        if (editor == nullptr) return false;
        if (holder.getWidth() != editor->getWidth() || holder.getHeight() != editor->getHeight())
            holder.setSize (jmax (60, editor->getWidth()), jmax (40, editor->getHeight()));
        editor->repaint();
        holder.toFront (false);
        pump (waitMs);
        Image img;
       #if JUCE_WINDOWS
        if (auto* peer = holder.getPeer())
        {
            int w = 0, h = 0; std::vector<unsigned char> px;
            if (maxlabCaptureWindow (peer->getNativeHandle(), w, h, px))
            {
                img = Image (Image::RGB, w, h, false);
                Image::BitmapData bd (img, Image::BitmapData::writeOnly);
                for (int y = 0; y < h; ++y)
                    for (int x = 0; x < w; ++x)
                    {
                        const auto* q = px.data() + ((size_t) y * (size_t) w + (size_t) x) * 4;
                        bd.setPixelColour (x, y, Colour (q[2], q[1], q[0]));
                    }
            }
        }
       #elif JUCE_MAC
        {
            const auto r = holder.getScreenBounds();
            auto tmp = File::createTempFile (".png");
            ChildProcess cp;
            if (cp.start (StringArray { "/usr/sbin/screencapture", "-x", "-R",
                                        String (r.getX()) + "," + String (r.getY()) + "," + String (r.getWidth()) + "," + String (r.getHeight()),
                                        tmp.getFullPathName() }))
            {
                cp.waitForProcessToFinish (15000);
                img = ImageFileFormat::loadFrom (tmp);
            }
            tmp.deleteFile();
        }
       #endif
        if (! img.isValid()) img = holder.createComponentSnapshot (holder.getLocalBounds(), true, 1.0f);
        if (! img.isValid()) return false;
        png.getParentDirectory().createDirectory();
        png.deleteFile();
        FileOutputStream os (png);
        PNGImageFormat fmt;
        return os.openedOk() && fmt.writeImageToStream (img, os);
    }
};

//==============================================================================
// the maker's own preset files on disk (.vstpreset, .fxp, .aupreset, Slate's .epf ...): where they are (each with the
// folder it was found under), for this plugin by its name
struct FoundPreset { File root, file; };
inline const char* presetExts() { return "*.vstpreset;*.fxp;*.fxb;*.aupreset;*.preset;*.uadpreset;*.ffp;*.h2p;*.nksf;*.tfx;*.patch;*.epf"; }
inline std::vector<FoundPreset> findPresetFiles (const PluginDescription& d)
{
    auto compact = [] (String s) { return s.toLowerCase().retainCharacters ("abcdefghijklmnopqrstuvwxyz0123456789"); };
    String core = d.name;
    for (auto pre : { "UAD ", "UADx ", "Waves ", "FabFilter " }) if (core.startsWithIgnoreCase (pre)) core = core.substring ((int) strlen (pre));
    StringArray words;
    for (auto w : StringArray::fromTokens (core, " -_()", "")) if (w.length() >= 3 && ! w.equalsIgnoreCase ("legacy") && ! w.equalsIgnoreCase ("stereo") && ! w.equalsIgnoreCase ("mono")) words.add (compact (w));
    const auto whole = compact (core);
    auto matches = [&] (const String& rel)
    {
        const auto r = compact (rel);
        if (whole.length() >= 3 && r.contains (whole)) return true;
        if (words.isEmpty()) return false;
        for (auto& w : words) if (! r.contains (w)) return false;
        return true;
    };
    String maker = d.manufacturerName.upToFirstOccurrenceOf (",", false, false).trim();
    const auto makerWord = StringArray::fromTokens (maker, " ", "")[0];

    Array<File> roots;
    auto addRoot = [&] (File f) { if (f.isDirectory()) roots.addIfNotAlreadyThere (f); };
    auto docs = File::getSpecialLocation (File::userDocumentsDirectory);
    auto appData = File::getSpecialLocation (File::userApplicationDataDirectory);
    auto common = File::getSpecialLocation (File::commonApplicationDataDirectory);
   #if JUCE_WINDOWS
    addRoot (docs.getChildFile ("VST3 Presets")); addRoot (common.getChildFile ("VST3 Presets")); addRoot (appData.getChildFile ("VST3 Presets"));
    auto publicDocs = File::getSpecialLocation (File::commonDocumentsDirectory);
    Array<File> makerParents { docs, publicDocs, common, appData, File::getSpecialLocation (File::globalApplicationsDirectory),
                               File::getSpecialLocation (File::globalApplicationsDirectoryX86) };
   #elif JUCE_MAC
    auto home = File::getSpecialLocation (File::userHomeDirectory);
    addRoot (home.getChildFile ("Library/Audio/Presets")); addRoot (File ("/Library/Audio/Presets"));
    Array<File> makerParents { docs, home.getChildFile ("Music"), home.getChildFile ("Library/Application Support"), File ("/Library/Application Support") };
   #else
    addRoot (File::getSpecialLocation (File::userHomeDirectory).getChildFile (".vst3/presets"));
    Array<File> makerParents { docs };
   #endif
    if (makerWord.length() >= 3)
        for (auto& par : makerParents)
            if (par.isDirectory())
                for (auto& sub : par.findChildFiles (File::findDirectories, false))
                    if (sub.getFileName().containsIgnoreCase (makerWord)) addRoot (sub);

    std::vector<FoundPreset> out;
    int64 bytes = 0;
    for (auto& root : roots)
    {
        int seen = 0;
        for (const auto& e : RangedDirectoryIterator (root, true, presetExts(), File::findFiles))
        {
            if (++seen > 20000 || out.size() >= 5000 || bytes > (int64) 500 * 1024 * 1024) break;
            const auto f = e.getFile();
            if (! matches (f.getRelativePathFrom (root))) continue;
            if (f.getFullPathName().containsIgnoreCase ("Plugin Lab")) continue;      // (our own output and its copies)
            if (std::any_of (out.begin(), out.end(), [&] (auto& x) { return x.file == f; })) continue;
            out.push_back ({ root, f }); bytes += f.getSize();
        }
    }
    std::sort (out.begin(), out.end(), [] (auto& a, auto& b) { return a.file.getFullPathName().compareNatural (b.file.getFullPathName()) < 0; });
    return out;
}
inline int copyPresetFiles (const PluginDescription& d, const File& to, StringArray& list)
{
    int copied = 0;
    for (auto& p : findPresetFiles (d))
    {
        const auto dest = to.getChildFile (folderSafe (p.root.getFileName())).getChildFile (p.file.getRelativePathFrom (p.root));
        dest.getParentDirectory().createDirectory();
        if (p.file.copyFileTo (dest)) { ++copied; list.add (p.file.getFullPathName()); }
    }
    return copied;
}


// (1.2) a VST3 preset made of other component data: the plugin's own .vstpreset (its class id, its controller part)
// with the component chunk ("Comp") replaced - how a maker's preset file in the plugin's own state format is loaded
inline MemoryBlock vstPresetWithComponent (AudioPluginInstance& p, const MemoryBlock& comp)
{
    auto* v3 = p.getVST3Client();
    if (v3 == nullptr) return {};
    const auto orig = v3->getPreset();
    if (orig.getSize() < 48 || std::memcmp (orig.getData(), "VST3", 4) != 0) return {};
    auto rd64 = [&] (size_t at) { int64 v = 0; if (at + 8 <= orig.getSize()) std::memcpy (&v, (const char*) orig.getData() + at, 8); return v; };
    auto rd32 = [&] (size_t at) { int32 v = 0; if (at + 4 <= orig.getSize()) std::memcpy (&v, (const char*) orig.getData() + at, 4); return v; };
    const auto listAt = (size_t) rd64 (40);
    if (listAt + 8 > orig.getSize() || std::memcmp ((const char*) orig.getData() + listAt, "List", 4) != 0) return {};
    const int count = rd32 (listAt + 4);
    MemoryBlock cont;
    for (int i = 0; i < count; ++i)
    {
        const size_t e = listAt + 8 + (size_t) i * 20;
        if (e + 20 > orig.getSize()) break;
        if (std::memcmp ((const char*) orig.getData() + e, "Cont", 4) == 0)
        {
            const auto off = (size_t) rd64 (e + 4), size = (size_t) rd64 (e + 12);
            if (off + size <= orig.getSize()) cont.append ((const char*) orig.getData() + off, size);
        }
    }
    MemoryOutputStream o;
    o.write (orig.getData(), 40);                        // "VST3", version, class id
    o.writeInt64 (0);                                    // (the list's place, written below)
    const int64 compAt = o.getPosition(); o.write (comp.getData(), comp.getSize());
    const int64 contAt = o.getPosition(); o.write (cont.getData(), cont.getSize());
    const int64 listPos = o.getPosition();
    o.write ("List", 4); o.writeInt (cont.getSize() > 0 ? 2 : 1);
    o.write ("Comp", 4); o.writeInt64 (compAt); o.writeInt64 ((int64) comp.getSize());
    if (cont.getSize() > 0) { o.write ("Cont", 4); o.writeInt64 (contAt); o.writeInt64 ((int64) cont.getSize()); }
    MemoryBlock out (o.getData(), o.getDataSize());
    std::memcpy ((char*) out.getData() + 40, &listPos, 8);
    return out;
}
inline std::vector<float> paramValues (AudioPluginInstance& p)
{
    std::vector<float> v;
    for (auto* prm : p.getParameters()) v.push_back (prm->getValue());
    return v;
}
// (1.3.1) after a state is loaded: some plugins (Virtual Mix Rack loading its modules) take a while before the
// parameters show it - wait until they have stopped changing (at least 0.3 s, at most maxMs)
inline std::vector<float> settledValues (AudioPluginInstance& p, int maxMs = 4000)
{
    const auto t0 = Time::getMillisecondCounter();
    auto prev = paramValues (p);
    int still = 0;
    while ((int) (Time::getMillisecondCounter() - t0) < maxMs)
    {
        pumpMessages (50);
        auto now = paramValues (p);
        if (now == prev) ++still; else { still = 0; prev = std::move (now); }
        if (still >= 5 && Time::getMillisecondCounter() - t0 >= 300) break;
    }
    return prev;
}
// (1.2) Slate's preset files are "package" XML; a module's preset (FG-Stress, Revival ...) is put into a one-module
// rack preset for Virtual Mix Rack: a rack preset found on disk is the template, slot A gets the module and its values,
// the other slots are emptied
inline String slateEntry (const XmlElement& pkg, const String& id)
{
    String v;
    std::function<void (const XmlElement&)> walk = [&] (const XmlElement& e)
    {
        if (e.hasTagName ("entry") && e.getStringAttribute ("id") == id) v = e.getStringAttribute ("value");
        for (auto* c : e.getChildIterator()) walk (*c);
    };
    walk (pkg);
    return v;
}
inline void setSlateEntry (XmlElement& pkg, const String& id, const String& value)
{
    std::function<void (XmlElement&)> walk = [&] (XmlElement& e)
    {
        if (e.hasTagName ("entry") && e.getStringAttribute ("id") == id) e.setAttribute ("value", value);
        for (auto* c : e.getChildIterator()) walk (*c);
    };
    walk (pkg);
}
inline String slateClient (const XmlElement& pkg)
{
    if (auto* m = pkg.getChildByName ("manifest")) if (auto* c = m->getFirstChildElement()) return c->getStringAttribute ("id");
    return {};
}
// the plugin's component state, when it is a Slate package: a 4-byte version, then the XML
// (1.3.2) a hosted VST3's state as JUCE keeps it: XML with the component's and the controller's data in base64.
// Loading it this way (setStateInformation) also hands the component data to the controller and reads the parameters
// back - the .vstpreset route (setPreset) does neither, so the parameters kept showing the old values (1.3.1: 0 taken)
inline MemoryBlock componentStateOf (AudioPluginInstance& p)
{
    MemoryBlock st; p.getStateInformation (st);
    MemoryBlock comp;
    if (auto head = AudioProcessor::getXmlFromBinary (st.getData(), (int) st.getSize()))
        if (auto* c = head->getChildByName ("IComponent")) comp.fromBase64Encoding (c->getAllSubText());
    return comp;
}
inline MemoryBlock stateWithComponent (AudioPluginInstance& p, const MemoryBlock& comp)
{
    MemoryBlock st; p.getStateInformation (st);
    auto head = AudioProcessor::getXmlFromBinary (st.getData(), (int) st.getSize());
    if (head == nullptr) return {};
    auto* c = head->getChildByName ("IComponent");
    if (c == nullptr) return {};
    c->deleteAllChildElements();
    c->addTextElement (comp.toBase64Encoding());
    MemoryBlock out;
    AudioProcessor::copyXmlToBinary (*head, out);
    return out;
}
inline std::unique_ptr<XmlElement> slateStateOf (AudioPluginInstance& p, uint32& version)
{
    if (p.getVST3Client() != nullptr)
    {
        const auto comp = componentStateOf (p);
        if (comp.getSize() < 8) return {};
        const char* d = (const char*) comp.getData();
        if (std::memcmp (d + 4, "<?xml", 5) != 0) return {};
        std::memcpy (&version, d, 4);
        return parseXML (String::fromUTF8 (d + 4, (int) comp.getSize() - 4));
    }
    return {};
}
inline std::unique_ptr<XmlElement> slateStateOfOld (AudioPluginInstance& p, uint32& version)
{
    auto* v3 = p.getVST3Client();
    if (v3 == nullptr) return {};
    const auto vp = v3->getPreset();
    if (vp.getSize() < 48) return {};
    int64 listAt = 0; std::memcpy (&listAt, (const char*) vp.getData() + 40, 8);
    int32 count = 0; if ((size_t) listAt + 8 <= vp.getSize()) std::memcpy (&count, (const char*) vp.getData() + listAt + 4, 4);
    for (int i = 0; i < count; ++i)
    {
        const size_t e = (size_t) listAt + 8 + (size_t) i * 20;
        if (e + 20 > vp.getSize()) break;
        if (std::memcmp ((const char*) vp.getData() + e, "Comp", 4) != 0) continue;
        int64 off = 0, size = 0;
        std::memcpy (&off, (const char*) vp.getData() + e + 4, 8); std::memcpy (&size, (const char*) vp.getData() + e + 12, 8);
        if (size < 8 || (size_t) (off + size) > vp.getSize()) return {};
        const char* d = (const char*) vp.getData() + off;
        if (std::memcmp (d + 4, "<?xml", 5) != 0) return {};
        std::memcpy (&version, d, 4);
        return parseXML (String::fromUTF8 (d + 4, (int) size - 4));
    }
    return {};
}
inline XmlElement* slateArchive (XmlElement& pkg, std::function<bool (const String&)> which)
{
    if (auto* arcs = pkg.getChildByName ("archives"))
        for (auto* a : arcs->getChildIterator()) if (which (a->getStringAttribute ("client_id"))) return a;
    return nullptr;
}
inline XmlElement* slateSection (XmlElement& archive, const String& id)
{
    for (auto* s : archive.getChildIterator()) if (s->getStringAttribute ("id") == id) return s;
    return nullptr;
}
inline void putEntry (XmlElement& section, const String& id, const String& type, const String& value)
{
    for (auto* e : section.getChildIterator()) if (e->getStringAttribute ("id") == id) { e->setAttribute ("value", value); return; }
    auto* e = section.createNewChildElement ("entry");
    e->setAttribute ("id", id); e->setAttribute ("type", type); e->setAttribute ("value", value);
}
inline bool presetMeta (const String& id) { return id == "Preset notes" || id == "Preset project" || id == "Preset author" || id == "Modification Date" || id == "Creation Date"; }
// a module preset ("XXXX-preset", ParameterValues) as the module's state ("XXXX-state": Common = the values, Slot0 = its name)
inline String slateModuleState (const XmlElement& preset, const String& presetName)
{
    auto& pr = const_cast<XmlElement&> (preset);
    auto* arc = slateArchive (pr, [] (const String& c) { return c.endsWith ("-preset") && ! c.endsWith ("Attributes"); });
    if (arc == nullptr) return {};
    const auto code = arc->getStringAttribute ("client_id").upToFirstOccurrenceOf ("-", false, false);
    auto* vals = slateSection (*arc, "ParameterValues");
    if (vals == nullptr) return {};
    XmlElement pkg ("package"); pkg.setAttribute ("version", "1.0");
    pkg.createNewChildElement ("manifest")->createNewChildElement ("client")->setAttribute ("id", code + "-state");
    auto* a = pkg.createNewChildElement ("archives")->createNewChildElement ("archive");
    a->setAttribute ("client_id", code + "-state"); a->setAttribute ("version", arc->getStringAttribute ("version", "1"));
    auto* common = a->createNewChildElement ("section"); common->setAttribute ("id", "Common");
    for (auto* e : vals->getChildIterator())
        if (! presetMeta (e->getStringAttribute ("id")))
            putEntry (*common, e->getStringAttribute ("id"), e->getStringAttribute ("type"), e->getStringAttribute ("value"));
    putEntry (*common, "Bypass", "float64", "0.0000000000000000e+00");
    auto* s0 = a->createNewChildElement ("section"); s0->setAttribute ("id", "Slot0");
    putEntry (*s0, "Preset notes", "string", ""); putEntry (*s0, "Preset project", "string", "");
    putEntry (*s0, "Preset name", "string", "./" + presetName); putEntry (*s0, "Preset author", "string", "");
    return pkg.toString();
}
// Virtual Mix Rack's state from a rack preset (each slot's module preset made a module state), or with one module
// alone in slot A (the other slots emptied); the plugin's present state is the template
// (1.4) Virtual Mix Rack with one module alone in slot A at the module's own defaults (its state left empty: the
// rack makes the module fresh), the other slots emptied
inline String slateRackOneModule (AudioPluginInstance& p, const String& code, const String& name, uint32& version)
{
    auto st = slateStateOf (p, version);
    if (st == nullptr || code.length() != 4) return {};
    auto* mods = slateArchive (*st, [] (const String& c) { return c == "VMXR-modules-state"; });
    auto* rack = slateArchive (*st, [] (const String& c) { return c == "VMXR-state"; });
    if (mods == nullptr || rack == nullptr) return {};
    const uint32 fourcc = ((uint32) (uint8) code[0] << 24) | ((uint32) (uint8) code[1] << 16) | ((uint32) (uint8) code[2] << 8) | (uint32) (uint8) code[3];
    for (auto* sec : mods->getChildIterator())
        for (auto sl : { "A", "B", "C", "D", "E", "F", "G", "H" }) putEntry (*sec, "Slot" + String (sl), "string", {});
    for (auto* sec : rack->getChildIterator())
    {
        if (! sec->getStringAttribute ("id").startsWith ("Slot")) continue;
        for (auto sl : { "A", "B", "C", "D", "E", "F", "G", "H" })
        {
            const String S (sl);
            const bool first = S == "A";
            putEntry (*sec, "Slot" + S + "Module", "uint32", first ? String (fourcc) : String ("0"));
            putEntry (*sec, "Slot" + S + "ModuleName", "string", first ? name : String());
            putEntry (*sec, "Slot" + S + "ModulePresetName", "string", "./Default");
            putEntry (*sec, "Slot" + S + "Power", "float64", first ? String ("1.0000000000000000e+00") : String ("7.5000000000000000e-01"));
            putEntry (*sec, "Slot" + S + "Solo", "float64", first ? String ("0.0000000000000000e+00") : String ("2.5000000000000000e-01"));
        }
        putEntry (*sec, "Preset name", "string", name + " alone");
    }
    return st->toString();
}
inline String fourccText (uint32 v)
{
    String s;
    for (int sh : { 24, 16, 8, 0 }) s += (juce_wchar) (char) ((v >> sh) & 0xff);
    return s;
}
inline String slateRackState (AudioPluginInstance& p, const XmlElement* rackPreset, const XmlElement* modulePreset,
                              const String& moduleName, const String& presetName, uint32& version)
{
    auto st = slateStateOf (p, version);
    if (st == nullptr) return {};
    auto* mods = slateArchive (*st, [] (const String& c) { return c == "VMXR-modules-state"; });
    auto* rack = slateArchive (*st, [] (const String& c) { return c == "VMXR-state"; });
    if (mods == nullptr || rack == nullptr) return {};
    const char* slots[] = { "A", "B", "C", "D", "E", "F", "G", "H" };
    std::map<String, String> slotState;                 // slot -> module state
    std::vector<std::pair<String, std::pair<String, String>>> rackVals;    // id -> (type, value)
    if (rackPreset != nullptr)
    {
        auto& rp = const_cast<XmlElement&> (*rackPreset);
        auto* mp = slateArchive (rp, [] (const String& c) { return c == "VMXR-modules-preset"; });
        auto* vp = slateArchive (rp, [] (const String& c) { return c == "VMXR-preset"; });
        if (mp == nullptr || vp == nullptr) return {};
        auto* sp = slateSection (*mp, "SlotPresets");
        auto* ss = sp == nullptr ? slateSection (*mp, "SlotStates") : nullptr;     // (older rack presets: the modules' states)
        if (sp == nullptr) sp = ss;
        auto* pv = slateSection (*vp, "ParameterValues");
        if (sp == nullptr || pv == nullptr) return {};
        for (auto* e : pv->getChildIterator())
            if (! presetMeta (e->getStringAttribute ("id")))
                rackVals.push_back ({ e->getStringAttribute ("id"), { e->getStringAttribute ("type"), e->getStringAttribute ("value") } });
        for (auto* sl : slots)
        {
            String inner;
            for (auto* e : sp->getChildIterator()) if (e->getStringAttribute ("id") == "Slot" + String (sl)) inner = e->getStringAttribute ("value");
            String pname = "Default";
            for (auto& [id, tv] : rackVals) if (id == "Slot" + String (sl) + "ModulePresetName") pname = tv.second.fromLastOccurrenceOf ("/", false, false);
            if (inner.trim().isNotEmpty())
            {
                auto m = parseXML (inner);
                if (m == nullptr) return {};
                slotState[sl] = ss != nullptr ? inner : slateModuleState (*m, pname);
                if (slotState[sl].isEmpty()) return {};
            }
            else slotState[sl] = {};
        }
    }
    else if (modulePreset != nullptr)
    {
        const auto ms = slateModuleState (*modulePreset, presetName);
        if (ms.isEmpty()) return {};
        const auto client = slateClient (*modulePreset);
        const auto code = client.substring (0, 4);
        const uint32 fourcc = ((uint32) (uint8) code[0] << 24) | ((uint32) (uint8) code[1] << 16) | ((uint32) (uint8) code[2] << 8) | (uint32) (uint8) code[3];
        for (auto* sl : slots)
        {
            const String S (sl);
            const bool first = S == "A";
            slotState[S] = first ? ms : String();
            rackVals.push_back ({ "Slot" + S + "Module", { "uint32", first ? String (fourcc) : String ("0") } });
            rackVals.push_back ({ "Slot" + S + "ModuleName", { "string", first ? moduleName : String() } });
            rackVals.push_back ({ "Slot" + S + "ModulePresetName", { "string", first ? "./" + presetName : String ("./Default") } });
            rackVals.push_back ({ "Slot" + S + "Power", { "float64", first ? String ("1.0000000000000000e+00") : String ("7.5000000000000000e-01") } });
            rackVals.push_back ({ "Slot" + S + "Solo", { "float64", first ? String ("0.0000000000000000e+00") : String ("2.5000000000000000e-01") } });
        }
    }
    else return {};
    for (auto* sec : mods->getChildIterator())          // Slot0, Slot1 (the A / B compare): the same
        for (auto& [sl, ms] : slotState) putEntry (*sec, "Slot" + sl, "string", ms);
    for (auto* sec : rack->getChildIterator())
    {
        if (! sec->getStringAttribute ("id").startsWith ("Slot")) continue;
        for (auto& [id, tv] : rackVals) putEntry (*sec, id, tv.first, tv.second);
        putEntry (*sec, "Preset name", "string", presetName);
    }
    return st->toString();
}
// another Slate plugin (Fresh Air ...): its state with the preset's values in "Common"
inline String slatePluginState (AudioPluginInstance& p, const XmlElement& preset, const String& presetName, uint32& version)
{
    auto st = slateStateOf (p, version);
    if (st == nullptr) return {};
    auto& pr = const_cast<XmlElement&> (preset);
    auto* parc = slateArchive (pr, [] (const String& c) { return c.endsWith ("-preset"); });
    auto* sarc = slateArchive (*st, [] (const String& c) { return c.endsWith ("-state"); });
    if (parc == nullptr || sarc == nullptr) return {};
    if (parc->getStringAttribute ("client_id").upToFirstOccurrenceOf ("-", false, false) != sarc->getStringAttribute ("client_id").upToFirstOccurrenceOf ("-", false, false)) return {};
    auto* vals = slateSection (*parc, "ParameterValues");
    auto* common = slateSection (*sarc, "Common");
    if (vals == nullptr || common == nullptr) return {};
    for (auto* e : vals->getChildIterator())
        if (! presetMeta (e->getStringAttribute ("id")))
            putEntry (*common, e->getStringAttribute ("id"), e->getStringAttribute ("type"), e->getStringAttribute ("value"));
    for (auto* sec : sarc->getChildIterator())
        if (sec->getStringAttribute ("id").startsWith ("Slot")) putEntry (*sec, "Preset name", "string", "./" + presetName);
    return st->toString();
}

// (1.1) a preset file read against the plugin: a .vstpreset is the plugin's own state; a text file (XML such as
// Slate's .epf, or name = value lines) gives parameter names and values, each matched to a parameter of the plugin by
// its name, the value taken as the control's own text ("4.5 dB", "On") or as 0..1 - checked by reading it back.
// A long encoded block in it is tried as the plugin's state. What was matched is written next to the render.
// (1.3) A Slate .epf is made the plugin's own state (above) and goes in that way or not at all.
struct ReadPreset { std::vector<std::pair<int, float>> set; MemoryBlock state; bool vst3 = false; StringArray notes; String name; };
inline String compactName (const String& s) { return s.toLowerCase().retainCharacters ("abcdefghijklmnopqrstuvwxyz0123456789"); }
// verify: the parameters at default (the file is loaded and kept when the values it moves are the file's; the plugin
// is not put back - the caller loads the default once at the end)
inline ReadPreset readPresetFile (const File& f, AudioPluginInstance& p, const std::vector<float>* verifyFrom = nullptr)
{
    ReadPreset r;
    r.name = f.getFileNameWithoutExtension();
    const auto ext = f.getFileExtension().toLowerCase();
    // (1.2) a "package" XML (Slate): the plugin's own state format - loaded as its component state, and kept only when
    // it changes the plugin's parameters (checked here, then the plugin is put back as it was)
    if (ext == ".epf" && p.getVST3Client() != nullptr)
    {
        String xml;
        uint32 stateVersion = 0;
        String how;
        uint32 probeVer = 0;
        const bool slatePlugin = slateStateOf (p, probeVer) != nullptr;
        if (auto preset = parseXML (f.loadFileAsString()))
        {
            const bool rack = p.getName().containsIgnoreCase ("Virtual Mix Rack");
            const auto client = slateClient (*preset);
            if (rack && client.isNotEmpty() && ! client.startsWith ("VMXR"))
            {
                const auto moduleName = f.getParentDirectory().getFileName();
                xml = slateRackState (p, nullptr, preset.get(), moduleName, r.name, stateVersion);
                how = "a module preset, alone in slot A of the rack (" + moduleName + "), as the plugin's state";
                r.name = moduleName + " - " + r.name;
            }
            else if (rack)
            {
                const auto rel = f.getParentDirectory().getFileName() + "/" + f.getFileNameWithoutExtension();
                xml = slateRackState (p, preset.get(), nullptr, {}, rel, stateVersion);
                how = "a rack preset, as the plugin's state";
            }
            else
            {
                xml = slatePluginState (p, *preset, r.name, stateVersion);
                how = "the preset, as the plugin's state";
            }
        }
        if (xml.isNotEmpty())      // (the plugin keeps its state as such a package: the file goes in as its state, or not at all)
        {
            MemoryOutputStream co;
            co.writeInt ((int) stateVersion);                 // (the state starts with its version, then the XML)
            co.write (xml.toRawUTF8(), xml.getNumBytesAsUTF8());
            MemoryBlock comp (co.getData(), co.getDataSize());
            auto vp = stateWithComponent (p, comp);
            if (vp.getSize() > 0)
            {
                bool ok = verifyFrom == nullptr;
                if (verifyFrom != nullptr)
                {
                    const auto& a = *verifyFrom;
                    p.setStateInformation (vp.getData(), (int) vp.getSize());
                    const auto b = settledValues (p);
                    // a parameter counts only when it moved to a value the file has (a state the plugin did not
                    // understand can still move a program or bypass parameter)
                    std::vector<double> fileVals;
                    {
                        auto t = xml.replace ("&quot;", "\"");
                        for (int at = 0; (at = t.indexOf (at, "value=\"")) >= 0; )
                        {
                            at += 7;
                            const auto v = t.substring (at, t.indexOf (at, "\""));
                            if (v.containsOnly ("0123456789.-+eE") && v.containsAnyOf ("0123456789")) fileVals.push_back (v.getDoubleValue());
                        }
                    }
                    int changed = 0, moved = 0, inner = 0;          // took a file value / moved at all / took one between 0 and 1
                    for (size_t i = 0; i < jmin (a.size(), b.size()); ++i)
                    {
                        if (std::abs (a[i] - b[i]) <= 1.0e-4f) continue;
                        ++moved;
                        if (std::any_of (fileVals.begin(), fileVals.end(), [&] (double v) { return std::abs (v - b[i]) < 2.0e-3; }))
                        {
                            ++changed;
                            if (b[i] > 0.002f && b[i] < 0.998f) ++inner;
                        }
                    }
                    // (a state the plugin rejected sends controls to their ends: 0 and 1 are in most files too)
                    ok = changed >= jmin (2, (int) fileVals.size()) && inner >= 1 && changed * 2 >= moved;
                    r.notes.add ("  " + how + ": " + String (changed) + " parameters took the file's values when loaded");
                }
                if (ok) { r.state = std::move (vp); r.vst3 = false; return r; }
            }
            r.notes.add ("  not read: the plugin did not take it as its state");
            return r;
        }
        if (slatePlugin) { r.notes.add ("  not read: could not be made into this plugin's state"); return r; }
    }
    if (ext == ".vstpreset")
    {
        if (p.getVST3Client() != nullptr) { f.loadFileAsData (r.state); r.vst3 = true; r.notes.add ("the plugin's own preset file (VST3 state)"); }
        return r;
    }
    if (ext == ".fxp" || ext == ".fxb" || ext == ".aupreset" || ext == ".nksf" || ext == ".uadpreset") return r;   // (binary: copied only)
    const auto text = f.loadFileAsString();
    if (text.isEmpty() || text.length() > 4 * 1024 * 1024) return r;

    // name / value pairs out of the file
    std::vector<std::pair<String, String>> pairs;
    String longest;
    if (auto x = parseXML (text))
    {
        std::function<void (const XmlElement&)> walk = [&] (const XmlElement& e)
        {
            if (e.isTextElement()) { auto t = e.getText().trim(); if (t.length() > longest.length()) longest = t; return; }
            String nm;
            for (auto* key : { "name", "id", "param", "parameter", "key" }) if (e.hasAttribute (key)) { nm = e.getStringAttribute (key); break; }
            String val;
            for (auto* key : { "value", "val", "v" }) if (e.hasAttribute (key)) { val = e.getStringAttribute (key); break; }
            if (nm.isNotEmpty() && val.isNotEmpty()) pairs.push_back ({ nm, val });
            for (int i = 0; i < e.getNumAttributes(); ++i)
            {
                const auto an = e.getAttributeName (i);
                if (an.length() > 200) continue;
                const auto av = e.getAttributeValue (i);
                if (av.length() > longest.length()) longest = av;
                pairs.push_back ({ an, av });
            }
            const auto inner = e.getAllSubText().trim();
            if (e.getNumChildElements() == 1 && e.getFirstChildElement()->isTextElement() && inner.length() < 64) pairs.push_back ({ e.getTagName(), inner });
            if (e.getTagName().equalsIgnoreCase ("name") || e.getTagName().equalsIgnoreCase ("presetname")) if (inner.isNotEmpty() && inner.length() < 80) r.name = inner;
            for (auto* ch : e.getChildIterator()) walk (*ch);
        };
        walk (*x);
    }
    else
        for (auto line : StringArray::fromLines (text))
        {
            const int eq = line.indexOfAnyOf ("=:\t");
            if (eq > 0) pairs.push_back ({ line.substring (0, eq).trim().unquoted(), line.substring (eq + 1).trim().unquoted() });
        }

    // each pair matched to a parameter by its name (exact, then one name inside the other)
    auto& params = p.getParameters();
    std::vector<String> pnames;
    for (auto* prm : params) pnames.push_back (compactName (prm->getName (64)));
    // a file whose numbers are all 0..1, where some can only be 0..1 (outside the control's shown range), is read
    // as 0..1 throughout (Attack 0.5 there is half-way, not 0.5 ms)
    bool allUnit = true, someOnlyUnit = false;
    for (auto& [n, v] : pairs)
    {
        const auto vt = v.trim();
        if (! (vt.containsOnly ("0123456789.-+eE ") && vt.containsAnyOf ("0123456789"))) continue;
        const auto cn = compactName (n);
        int hit = -1;
        for (int i = 0; i < (int) pnames.size() && hit < 0; ++i) if (pnames[(size_t) i] == cn) hit = i;
        if (hit < 0) continue;
        const double d = vt.getDoubleValue();
        if (d < 0.0 || d > 1.0) { allUnit = false; continue; }
        auto* prm = params[hit];
        const auto back = prm->getText (prm->getValueForText (vt), 64).trim().getDoubleValue();
        if (std::abs (back - d) > 0.02 * std::abs (d) + 1e-3) someOnlyUnit = true;
    }
    const bool unitFile = allUnit && someOnlyUnit;
    if (unitFile) r.notes.add ("  (every number in the file is 0..1 and some are outside the controls' shown ranges: read as 0..1)");
    std::set<int> used;
    for (auto& [n, v] : pairs)
    {
        const auto cn = compactName (n);
        if (cn.length() < 2) continue;
        int hit = -1;
        for (int i = 0; i < (int) pnames.size() && hit < 0; ++i) if (pnames[(size_t) i] == cn) hit = i;
        if (hit < 0 && cn.length() >= 4)
            for (int i = 0; i < (int) pnames.size() && hit < 0; ++i)
                if (pnames[(size_t) i].length() >= 4 && (pnames[(size_t) i].contains (cn) || cn.contains (pnames[(size_t) i]))) hit = i;
        if (hit < 0 || used.count (hit) > 0) continue;
        auto* prm = params[hit];
        const auto vt = v.trim();
        float norm = -1.0f; String how;
        // as the control's own text, read back
        const float byText = prm->getValueForText (vt);
        const auto back = prm->getText (byText, 64).trim();
        const bool numeric = vt.containsOnly ("0123456789.-+eE ") && vt.containsAnyOf ("0123456789");
        if (unitFile && numeric) { norm = (float) vt.getDoubleValue(); how = "as 0..1"; }
        else if (back.equalsIgnoreCase (vt) || (numeric && back.getDoubleValue() != 0.0 && std::abs (back.getDoubleValue() - vt.getDoubleValue()) <= 0.02 * std::abs (vt.getDoubleValue()) + 1e-3)
            || (numeric && vt.getDoubleValue() == 0.0 && back.retainCharacters ("0123456789.-").getDoubleValue() == 0.0 && back.containsAnyOf ("0")))
        { norm = byText; how = "as shown"; }
        else if (numeric && vt.getDoubleValue() >= 0.0 && vt.getDoubleValue() <= 1.0) { norm = (float) vt.getDoubleValue(); how = "as 0..1"; }
        if (norm < 0.0f || norm > 1.0f) { r.notes.add ("  not used: " + n + " = " + vt + " (matches " + prm->getName (64) + ", value not understood)"); continue; }
        used.insert (hit);
        r.set.push_back ({ hit, norm });
        r.notes.add ("  " + n + " = " + vt + "  ->  " + prm->getName (64) + " = " + prm->getText (norm, 64) + " | " + String (norm, 5) + " (" + how + ")");
    }
    // nothing matched by name: a long encoded block may be the plugin's state
    if (r.set.empty() && longest.length() > 200)
    {
        MemoryBlock mb;
        const auto clean = longest.removeCharacters (" \r\n\t");
        bool ok = mb.fromBase64Encoding (clean) && mb.getSize() > 32;
        if (! ok && clean.containsOnly ("0123456789abcdefABCDEF")) { mb.loadFromHexString (clean); ok = mb.getSize() > 32; }
        if (ok) { r.state = std::move (mb); r.notes.add ("  an encoded block (" + String ((int) r.state.getSize()) + " bytes), tried as the plugin's state"); }
    }
    return r;
}
// a preset file put on the instance: its state first, then its values
inline void applyPresetFile (AudioPluginInstance& p, const Setting& s)
{
    if (s.state.getSize() > 0)
    {
        if (s.vst3Preset) { if (auto* v3 = p.getVST3Client()) v3->setPreset (s.state); }
        else p.setStateInformation (s.state.getData(), (int) s.state.getSize());
        settledValues (p);
    }
    for (auto& [pi, v] : s.set) if (auto* prm = paramAt (p, pi)) prm->setValueNotifyingHost (v);
}

//==============================================================================
// scan: every plugin file of every format this build hosts; the list is saved after each file, so a crash loses
// nothing, and the dead-man's-pedal file puts the plugin that crashed on the list of plugins not to open again
inline int scan (const File& knownXml, const File& pedal, const File& progressFile)
{
    Progress prog { progressFile };
    Host host;
    KnownPluginList list;
    if (auto x = parseXML (knownXml)) list.recreateFromXml (*x);
    const int nf = host.formats.getNumFormats();
    for (int fi = 0; fi < nf; ++fi)
    {
        auto* fmt = host.formats.getFormat (fi);
        PluginDirectoryScanner sc (list, *fmt, fmt->getDefaultLocationsToSearch(), true, pedal, true);
        String name;
        for (;;)
        {
            prog.set ((fi + sc.getProgress()) / (double) jmax (1, nf), fmt->getName() + ": " + sc.getNextPluginFileThatWillBeScanned(), list.getNumTypes(), 0);
            const bool more = sc.scanNextFile (true, name);
            if (auto x = list.createXml()) x->writeTo (knownXml);
            if (! more) break;
        }
    }
    prog.set (1.0, "done", list.getNumTypes(), list.getNumTypes(), "done", String (list.getNumTypes()) + " plugins", true);
    return 0;
}

// info: one plugin's parameters and presets (for the list and the estimate)
inline int info (const File& descXml, const File& outXml)
{
    PluginDescription d;
    auto x = parseXML (descXml);
    PluginInfo i;
    if (x == nullptr || ! d.loadFromXml (*x)) i.error = "bad description";
    else
    {
        Host host; String err;
        if (auto inst = host.open (d, 48000.0, 512, false, err))
        {
            i = infoOf (*inst);
            // (only counted here: reading them all takes the plugin too long for the list; the measuring reads them)
            for (auto& fp : findPresetFiles (d))
                if (! fp.file.hasFileExtension ("fxp;fxb;aupreset;nksf;uadpreset")) ++i.filePresets;
            inst->releaseResources();
        }
        else i.error = err.isNotEmpty() ? err : "could not open";
    }
    i.toXml()->writeTo (outXml);
    return i.error.isEmpty() ? 0 : 2;
}

//==============================================================================
// measure one plugin (the job file: the plugin's description, what to collect, the folder)
inline int measure (const File& jobFile)
{
    auto job = parseXML (jobFile);
    if (job == nullptr) return 3;
    PluginDescription desc;
    if (auto* pd = job->getChildByName ("PLUGIN")) desc.loadFromXml (*pd);
    const Collect c = Collect::fromXml (job->getChildByName ("collect"));
    const File labDir (job->getStringAttribute ("out"));
    Progress prog { File (job->getStringAttribute ("progress")) };
    const auto started = Time::getCurrentTime();

    const bool paced = runsPaced (desc, c);
    const double sr = paced ? c.deviceRate : 48000.0;
    const int block = 512;
    Host host;
    String err;
    prog.set (0, "opening " + desc.name, 0, 0, "running", {}, true);
    auto inst = host.open (desc, sr, block, paced, err);
    if (inst == nullptr) { prog.set (1, "could not open: " + err, 0, 0, "error", "could not open " + desc.name + ": " + err, true); return 2; }

    auto dir = labDir.getChildFile (safeName (desc.name));
    dir.createDirectory();
    PluginInfo pinfo = infoOf (*inst);
    // (1.1) the maker's preset files, read against this plugin (the ones it can't read are left out)
    std::vector<std::pair<FoundPreset, ReadPreset>> filePresets;
    StringArray notRead;
    if (c.presets && c.pRender)
    {
        const auto found = findPresetFiles (desc);
        notRead.clear();
        MemoryBlock before; inst->getStateInformation (before);
        const auto defaults = paramValues (*inst);
        int k = 0;
        for (auto& fp : found)
        {
            prog.set (0, desc.name + ": reading the maker's preset files (" + String (++k) + " of " + String ((int) found.size()) + ")", 0, 0, "running", {}, true);
            auto rp = readPresetFile (fp.file, *inst, &defaults);
            if (! rp.set.empty() || rp.state.getSize() > 0) filePresets.push_back ({ fp, std::move (rp) });
            else notRead.add (fp.file.getFullPathName() + "\n" + rp.notes.joinIntoString ("\n"));
        }
        inst->setStateInformation (before.getData(), (int) before.getSize());
        pumpMessages (50);
        pinfo.filePresets = (int) filePresets.size();
    }
    auto settings = plan (pinfo, c, paced);
    for (auto& s : settings)
        if (s.kind == Setting::kPresetFile && s.program < (int) filePresets.size())
        {
            auto& [fp, rp] = filePresets[(size_t) s.program];
            s.label = rp.name; s.source = fp.file.getFullPathName(); s.set = rp.set; s.state = rp.state; s.vst3Preset = rp.vst3;
        }
    // (1.4, user 13:24 "tekshirishni kuchaytirish kerak") Virtual Mix Rack: every module alone in slot A - at its own
    // defaults (every signal: the module's own null-test material), then each of its controls across its range from
    // there; a switch at each of its positions. The modules: every one named in the preset files.
    StringArray moduleReport;
    if (c.everyParam && desc.name.containsIgnoreCase ("Virtual Mix Rack") && inst->getVST3Client() != nullptr)
    {
        std::map<String, String> modules;     // code -> name
        for (auto& fp : findPresetFiles (desc))
            if (auto x = parseXML (fp.file.loadFileAsString()))
            {
                const auto client = slateClient (*x);
                if (client.startsWith ("VMXR"))
                {
                    if (auto* vp = slateArchive (*x, [] (const String& c) { return c == "VMXR-preset"; }))
                        if (auto* pv = slateSection (*vp, "ParameterValues"))
                            for (auto sl : { "A", "B", "C", "D", "E", "F", "G", "H" })
                            {
                                const auto code = (uint32) slateEntry (*pv, "Slot" + String (sl) + "Module").getLargeIntValue();
                                const auto name = slateEntry (*pv, "Slot" + String (sl) + "ModuleName");
                                if (code != 0 && name.isNotEmpty()) modules[fourccText (code)] = name.replaceCharacters ("\r\n\t", "   ").trim().replace ("  ", " ");
                            }
                }
                else if (client.length() > 4 && fp.file.getFullPathName().contains ("Modules"))
                    modules[client.substring (0, 4)] = fp.file.getParentDirectory().getFileName();
            }
        // (1.6.2, user 14:11: the Mics modules) every module the rack has installed, presets or not: each
        // Modules/<name>.epl/Contents/Resources/moduleInfo.json gives its code (ModuleId) and name
        {
           #if JUCE_WINDOWS
            const File modDir = File::getSpecialLocation (File::commonApplicationDataDirectory).getChildFile ("Slate Digital/Virtual Mix Rack/Modules");
           #else
            const File modDir ("/Library/Application Support/Slate Digital/Virtual Mix Rack/Modules");
           #endif
            int added = 0;
            if (modDir.isDirectory())
                for (auto& e : RangedDirectoryIterator (modDir, false, "*.epl", File::findDirectories))
                {
                    const auto info = JSON::parse (e.getFile().getChildFile ("Contents/Resources/moduleInfo.json"));
                    const String code = info.getProperty ("ModuleId", "").toString(), name = info.getProperty ("EplDisplayName", "").toString().replaceCharacters ("\r\n\t", "   ").trim().replace ("  ", " ");   // "Classic\nTubes" -> "Classic Tubes"
                    if (code.length() == 4 && name.isNotEmpty() && modules.find (code) == modules.end()) { modules[code] = name; ++added; }
                }
            moduleReport.add (String (added) + " modules found only in the rack's installed modules (" + modDir.getFullPathName() + ")");
        }
        // (1.6.2) "modules only.txt" next to the runs (the Lab's folder): only the modules named there (one per line) are measured
        {
            const auto onlyFile = labDir.getChildFile ("modules only.txt");
            if (onlyFile.existsAsFile())
            {
                StringArray only; only.addLines (onlyFile.loadFileAsString()); only.trim(); only.removeEmptyStrings();
                for (auto it = modules.begin(); it != modules.end();)
                    it = only.contains (it->second, true) ? std::next (it) : modules.erase (it);
                moduleReport.add ("modules only.txt: " + String ((int) modules.size()) + " of the named modules found - " + only.joinIntoString (", "));
            }
        }
        MemoryBlock before; inst->getStateInformation (before);
        auto isGeneric = [] (const String& n) { return n.length() == 4 && n[1] == '-' && n.substring (2).containsOnly ("0123456789"); };
        // (1.6.1, user 2026-11-12 10:50: every module drawn 1:1 from its own picture) each module alone gets a panel
        // picture at its defaults: modules/<module>/default/panel.png
        std::unique_ptr<PanelShooter> modShot = std::make_unique<PanelShooter> (*inst);
        if (! modShot->ok()) modShot.reset();
        int mi = 0, modPics = 0;
        for (auto& [code, name] : modules)
        {
            prog.set (0, desc.name + ": setting up " + name + " alone (" + String (++mi) + " of " + String ((int) modules.size()) + ")", 0, 0, "running", {}, true);
            uint32 ver = 0;
            const auto xml = slateRackOneModule (*inst, code, name, ver);
            if (xml.isEmpty()) { moduleReport.add (name + ": could not be made"); continue; }
            MemoryOutputStream co; co.writeInt ((int) ver); co.write (xml.toRawUTF8(), xml.getNumBytesAsUTF8());
            auto base = stateWithComponent (*inst, MemoryBlock (co.getData(), co.getDataSize()));
            inst->setStateInformation (base.getData(), (int) base.getSize());
            settledValues (*inst);
            // the module's controls: slot A's parameters that got a name
            std::vector<std::pair<int, std::vector<float>>> sweeps;
            StringArray names;
            for (auto* prm : inst->getParameters())
            {
                const auto n = prm->getName (64);
                if (! n.startsWith ("A-") || isGeneric (n) || n == "A-Power" || n == "A-Solo") continue;
                // a switch (its texts are words): each position once, in the middle of its step; a knob: knobSteps
                std::vector<std::pair<String, float>> runs;
                bool words = false;
                for (int k = 0; k <= 64; ++k)
                {
                    const float v = (float) k / 64.0f;
                    const auto t = prm->getText (v, 64).trim();
                    const auto letters = t.retainCharacters ("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ").toLowerCase();
                    const bool unit = letters.isEmpty() || letters == "hz" || letters == "khz" || letters == "db" || letters == "ms" || letters == "k" || letters == "s";
                    if (! t.containsAnyOf ("0123456789") || ! unit) words = true;
                    if (runs.empty() || runs.back().first != t) runs.push_back ({ t, v });
                }
                std::vector<float> vals;
                if (words && runs.size() <= 12)
                    for (size_t r = 0; r < runs.size(); ++r)
                    {
                        const float a = runs[r].second, b = r + 1 < runs.size() ? runs[r + 1].second : 1.0f + 1.0f / 64.0f;
                        vals.push_back (jlimit (0.0f, 1.0f, (a + b - 1.0f / 64.0f) * 0.5f));
                    }
                else
                    for (int k = 0; k < c.knobSteps; ++k) vals.push_back ((float) k / (float) (c.knobSteps - 1));
                sweeps.push_back ({ prm->getParameterIndex(), vals });
                names.add (n.substring (2) + " (" + String ((int) vals.size()) + ")");
            }
            if (sweeps.empty()) { moduleReport.add (name + " [" + code + "]: no named controls after loading - not measured"); continue; }
            moduleReport.add (name + " [" + code + "]: " + String ((int) sweeps.size()) + " controls - " + names.joinIntoString (", "));
            auto def = Setting::make (Setting::kModule, name + "/default", -1, 0.0f, true);
            def.state = base; def.source = name + " alone at its defaults";
            auto beforeAgain = [&settings] { return std::find_if (settings.begin(), settings.end(), [] (auto& x) { return x.kind == Setting::kAgain; }); };
            settings.insert (beforeAgain(), def);
            if (modShot != nullptr)
            {
                prog.set (0, desc.name + ": picture of " + name, 0, 0, "running", {}, true);
                auto pd = dir.getChildFile ("modules/" + safeName (name) + "/default"); pd.createDirectory();
                if (modShot->shoot (pd.getChildFile ("panel.png"), 1500)) ++modPics;
            }
            // (1.6) a control only does something when its section is in: when a band's frequency / Q / slope /
            // shape is swept, its section's "On" / "In" switch is put on and its gain set to a clear boost (about
            // +12 dB, or 80 % of the knob); a gain swept with its section's switch on. The companions are written in
            // settings.txt ("with ..."). Sections are the name before its last word: "HMF Frequency" -> "HMF".
            auto sectionOf = [] (const String& n) { return n.upToLastOccurrenceOf (" ", false, false).trim(); };
            auto lastWord = [] (const String& n) { return n.fromLastOccurrenceOf (" ", false, false).trim().toLowerCase(); };
            auto findParam = [&] (const String& nm) -> AudioProcessorParameter*
            {
                for (auto* q : inst->getParameters()) if (q->getName (64).equalsIgnoreCase ("A-" + nm)) return q;
                return nullptr;
            };
            auto valueForText = [] (AudioProcessorParameter* q, std::function<bool (const String&)> ok, float fallback)
            {
                for (int k = 0; k <= 200; ++k) { const float v = (float) k / 200.0f; if (ok (q->getText (v, 64).trim())) return v; }
                return fallback;
            };
            auto companions = [&] (int pi, String& note) -> std::vector<std::pair<int, float>>
            {
                std::vector<std::pair<int, float>> out;
                auto* prm = paramAt (*inst, pi);
                const auto full = prm->getName (64).substring (2), sec = sectionOf (full), lw = lastWord (full);
                if (sec.isEmpty()) return out;
                for (auto sw : { "On", "In" })
                    if (auto* q = findParam (sec + " " + sw); q != nullptr && q != prm)
                    {
                        const float v = valueForText (q, [] (const String& t) { return t.equalsIgnoreCase ("On") || t.equalsIgnoreCase ("In"); }, 1.0f);
                        out.push_back ({ q->getParameterIndex(), v }); note << " with " << sec << " " << sw << " = " << q->getText (v, 64).trim();
                    }
                const bool shapeLike = lw == "frequency" || lw == "freq" || lw == "q" || lw == "slope" || lw == "shelf" || lw == "mode" || lw == "bandwidth";
                if (shapeLike)
                    if (auto* q = findParam (sec + " Gain"); q != nullptr && q != prm)
                    {
                        const float v = valueForText (q, [] (const String& t) { return t.getFloatValue() >= 11.9f && t.getFloatValue() <= 12.6f; }, 0.8f);
                        out.push_back ({ q->getParameterIndex(), v }); note << " with " << sec << " Gain = " << q->getText (v, 64).trim();
                    }
                // (1.6) a section's own amount knob ("High Lift" for "High Lift Circuit") up when its switches are swept
                const bool switchLike = lw == "circuit" || lw == "mode" || lw == "type" || lw == "character" || lw == "shape";
                if (switchLike)
                    if (auto* q = findParam (sec); q != nullptr && q != prm)
                    {
                        out.push_back ({ q->getParameterIndex(), 0.75f }); note << " with " << sec << " = " << q->getText (0.75f, 64).trim();
                    }
                // (1.6) a module whose master amount sits at 0 by default (Intensity / Amount / Blend) is silent: the other
                // controls are swept with it at 75 %
                for (auto nm : { "Intensity", "Amount", "Blend" })
                    if (auto* q = findParam (nm); q != nullptr && q != prm && q->getValue() < 0.01f)
                    {
                        out.push_back ({ q->getParameterIndex(), 0.75f }); note << " with " << nm << " = " << q->getText (0.75f, 64).trim();
                    }
                // (1.6) a compressor's time / ratio / knee controls swept at a threshold that does nothing (0 dB: FG-401) are
                // silent: they are swept with the Threshold at about -20 dB
                const bool dynLike = lw == "attack" || lw == "release" || lw == "ratio" || lw == "knee" || lw == "hold";
                if (dynLike)
                    if (auto* q = findParam ("Threshold"); q != nullptr && q != prm && q->getText (q->getValue(), 64).getFloatValue() > -3.0f)
                    {
                        const float v = valueForText (q, [] (const String& t) { return t.getFloatValue() <= -18.0f && t.getFloatValue() >= -22.5f; }, 0.6f);
                        out.push_back ({ q->getParameterIndex(), v }); note << " with Threshold = " << q->getText (v, 64).trim();
                    }
                // (1.6) "<Section> Amount" swept with that section's own switch on (Opto "Tone Amount" with "Tone" off: silent)
                if (lw == "amount")
                    if (auto* q = findParam (sec); q != nullptr && q != prm && q->getValue() < 0.5f)
                    {
                        out.push_back ({ q->getParameterIndex(), 1.0f }); note << " with " << sec << " = " << q->getText (1.0f, 64).trim();
                    }
                return out;
            };
            for (auto& [pi, vals] : sweeps)
            {
                String note; const auto comp = companions (pi, note);
                for (auto v : vals)
                {
                    auto* prm = paramAt (*inst, pi);
                    auto s = Setting::make (Setting::kModule, name + "/" + prm->getName (64).substring (2) + " - " + prm->getText (v, 64).trim(), pi, v);
                    s.state = base; s.source = name + " alone, " + prm->getName (64).substring (2) + " = " + prm->getText (v, 64).trim() + note;
                    s.set = comp; s.set.push_back ({ pi, v });
                    settings.insert (beforeAgain(), s);
                }
                if (note.isNotEmpty()) moduleReport.add ("  " + name + ": " + paramAt (*inst, pi)->getName (64).substring (2) + note);
            }
        }
        modShot.reset();
        moduleReport.add (String (modPics) + " module pictures (modules/<module>/default/panel.png)");
        inst->setStateInformation (before.getData(), (int) before.getSize());
        settledValues (*inst);
        // (1.4.1) the default chain's own control sweeps are left out: its slots' parameters have no names when the
        // plan is made (A-01 ..), switches were stepped 9 times and the slots' unused parameters swept too - and each
        // module is now measured alone, without the other five colouring it
        if (std::any_of (settings.begin(), settings.end(), [] (auto& x) { return x.kind == Setting::kModule; }))
        {
            const auto n0 = settings.size();
            settings.erase (std::remove_if (settings.begin(), settings.end(), [] (auto& x) { return (x.kind == Setting::kParam || x.kind == Setting::kDriven) && x.param >= 0; }),
                            settings.end());
            moduleReport.add ("(the default chain's own control sweeps left out: " + String ((int) (n0 - settings.size())) + " settings)");
        }
        dir.getChildFile ("modules measured.txt").replaceWithText (desc.name + ": each module alone in slot A, at its defaults and every control across its range\n"
                                                                   + moduleReport.joinIntoString ("\n"));
    }
    if (! filePresets.empty() || ! notRead.isEmpty())
    {
        StringArray l;
        l.add (desc.name + ": " + String ((int) filePresets.size()) + " preset files read (each rendered in 'preset files rendered'), "
               + String (notRead.size()) + " not read (below, with why)");
        for (auto& [fp, rp] : filePresets)
        {
            l.add (fp.file.getFullPathName() + "  ->  " + (rp.state.getSize() > 0 ? String ("state") : String ((int) rp.set.size()) + " parameters"));
            for (auto& n : rp.notes) if (n.contains ("took the file")) l.add (n);
        }
        l.add ("");
        l.add ("NOT READ:");
        for (auto& n : notRead) l.add (n);
        dir.getChildFile ("preset files read.txt").replaceWithText (l.joinIntoString ("\n"));
    }
    const auto sig = signalsFor (c, paced);
    Runner runner; runner.paced = paced; runner.block = block;

    // the folder of each setting (the plugin's own value texts; the same names the older lab gave)
    {
        StringArray used;
        for (auto& s : settings)
        {
            String f;
            auto* prm = paramAt (*inst, s.param);
            const String text = prm != nullptr ? prm->getText (s.value, 64).trim() : String();
            switch (s.kind)
            {
                case Setting::kPlain:  f = "default"; break;
                case Setting::kDriven: f = prm != nullptr ? s.label + " - " + (text.isNotEmpty() ? text : String (s.value, 3)) + " (driven)" : s.label; break;
                case Setting::kParam:  f = s.label + " - " + (text.isNotEmpty() ? text : String (s.value, 3)); break;
                case Setting::kAgain:  f = "default again"; break;
                case Setting::kRate:   f = s.label; break;
                case Setting::kPreset: f = String (s.program + 1).paddedLeft ('0', 3) + " " + s.label; break;
                case Setting::kPresetFile: f = String (s.program + 1).paddedLeft ('0', 3) + " " + s.label; break;
                case Setting::kModule: f = s.label; break;
                case Setting::kCombo:
                {
                    // the folder says every control the combination sets: "FG456, 15ips, A827, High, in +5.40"
                    StringArray parts;
                    for (auto& [pi, v] : s.set) if (auto* q = paramAt (*inst, pi)) parts.add (q->getText (v, 64).trim().upToFirstOccurrenceOf (" (", false, false).substring (0, 12));
                    f = parts.joinIntoString (", ");
                    break;
                }
            }
            if (c.mixMode == 1 && s.kind != Setting::kPreset && s.kind != Setting::kPresetFile && s.kind != Setting::kModule) f = "asis " + f;
            if (s.kind == Setting::kModule) f = "modules/" + safeName (f.upToFirstOccurrenceOf ("/", false, false)) + "/" + safeName (f.fromFirstOccurrenceOf ("/", false, false));
            else if (s.kind == Setting::kCombo) f = "combinations/" + safeName (f);
            else f = safeName (f);
            String unique = f; int k = 2;
            while (used.contains (unique)) unique = f + "_(" + String (k++) + ")";
            used.add (unique);
            s.folder = s.kind == Setting::kPreset ? "presets/" + unique : (s.kind == Setting::kPresetFile ? "preset files rendered/" + unique : unique);
        }
    }

    // what to tell the window: settings in all, and a rough share of the time for the pictures
    double totalUnits = 0;
    for (auto& s : settings) totalUnits += secondsFor (sig, s) + learnExtraFor (sig, s, c, pinfo);
    const int pictures = (c.presets && c.pPanel ? pinfo.programs : 0) + (int) std::count_if (settings.begin(), settings.end(), [] (auto& s) { return s.panel; });
    totalUnits += pictures * 1.0 + (c.presets ? pinfo.programs * 0.2 : 0.0);
    double units = 0;
    const int total = (int) settings.size();
    auto tell = [&] (const String& now, int done) { prog.set (totalUnits > 0 ? jmin (0.999, units / totalUnits) : 0, desc.name + ": " + now, done, total); };

    // plugin.txt (the format the analysis tools read) and plugin.json
    {
        StringArray infoLines;
        infoLines.add (desc.name + "  " + desc.manufacturerName + "  " + desc.pluginFormatName + "  " + desc.version);
        infoLines.add ("latency " + String (inst->getLatencySamples()) + " samples at " + String (sr / 1000.0, 1) + " kHz");
        infoLines.add ("parameters:");
        for (auto* prm : inst->getParameters())
            infoLines.add ("  " + prm->getName (64) + " = " + prm->getCurrentValueAsText() + "  (steps " + String (prm->getNumSteps()) + ", default " + String (prm->getDefaultValue(), 3) + ")");
        dir.getChildFile ("plugin.txt").replaceWithText (infoLines.joinIntoString ("\n"));
        // (1.2) the plugin's own state at default (how its presets are stored: the next lab version can read them)
        {
            MemoryBlock st; inst->getStateInformation (st);
            if (st.getSize() > 0) dir.getChildFile ("default state.bin").replaceWithData (st.getData(), st.getSize());
            if (auto* v3 = inst->getVST3Client())
            {
                const auto vp = v3->getPreset();
                if (vp.getSize() > 0) dir.getChildFile ("default state.vstpreset").replaceWithData (vp.getData(), vp.getSize());
            }
        }

        auto* o = new DynamicObject();
        o->setProperty ("name", desc.name); o->setProperty ("maker", desc.manufacturerName); o->setProperty ("format", desc.pluginFormatName);
        o->setProperty ("version", desc.version); o->setProperty ("file", desc.fileOrIdentifier); o->setProperty ("category", desc.category);
        o->setProperty ("sampleRate", sr); o->setProperty ("block", block); o->setProperty ("realTime", paced);
        o->setProperty ("latency", inst->getLatencySamples()); o->setProperty ("lab", "Max Plugin Lab " + appVersion());
        o->setProperty ("measured", started.toISO8601 (true));
        Array<var> ps;
        for (auto* prm : inst->getParameters())
        {
            auto* p = new DynamicObject();
            p->setProperty ("index", prm->getParameterIndex()); p->setProperty ("name", prm->getName (64));
            p->setProperty ("steps", prm->getNumSteps() < 100000 ? prm->getNumSteps() : 0);
            p->setProperty ("default", prm->getDefaultValue()); p->setProperty ("defaultText", prm->getCurrentValueAsText());
            p->setProperty ("label", prm->getLabel()); p->setProperty ("automatable", prm->isAutomatable());
            // the shown value at 0, 1/8 .. 1: how the 0..1 range maps to the control's units
            Array<var> map;
            for (int k = 0; k <= 8; ++k) map.add (prm->getText ((float) k / 8.0f, 64));
            p->setProperty ("textAt0to1", map);
            ps.add (var (p));
        }
        o->setProperty ("parameters", ps);
        Array<var> sl;
        for (auto& s : settings) sl.add (s.folder);
        o->setProperty ("settings", sl);
        dir.getChildFile ("plugin.json").replaceWithText (JSON::toString (var (o)));
    }

    // 1) on this first instance: the presets (values, state, panel pictures) and the panel at default and every switch step
    int presetCount = 0, panelCount = 0;
    {
        MemoryBlock defaultState; inst->getStateInformation (defaultState);
        std::unique_ptr<PanelShooter> shooter;
        const bool wantPanels = (c.presets && c.pPanel && pinfo.programs > 0)
                             || std::any_of (settings.begin(), settings.end(), [] (auto& s) { return s.panel; });
        if (wantPanels) { tell ("opening the panel", 0); shooter = std::make_unique<PanelShooter> (*inst); if (! shooter->ok()) shooter.reset(); }

        if (c.presets && pinfo.programs > 0)
        {
            StringArray lines;
            lines.add (desc.name + ": " + String (pinfo.programs) + " presets (every parameter: shown value | 0..1)");
            Array<var> pj;
            for (int pi = 0; pi < pinfo.programs; ++pi)
            {
                selectProgram (*inst, runner, pi, pinfo.programs);
                const auto pname = inst->getProgramName (pi).trim();
                tell ("preset " + String (pi + 1) + " of " + String (pinfo.programs) + ": " + pname, 0);
                String folder;
                for (auto& s : settings) if (s.kind == Setting::kPreset && s.program == pi) folder = s.folder;
                if (folder.isEmpty()) folder = "presets/" + safeName (String (pi + 1).paddedLeft ('0', 3) + " " + pname);
                auto pdir = dir.getChildFile (folder);
                pdir.createDirectory();
                lines.add ("");
                lines.add ("[" + String (pi) + "] " + pname);
                StringArray vals;
                auto* po = new DynamicObject();
                po->setProperty ("index", pi); po->setProperty ("name", pname); po->setProperty ("folder", folder);
                auto* pv = new DynamicObject();
                for (auto* prm : inst->getParameters())
                {
                    lines.add ("  " + prm->getName (64) + " = " + prm->getCurrentValueAsText() + " | " + String (prm->getValue(), 5));
                    vals.add (prm->getName (64) + " = " + prm->getCurrentValueAsText() + " | " + String (prm->getValue(), 5));
                    Array<var> pair { prm->getCurrentValueAsText(), prm->getValue() };
                    pv->setProperty (prm->getName (64), pair);
                }
                po->setProperty ("values", var (pv));
                pj.add (var (po));
                if (c.pValues) pdir.getChildFile ("values.txt").replaceWithText (pname + "\n" + vals.joinIntoString ("\n"));
                if (c.pState)
                {
                    MemoryBlock st; inst->getStateInformation (st);
                    pdir.getChildFile ("state.bin").replaceWithData (st.getData(), st.getSize());
                    MemoryBlock prg; inst->getCurrentProgramStateInformation (prg);
                    if (prg.getSize() > 0) pdir.getChildFile ("program.bin").replaceWithData (prg.getData(), prg.getSize());
                    if (auto* v3 = inst->getVST3Client())
                    {
                        const auto vp = v3->getPreset();
                        if (vp.getSize() > 0) pdir.getChildFile (safeName (pname.isNotEmpty() ? pname : String (pi)) + ".vstpreset").replaceWithData (vp.getData(), vp.getSize());
                    }
                }
                if (shooter != nullptr && c.pPanel && shooter->shoot (pdir.getChildFile ("panel.png"), 450)) ++panelCount;
                units += 1.2;
                ++presetCount;
            }
            dir.getChildFile ("presets.txt").replaceWithText (lines.joinIntoString ("\n"));
            dir.getChildFile ("presets.json").replaceWithText (JSON::toString (var (pj)));
            inst->setStateInformation (defaultState.getData(), (int) defaultState.getSize());
            runner.silence (*inst, 0.02);
        }

        if (shooter != nullptr)
            for (auto& s : settings)
            {
                if (! s.panel) continue;
                auto* prm = paramAt (*inst, s.param);
                if (prm != nullptr) { prm->setValueNotifyingHost (s.value); runner.silence (*inst, 0.02); }
                tell ("panel picture: " + s.folder, 0);
                if (shooter->shoot (dir.getChildFile (s.folder).getChildFile ("panel.png"))) ++panelCount;
                if (prm != nullptr) { prm->setValueNotifyingHost (prm->getDefaultValue()); runner.silence (*inst, 0.02); }
                units += 1.0;
            }
        shooter.reset();
    }
    inst->releaseResources();
    inst.reset();      // one instance alive at a time (a second one open made some plugins measure wrong)

    // the maker's preset files from disk
    int presetFiles = 0;
    if (c.presets && c.pFiles)
    {
        tell ("looking for the maker's preset files", 0);
        StringArray list;
        presetFiles = copyPresetFiles (desc, dir.getChildFile ("preset files"), list);
        if (presetFiles > 0) dir.getChildFile ("preset files").getChildFile ("list.txt").replaceWithText (list.joinIntoString ("\n"));
    }

    // 2) every setting on a fresh instance (some plugins keep the last values through a state change)
    std::map<String, AudioBuffer<float>> inputs;         // test signals by rate + file
    auto input = [&] (const Signal& g, double rate) -> const AudioBuffer<float>&
    {
        const auto key = String (rate) + "/" + g.file;
        auto it = inputs.find (key);
        if (it != inputs.end()) return it->second;
        AudioBuffer<float> b;
        if (g.source.existsAsFile()) b = readMaterial (g.source, rate, g.maxSeconds);
        else if (g.make) g.make (b, rate);
        return inputs.emplace (key, std::move (b)).first->second;
    };
    std::map<String, AudioBuffer<float>> firstRun;
    StringArray repeat, report;
    int done = 0;
    for (auto& s : settings)
    {
        const double rate = s.rate > 0 ? s.rate : sr;
        auto cur = host.open (desc, rate, block, paced, err);
        if (cur == nullptr) { report.add (s.folder + ": could not open a fresh instance (" + err + ")"); units += secondsFor (sig, s); ++done; continue; }
        StringArray notes;
        // the setting, put on an instance (the main one; with "learns" also the new one of every material file)
        auto applySetting = [&] (AudioPluginInstance& inst, StringArray& notes)
        {
        auto* cur = &inst;
        if (s.kind == Setting::kPreset)
        {
            selectProgram (*cur, runner, s.program, pinfo.programs);
            notes.add ("preset " + String (s.program) + ": " + cur->getProgramName (s.program) + " (as the preset has it, mix included)");
        }
        else if (s.kind == Setting::kPresetFile || s.kind == Setting::kModule)
        {
            applyPresetFile (*cur, s);
            pumpMessages (60);
            if (s.kind == Setting::kModule) notes.add ("module: " + s.source + " (slot A, the other slots empty)");
            else notes.add ("preset file: " + s.source + " (as the preset has it, mix included)");
            if (s.kind == Setting::kPresetFile && s.program >= 0 && s.program < (int) filePresets.size())
                for (auto& n : filePresets[(size_t) s.program].second.notes) notes.add (n);
            notes.add ("every parameter after loading it (shown value | 0..1):");
            for (auto* prm : cur->getParameters()) notes.add ("  " + prm->getName (64) + " = " + prm->getCurrentValueAsText() + " | " + String (prm->getValue(), 5));
        }
        else
        {
            if (c.mixMode == 0) makeFullyWet (*cur, notes); else notes.add ("dry / wet as the plugin has it (asis)");
            for (auto& [pi, v] : s.set)
                if (auto* prm = paramAt (*cur, pi)) { prm->setValueNotifyingHost (v); notes.add ("set " + prm->getName (64) + " = " + prm->getCurrentValueAsText() + (s.kind == Setting::kCombo ? "" : " (driven)")); }
            if (auto* prm = paramAt (*cur, s.param))
            {
                prm->setValueNotifyingHost (s.value);
                notes.add ("set " + prm->getName (64) + " = " + prm->getCurrentValueAsText() + (s.kind == Setting::kParam ? "" : " (sweep, driven)"));
            }
            if (s.rate > 0) notes.add ("sample rate " + String (rate, 0));
        }
        };
        applySetting (*cur, notes);
        runner.silence (*cur, 0.02);                 // the values are handed over with the audio
        auto out = dir.getChildFile (s.folder);
        out.createDirectory();
        double worst = -999;
        for (auto& g : sig)
        {
            if (! wanted (g, s)) continue;
            tell (s.folder + " - " + g.file, done);
            const auto& in = input (g, rate);
            if (in.getNumSamples() == 0) continue;
            AudioBuffer<float> res;
            if (c.learns && g.source != File())
            {
                // (1.7) a learning plugin: this file in a new instance (nothing learnt from the files before), played once
                // (it listens: "learn/<file>"), the parameters / state after that kept, then played again and kept
                auto fresh = host.open (desc, rate, block, paced, err);
                if (fresh == nullptr) { report.add (s.folder + "/" + g.file + ": could not open a new instance (" + err + ")"); continue; }
                StringArray n2;
                applySetting (*fresh, n2);
                runner.silence (*fresh, 0.02);
                auto valuesOf = [] (AudioPluginInstance& p)
                {
                    std::vector<std::pair<String, String>> v;
                    for (auto* prm : p.getParameters()) v.push_back ({ prm->getName (64), prm->getCurrentValueAsText() + " | " + String (prm->getValue(), 5) });
                    return v;
                };
                const auto before = valuesOf (*fresh);
                fresh->reset();
                runner.silence (*fresh, 1.0);
                tell (s.folder + " - " + g.file + " (listening)", done);
                auto learnt = runner.run (*fresh, in, (int) (g.tail * rate));
                auto ldir = out.getChildFile ("learn"); ldir.createDirectory();
                writeWav (ldir.getChildFile (g.file), learnt, rate);
                pumpMessages (60);
                const auto after = valuesOf (*fresh);
                StringArray pv, changed;
                pv.add ("every parameter after hearing " + g.file + " once (shown value | 0..1); * = changed by the plugin itself:");
                for (size_t k = 0; k < after.size(); ++k)
                {
                    const bool moved = k < before.size() && before[k].second != after[k].second;
                    pv.add (String (moved ? "* " : "  ") + after[k].first + " = " + after[k].second);
                    if (moved) changed.add (after[k].first + ": " + before[k].second + " -> " + after[k].second);
                }
                pv.add ("");
                pv.add (String (changed.size()) + " parameters changed while it listened" + (changed.isEmpty() ? String() : ":"));
                pv.addArray (changed);
                ldir.getChildFile (g.file.upToLastOccurrenceOf (".", false, false) + " params.txt").replaceWithText (pv.joinIntoString ("\n"));
                {
                    MemoryBlock st; fresh->getStateInformation (st);
                    ldir.getChildFile (g.file.upToLastOccurrenceOf (".", false, false) + " state.bin").replaceWithData (st.getData(), st.getSize());
                }
                // (1.7.1) its panel after listening: the chain it set up (before, it only waits for the audio)
                if (c.panel)
                {
                    PanelShooter ps (*fresh);
                    if (ps.ok()) ps.shoot (ldir.getChildFile (g.file.upToLastOccurrenceOf (".", false, false) + " panel.png"));
                }
                units += g.seconds + g.tail + 2.0;
                // played again as it is now (no reset: what it learnt stays)
                runner.silence (*fresh, 1.0);
                res = runner.run (*fresh, in, (int) (g.tail * rate));
                const auto stem = g.file.upToLastOccurrenceOf (".", false, false);
                // (1.7.2) each module alone (only its "<Module> On" switch on), and all of them off - what each adds
                if (c.learnModules)
                {
                    std::vector<std::pair<AudioProcessorParameter*, float>> mods;
                    for (auto& pi : pinfo.params)
                        if (isModuleSwitch (pi))
                            if (auto* prm = paramAt (*fresh, pi.index)) mods.push_back ({ prm, prm->getValue() });
                    if (! mods.empty())
                    {
                        auto mdir = ldir.getChildFile (stem + " modules"); mdir.createDirectory();
                        StringArray mlist;
                        for (int k = -1; k < (int) mods.size(); ++k)
                        {
                            for (int j = 0; j < (int) mods.size(); ++j) mods[(size_t) j].first->setValueNotifyingHost (j == k ? 1.0f : 0.0f);
                            runner.silence (*fresh, 0.3);
                            const String name = k < 0 ? String ("all off") : mods[(size_t) k].first->getName (64).dropLastCharacters (3).trim();
                            tell (s.folder + " - " + g.file + " (" + name + " alone)", done);
                            auto mr = runner.run (*fresh, in, (int) (g.tail * rate));
                            writeWav (mdir.getChildFile (File::createLegalFileName (name) + ".wav"), mr, rate);
                            mlist.add (name + (k < 0 ? "" : String (" (after listening it was ") + (mods[(size_t) k].second > 0.5f ? "on" : "off") + ")"));
                            units += g.seconds + g.tail + 1.3;
                        }
                        for (auto& [prm, v] : mods) prm->setValueNotifyingHost (v);      // back as it learnt them
                        runner.silence (*fresh, 0.3);
                        mdir.getChildFile ("modules.txt").replaceWithText ("each file: " + g.file + " through it with only that module on (all off = every module off)\n" + mlist.joinIntoString ("\n"));
                    }
                }
                // (1.7.2) the test signals through the learnt chain (its EQ curve, compression curve ... for this voice)
                if (c.learnSignals)
                {
                    auto tdir = ldir.getChildFile (stem + " signals"); tdir.createDirectory();
                    for (auto& g2 : sig)
                    {
                        if (g2.source != File() || ! wanted (g2, s)) continue;
                        const auto& in2 = input (g2, rate);
                        if (in2.getNumSamples() == 0) continue;
                        tell (s.folder + " - " + g.file + " (learnt chain: " + g2.file + ")", done);
                        runner.silence (*fresh, 1.0);
                        auto r2 = runner.run (*fresh, in2, (int) (g2.tail * rate));
                        writeWav (tdir.getChildFile (g2.file), r2, rate);
                        units += g2.seconds + g2.tail + 1.0;
                    }
                }
                fresh->releaseResources();
                fresh.reset();
            }
            else
            {
                cur->reset();
                runner.silence (*cur, 1.0);
                res = runner.run (*cur, in, (int) (g.tail * rate));
            }
            writeWav (out.getChildFile (g.file), res, rate);
            units += g.seconds + g.tail + 1.0;
            if (s.kind == Setting::kPlain) firstRun[g.file] = res;
            if (s.kind == Setting::kAgain)
                if (auto it = firstRun.find (g.file); it != firstRun.end() && it->second.getNumSamples() == res.getNumSamples())
                {
                    double e = 0, d = 0;
                    for (int ch = 0; ch < 2; ++ch)
                        for (int i = 0; i < res.getNumSamples(); ++i)
                        {
                            const double a = it->second.getSample (ch, i), b = res.getSample (ch, i);
                            e += (a - b) * (a - b); d += a * a;
                        }
                    if (d > 1e-12)
                    {
                        const double db = 10.0 * std::log10 (e / d + 1e-30);
                        worst = jmax (worst, db);
                        repeat.add (g.file + ": " + String (db, 1) + " dB");
                    }
                }
        }
        if (s.kind == Setting::kAgain && worst > -999)
            report.add ("repeat check " + String (worst, 1) + " dB (default measured again at the end, worst signal)");
        notes.add ("latency " + String (cur->getLatencySamples()));
        if (c.learns) notes.add (String ("learns: every material file in a new instance, heard once first (learn/), then rendered")
                                 + (c.learnModules ? "; each module alone (learn/<file> modules/)" : "")
                                 + (c.learnSignals ? "; the test signals through the learnt chain (learn/<file> signals/)" : ""));
        out.getChildFile ("settings.txt").replaceWithText (notes.joinIntoString ("\n"));
        cur->releaseResources();
        ++done;
    }

    // the test signals themselves (the analysis needs the exact inputs), at each rate used
    {
        StringArray readme;
        readme.add ("Max Plugin Lab " + appVersion() + " test signals (32-bit float WAV, stereo; the plugin's output files have the same name, plus the tail).");
        for (auto& [key, buf] : inputs)
        {
            const double rate = key.upToFirstOccurrenceOf ("/", false, false).getDoubleValue();
            const auto file = key.fromFirstOccurrenceOf ("/", false, false);
            auto sdir = labDir.getChildFile ("_signals");
            if (std::abs (rate - 48000.0) > 1.0) sdir = sdir.getChildFile (String (rate, 0));
            sdir.createDirectory();
            if (! file.startsWith ("m_") && file != "voice.wav" && sdir.getChildFile (file).existsAsFile()) continue;
            writeWav (sdir.getChildFile (file), buf, rate);
        }
        for (auto& g : sig) readme.add (g.file + "  -  " + g.what + "  (tail " + String (g.tail, 0) + " s)");
        labDir.getChildFile ("_signals").getChildFile ("README.txt").replaceWithText (readme.joinIntoString ("\n"));
        StringArray mat;
        for (auto& g : sig) if (g.source != File()) mat.add (g.file + " <- " + g.source.getFullPathName() + "  (" + String (g.source.getSize()) + " bytes, " + g.source.getLastModificationTime().toISO8601 (true) + ")");
        if (! mat.isEmpty()) dir.getChildFile ("material.txt").replaceWithText (mat.joinIntoString ("\n"));
    }

    // the report: plugin.txt gets the checks; report.html for reading
    const auto took = Time::getCurrentTime() - started;
    {
        auto pt = dir.getChildFile ("plugin.txt");
        StringArray extra;
        extra.add ("");
        extra.add ("measured by Max Plugin Lab " + appVersion() + ", " + started.toString (true, true) + ", " + durationText (took.inSeconds())
                   + (paced ? ", in real time" : ", offline") + ", " + String (sr, 0) + " Hz");
        extra.add (String (done) + " settings, " + String (presetCount) + " presets, " + String (panelCount) + " panel pictures, "
                   + String (presetFiles) + " preset files from disk");
        extra.addArray (report);
        if (! repeat.isEmpty()) extra.add ("repeat check per signal: " + repeat.joinIntoString (", "));
        pt.appendText (extra.joinIntoString ("\n") + "\n");

        String h;
        h << "<!doctype html><html><head><meta charset='utf-8'><title>" << desc.name << " - Max Plugin Lab</title><style>"
          << "body{background:#121214;color:#ececef;font:13px Segoe UI,Helvetica,Arial,sans-serif;margin:24px}"
          << "h1{font-size:20px;margin:0 0 4px} .m{color:#83838c;margin-bottom:16px} table{border-collapse:collapse;width:100%}"
          << "td,th{padding:5px 8px;border-bottom:1px solid #2b2b30;text-align:left;vertical-align:top} th{color:#83838c;font-size:11px;letter-spacing:.5px}"
          << "img{max-width:220px;border-radius:4px;border:1px solid #3a3a40} .ok{color:#00c853} .bad{color:#ff3d2e}</style></head><body>"
          << "<h1>" << desc.name << "</h1><div class='m'>" << desc.manufacturerName << " &middot; " << desc.pluginFormatName << " " << desc.version
          << " &middot; " << String (sr, 0) << " Hz &middot; " << (paced ? "real time" : "offline") << " &middot; latency " << pinfo.latency
          << " &middot; " << durationText (took.inSeconds()) << "</div><p>";
        for (auto& r : report) h << r << "<br>";
        h << String (done) << " settings &middot; " << String (presetCount) << " presets &middot; " << String (panelCount) << " panel pictures &middot; "
          << String (presetFiles) << " preset files from disk</p><table><tr><th>SETTING</th><th>WHAT WAS SET</th><th>PANEL</th></tr>";
        for (auto& s : settings)
        {
            const auto f = dir.getChildFile (s.folder);
            h << "<tr><td>" << s.folder << "</td><td>" << f.getChildFile ("settings.txt").loadFileAsString().replace ("\n", "<br>") << "</td><td>";
            if (f.getChildFile ("panel.png").existsAsFile()) h << "<img src='" << s.folder << "/panel.png'>";
            h << "</td></tr>";
        }
        h << "</table></body></html>";
        dir.getChildFile ("report.html").replaceWithText (h);
    }
    String summary = String (done) + " settings, " + String (presetCount) + " presets, " + String (panelCount) + " pictures, " + durationText (took.inSeconds());
    for (auto& r : report) summary << ", " << r.upToFirstOccurrenceOf (" (", false, false);
    prog.set (1.0, desc.name + ": done", done, total, "done", summary, true);
    return 0;
}
}
