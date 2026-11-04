#pragma once
// included from Main.cpp (after Session.h, Project.h)
//==============================================================================
// Reaper project (.rpp) -> Max Studio project.
//  tracks (folders too), names, volume, pan, mute, solo, tempo / time signature, audio items,
//  every plugin with ITS SETTINGS (VST3, VST2, AU - the plugin's own state, converted from Reaper's format),
//  bypassed plugins stay bypassed, master FX, sends (pre / post fader) to bus tracks, sidechain inputs.
//  A plugin that is not installed (or not scanned yet) is still added with its settings: it loads once it is there.
namespace ReaperImport
{
    //==============================================================================
    // the .rpp text: "<NAME args" opens a block, ">" closes it, other lines belong to the open block
    struct Node
    {
        String name;
        StringArray head;                       // the tokens after the name on the opening line
        struct Entry { String line; StringArray tokens; Node* node = nullptr; };
        std::vector<Entry> entries;             // lines and child blocks in file order
        OwnedArray<Node> kids;

        Array<Node*> children (const String& n) const
        {
            Array<Node*> r;
            for (auto* k : kids) if (k->name == n) r.add (k);
            return r;
        }
        Node* child (const String& n) const { for (auto* k : kids) if (k->name == n) return k; return nullptr; }
        StringArray value (const String& key) const
        {
            for (auto& e : entries) if (e.node == nullptr && e.tokens.size() > 0 && e.tokens[0] == key) { auto t = e.tokens; t.remove (0); return t; }
            return {};
        }
        Array<StringArray> values (const String& key) const
        {
            Array<StringArray> r;
            for (auto& e : entries) if (e.node == nullptr && e.tokens.size() > 0 && e.tokens[0] == key) { auto t = e.tokens; t.remove (0); r.add (t); }
            return r;
        }
    };

    // Reaper quotes with " ' or ` (whichever the text does not contain)
    inline StringArray tokenize (const String& line)
    {
        StringArray out;
        auto p = line.getCharPointer();
        while (! p.isEmpty())
        {
            while (! p.isEmpty() && CharacterFunctions::isWhitespace (*p)) ++p;
            if (p.isEmpty()) break;
            auto c = *p;
            String tok;
            if (c == '"' || c == '\'' || c == '`')
            {
                ++p;
                while (! p.isEmpty() && *p != c) tok += *p++;
                if (! p.isEmpty()) ++p;
            }
            else
                while (! p.isEmpty() && ! CharacterFunctions::isWhitespace (*p)) tok += *p++;
            out.add (tok);
        }
        return out;
    }

    inline std::unique_ptr<Node> parse (const String& text)
    {
        auto root = std::make_unique<Node>();
        Array<Node*> stack { root.get() };
        for (auto& raw : StringArray::fromLines (text))
        {
            auto line = raw.trim();
            if (line.isEmpty()) continue;
            if (line.startsWithChar ('<'))
            {
                auto t = tokenize (line.substring (1));
                auto* n = stack.getLast()->kids.add (new Node());
                n->name = t[0];
                t.remove (0);
                n->head = t;
                stack.getLast()->entries.push_back ({ line, {}, n });
                stack.add (n);
            }
            else if (line == ">")
            {
                if (stack.size() > 1) stack.removeLast();
            }
            else
                stack.getLast()->entries.push_back ({ line, tokenize (line), nullptr });
        }
        return root;
    }

    //==============================================================================
    inline MemoryBlock fromBase64 (const String& s)
    {
        MemoryOutputStream o;
        Base64::convertFromBase64 (o, s.trim());
        return o.getMemoryBlock();
    }
    inline int32 readInt (const MemoryBlock& m, size_t at)
    {
        if (at + 4 > m.getSize()) return 0;
        return (int32) ByteOrder::littleEndianInt (static_cast<const char*> (m.getData()) + at);
    }

    // a plugin block in Reaper's form: header (id, magic, input / output pin maps, chunk size, 2 more ints), the
    // plugin's chunk, then the program name. The header can run over several lines (many pins).
    struct ReaperChunk { MemoryBlock data; bool ok = false; bool usesExtraInputs = false; };
    inline ReaperChunk readVstChunk (const Node& fx)
    {
        ReaperChunk r;
        MemoryBlock all;
        for (auto& e : fx.entries) if (e.node == nullptr) { auto b = fromBase64 (e.line); all.append (b.getData(), b.getSize()); }
        if (all.getSize() < 16 || (uint32) readInt (all, 4) != 0xfeed5eeeu) return r;
        size_t at = 8;
        auto nIn = readInt (all, at); at += 4;
        if (nIn < 0 || nIn > 256) return r;
        for (int i = 0; i < nIn; ++i, at += 8)
            if (i >= 2 && (readInt (all, at) & ~3) != 0) r.usesExtraInputs = true;     // inputs 3+ fed from channels 3+ (sidechain)
        auto nOut = readInt (all, at); at += 4;
        if (nOut < 0 || nOut > 256) return r;
        at += (size_t) nOut * 8;
        auto size = readInt (all, at); at += 4 + 8;
        if (size <= 0 || at + (size_t) size > all.getSize()) return r;
        r.data.append (static_cast<const char*> (all.getData()) + at, (size_t) size);
        r.ok = true;
        return r;
    }

    // JUCE's VST3 state: <VST3PluginState><IComponent>..</IComponent><IEditController>..</IEditController>
    inline MemoryBlock vst3State (const MemoryBlock& reaper)
    {
        MemoryBlock out;
        auto compSize = readInt (reaper, 0);
        if (compSize < 0 || (size_t) compSize + 8 > reaper.getSize()) return out;
        XmlElement x ("VST3PluginState");
        x.createNewChildElement ("IComponent")->addTextElement (MemoryBlock (static_cast<const char*> (reaper.getData()) + 8, (size_t) compSize).toBase64Encoding());
        auto at = (size_t) compSize + 8;
        auto ctrlSize = readInt (reaper, at);
        if (ctrlSize > 0 && at + 8 + (size_t) ctrlSize <= reaper.getSize())
            x.createNewChildElement ("IEditController")->addTextElement (MemoryBlock (static_cast<const char*> (reaper.getData()) + at + 8, (size_t) ctrlSize).toBase64Encoding());
        AudioProcessor::copyXmlToBinary (x, out);
        return out;
    }

    // JUCE's VST2 state: an .fxb "bank chunk" (FBCh) around the plugin's own chunk
    inline MemoryBlock vst2State (const MemoryBlock& chunk, int fxID)
    {
        MemoryOutputStream o;
        auto be = [&o] (uint32 v) { o.writeIntBigEndian ((int) v); };
        auto magic = [&o] (const char* m) { o.write (m, 4); };
        magic ("CcnK");
        be ((uint32) (4 * 5 + 128 + 4 + chunk.getSize()));              // byte size after this field
        magic ("FBCh");
        be (1); be ((uint32) fxID); be (1); be (1);                        // version, fxID, fxVersion, numPrograms
        for (int i = 0; i < 128; ++i) o.writeByte (0);                     // future
        be ((uint32) chunk.getSize());
        o.write (chunk.getData(), chunk.getSize());
        return o.getMemoryBlock();
    }

    // an Audio Unit's state is its ClassInfo property list (Reaper keeps it as XML after a small binary header)
    inline MemoryBlock auState (const Node& fx)
    {
        MemoryBlock all;
        for (auto& e : fx.entries) if (e.node == nullptr) { auto b = fromBase64 (e.line); all.append (b.getData(), b.getSize()); }
        auto* d = static_cast<const char*> (all.getData());
        auto* end = d + all.getSize();
        const char a[] = "<?xml", b[] = "</plist>";
        auto from = std::search (d, end, a, a + 5);
        auto to = std::search (from, end, b, b + 8);
        if (from == end || to == end) return {};
        return MemoryBlock (from, (size_t) (to + 8 - from));
    }

    //==============================================================================
    // finding the installed plugin
    inline int vst3Uid (const String& guid)       // JUCE's uniqueId for a VST3 class id ({XXXXXXXX...})
    {
        auto hex = guid.removeCharacters ("{}-");
        if (hex.length() != 32) return 0;
        uint32 v = 0;
        for (int i = 0; i < 4; ++i) v = v * 31 + (uint32) hex.substring (i * 8, i * 8 + 8).getHexValue64();
        return (int) v;
    }
    inline String fourCC (int64 v)
    {
        String s;
        for (int sh = 24; sh >= 0; sh -= 8) s += (juce_wchar) (((uint32) v >> sh) & 0xff);
        return s;
    }

    struct FxInfo { String kind, name, vendor, file; int uid = 0, vst3OldUid = 0; String auSub, auManu; };

    // JUCE's older VST3 id (deprecatedUid): the same hash over the 16 class-id bytes (as signed chars)
    inline int vst3OldUid (const String& guid)
    {
        auto hex = guid.removeCharacters ("{}-");
        if (hex.length() != 32) return 0;
        uint32 v = 0;
        for (int i = 0; i < 16; ++i) v = v * 31 + (uint32) (int32) (int8) hex.substring (i * 2, i * 2 + 2).getHexValue32();
        return (int) v;
    }

    // "VST3: Pro-Q 4 (FabFilter)" -> Pro-Q 4 / FabFilter
    inline FxInfo describe (const Node& fx)
    {
        FxInfo f;
        auto full = fx.head[0];
        f.kind = full.upToFirstOccurrenceOf (":", false, false).trim();
        auto rest = full.fromFirstOccurrenceOf (":", false, false).trim();
        if (rest.endsWithChar (')'))
        {
            f.vendor = rest.fromLastOccurrenceOf ("(", false, false).dropLastCharacters (1).trim();
            rest = rest.upToLastOccurrenceOf ("(", false, false).trim();
        }
        rest = rest.replace ("(x86_64)", "").replace ("(x64)", "").trim();
        f.name = rest;
        if (fx.name == "VST")
        {
            f.file = fx.head[1];
            auto id = fx.head[4];                          // 934538646{ED57...} or 1182090804<5653...>
            if (id.containsChar ('{'))
            {
                auto g = id.fromFirstOccurrenceOf ("{", false, false).upToFirstOccurrenceOf ("}", false, false);
                f.uid = vst3Uid (g);
                f.vst3OldUid = vst3OldUid (g);
            }
            else f.uid = id.upToFirstOccurrenceOf ("<", false, false).getIntValue();
        }
        else if (fx.name == "AU")
        {
            f.kind = "AU";
            f.file = fx.head[1];
            f.auSub = fourCC (fx.head[4].getLargeIntValue());
            f.auManu = fourCC (fx.head[5].getLargeIntValue());
        }
        return f;
    }

    inline std::optional<PluginDescription> findInstalled (te::Engine& engine, const FxInfo& f)
    {
        auto types = engine.getPluginManager().knownPluginList.getTypes();
        auto formatOk = [&f] (const PluginDescription& d)
        {
            auto fmt = d.pluginFormatName;
            if (f.kind == "VST3") return fmt.startsWith ("VST3");
            if (f.kind == "VST")  return fmt == "VST" || fmt == "VST (Intel)";
            if (f.kind == "AU")   return fmt == "AudioUnit" || fmt == "AU (Intel)";
            return false;
        };
        auto native = [] (const PluginDescription& d) { return ! d.pluginFormatName.contains ("(Intel)"); };
        auto pick = [&] (std::function<bool (const PluginDescription&)> match) -> std::optional<PluginDescription>
        {
            std::optional<PluginDescription> best;
            for (auto& d : types)
                if (formatOk (d) && match (d) && (! best || (native (d) && ! native (*best)))) best = d;
            return best;
        };
        if (f.uid != 0)
            if (auto d = pick ([&] (const PluginDescription& d) { return d.uniqueId == f.uid || d.deprecatedUid == f.uid; })) return d;
        if (f.kind == "AU")
            if (auto d = pick ([&] (const PluginDescription& d) { return d.fileOrIdentifier.endsWith ("," + f.auSub + "," + f.auManu); })) return d;
        auto norm = [] (String s) { return s.toLowerCase().removeCharacters (" -_.()"); };
        if (auto d = pick ([&] (const PluginDescription& d) { return norm (d.name) == norm (f.name); })) return d;
        // Waves: "Waves Harmony Stereo" in Reaper, "Harmony Stereo" in the scan (or the other way round)
        return pick ([&] (const PluginDescription& d)
        {
            auto a = norm (d.name), b = norm (f.name);
            return a.isNotEmpty() && b.isNotEmpty() && (a.endsWith (b) || b.endsWith (a)) && jmin (a.length(), b.length()) >= 4;
        });
    }

    //==============================================================================
    struct Report
    {
        int tracks = 0, folders = 0, plugins = 0, withState = 0, sends = 0, sidechains = 0, items = 0;
        StringArray missing, notes;
        String summary() const
        {
            String s;
            s << tracks << " tracks (" << folders << " folders), " << plugins << " plugins (" << withState << " with their settings), "
              << sends << " sends, " << sidechains << " sidechains, " << items << " audio items";
            if (! missing.isEmpty()) s << "\nNot installed / not scanned (added with their settings, they load once installed):\n  " << missing.joinIntoString ("\n  ");
            if (! notes.isEmpty()) s << "\n" << notes.joinIntoString ("\n");
            return s;
        }
    };

    // one plugin block -> a Max Studio plugin (its settings included); nullptr for formats we cannot host (JS, CLAP)
    inline te::Plugin::Ptr addPlugin (te::Edit& edit, te::PluginList& list, const Node& fx, bool bypassed, int index, Report& rep)
    {
        if (fx.name != "VST" && fx.name != "AU")
        {
            rep.notes.add ("Skipped " + fx.head[0] + " (" + fx.name + " plugins are Reaper's own)");
            return nullptr;
        }
        auto info = describe (fx);
        MemoryBlock state;
        if (info.kind == "VST3")      { auto c = readVstChunk (fx); if (c.ok) state = vst3State (c.data); }
        else if (info.kind == "VST")  { auto c = readVstChunk (fx); if (c.ok) state = vst2State (c.data, info.uid); }
        else if (info.kind == "AU")   state = auState (fx);

        auto desc = findInstalled (edit.engine, info);
        if (! desc)
        {
            // not in this computer's plugin list: describe it the way the Mac's scan will (so it is found there on load)
            rep.missing.addIfNotAlreadyThere (info.kind + ": " + info.name + (info.vendor.isNotEmpty() ? " (" + info.vendor + ")" : String()));
            PluginDescription d;
            d.name = info.name; d.manufacturerName = info.vendor; d.uniqueId = d.deprecatedUid = info.uid;
            d.pluginFormatName = info.kind == "AU" ? "AudioUnit" : info.kind;
            if (info.kind == "VST3")
            {
                d.fileOrIdentifier = "/Library/Audio/Plug-Ins/VST3/" + info.file;
                d.deprecatedUid = info.vst3OldUid;
            }
            else if (info.kind == "VST") d.fileOrIdentifier = "/Library/Audio/Plug-Ins/VST/" + info.file;
            else d.fileOrIdentifier = "AudioUnit:Effects/aufx," + info.auSub + "," + info.auManu;
            desc = d;
        }
        auto v = te::ExternalPlugin::create (edit.engine, *desc);
        if (state.getSize() > 0) { v.setProperty (te::IDs::state, state.toBase64Encoding(), nullptr); ++rep.withState; }
        if (fx.name == "VST" && readVstChunk (fx).usesExtraInputs) v.setProperty ("maxReaperSidechain", true, nullptr);
        if (bypassed) v.setProperty (te::IDs::enabled, false, nullptr);
        ++rep.plugins;
        return list.insertPlugin (v, index);
    }

    inline te::VolumeAndPanPlugin* faderOf (te::Track& t)
    {
        if (auto at = dynamic_cast<te::AudioTrack*> (&t)) return at->getVolumePlugin();
        if (auto ft = dynamic_cast<te::FolderTrack*> (&t)) return ft->getVolumePlugin();
        return nullptr;
    }

    // the plugins of an FXCHAIN / MASTERFXLIST, in order, before the track's fader
    inline Array<te::Plugin*> addChain (te::Edit& edit, te::Track& t, const Node* chain, Report& rep, bool master = false)
    {
        Array<te::Plugin*> added;
        if (chain == nullptr) return added;
        bool bypassNext = false;
        for (auto& e : chain->entries)
        {
            if (e.node == nullptr)
            {
                if (e.tokens[0] == "BYPASS") bypassNext = e.tokens[1].getIntValue() != 0 || e.tokens[2].getIntValue() != 0;
                continue;
            }
            auto& list = master ? edit.getMasterPluginList() : t.pluginList;
            int index = -1;
            if (! master)
                if (auto* vol = faderOf (t)) index = list.indexOf (vol);
            if (auto p = addPlugin (edit, list, *e.node, bypassNext, index, rep)) added.add (p.get());
            bypassNext = false;
        }
        return added;
    }

    inline float toDb (double gain) { return gain <= 0.0 ? -100.0f : (float) Decibels::gainToDecibels (gain, -100.0); }

    //==============================================================================
    // fills the (new, empty) edit from the .rpp file; returns what was done
    inline Report import (te::Edit& edit, const File& rpp)
    {
        Report rep;
        auto root = parse (rpp.loadFileAsString());
        auto* proj = root->child ("REAPER_PROJECT");
        if (proj == nullptr) { rep.notes.add ("Not a Reaper project"); return rep; }

        // tempo / time signature
        if (auto tp = proj->value ("TEMPO"); tp.size() >= 3)
        {
            if (auto* t0 = edit.tempoSequence.getTempo (0)) t0->setBpm (jlimit (20.0, 400.0, tp[0].getDoubleValue()));
            if (auto* s0 = edit.tempoSequence.getTimeSig (0)) { s0->numerator = jmax (1, tp[1].getIntValue()); s0->denominator = jmax (1, tp[2].getIntValue()); }
        }

        // master
        if (auto mv = proj->value ("MASTER_VOLUME"); mv.size() >= 2)
            if (auto* m = edit.getMasterVolumePlugin().get()) { m->setVolumeDb (toDb (mv[0].getDoubleValue())); m->setPan ((float) mv[1].getDoubleValue()); }
        if (auto* mfx = proj->child ("MASTERFXLIST"))
            if (auto* any = te::getAllTracks (edit).getFirst()) addChain (edit, *any, mfx, rep, true);

        // tracks, folders by ISBUS (1 = a folder starts here, 2 = the folder(s) end after this track)
        Array<te::Track*> byIndex;
        Array<te::FolderTrack*> folderStack;
        te::Track* lastAtLevel = nullptr;
        Array<te::Track*> lastInFolder;     // the last track added in each open folder
        for (auto* tn : proj->children ("TRACK"))
        {
            auto name = tn->value ("NAME")[0];
            auto isbus = tn->value ("ISBUS");
            const int busMode = isbus[0].getIntValue(), busDepth = isbus[1].getIntValue();
            te::Track* parent = folderStack.isEmpty() ? nullptr : (te::Track*) folderStack.getLast();
            te::Track* preceding = folderStack.isEmpty() ? lastAtLevel : lastInFolder.getLast();
            te::Track* made = nullptr;
            if (busMode == 1)
            {
                auto f = edit.insertNewFolderTrack (te::TrackInsertPoint (parent, preceding), nullptr, true);
                made = f.get();
                ++rep.folders;
            }
            else
            {
                auto a = edit.insertNewAudioTrack (te::TrackInsertPoint (parent, preceding), nullptr);
                made = a.get();
            }
            if (made == nullptr) { byIndex.add (nullptr); continue; }
            made->setName (name.isNotEmpty() ? name : "Track " + String (byIndex.size() + 1));
            ++rep.tracks;
            if (folderStack.isEmpty()) lastAtLevel = made; else lastInFolder.getReference (lastInFolder.size() - 1) = made;
            byIndex.add (made);

            // volume / pan / mute / solo
            auto vp = tn->value ("VOLPAN");
            auto ms = tn->value ("MUTESOLO");
            te::VolumeAndPanPlugin* vol = nullptr;
            if (auto at = dynamic_cast<te::AudioTrack*> (made)) vol = at->getVolumePlugin();
            else if (auto ft = dynamic_cast<te::FolderTrack*> (made)) vol = ft->getVolumePlugin();
            if (vol != nullptr && vp.size() >= 2) { vol->setVolumeDb (toDb (vp[0].getDoubleValue())); vol->setPan ((float) vp[1].getDoubleValue()); }
            if (ms.size() >= 2) { made->setMute (ms[0].getIntValue() != 0); made->setSolo (ms[1].getIntValue() != 0); }

            auto added = addChain (edit, *made, tn->child ("FXCHAIN"), rep);
            if (tn->value ("FX")[0] == "0")                    // the track's FX switched off in Reaper
                for (auto* p : added) p->setEnabled (false);

            // audio items
            if (auto at = dynamic_cast<te::AudioTrack*> (made))
                for (auto* it : tn->children ("ITEM"))
                {
                    auto* src = it->child ("SOURCE");
                    if (src == nullptr) continue;
                    File f;
                    auto fn = src->value ("FILE")[0];
                    if (fn.isNotEmpty()) f = File::isAbsolutePath (fn) ? File (fn) : rpp.getParentDirectory().getChildFile (fn);
                    if (! f.existsAsFile()) { if (fn.isNotEmpty()) rep.notes.add ("Audio file not found: " + fn); continue; }
                    auto pos = it->value ("POSITION")[0].getDoubleValue(), len = it->value ("LENGTH")[0].getDoubleValue();
                    auto offs = it->value ("SOFFS")[0].getDoubleValue();
                    auto c = at->insertWaveClip (it->value ("NAME")[0].isNotEmpty() ? it->value ("NAME")[0] : f.getFileNameWithoutExtension(), f,
                                                 { { te::TimePosition::fromSeconds (pos), te::TimeDuration::fromSeconds (len) }, te::TimeDuration::fromSeconds (offs) }, false);
                    if (c != nullptr)
                    {
                        if (auto iv = it->value ("VOLPAN"); iv.size() >= 4) c->setGainDB (toDb (iv[3].getDoubleValue()));
                        ++rep.items;
                    }
                }

            if (busMode == 1)
            {
                folderStack.add (dynamic_cast<te::FolderTrack*> (made));
                lastInFolder.add (nullptr);
            }
            else if (busMode == 2)
                for (int k = 0; k < -busDepth && ! folderStack.isEmpty(); ++k)
                {
                    auto* closed = folderStack.getLast();
                    folderStack.removeLast();
                    lastInFolder.removeLast();
                    if (folderStack.isEmpty()) lastAtLevel = closed; else lastInFolder.getReference (lastInFolder.size() - 1) = closed;
                }
        }

        // sends (AUXRECV on the receiving track: source index, mode, volume...): channels 3/4 = a sidechain input
        int nextBus = 0;
        auto tracksIn = proj->children ("TRACK");
        for (int ri = 0; ri < tracksIn.size(); ++ri)
        {
            auto* rcv = byIndex[ri];
            if (rcv == nullptr) continue;
            int bus = -1;
            for (auto& r : tracksIn[ri]->values ("AUXRECV"))
            {
                auto* src = byIndex[r[0].getIntValue()];
                if (src == nullptr || src == rcv) continue;
                const int mode = r[1].getIntValue();
                const double gain = r[2].getDoubleValue();
                const int dstChan = r[8].getIntValue();
                if (dstChan >= 2)
                {
                    // into a plugin's sidechain (Trackspacer, a compressor's key input...)
                    // the plugin whose inputs 3/4 Reaper fed from these channels (else the first enabled one)
                    te::Plugin* target = nullptr;
                    for (auto* p : rcv->pluginList)
                        if (target == nullptr && p->state.getProperty ("maxReaperSidechain")) target = p;
                    for (auto* p : rcv->pluginList)
                        if (target == nullptr && dynamic_cast<te::ExternalPlugin*> (p) != nullptr && p->isEnabled()) target = p;
                    for (auto* p : rcv->pluginList)
                        if (p == target)
                        {
                            p->setSidechainSourceID (src->itemID);
                            p->guessSidechainRouting();
                            ++rep.sidechains;
                            break;
                        }
                    continue;
                }
                if (bus < 0)
                {
                    if (nextBus > 31) { rep.notes.add ("More than 32 send buses: some sends were left out"); break; }
                    bus = nextBus++;
                    edit.setAuxBusName (bus, rcv->getName());          // the send shows "PARALLEL", not "Bus 3"
                    if (auto ret = dynamic_cast<te::AuxReturnPlugin*> (edit.getPluginCache().createNewPlugin (te::AuxReturnPlugin::xmlTypeName, {}).get()))
                    {
                        ret->busNumber = bus;
                        rcv->pluginList.insertPlugin (*ret, 0, nullptr);
                    }
                }
                if (auto s = dynamic_cast<te::AuxSendPlugin*> (edit.getPluginCache().createNewPlugin (te::AuxSendPlugin::xmlTypeName, {}).get()))
                {
                    s->busNumber = bus;
                    int idx = -1;                                       // post-fader (mode 0): after the fader
                    te::VolumeAndPanPlugin* v = nullptr;
                    if (auto at = dynamic_cast<te::AudioTrack*> (src)) v = at->getVolumePlugin();
                    else if (auto ft = dynamic_cast<te::FolderTrack*> (src)) v = ft->getVolumePlugin();
                    auto vi = v != nullptr ? src->pluginList.indexOf (v) : -1;
                    if (mode == 1) idx = 0;                             // pre-FX
                    else if (mode == 3) idx = vi;                       // pre-fader (after the plugins)
                    else idx = vi < 0 ? -1 : vi + 1;
                    src->pluginList.insertPlugin (*s, idx, nullptr);
                    s->setGainDb (toDb (gain));
                    ++rep.sends;
                }
            }
        }
        return rep;
    }
}
