#pragma once
// Every setting Max Studio has, in one list (see SettingsCore.h for the store and SETTINGS.md for the table).
// Only settings that really change something are here: no placeholder switches.

namespace Prefs
{
    // what the settings need from the running app (set by the main window)
    struct Ctx
    {
        std::function<te::Edit*()> edit;                                   // the open project
        std::function<std::unique_ptr<Component> (const String&)> page;   // "audio", "plugins", "theme", "controllers", "shortcuts"
        std::function<void (const String&)> status;
        std::function<File()> backupsFolder;
        std::function<void()> recolour;                                    // Track > Re-colour Tracks by Type
        std::function<void()> clearCache;                                  // waveform pictures
        std::function<void()> repaintClips;                                // after a change to how regions look
        std::function<String()> diagnostics;                               // text for a bug report
        std::function<void()> trackHeaderPanel;                            // the track header's own panel (track menu)
        std::function<String (const String&)> problems;                    // a page's problem badge ("1 !"), empty = none
        std::function<void()> lookForPlugins;                              // PluginWatch, now
        std::function<void()> testTone;                                    // plays a short tone on the output
        std::function<void()> resetLayout;                                 // panel sizes back to the start
        std::function<void (const String&)> claudeSignIn;                  // Max AI: "check" | "login" | "logout" (the answer goes to the status line)
        std::function<void()> apiKeyTest;                                  // Max AI: one tiny request with the typed key
    };
    inline Ctx& ctx() { static Ctx c; return c; }

    inline te::PanLaw panLawFor (int i)
    {
        const te::PanLaw laws[] = { te::PanLawLinear, te::PanLaw2point5dBCenter, te::PanLaw3dBCenter, te::PanLaw4point5dBCenter, te::PanLaw6dBCenter,
                                    te::PanLaw3dBCompensated, te::PanLaw4point5dBCompensated, te::PanLaw6dBCompensated };
        return laws[jlimit (0, 7, i)];
    }
    inline int middleC() { return 3 + S().getInt ("midi.middleC"); }
    inline double gridBeatsFor (int i) { const double g[] = { 0.25, 0.5, 1.0, 2.0, 4.0 }; return g[jlimit (0, 4, i)]; }
    inline int undoStepsFor (int i) { const int u[] = { 30, 100, 500, 2000 }; return u[jlimit (0, 3, i)]; }

    inline void registerCatalogue (Store& s)
    {
        using T = Type;
        auto add = [&s] (Def d) { s.add (std::move (d)); };
        auto toggle = [&] (String key, String section, String group, String label, String help, bool def)
        {
            Def d; d.key = key; d.section = section; d.group = group; d.label = label; d.help = help; d.type = T::toggle; d.def = def;
            return d;
        };
        auto choice = [&] (String key, String section, String group, String label, String help, StringArray choices, int def)
        {
            Def d; d.key = key; d.section = section; d.group = group; d.label = label; d.help = help; d.type = T::choice; d.choices = choices; d.def = def;
            return d;
        };
        auto number = [&] (String key, String section, String group, String label, String help, double def, double mn, double mx, double step, String unit)
        {
            Def d; d.key = key; d.section = section; d.group = group; d.label = label; d.help = help; d.type = T::number;
            d.def = def; d.min = mn; d.max = mx; d.step = step; d.unit = unit;
            return d;
        };
        auto action = [&] (String key, String section, String group, String label, String help, String button, std::function<void()> run)
        {
            Def d; d.key = key; d.section = section; d.group = group; d.label = label; d.help = help; d.type = T::action; d.buttonText = button; d.run = std::move (run);
            return d;
        };
        auto embed = [&] (String key, String section, String group, String label, String page, int height)
        {
            Def d; d.key = key; d.section = section; d.group = group; d.label = label; d.type = T::embed; d.height = height;
            d.make = [page] { return ctx().page ? ctx().page (page) : std::unique_ptr<Component>(); };
            return d;
        };

        //============================================================================== General
        add (choice ("startup.mode", "General", "Startup", "When Max Studio starts", "A new empty project, the project you had open last, or the Startup window (recent projects with their pictures, templates, backups)",
                     { "New empty project", "Last project", "Show the Startup window" }, 2));
        add (toggle ("project.collect", "General", "Saving", "Collect audio into the project folder",
                     "When saving, audio files used from other folders (imports, drags from Finder) are copied into the project's Audio folder and the clips use the copies - the project folder then holds everything it needs", true));
        add (toggle ("startup.splash", "General", "Startup", "Show the splash screen", "MAX STUDIO and what is loading, while Max Studio starts", true));
        add (number ("recent.count", "General", "Startup", "Recent projects to remember", "How many projects File > Open Recent lists", 12, 0, 30, 1, "projects"));
        {
            // (302) a new project's pan law: -3 dB (equal power) - a sound keeps its loudness wherever it is panned.
            // Kept in the project, so projects made before (no value of their own) go on with the app-wide law.
            auto d = choice ("new.panLaw", "General", "New projects", "Pan law", "The pan law a new project starts with (stored in it)",
                             { "0 dB", "-2.5 dB", "-3 dB", "-4.5 dB", "-6 dB", "-3 dB compensated", "-4.5 dB compensated", "-6 dB compensated" }, 2);
            d.keywords = { "pan", "law", "new project", "equal power" };
            add (d);
        }
        {
            auto d = number ("new.tempo", "General", "New projects", "Tempo", "The tempo a new project starts with", 120, 30, 300, 1, "BPM");
            d.keywords = { "bpm", "default" };
            add (d);
        }
        add (choice ("new.timeSig", "General", "New projects", "Time signature", "The time signature a new project starts with",
                     { "4/4", "3/4", "6/8", "2/4", "5/4", "7/8", "12/8" }, 0));
        add (choice ("new.key", "General", "New projects", "Key", "The key a new project starts in (the display and AI tools use it)", { "Not set", "C major", "C# major", "D major", "Eb major", "E major", "F major", "F# major", "G major", "Ab major", "A major", "Bb major", "B major", "C minor", "C# minor", "D minor", "Eb minor", "E minor", "F minor", "F# minor", "G minor", "Ab minor", "A minor", "Bb minor", "B minor" }, 0));
        {
            Def d; d.key = "projects.folder"; d.section = "General"; d.group = "New projects"; d.label = "Projects folder";
            d.help = "Where Save puts a new project first (default: Music / Max Studio / Projects)";
            d.type = T::folder; d.def = String();
            add (d);
        }
        add (choice ("lcdPosMode", "General", "Display", "Time display", "What the big display in the control bar shows", { "Bars + Time", "Bars", "Time" }, 0));
        add (toggle ("tooltips.show", "General", "Display", "Show tooltips (Quick Help)", "Short help when the pointer rests on a control (Shift+/)", true));
        {
            auto d = number ("tooltips.delay", "General", "Display", "Tooltip delay", "How long the pointer rests before the help shows", 350, 100, 2000, 50, "ms");
            d.unavailable = [&s] { return s.getBool ("tooltips.show") ? String() : String ("Tooltips are off"); };
            add (d);
        }

        //============================================================================== Mixing
        {
            auto d = choice ("mix.panLaw", "Mixing", "Panning", "Pan law",
                             "Level of a centred sound against hard left / right",
                             { "0 dB", "-2.5 dB", "-3 dB", "-4.5 dB", "-6 dB", "-3 dB compensated", "-4.5 dB compensated", "-6 dB compensated" }, 0);
            d.scope = Scope::project;
            d.keywords = { "pan", "law", "equal power", "balance", "centre", "center" };
            d.apply = [] (const var& v) { te::setDefaultPanLaw (panLawFor ((int) v)); };
            d.warning = [] (const var& v)
            {
                switch ((int) v)
                {
                    case 0: return String ("i: Balance: centre and sides at full level; panning only turns the far side down");
                    case 2: return String ("i: Equal power: same loudness anywhere (the usual studio choice)");
                    case 4: return String ("i: Linear: mono-compatible, centre 6 dB down");
                    case 5: case 6: case 7: return String ("i: Mono tracks: centre at full level, a hard pan louder by the law's amount (stereo tracks use balance)");
                    default: return String();
                }
            };
            add (d);
        }
        {
            // (2026-12-26, sound-6) the engine reads the project's own value; "off" is what every project made before has
            auto d = toggle ("mix.busLaw", "Mixing", "Panning", "Buses at full level",
                             "Buses and tracks that other tracks play into are stereo: 0 dB in the middle, whatever the pan law. "
                             "On in new projects. Off in projects made before: there the pan law turns them down (3 dB with -3 dB); on makes them that much louder", false);
            d.scope = Scope::project;
            d.keywords = { "bus", "pan", "law", "send", "aux", "level" };
            add (d);
        }
        {
            auto d = choice ("mix.sendTap", "Mixing", "Sends", "New send taps", "Where a new send takes the signal from",
                             { "Post-fader", "Pre-fader", "Pre-FX (dry)" }, 0);
            d.keywords = { "send", "aux", "bus", "pre", "post", "fader", "tap" };
            add (d);
        }
        {
            auto d = choice ("mix.sendLevel", "Mixing", "Sends", "New send level", "The level a new send starts at",
                             { "0 dB", "-6 dB", "-12 dB", "Off (-inf)" }, 0);
            d.keywords = { "send", "aux", "bus", "level" };
            add (d);
        }
        {
            auto d = choice ("loud.target", "Mixing", "Loudness", "Loudness target", "The goal shown on the master's loudness meter",
                             { "-14 LUFS Streaming", "-16 LUFS Apple Music", "-9 LUFS CD / loud", "-8 LUFS Club", "-23 LUFS Broadcast" }, 0);
            d.keywords = { "lufs", "master", "meter" };
            add (d);
        }
        {
            auto d = choice ("meter.peakHold", "Mixing", "Meters", "Peak hold", "How long the peak line stays before it falls",
                             { "Off", "1 s", "1.5 s", "3 s", "Until clicked" }, 2);
            d.apply = [] (const var& v) { MeterPrefs::holdIndex = (int) v; };
            add (d);
        }
        {
            auto d = toggle ("meter.preFader", "Mixing", "Meters", "Track meters before the fader",
                             "Each track's meter shows what goes into its fader, not what comes out (the master is not changed)", false);
            d.keywords = { "meter", "pre", "post", "fader", "metering" };
            add (d);
        }
        {
            auto d = choice ("meter.fallTracks", "Mixing", "Meters", "Meter fall-off: tracks", "How fast the track level bars come down", MeterPrefs::fallChoices(), 5);
            d.keywords = { "meter", "decay", "release", "return", "ballistics" };
            d.apply = [] (const var& v) { MeterPrefs::trackFall = (int) v; };
            add (d);
        }
        {
            auto d = choice ("meter.fallMaster", "Mixing", "Meters", "Meter fall-off: master", "How fast the master level bars come down", MeterPrefs::fallChoices(), 1);
            d.keywords = { "meter", "decay", "release", "return", "ballistics", "iec" };
            d.apply = [] (const var& v) { MeterPrefs::masterFall = (int) v; };
            add (d);
        }

        //============================================================================== Editing
        {
            // (302) after a Touch pass the line glides back to what was there (one DAW measured 100 ms, the other 200 ms)
            auto d = number ("auto.touchReturn", "Editing", "Automation", "Touch return time", "How fast the line glides back after you let go in Touch", 150, 0, 2000, 10, "ms");
            d.keywords = { "automation", "touch", "latch", "glide", "return" };
            d.apply = [] (const var& v)
            {
                if (auto* e = ctx().edit ? ctx().edit() : nullptr)
                    te::AutomationRecordManager::setGlideSeconds (e->engine, te::TimeDuration::fromSeconds (jmax (0.0, (double) v) / 1000.0));
            };
            add (d);
        }
        // (2026-11-27) Audio to MIDI: what is fixed in the notes after the conversion (maxdsp/NoteClean.h)
        add (toggle ("a2m.clean", "Editing", "Audio to MIDI", "Clean up the notes after converting", "Joins a note the tracker dropped for a moment, fixes octave slips, removes clicks and quiet harmonics found as notes", true));
        add (number ("a2m.minLenMs", "Editing", "Audio to MIDI", "Shortest note kept", "Shorter notes are dropped as clicks or noise", 60, 0, 300, 10, "ms"));
        add (toggle ("a2m.snapKey", "Editing", "Audio to MIDI", "Move notes outside the project's key into it", "Uses the project key (set it in the top bar or ask Max AI). Off keeps chromatic notes as they were played", false));
        add (choice ("a2m.quantize", "Editing", "Audio to MIDI", "Pull note starts to the grid", "Full strength; after converting you can still quantize in the piano roll",
                     { "Off", "1/4", "1/8", "1/16", "1/32" }, 0));
        add (toggle ("edit.autoFades", "Editing", "Clips", "Short fades on new audio clips", "Fades on the edges of new / cut audio clips, so they never click", true));
        {
            auto d = number ("edit.fadeMs", "Editing", "Clips", "Short fade length", "The fade in / out those clips get", 5, 1, 50, 1, "ms");
            d.unavailable = [&s] { return s.getBool ("edit.autoFades") ? String() : String ("Short fades are off"); };
            add (d);
        }
        add (choice ("edit.dblClickAudio", "Editing", "Clips", "Double-click on an audio clip opens", "Melodyne clips always open Melodyne",
                     { "Audio editor", "Clip properties" }, 0));
        add (toggle ("edit.araLinkCopies", "Editing", "Clips", "Melodyne copies stay linked", "A copied Melodyne clip shares its edits with the original: change one, both change (Item > Unlink Melodyne Copy separates one)", true));
        add (toggle ("smartTool", "Editing", "Tools", "Smart Tool", "The place on a clip picks the job: fades, trim, select, move", true));
        add (toggle ("flexView", "Editing", "Tools", "Word Stretch (Cmd+F)", "Click a word on the waveform and drag it onto the beat", false));
        add (toggle ("flex.anchors", "Editing", "Tools", "Word Stretch: also hold the neighbouring words",
                     "Off: one marker per click. On: the words more than one grid step away (at least a beat) stay exactly in place", false));
        add (choice ("rippleMode", "Editing", "Tools", "Ripple edit", "Deleting closes the gap (Option+P cycles)", { "Off", "Per track", "All tracks" }, 0));
        add (toggle ("edit.snap", "Editing", "Grid", "Snap to grid", "Acts at once, and is what Max Studio starts with", true));
        add (choice ("edit.grid", "Editing", "Grid", "Grid size", "Acts at once, and is what Max Studio starts with", { "1/16", "1/8", "1/4", "1/2", "1 bar" }, 2));
        add (choice ("view.wheel", "Editing", "Grid", "Mouse wheel", "Zoom: the plain wheel zooms at the mouse, Cmd + wheel scrolls", { "Scroll", "Zoom" }, 0));
        {
            auto d = toggle ("ui.glass", "Appearance", "Windows", "Glass pop-up windows", "Stem Splitter windows, menus, tooltips and alerts are see-through and blur what is behind them; off: solid. Mac only; applies to windows opened after the change", true);
            d.apply = [] (const var& v) { Glass::set ((bool) v); };
            add (d);
        }
        { auto d = number ("ui.textSize", "Appearance", "Text", "Text size", "Every text in Max Studio, from 85 to 140 %", 107, 85, 140, 1, "%"); d.restart = true; add (d); }
        add (toggle ("th.onoff", "Appearance", "Track Header", "On / Off button", "A power button: an off track does no work at all", false));
        add (toggle ("th.mute", "Appearance", "Track Header", "Mute button", "", true));
        add (toggle ("th.solo", "Appearance", "Track Header", "Solo button", "", true));
        add (toggle ("th.phase", "Appearance", "Track Header", "Phase button", "Polarity (phase) invert from the track header", true));
        add (toggle ("th.freeze", "Appearance", "Track Header", "Freeze button", "Render the track to audio from its header", false));
        add (toggle ("th.record", "Appearance", "Track Header", "Record button", "", true));
        add (toggle ("th.input", "Appearance", "Track Header", "Input Monitoring button", "Hear the input while not recording", false));
        add (toggle ("th.automation", "Appearance", "Track Header", "Automation button", "", true));
        add (toggle ("th.volume", "Appearance", "Track Header", "Volume", "", true));
        add (toggle ("th.pan", "Appearance", "Track Header", "Pan", "", true));
        add (toggle ("th.numbers", "Appearance", "Track Header", "Track numbers", "", true));
        add (toggle ("th.colourBar", "Appearance", "Track Header", "Colour column", "A wide column in the track's colour; off: a thin colour edge", false));
        add (toggle ("th.icons", "Appearance", "Track Header", "Track icons", "They grow with the track height", true));
        add (toggle ("th.instrument", "Appearance", "Track Header", "Instrument name", "", true));
        add (number ("track.height", "Editing", "Tracks", "Track height", "Height of a track that was not resized by hand", 62, 28, 220, 2, "px"));
        add (toggle ("defaultEqOnNewTracks", "Editing", "Tracks", "Channel EQ on every new track", "Flat, so it costs nothing until you use it. Which EQ: View > More options > Channel EQ", true));
        add (choice ("mix.newTrackDb", "Mixing", "New tracks", "Fader of a new track", "Where the fader of a track you add starts", { "0 dB", "-6 dB", "-10 dB" }, 0));
        add (number ("mix.doublePan", "Mixing", "New tracks", "Pan of a new double", "Track menu > Next Double: the doubles go left and right by turns. 0: centre", 50, 0, 100, 5, "%"));
        add (toggle ("mix.soloExclusive", "Mixing", "Panning", "Exclusive solo", "Soloing a track un-solos the others (Cmd+click on Solo still adds)", false));
        add (toggle ("clips.layer", "Editing", "Tracks", "Overlapping clips: layer them",
                     "On: a clip can sit over another on the same track and both play (the track shows them in rows, W mutes one); off: a clip put over another cuts the part under it",
                     true));
        add (choice ("dropMulti", "Editing", "Tracks", "Several files dropped at once", "Where they go on the timeline",
                     { "Separate tracks", "One after another", "Takes on one track" }, 0));
        {
            auto d = choice ("undo.steps", "Editing", "Undo", "Undo steps kept", "Older steps are forgotten (the project is not affected)", { "30", "100", "500", "2000" }, 1);
            d.apply = [] (const var& v)
            {
                if (ctx().edit) if (auto* e = ctx().edit()) e->getUndoManager().setMaxNumberOfStoredUnits (0, undoStepsFor ((int) v));
            };
            d.warning = [] (const var& v) { return (int) v == 3 ? String ("Uses more memory on long sessions") : String(); };
            add (d);
        }

        //============================================================================== Recording
        {
            auto d = choice ("metronome.when", "Recording", "Metronome", "Metronome plays", "When the click is on",
                             { "Playback + recording", "Recording only" }, 0);
            d.apply = [] (const var& v) { if (ctx().edit) if (auto* e = ctx().edit()) e->clickTrackRecordingOnly = (int) v == 1; };
            add (d);
        }
        {
            auto d = number ("metronome.volume", "Recording", "Metronome", "Click volume for new projects", "Each project keeps its own (right-click the metronome button)", 100, 20, 100, 5, "%");
            add (d);
        }
        add (toggle ("metronome.accent", "Recording", "Metronome", "Accent the first beat in new projects", "A higher click on every bar's downbeat", true));
        add (choice ("countIn.length", "Recording", "Count-in", "Count-in length", "When count-in is switched on (right-click Record)", { "1 bar", "2 bars", "1 beat", "2 beats" }, 0));
        add (choice ("rec.preRoll", "Recording", "Count-in", "Pre-roll for new projects", "Play starts this much before the playhead when recording (Record > Pre-roll changes it per project)",
                     { "Off", "1 bar", "2 bars", "4 bars" }, 0));
        add (toggle ("rec.muteUnder", "Recording", "Takes", "A new take mutes the old one under it",
                     "Audio: the old take is silent where the new one runs, and stays muted there (W brings it back). With \"Overlapping clips: layer them\" off it is cut away instead",
                     true));
        add (choice ("rec.midiOver", "Recording", "MIDI", "MIDI in a cycle or over a clip", "Merge: every pass goes into the same clip. New take: each pass of a cycle is a take (Piano Roll > Notes > Takes), over a clip a clip of its own. Replace: the last pass takes the place of what was there",
                     { "Merge", "New take", "Replace" }, 0));
        {
            auto d = choice ("rec.bits", "Recording", "Recording files", "Bit depth of recorded audio", "24-bit is plenty; 32-bit float can not clip in the file", { "16-bit", "24-bit", "32-bit float" }, 1);
            add (d);
        }

        //============================================================================== Playback
        // Play starts from... (the same four switches as right-clicking the Play button; the first that applies wins)
        add (toggle ("playFrom.marquee", "Playback", "Play starts from", "The marquee selection", "When a part is marked with the marquee tool", false));
        add (toggle ("playFrom.cycle", "Playback", "Play starts from", "The cycle start", "When the cycle is on", false));
        add (toggle ("playFrom.region", "Playback", "Play starts from", "The selected region", "When a region is selected", false));
        add (toggle ("playFrom.lastLocate", "Playback", "Play starts from", "Where you last put the playhead", "Otherwise: where the playhead is now", true));
        add (toggle ("returnOnStop", "Playback", "Stop", "Return to start position on stop", "Stop sends the playhead back to where play started", true));
        add (toggle ("playback.stopAtEnd", "Playback", "Stop", "Stop at the end of the project", "After the last region (not while cycling or recording)", false));
        add (toggle ("view.follow", "Playback", "Playhead", "Follow the playhead", "The view scrolls along while playing (F toggles)", true));
        // ("Follow style" was never read by the arrange: Scroll in Play below is the smooth way)
        add (toggle ("edit.clickLocates", "Playback", "Playhead", "Clicking in the arrange moves the playhead", "Off: a click selects; the playhead moves from the ruler or by dragging it", false));
        add (toggle ("edit.pasteMoves", "Playback", "Playhead", "Pasting clips moves the playhead to their end", "While stopped, so pasting again puts the next copy after the last one", true));
        add (toggle ("playback.scrub", "Playback", "Playhead", "Hear the audio while dragging the playhead", "Scrubbing: drag the playhead or the ruler while stopped", false));

        //============================================================================== Audio
        add (embed ("audio.device", "Audio", "Device", "Audio device, sample rate and buffer", "audio", 410));
        add (action ("audio.testTone", "Audio", "Device", "Test tone", "One second of 1 kHz at -18 dBFS on the output: is the right device playing?",
                     "Play", [] { if (ctx().testTone) ctx().testTone(); }));
        add (number ("mix.dimDb", "Audio", "Device", "DIM lowers the master by", "The master panel's DIM button", 20, 6, 40, 1, "dB"));
        {
            auto d = choice ("lowLatencyMs", "Audio", "Low Latency", "Low Latency bypasses plug-ins that delay more than",
                             "The Low Latency button in the control bar", { "1 ms", "3 ms", "5 ms", "10 ms", "20 ms" }, 1);
            add (d);
        }

        //============================================================================== Audio files
        add (toggle ("followOnDrop", "Audio files", "Dropping files", "Loops follow the project tempo and key", "One-shots stay as they are", true));
        add (toggle ("followChordsOnDrop", "Audio files", "Dropping files", "...and the chord track", "A loop is cut at the chord changes and follows them", true));
        add (toggle ("ai.nameOnDrop", "Audio files", "Dropping files", "AI names, icons and colours new tracks", "From the sound of a file dropped on empty space", true));
        add (toggle ("render.intoProject", "Audio files", "Render", "Render into the project's folder", "Files go to the Renders folder beside the project file; off: to the folder below. The Render window can change it too", false));      // (2026-12-26, render-settings-18)
        {
            Def d; d.key = "render.folder"; d.section = "Audio files"; d.group = "Render"; d.label = "Render folder";
            d.help = "Where Render saves files (empty: Music / Max Studio / Renders)"; d.type = T::folder; d.def = String();
            d.unavailable = [&s] { return s.getBool ("render.intoProject") ? String ("Renders go into the project's folder") : String(); };
            add (d);
        }
        {
            Def d; d.key = "render.pattern"; d.section = "Audio files"; d.group = "Render"; d.label = "File name";
            d.help = "Tokens: $project $part $region $track $date $bpm $key"; d.type = T::text; d.def = String ("$project $part $region");
            add (d);
        }
        add (choice ("render.bits", "Audio files", "Render", "Bit depth", "WAV / AIFF renders", { "16-bit", "24-bit", "32-bit float" }, 1));
        add (choice ("render.rate", "Audio files", "Render", "Sample rate", "Of rendered files", { "Project / device", "44.1 kHz", "48 kHz", "88.2 kHz", "96 kHz" }, 0));
        add (toggle ("render.dither", "Audio files", "Render", "Dither 16-bit renders", "Adds a tiny noise that hides the quantising distortion", true));
        add (choice ("render.level", "Audio files", "Render", "Normalise", "Level of rendered files",
                     { "Off", "Peak -0.1 dB", "Peak -1 dB", "-14 LUFS", "-16 LUFS", "-9 LUFS", "-23 LUFS" }, 0));
        add (choice ("render.tail", "Audio files", "Render", "Tail", "Extra time after the end for reverb / delay tails", { "None", "1 s", "2 s", "4 s", "8 s" }, 0));
        add (toggle ("render.reveal", "Audio files", "Render", "Show in Finder when done", "Opens the folder of the rendered file", true));
        add (toggle ("render.saveFirst", "Audio files", "Render", "Save the project before rendering", "So the render always matches a saved version", false));
        add (choice ("stretch.default", "Audio files", "Time stretch", "Stretch algorithm", "For new stretching on instruments and mixes",
                     { "Polyphonic", "Polyphonic light", "Beats" }, 0));
        add (toggle ("stretch.voiceSoloist", "Audio files", "Time stretch", "Voices use Soloist", "Vocal tracks get the monophonic voice algorithm (no phasiness)", true));
        add (action ("media.clearCache", "Audio files", "Waveforms", "Waveform cache", "Pictures of waveforms are made again when needed",
                     "Clear", [] { if (ctx().clearCache) ctx().clearCache(); }));

        //============================================================================== Plugins
        add (toggle ("bridge.enabled", "Plugins", "Intel plugins", "Run Intel-only plug-ins (Max Bridge)", "In their own Rosetta process, so they load on Apple Silicon", true));
        add (action ("bridge.unblock", "Plugins", "Intel plugins", "Blocked plug-ins", "Plug-ins that crashed while being scanned are skipped",
                     "Allow all again", [] { File (Settings::appDataDir().getChildFile ("bridge-blacklist.txt")).deleteFile(); if (ctx().status) ctx().status ("Blocked plug-ins will be scanned again"); }));
        add (choice ("quickFxSort", "Plugins", "Quick FX", "Quick FX order", "How the Quick FX window lists plug-ins", { "By type", "A-Z", "My order" }, 0));
        add (toggle ("plugins.onTop", "Plugins", "Plugin windows", "Plug-in windows stay on top", "While Max Studio is in front; off: they can go behind the main window", true));
        add (toggle ("plugins.openOnAdd", "Plugins", "Plugin windows", "Open a plug-in's window when it is added", "Off: it goes into the slot quietly (double-click the slot to open it)", true));
        add (choice ("plugins.prefer", "Plugins", "Plugin list", "A plug-in installed as both AU and VST3", "Which one the plug-in lists show",
                     { "Show both", "Only VST3", "Only AU" }, 0));
        add (embed ("plugins.list", "Plugins", "Plugin list", "Installed plug-ins (scan, remove, sort)", "plugins", 380));

        //============================================================================== Appearance
        {
            // (the choice index is the theme mode: 0 match system, 1 dark, 2 Studio Grey)
            auto d = choice ("theme2", "Appearance", "Theme", "Theme", "Match system: macOS Light = Studio Grey, Dark = Dark (Option+Cmd+T)",
                             { "Match system", "Dark", "Studio Grey" }, 1);
            d.apply = [] (const var& v) { if (SystemStats::getEnvironmentVariable ("MAXSTUDIO_THEME", {}).isEmpty() && ThemeManager::get().getMode() != (ThemeManager::Mode) (int) v) ThemeManager::get().setMode ((ThemeManager::Mode) jlimit (0, 2, (int) v)); };
            add (d);
        }
        { auto d = toggle ("ui.fastDraw", "Appearance", "Theme", "Draw only what changed", "The playhead and the meters do not make the whole window be drawn again. Off: the older way (or hold Option at the start)", true); d.restart = true; add (d); }
        {
            auto d = choice ("ui.scale", "Appearance", "Theme", "Interface size", "Makes everything bigger or smaller", { "90%", "100%", "110%", "125%", "150%" }, 1);
            d.apply = [] (const var& v)
            {
                const float sc[] = { 0.9f, 1.0f, 1.1f, 1.25f, 1.5f };
                Desktop::getInstance().setGlobalScaleFactor (sc[jlimit (0, 4, (int) v)]);
            };
            add (d);
        }
        add (embed ("ui.preview", "Appearance", "Theme", "Preview", "preview", 168));
        {
            auto d = choice ("clips.waveStyle", "Appearance", "Waveforms", "Waveform look",
                             "Light: the region in the track colour, the waveform a light tint of it. Dark: a bright region, the waveform near-black",
                             { "Light on the track colour", "Dark on a bright region" }, 0);
            d.keywords = { "waveform", "region", "clip", "black", "dark", "light" };
            d.apply = [] (const var&) { if (ctx().repaintClips) ctx().repaintClips(); };
            add (d);
        }
        {
            auto d = choice ("clips.waveDraw", "Appearance", "Waveforms", "Waveform drawing",
                             "Smooth: one soft-edged outline, thin lines stay whole. Sharp: whole pixels, every column on its own",
                             { "Smooth", "Sharp" }, 0);
            d.keywords = { "waveform", "smooth", "sharp", "pixel", "outline", "clip" };
            d.apply = [] (const var&) { if (ctx().repaintClips) ctx().repaintClips(); };
            add (d);
        }
        {
            auto d = choice ("colour.newTrack", "Appearance", "Track colours", "New track colour",
                             "Calm: two colours for the whole song. By type: instruments green, drums red, vocals pink ... Old projects: Track > Re-colour Tracks by Type", { "By type", "Cycle palette", "Single colour", "None", "Calm: instruments green, audio blue" }, 4);
            d.keywords = { "colour", "color", "rainbow", "import", "palette" };
            add (d);
        }
        {
            auto d = choice ("colour.single", "Appearance", "Track colours", "Single colour", "Every new track gets this one", TrackPalette::names(), 7);
            d.unavailable = [&s] { return s.getInt ("colour.newTrack") == 2 ? String() : String ("Only with New track colour: Single colour"); };
            add (d);
        }
        add (choice ("colour.preset", "Appearance", "Track colours", "Palette", "The 16 colours tracks are given", { "Max Deep", "Classic", "Muted", "Mono", "Studio" }, 4));
        add (embed ("colour.palette", "Appearance", "Track colours", "Palette colours (click one to change it)", "palette", 112));
        add (action ("colour.recolour", "Appearance", "Track colours", "Re-colour this project's tracks by type", "Undo puts the old colours back",
                     "Re-colour", [] { if (ctx().recolour) ctx().recolour(); }));
        add (toggle ("animateWindows", "Appearance", "Windows", "Windows fade in", "Off: windows and dialogs appear at once (snappiest)", false));
        add (toggle ("ui.slidePanels", "Appearance", "Windows", "Slide panels in", "Mixer, browser, editors slide in instead of appearing at once", false));
        add (toggle ("masterVisible", "Appearance", "Windows", "Show the master channel (F4)", "Hide it e.g. while its analyser is on another device", true));
        add (action ("ui.resetLayout", "Appearance", "Windows", "Panel sizes", "The inspector, master, library and editor sizes back to where they started",
                     "Reset", [] { if (ctx().resetLayout) ctx().resetLayout(); }));

        //============================================================================== Backups
        add (number ("backupMinutes", "Backups", "Automatic backups", "Back up every", "A copy of the project is kept in its Backups folder", 5, 1, 60, 1, "min"));
        add (action ("backups.open", "Backups", "Automatic backups", "Backups folder", "Unsaved projects: Music / Max Studio / Unsaved Backups",
                     String (juce::CharPointer_UTF8 ("Show in Finder")), [] { if (ctx().backupsFolder) ctx().backupsFolder().revealToUser(); }));
        add (number ("backups.keep", "Backups", "Automatic backups", "Backups kept per project", "Older ones are deleted", 50, 1, 500, 1, "copies"));

        //============================================================================== Controllers
        add (embed ("controllers", "Controllers", "Control surfaces and MIDI", "Komplete Kontrol, FaderPort, MIDI Learn, MIDI monitor", "controllers", 660));
        add (embed ("midi.inputs", "Controllers", "MIDI inputs", "MIDI keyboards and controllers (switch one off to ignore it)", "midiInputs", 150));
        add (embed ("shortcuts", "Controllers", "Keyboard shortcuts", "Every command and its keys (click a key to change it)", "shortcuts", 460));

        //============================================================================== Performance
        {
            auto d = toggle ("perf.readAhead", "Performance", "Audio engine", "Read stretched audio ahead", "A media buffer: less work on the audio thread", true);
            d.restart = true;
            add (d);
        }
        {
            add (toggle ("perf.sleepIdle", "Performance", "Audio engine", "Idle tracks sleep (save CPU)",
                         "A track with no clips, no input and no send coming in leaves the audio engine until it gets one", true));
        }
        {
            auto d = toggle ("perf.stopRest", "Performance", "Audio engine", "Rest plug-ins while stopped (save CPU)",
                             "Stopped, an effect that gets only silence and has gone quiet is not run; it runs again with the first sound or Play (nothing is rebuilt, Play is instant)", true);
            d.apply = [] (const var& v) { te::PluginSilenceGate::enabled = (bool) v; };
            add (d);
        }
        {
            auto d = number ("perf.stopRestAfter", "Performance", "Audio engine", "Rest after", "How long an effect must be quiet (its tail rung out) before it rests", 2, 0, 30, 0.5, "s");
            d.unavailable = [&s] { return s.getBool ("perf.stopRest") ? String() : String ("Resting is off"); };
            d.apply = [] (const var& v) { te::PluginSilenceGate::holdSeconds = jmax (0.0, (double) v); };
            add (d);
        }
        {
            auto d = toggle ("perf.dropBypassed", "Performance", "Audio engine", "Bypassed plug-ins use no CPU", "They leave the audio graph (switching bypass can click once)", false);
            d.restart = true;
            add (d);
        }
        add (toggle ("perf.clipCache", "Performance", "Drawing", "Cache clip pictures", "Clips are drawn once and reused while scrolling", true));
        { auto d = toggle ("perf.neuralEngine", "Performance", "AI", "Use the Neural Engine", "Stem Splitter and chord detection run on the Apple Neural Engine + GPU (off: the CPU)", true); d.restart = true; add (d); }
        {
            StringArray cores { "Automatic (" + String (jlimit (1, 4, SystemStats::getNumCpus())) + ")" };
            for (int i = 1; i <= SystemStats::getNumCpus(); ++i) cores.add (i == SystemStats::getNumCpus() ? "All (" + String (i) + ")" : String (i));
            auto d = choice ("perf.cpus", "Performance", "Audio engine", "Audio threads", "Cores the audio engine may use. Automatic uses up to 4 fast ones (more cores can mean more dropouts, not fewer)", cores, 0);
            d.restart = true;
            add (d);
        }
        add (embed ("perf.latency", "Performance", "Latency", "Latency now", "latency", 70));

        //============================================================================== Advanced
        add (action ("adv.log", "Advanced", "Diagnostics", "Logs and crash reports", "bridge.log, render.log, crash-*.txt",
                     String (juce::CharPointer_UTF8 ("Show in Finder")), [] { Settings::appDataDir().revealToUser(); }));
        add (action ("adv.copyDiag", "Advanced", "Diagnostics", "Copy diagnostics", "System, audio device, plug-in count and settings (no personal paths), for a bug report",
                     "Copy", [] { if (ctx().diagnostics) { SystemClipboard::copyTextToClipboard (ctx().diagnostics()); if (ctx().status) ctx().status ("Diagnostics copied"); } }));
        add (action ("adv.export", "Advanced", "Settings file", "Export settings", "Every setting, the keyboard shortcuts, your Quick Actions and track colours in a file (to move to another Mac). Not in it: the Claude API key",
                     String (juce::CharPointer_UTF8 ("Export\xe2\x80\xa6")), []
                     {
                         static std::unique_ptr<FileChooser> fc;
                         fc = std::make_unique<FileChooser> ("Export settings", File::getSpecialLocation (File::userDesktopDirectory).getChildFile ("Max Studio settings.json"), "*.json");
                         fc->launchAsync (FileBrowserComponent::saveMode | FileBrowserComponent::warnAboutOverwriting, [] (const FileChooser& c)
                         {
                             if (c.getResult() != File()) { const bool ok = Store::get().exportTo (c.getResult()); if (ctx().status) ctx().status (ok ? String ("Settings exported") : "The settings could not be written to " + c.getResult().getFullPathName()); }       // (2026-12-26, main-31)
                         });
                     }));
        add (action ("adv.import", "Advanced", "Settings file", "Import settings", "A backup of the current settings is made first",
                     String (juce::CharPointer_UTF8 ("Import\xe2\x80\xa6")), []
                     {
                         static std::unique_ptr<FileChooser> fc;
                         fc = std::make_unique<FileChooser> ("Import settings", File::getSpecialLocation (File::userDesktopDirectory), "*.json");
                         fc->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles, [] (const FileChooser& c)
                         {
                             if (c.getResult().existsAsFile())
                             {
                                 auto n = Store::get().importFrom (c.getResult());
                                 if (ctx().status) ctx().status (String (n) + " settings imported");
                             }
                         });
                     }));
        add (action ("adv.saveDefaults", "Advanced", "Settings file", "Use this project's settings for new projects",
                     "A new project starts with this project's pan law; projects made before stay as they are", "Save as default", []
                     {
                         Store::get().saveProjectAsDefaults();
                         if (ctx().status) ctx().status ("This project's settings are now the defaults");
                     }));
        add (action ("adv.resetAll", "Advanced", "Settings file", "Reset all settings", "Every setting back to its default (a backup is made first)",
                     String (juce::CharPointer_UTF8 ("Reset all\xe2\x80\xa6")), []
                     {
                         AlertWindow::showOkCancelBox (MessageBoxIconType::WarningIcon, "Reset all settings?",
                                                       "Every setting goes back to its default. A backup of the current settings is saved first.",
                                                       "Reset all", "Cancel", nullptr,
                                                       ModalCallbackFunction::create ([] (int r)
                                                       {
                                                           if (r == 0) return;
                                                           Store::get().backupFile ("before-reset");
                                                           Store::get().resetAll();
                                                           if (ctx().status) ctx().status ("All settings are back to their defaults");
                                                       }));
                     }));
        add (toggle ("prefs.showHidden", "Advanced", "Settings file", "Show hidden / experimental settings", "Settings that are still being tried out", false));

        //============================================================================== settings that lived only in a window / menu
        add (toggle ("view.scrollInPlay", "Playback & Playhead", "Playhead", "Scroll in Play",
                     "While playing, the playhead stays in the middle and the song glides under it. Scrolled away, the view waits until the playhead is back in it", false));
        add (toggle ("prGhost", "Editing", "Piano roll", "Ghost notes", "The notes of the other MIDI clips, greyed, to play along with", true));
        add (toggle ("prVelColours", "Editing", "Piano roll", "Colour notes by velocity", "Quiet notes blue, loud ones red; off: the track's colour, a quiet note darker", false));
        add (toggle ("pr.bar", "Editing", "Piano roll", "Bar over the chosen notes", "-12, -1, +1, +12, length and velocity right above the notes you choose", true));
        add (toggle ("prScaleLock", "Editing", "Piano roll", "Scale lock", "New and moved notes always land on the project key's scale", false));
        add (toggle ("browserAuto", "Files & Render", "Library", "Preview files when they are clicked", "The Library plays a sound as soon as it is selected", true));
        add (toggle ("browserLoop", "Files & Render", "Library", "Loop the preview", "The Library's preview repeats until it is stopped", false));
        { auto d = choice ("stems.quality", "Audio & Performance", "Stem Splitter", "Quality", "Fast: one model, 25 % overlap. Balanced: the same model, 50 % overlap. Best: a fine-tuned model per part, 50 % overlap (slowest). The Stem Splitter window can change it each time", { "Fast", "Balanced", "Best" }, 1); add (d); }
        add (toggle ("stems.instrumental", "Audio & Performance", "Stem Splitter", "Also make an instrumental", "Everything but the vocal, as one more stem", false));
        add (toggle ("maxcomp.classic", "Appearance", "Plugin windows", "Max Comp: the classic hardware look", "Off: the new look (colour by character)", false));
        add (toggle ("kk.on", "MIDI & Controllers", "Control surfaces", "Komplete Kontrol keyboards (S MK2, A, M)",
                     "Transport, 4D encoder, the Mixer view with names and meters, the knobs on the Komplete Kontrol plug-in. Needs NI's Komplete Kontrol software installed", true));
        //============================================================================== small things done by hand before (user 2026-12-22 19:25)
        add (toggle ("plugins.autoScan", "Plugins", "New plug-ins", "Find new plug-ins by themselves", "At the start and while Max Studio is open: a plug-in you install (or update) is added to the lists, no Scan needed. Not while playing or recording", true));
        add (toggle ("plugins.forget", "Plugins", "New plug-ins", "Take uninstalled plug-ins out of the lists", "Only when their folder is there: a drive that is not plugged in changes nothing", true));
        {
            Def d; d.key = "plugins.extraFolder"; d.section = "Plugins"; d.group = "New plug-ins"; d.label = "One more folder to look in";
            d.help = "Besides the usual plug-in folders of the Mac (VST3 and AU)"; d.type = T::folder; d.def = String();
            add (d);
        }
        add (action ("plugins.lookNow", "Plugins", "New plug-ins", "Look for new plug-ins", "Now, also at those that gave nothing before", "Look now", [] { if (ctx().lookForPlugins) ctx().lookForPlugins(); }));
        add (toggle ("system.awake", "General", "While you work", "Keep the Mac awake while playing, recording or rendering", "The screen does not go dark and the Mac does not sleep in the middle of a take or a render", true));
        add (toggle ("jobs.call", "General", "While you work", "Call me when a long job is done", "A short sound and a jump of the Dock icon when a render, a stem split ... of more than 15 seconds ends while you are in another app", true));
        add (toggle ("audio.reconnect", "Audio & Performance", "Device", "Take my interface again when it comes back", "Switched off or unplugged: the Mac's own output plays meanwhile; when the interface is back it is used again (once playback stops)", true));
        add (toggle ("rec.diskWarn", "Recording", "Recording files", "Say when the disk is nearly full", "At the start of a recording, when less than 5 GB are free", true));
        add (toggle ("new.click", "General", "New projects", "Metronome on", "A new project starts with the click switched on", false));
        add (toggle ("pr.hear", "Editing", "Piano roll", "Hear a note when it is clicked or drawn", "", true));
        { auto d = number ("pr.velocity", "Editing", "Piano roll", "Velocity of the first note drawn", "After that: as the note you touched last. From the next piano roll on", 100, 1, 127, 1, ""); add (d); }
        add (choice ("midi.middleC", "Editing", "Piano roll", "Middle C is called", "The name of MIDI note 60: C3 in most DAWs and Yamaha, C4 in Roland and in music books", { "C3", "C4" }, 0));
        add (choice ("view.zoomSpeed", "Editing", "Navigation", "Zoom speed", "How much one turn of the wheel / one swipe zooms", { "Slow", "Normal", "Fast" }, 1));
        { auto d = choice ("grid.clips", "Appearance", "Grid lines", "Grid lines", "Behind: the clips stay clean. Over: faint dark lines on the clips too, to cut and move by", { "Behind the clips", "Over the clips" }, 0);
          d.apply = [] (const var&) { if (ctx().repaintClips) ctx().repaintClips(); }; add (d); }
        add (toggle ("autofx.oneTrack", "Editing", "Auto FX", "All effects on one track", "Off: a track for every kind of effect", false));

        // Bounce in Place: what its window starts with (Ctrl/Cmd key: at once, with these)
        add (choice ("bounce.source", "Files & Render", "Bounce in Place", "The original", "What happens to the clips (or the track) that were bounced", { "Stays as it is", "Is muted", "Is deleted" }, 1));
        add (choice ("bounce.tail", "Files & Render", "Bounce in Place", "Reverb and delay tail", "In the file: the clip ends where the original did, pull its edge to hear the rest", { "Cut off", "In the file", "In the file and the clip" }, 1));
        add (choice ("bounce.norm", "Files & Render", "Bounce in Place", "Level", "Protect: a 32-bit float file, nothing can clip in it", { "As it is, 24-bit", "Protect from overload", "Normalise to -0.1 dB" }, 1));
        add (toggle ("bounce.fx", "Files & Render", "Bounce in Place", "With the track's effects", "Off: the plug-ins are left out of the file and put on the new track", true));
        add (toggle ("bounce.vol", "Files & Render", "Bounce in Place", "With volume and pan", "Off: the new track gets the old one's fader and pan instead", true));
        add (toggle ("bounce.sends", "Files & Render", "Bounce in Place", "Keep the sends", "The new track sends to the same reverb and delay buses as the old one", true));      // (2026-12-26, render-settings-40)
        //============================================================================== Max AI (MaxAI.h, user 2026-11-18)
        add (choice ("ai.brain", "Max AI", "Brain", "What Max AI thinks with",
                     "Claude - signed in: your own Claude plan through Claude Code on this Mac (press \"Sign in with Claude\" below; counts against the plan's limits). "
                     "Claude - API key: your own key, billed to it. Simple: offline, plain commands only (\"vox -3 db\", \"mute drums\")",
                     { "Claude - signed in (your plan)", "Claude - API key", "Simple - offline" }, 0));
        add (action ("ai.signin", "Max AI", "Sign in", "Sign in with Claude", "Opens your browser to sign in to your Claude account (needs Claude Code on this Mac). The answer appears in the status line",
                     "Sign in", [] { if (ctx().claudeSignIn) ctx().claudeSignIn ("login"); }));
        add (action ("ai.signcheck", "Max AI", "Sign in", "Am I signed in?", "Checks Claude Code's sign-in without opening anything",
                     "Check", [] { if (ctx().claudeSignIn) ctx().claudeSignIn ("check"); }));
        add (action ("ai.signout", "Max AI", "Sign in", "Sign out of Claude", "Max AI stops using your plan until you sign in again",
                     "Sign out", [] { if (ctx().claudeSignIn) ctx().claudeSignIn ("logout"); }));
        add (action ("ai.getclaude", "Max AI", "Sign in", "Get Claude Code", "The page where Claude Code is installed from (once per Mac)",
                     "Open page", [] { URL ("https://claude.com/code").launchInDefaultBrowser(); }));
        add (choice ("ai.model", "Max AI", "Brain", "Model", "Fast answers, or the strongest model for harder requests",
                     { "Fast (Sonnet)", "Strongest (Opus)" }, 0));
        {
            Def d; d.key = "ai.claudePath"; d.section = "Max AI"; d.group = "Claude Code"; d.label = "Claude Code at";
            d.help = "Empty: found by itself (~/.local/bin, Homebrew ...). Or the full path of the claude program"; d.type = T::text; d.def = String();
            add (d);
        }
        {
            Def d; d.key = "ai.apiKey"; d.section = "Max AI"; d.group = "API key"; d.label = "Claude API key";
            d.help = "Only for \"Claude - API key\": a key from platform.claude.com, kept on this computer, sent only to api.anthropic.com";
            d.type = T::text; d.def = String(); d.secret = true;
            add (d);
        }
        add (action ("ai.keytest", "Max AI", "API key", "Test the key", "One tiny request with the key above; the answer appears in the status line",
                     "Test", [] { if (ctx().apiKeyTest) ctx().apiKeyTest(); }));
        {
            Def d; d.key = "ai.presetFolders"; d.section = "Max AI"; d.group = "Knowledge"; d.label = "Preset libraries";
            d.help = "Folders where plug-ins keep their own presets (separate with ;). Max AI learns the names from them - reFX's usual folders are looked in by itself";
            d.type = T::text; d.def = String();
            add (d);
        }
        add (action ("ai.notes", "Max AI", "Knowledge", "My notes for Max AI",
                     "Your own rules, in plain words (\"my BGV always 6 dB under the lead\", \"I like a dark plate on vocals\"): Max AI reads them with every request",
                     "Open", []
                     {
                         auto f = File::getSpecialLocation (File::userApplicationDataDirectory)
                                    #if JUCE_MAC
                                      .getChildFile ("Application Support")
                                    #endif
                                      .getChildFile ("Max Studio").getChildFile ("Max AI notes.md");
                         if (! f.existsAsFile())
                             f.replaceWithText ("# My notes for Max AI\n\nWrite your habits here, one per line. Max AI reads them with every request.\n\n"
                                                "- Backing vocals sit 6 dB under the lead.\n- On vocals I like a dark plate, 1.6 s.\n");
                         f.startAsProcess();
                     }));
        add (toggle ("fp.on", "MIDI & Controllers", "Control surfaces", "PreSonus FaderPort v2", "The built-in driver: motor fader, knob, every button", true));

        //============================================================================== the pages (2026-11-09: 12 pages in 4 groups)
        s.relocateSection ("Backups", "General");
        s.relocate ("backupMinutes", "General", "Backups");
        s.relocate ("backups.open", "General", "Backups");
        s.relocate ("backups.keep", "General", "Backups");
        s.relocateSection ("Playback", "Playback & Playhead");
        s.relocateSection ("Audio files", "Files & Render");
        s.relocate ("media.clearCache", "Advanced", "Storage");
        s.relocateSection ("Audio", "Audio & Performance");
        s.relocate ("lowLatencyMs", "Recording", "Low Latency");
        for (auto k : { "perf.readAhead", "perf.sleepIdle", "perf.stopRest", "perf.stopRestAfter", "perf.dropBypassed", "perf.cpus" }) s.relocate (k, "Audio & Performance", "Engine");
        s.relocate ("perf.latency", "Audio & Performance", "Latency");
        s.relocate ("perf.clipCache", "Advanced", "Drawing");
        s.relocate ("perf.neuralEngine", "Advanced", "AI");
        s.relocate ("controllers", "MIDI & Controllers", "Control surfaces");
        s.relocate ("midi.inputs", "MIDI & Controllers", "MIDI inputs");
        s.relocate ("shortcuts", "Keyboard Shortcuts", "Shortcuts");
        s.relocate ("lcdPosMode", "Appearance", "Display");
        s.relocate ("tooltips.show", "Appearance", "Display");
        s.relocate ("tooltips.delay", "Appearance", "Display");
        s.relocate ("view.wheel", "Editing", "Navigation");
        s.relocate ("defaultEqOnNewTracks", "Mixing", "New tracks");

        // settings that have a place of their own in the app too: shown on the pages, with where else they are
        // (the track header's buttons are on the Appearance page itself now: one kind of window for settings)
        s.markInPlace ("smartTool", "the toolbar");
        s.markInPlace ("flexView", "the Stretch button above the tracks (Cmd+F)");
        s.markInPlace ("rippleMode", "Edit > Ripple (Option+P)");
        s.markInPlace ("view.follow", "View > Follow Playhead (F)");
        s.markInPlace ("view.scrollInPlay", "View > Scroll in Play");
        s.markInPlace ("masterVisible", "View > Master (F4)");
        s.markInPlace ("tooltips.show", "Help > Quick Help (Shift+/)");
        s.markInPlace ("quickFxSort", "the Quick FX window");
    }
}
