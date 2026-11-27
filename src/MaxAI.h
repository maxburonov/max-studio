#pragma once
// included from Main.cpp (after AiLook.h, SettingsCore.h; MaxAiGlyph.h comes with TopBar.h)

//==============================================================================
// Max AI (user 2026-11-18 01:58 / 02:14, design/max_ai_panel.png): say what you want, it is done in the project.
// Part 1: commands. The request and a short picture of the project (tracks, levels, plug-ins, song parts, the
// commands and plug-ins there are) go to the brain; it answers with a plan in JSON - a few steps from a fixed list
// (volume, pan, mute, add a plug-in, run a command ...). Max Studio checks and runs each step itself, all of them in
// one undo step ("Undo all"). The brain never runs code here: only the listed steps exist.
// The brain (Settings > Max AI):
//   - Claude Code on this Mac, signed in with the user's own Claude plan (personal use; it counts against the plan's
//     limits; ANTHROPIC_API_KEY is taken out of its environment so it never bills an API key by accident). The sign-in
//     is done from Settings > Max AI ("Sign in with Claude" runs "claude auth login", the browser opens by itself)
//   - Claude with the user's own API key, typed into Settings > Max AI (billed to that key; "Test the key" checks it)
//   - Simple: offline, a handful of plain commands understood without any model ("vox -3 db", "mute drums", "tempo 120")
#include "MaxAIKnowledge.h"

namespace MaxAI
{
    namespace C = AiLook::C;

    //==========================================================================
    // the brain
    enum class Brain { claude = 0, apiKey = 1, simple = 2 };
    inline Brain brain() { return (Brain) jlimit (0, 2, Prefs::choice ("ai.brain")); }
    inline String brainName (Brain b)
    {
        return b == Brain::claude ? String ("Claude - signed in") : b == Brain::apiKey ? String ("Claude - API key") : String ("Simple - offline");
    }

    inline File findClaude()
    {
        auto set = Prefs::S().getString ("ai.claudePath").trim();
        if (set.isNotEmpty() && File::isAbsolutePath (set) && File (set).existsAsFile()) return File (set);
        auto home = File::getSpecialLocation (File::userHomeDirectory);
        for (auto f : { home.getChildFile (".local/bin/claude"), home.getChildFile (".claude/local/claude"), File ("/opt/homebrew/bin/claude"),
                        File ("/usr/local/bin/claude"), home.getChildFile (".npm-global/bin/claude"), home.getChildFile (".bun/bin/claude") })
            if (f.existsAsFile()) return f;
        return {};
    }

    //==========================================================================
    // Claude Code's own sign-in (user 2026-11-25: the app works with an API key typed in, or with a Claude login).
    // Used by the Settings > Max AI buttons; every call blocks, so they run on a worker thread.
    inline StringArray claudeCommand (const File& exe, std::initializer_list<const char*> args)
    {
        const auto home = File::getSpecialLocation (File::userHomeDirectory);
        StringArray a { "/usr/bin/env", "-u", "ANTHROPIC_API_KEY",
                        "PATH=" + home.getChildFile (".local/bin").getFullPathName() + ":/opt/homebrew/bin:/usr/local/bin:/usr/bin:/bin",
                        exe.getFullPathName() };
        for (auto s : args) a.add (s);
        return a;
    }

    struct SignInState { bool installed = false, loggedIn = false; };

    inline SignInState signInState()
    {
        SignInState r;
        const auto exe = findClaude();
        r.installed = exe.existsAsFile();
        if (! r.installed) return r;
        ChildProcess cp;
        if (! cp.start (claudeCommand (exe, { "auth", "status", "--json" }), ChildProcess::wantStdOut)) return r;
        if (! cp.waitForProcessToFinish (20000)) { cp.kill(); return r; }
        const auto out = cp.readAllProcessOutput();
        const auto v = JSON::parse (out.substring (out.indexOfChar ('{')));
        r.loggedIn = (bool) v.getProperty ("loggedIn", false);
        return r;
    }

    inline String signInSentence (const SignInState& st)
    {
        if (! st.installed)
            return "Claude Code is not on this Mac: Settings > Max AI > \"Get Claude Code\" opens its page. Or type an API key instead.";
        return st.loggedIn ? String ("Signed in to Claude: Max AI can think with your plan (Brain: Claude - signed in).")
                           : String ("Not signed in to Claude yet: press \"Sign in with Claude\" (Settings > Max AI). Or type an API key instead.");
    }

    // "check" | "login" | "logout" -> the sentence for the status line
    inline String signInRun (const String& what)
    {
        const auto exe = findClaude();
        if (! exe.existsAsFile()) return signInSentence ({});
        if (what == "check") return signInSentence (signInState());
        ChildProcess cp;
        const bool login = what == "login";
        if (! cp.start (login ? claudeCommand (exe, { "auth", "login", "--claudeai" }) : claudeCommand (exe, { "auth", "logout" }), 0))
            return "Claude Code could not be started (" + exe.getFullPathName() + ")";
        // the sign-in waits for the browser: up to 5 minutes
        if (! cp.waitForProcessToFinish (login ? 300000 : 30000)) { cp.kill(); return login ? "The sign-in was not finished in the browser (5 minutes): press the button to try again" : "Sign-out took too long"; }
        return signInSentence (signInState());
    }

    struct Answer { String text, error; };

    // Claude Code, headless: one prompt in, one JSON result out; no tools, no session saved, no MCP servers
    inline Answer askClaudeCode (const String& system, const String& user)
    {
        const auto exe = findClaude();
        if (! exe.existsAsFile())
            return { {}, "Claude Code is not on this Mac. Settings > Max AI > \"Get Claude Code\" opens its page; then press \"Sign in with Claude\" "
                         "and ask again. Or type an API key there and pick the brain \"Claude - API key\"." };
        const auto home = File::getSpecialLocation (File::userHomeDirectory);
        const String model = Prefs::choice ("ai.model") == 1 ? "opus" : "sonnet";
        StringArray a { "/usr/bin/env", "-u", "ANTHROPIC_API_KEY",
                        "PATH=" + home.getChildFile (".local/bin").getFullPathName() + ":/opt/homebrew/bin:/usr/local/bin:/usr/bin:/bin",
                        exe.getFullPathName(), "-p", user, "--system-prompt", system, "--output-format", "json", "--model", model,
                        "--no-session-persistence", "--strict-mcp-config",
                        "--disallowedTools", "Bash,Edit,Write,Read,Glob,Grep,WebFetch,WebSearch,NotebookEdit,Task,TodoWrite" };
        ChildProcess cp;
        if (! cp.start (a, ChildProcess::wantStdOut | ChildProcess::wantStdErr)) return { {}, "Claude Code could not be started (" + exe.getFullPathName() + ")" };
        if (! cp.waitForProcessToFinish (180000)) { cp.kill(); return { {}, "Claude Code gave no answer in 3 minutes" }; }
        const auto out = cp.readAllProcessOutput();
        const auto v = JSON::parse (out.substring (out.indexOfChar ('{')));
        if (auto* o = v.getDynamicObject())
        {
            const auto r = o->getProperty ("result").toString();
            if ((bool) o->getProperty ("is_error") || o->getProperty ("subtype").toString().startsWith ("error"))
                return { {}, "Claude Code: " + (r.isNotEmpty() ? r : o->getProperty ("subtype").toString()) };
            return { r, {} };
        }
        if (out.containsIgnoreCase ("login") || out.containsIgnoreCase ("log in") || out.containsIgnoreCase ("authenticat"))
            return { {}, "Claude is not signed in: Settings > Max AI > \"Sign in with Claude\" (the browser opens), then ask again. Or type an API key there." };
        return { {}, "Claude Code answered something else: " + out.trim().substring (0, 300) };
    }

    // the Messages API with the user's own key
    inline Answer askApi (const String& system, const String& user)
    {
        const auto key = Prefs::S().getString ("ai.apiKey").trim();
        if (key.isEmpty()) return { {}, "No API key yet: Settings > Max AI > API key (from platform.claude.com)." };
        auto body = std::make_unique<DynamicObject>();
        body->setProperty ("model", Prefs::choice ("ai.model") == 1 ? "claude-opus-5-5" : "claude-sonnet-5-5");
        body->setProperty ("max_tokens", 4096);
        body->setProperty ("system", system);
        auto msg = std::make_unique<DynamicObject>(); msg->setProperty ("role", "user"); msg->setProperty ("content", user);
        body->setProperty ("messages", Array<var> { var (msg.release()) });
        int status = 0;
        const auto url = URL ("https://api.anthropic.com/v1/messages").withPOSTData (JSON::toString (var (body.release()), true));
        auto opts = URL::InputStreamOptions (URL::ParameterHandling::inPostData)
                        .withExtraHeaders ("x-api-key: " + key + "\r\nanthropic-version: 2023-06-01\r\ncontent-type: application/json")
                        .withConnectionTimeoutMs (30000).withStatusCode (&status);
        auto s = url.createInputStream (opts);
        if (s == nullptr) return { {}, "No connection to Claude (internet?)" };
        const auto text = s->readEntireStreamAsString();
        const auto v = JSON::parse (text);
        if (status != 200)
        {
            const auto m = v.getProperty ("error", var()).getProperty ("message", var()).toString();
            return { {}, "Claude API " + String (status) + ": " + (m.isNotEmpty() ? m : text.substring (0, 200)) };
        }
        String r;
        if (auto* arr = v.getProperty ("content", var()).getArray())
            for (auto& c : *arr) if (c.getProperty ("type", var()).toString() == "text") r << c.getProperty ("text", var()).toString();
        return { r, {} };
    }

    // Settings > Max AI > "Test the key": one tiny request
    inline String testApiKey()
    {
        const auto r = askApi ("Answer with the single word OK.", "ping");
        return r.error.isNotEmpty() ? r.error : String ("The API key works: Max AI can think with it (Brain: Claude - API key).");
    }

    //==========================================================================
    // the plan: what the brain may answer
    inline String systemPrompt()
    {
        return String (R"MAXAI(You are Max AI, the assistant inside Max Studio, a music production app (a DAW). The user asks for something in plain words (often Uzbek, Russian or English). You do it by answering with a plan that Max Studio runs. Answer with ONE JSON object and nothing else:
{"say": "<one or two short sentences to the user, in the user's language: what you did, or your question>",
 "title": "<2-4 words naming the change, English, e.g. \"Vocal level\">",
 "steps": [ {"do": "<action>", ...}, ... ]}

Actions (use only these; "track" is a track's number "n" or its exact name from PROJECT):
 {"do":"volume","track":T,"db":-3.0}            set the fader (dB, -60..+12)
 {"do":"volumeBy","track":T,"db":-2.0}          move the fader by dB
 {"do":"pan","track":T,"pan":-30}               -100 left .. 0 centre .. 100 right
 {"do":"mute","track":T,"on":true}   {"do":"solo","track":T,"on":true}
 {"do":"rename","track":T,"name":"Lead Vox"}
 {"do":"colour","track":T,"colour":"#7c4dff"}   saturated colours only, never yellow or amber
 {"do":"addTrack","kind":"audio"|"instrument","name":"Pad"}     the new track is "new" in later steps
 {"do":"select","track":T}
 {"do":"addPlugin","track":T,"plugin":"<a name from PLUGINS or INSTRUMENTS, without the maker>"}   effects from any maker, not only Max
 {"do":"removePlugin","track":T,"plugin":"<a plug-in on that track>"}
 {"do":"bypass","track":T,"plugin":"<a plug-in on that track>","on":true}
 {"do":"tempo","bpm":120}
 {"do":"marker","bar":17,"name":"Chorus"}
 {"do":"play"}   {"do":"stop"}   {"do":"goto","bar":9}
 {"do":"command","name":"<a name from COMMANDS>"}   any menu command or Action List item (Stem Splitter, Match to Reference ...), run on the current selection; for "split this track into stems" do {"do":"select","track":T} first, then {"do":"command","name":"Stem Splitter"} (it opens its own window where the user picks the parts and quality)
 {"do":"clip","track":T,"op":"split","bar":17}   cut the clip(s) under that bar; ops: split | delete | mute (+"on") | move (+"toBar") | duplicate | gain ("db": absolute, or "dbBy") | fadeIn / fadeOut ("seconds")
     more clip ops: pitch ("semitones": audio pitch shift, or MIDI transpose) | stretch ("bars": make the clip that many bars long, audio or MIDI) | reverse | normalise ("db": peak, default -1) | quantize (MIDI: "grid" in beats 0.25 = 1/16, "strength" 0..1) | velocity (MIDI: "value" or "velocityBy")
     "bar" picks the clip under that bar (17.5 = half way); without "bar" it works on all of the track's clips
 {"do":"cycle","fromBar":9,"toBar":13}   set the loop range and turn it on; {"do":"cycle","on":false} turns it off
 {"do":"master","db":-3}  or "dbBy":-1   the master fader      {"do":"timeSig","numerator":6,"denominator":8}
 {"do":"recArm","track":T,"on":true}   record-arm a track that has an input          {"do":"deleteTrack","track":T}   only when the user asked to remove it
 {"do":"setting","name":"<a name from SETTINGS>","value":"on"|"off"|"<a choice word>"|<number>}   an app setting (Settings window)
 {"do":"stems","track":T,"parts":["vocals","drums","bass","other","instrumental"],"quality":"fast"|"balanced"|"best"}   the Stem Splitter without its window, on that track's audio clip (use this when the user already said what they want)
 If something has no command or step, build it from the steps that exist (select, clip, command ...), or say in "say" what is missing.
 {"do":"sidechain","track":T,"plugin":"<a plug-in on T>","from":"<another track>"|"none"}   feed a track into the plug-in's sidechain input
 {"do":"inspect","track":T,"plugin":"<a plug-in on T>"}   read its parameters (name, value, range) and presets
 {"do":"set","track":T,"plugin":P,"param":"<a parameter name as inspect showed it>","value":"-6 dB"}   in the parameter's own units or words ("On", "Soft") as inspect shows them; or "norm": 0..1
 {"do":"findPreset","track":T,"plugin":P,"query":"pluck bright"}   search all its presets (words in the name or the category)
 {"do":"preset","track":T,"plugin":P,"name":"<a preset name as inspect / findPreset showed it, \"Category / Name\" works too>"}
     loads it; one marked "(pick in window)" can only be loaded by the plug-in itself: its window opens and you tell the
     user the exact name to pick (say it in "say")
 {"do":"openWindow","track":T,"plugin":P}   open the plug-in's window
 {"do":"measure"}   how loud each audio track really is (the loud part of its clip) - comes back like inspect
 {"do":"balance"}   a first mix balance: every audio track's fader from its measured loudness and what it is (+ pans)
 {"do":"key","key":"Am"}   the project key (chords, bass and melody follow it)
 {"do":"songForm","form":"<a name from SONG_FORMS>"}   song parts (Intro, Verse, Chorus ...) on the arranger track
 {"do":"beat","style":"<a name from BEAT_STYLES>"}   a drum beat into the Step Rack (the old pattern is kept)
 {"do":"chords","track":T}   a chord progression in the key on the chord track (and as MIDI on T if it is an instrument track)
 {"do":"bass","track":T,"style":"808"|"8ths"|"rootFifth"}   a bass line on an instrument track, following the chords
 {"do":"melody","track":T}   a melody idea on an instrument track, following the chords
 {"do":"listen","tracks":[T,...],"fromBar":17,"toBar":24}   render that part (no tracks = the whole mix with the master; or "part":"Chorus"
     instead of bars; default 8 bars from the playhead, at most 60 s) and measure it: LUFS, loudest 3 s, peak, crest,
     7-band spectrum, stereo - comes back like inspect. Listen before and after a change you are unsure of.
 {"do":"findSamples","query":"dark piano loop","kind":"loop"|"shot"|"midi","bpm":120,"key":"am","max":15}
     search the user's own sound library (names and folders); comes back like inspect with ids S1, S2 ... (names only)
 {"do":"placeSample","sample":"S12","track":T|"new","name":"Piano","bar":17,"toBar":25}
     put a found sample on a track at a bar (loops follow the tempo; repeated up to toBar)
 {"do":"audioToMidi","track":T,"bar":1,"mode":"melody"|"poly"|"drums"}   the audio clip (under that bar, else the first) -> notes on a NEW instrument track
     (melody: a voice / bass / lead line; poly: chords, piano, guitar; drums: kick / snare / hat). It takes a moment and comes back like inspect with the
     note count and range, then add an instrument to that track ("addPlugin" with the new track's name) and a preset. Split a full song into stems first.
 {"do":"placeMidi","sample":"S4","track":T|"new","name":"Piano","bar":1,"transpose":0,"channel":0}
     a MIDI file found with findSamples (kind "midi") as a clip on an instrument track (a missing track is made). To "play it with
     <an instrument>": addTrack instrument -> addPlugin (<an instrument from INSTRUMENTS>) -> placeMidi on it -> then inspect / findPreset
     / preset for the sound (those need the plug-in first, so they come in the next round). Say the file's tempo if it differs from the project's.
 {"do":"rackSample","drum":"kick"|"snare"|"clap"|"hat"|"openHat"|"perc","sample":"S3"}
     the Step Rack's drum plays this sample (a channel is made if there is none); "beat" then writes the pattern
 {"do":"send","track":T,"to":"<a return track name, or a new one: Reverb / Delay / Vocal Plate ...>","db":-12,"plugin":"<effect for a new return>"}
     a post-fader send; a missing return is made (Reverb -> Max Verb, Delay -> MS Delay unless "plugin" says)
 {"do":"automate","track":T,"param":"volume"|"pan"|"<a plug-in parameter>","plugin":"<for a plug-in parameter>","points":[{"bar":17,"value":"-3 dB"},{"bar":17.5,"value":"0 dB"}]}
     automation points at bars (17.5 = half way through bar 17); volume in dB, pan -100..100, plug-in values as inspect shows

Looking first: to change a plug-in's settings or preset you need its parameters. Put an "inspect" step in the plan
(after "addPlugin" when the plug-in is new); Max Studio runs the plan, then sends you what it read ("LOOKED AT") with the
request again, and you answer with the next plan ("set" / "preset" steps). Do not inspect the same plug-in twice.
When the settings are a matter of taste (a preset for a vocal, how hard), choose sensible ones and say what you set.

Rules:
- Only tracks, plug-ins and commands listed in PROJECT exist. Never invent them. If the request is unclear or needs
  something not in the list, ask in "say" with "steps": [].
- Keep plans small and exact: the fewest steps that do what was asked. Do not change anything not asked for.
- A question about the project (no change wanted): answer in "say", "steps": [].
- Numbers the user gives are kept exactly. Bars count from 1.
- "say" is plain text, short, friendly, no markdown.)MAXAI") + knowledge() + userNotes();
    }

    inline var parsePlan (const String& text)
    {
        const int a = text.indexOfChar ('{'), z = text.lastIndexOfChar ('}');
        if (a < 0 || z <= a) return {};
        auto v = JSON::parse (text.substring (a, z + 1));
        return v.isObject() ? v : var();
    }

    //==========================================================================
    // the Simple brain: a few plain commands, no model (English / Uzbek words)
    inline var simplePlan (const String& request, const var& project)
    {
        auto s = request.toLowerCase().trim();
        auto plan = std::make_unique<DynamicObject>();
        Array<var> steps;
        auto step = [&] (std::initializer_list<std::pair<const char*, var>> kv)
        {
            auto o = std::make_unique<DynamicObject>(); for (auto& p : kv) o->setProperty (p.first, p.second); steps.add (var (o.release()));
        };
        // the track named in the request (the longest name that is in it), else the selected one
        String track;
        if (auto* tr = project.getProperty ("tracks", var()).getArray())
            for (auto& t : *tr) { auto n = t.getProperty ("name", var()).toString(); if (n.isNotEmpty() && s.contains (n.toLowerCase()) && n.length() > track.length()) track = n; }
        if (track.isEmpty()) track = project.getProperty ("selectedTrack", var()).toString();
        auto numberAfter = [&] (const String& word) -> std::optional<double>
        {
            const int i = s.indexOf (word); if (i < 0) return {};
            auto rest = s.substring (i + word.length()).trimStart();
            auto num = rest.initialSectionContainingOnly ("+-0123456789.,").replaceCharacter (',', '.');
            if (num.isEmpty() || num == "-" || num == "+") return {};
            return num.getDoubleValue();
        };
        auto anyNumber = [&] () -> std::optional<double>
        {
            for (int i = 0; i < s.length(); ++i)
                if (CharacterFunctions::isDigit (s[i]) || ((s[i] == '-' || s[i] == '+') && i + 1 < s.length() && CharacterFunctions::isDigit (s[i + 1])))
                    return s.substring (i).initialSectionContainingOnly ("+-0123456789.,").replaceCharacter (',', '.').getDoubleValue();
            return {};
        };
        String say;
        if (auto bpm = numberAfter ("tempo")) { step ({ { "do", "tempo" }, { "bpm", *bpm } }); say = "Tempo " + String (*bpm, 1) + " BPM."; }
        else if (s.contains ("unmute") || s.contains ("yoq")) { if (track.isNotEmpty()) { step ({ { "do", "mute" }, { "track", track }, { "on", false } }); say = track + " on."; } }
        else if (s.contains ("mute") || s.contains ("o'chir") || s.contains ("ochir")) { if (track.isNotEmpty()) { step ({ { "do", "mute" }, { "track", track }, { "on", true } }); say = track + " muted."; } }
        else if (s.contains ("solo")) { if (track.isNotEmpty()) { step ({ { "do", "solo" }, { "track", track }, { "on", ! s.contains ("off") } }); say = track + " solo."; } }
        else if (s.contains ("pan")) { if (auto p = anyNumber(); p && track.isNotEmpty()) { step ({ { "do", "pan" }, { "track", track }, { "pan", *p } }); say = track + " pan " + String ((int) *p) + "."; } }
        else if (s.contains ("db") || s.contains ("volume") || s.contains ("ovoz"))
        {
            if (auto d = anyNumber(); d && track.isNotEmpty())
            {
                const bool by = s.contains ("by") || s.contains ("ga ") || s.contains ("pasayt") || s.contains ("ko'tar") || s.contains ("kotar");
                double db = *d; if ((s.contains ("pasayt") || s.contains ("down")) && db > 0) db = -db;
                step ({ { "do", by ? "volumeBy" : "volume" }, { "track", track }, { "db", db } });
                say = track + (by ? " moved by " : " at ") + String (db, 1) + " dB.";
            }
        }
        else if ((s.contains ("add") && s.contains ("track")) || s.contains ("trek qo'sh") || s.contains ("trek qosh"))
        { step ({ { "do", "addTrack" }, { "kind", s.contains ("midi") || s.contains ("instrument") ? "instrument" : "audio" }, { "name", "" } }); say = "A new track."; }
        else if (s == "play" || s.contains ("ijro")) { step ({ { "do", "play" } }); say = "Playing."; }
        else if (s == "stop" || s.contains ("to'xtat")) { step ({ { "do", "stop" } }); say = "Stopped."; }
        if (steps.isEmpty())
            say = "Simple mode understands only plain commands (\"vox -3 db\", \"mute drums\", \"pan keys -30\", \"tempo 120\"). "
                  "For anything else choose Claude in Settings > Max AI.";
        plan->setProperty ("say", say);
        plan->setProperty ("title", steps.isEmpty() ? "" : "Quick change");
        plan->setProperty ("steps", steps);
        return var (plan.release());
    }


    //==========================================================================
    // what the app gives Max AI (set by MainComponent)
    struct Done { String track, label, from, to, kind, info; bool async = false; };   // async: it finishes later (stepFinished)   // info: what an "inspect" read (goes back to the brain)                     // one step done: "Fader", "0.0 dB" -> "-3.0 dB"
    struct Host
    {
        std::function<var()> project;                                         // tracks, plug-ins, parts, commands ...
        std::function<String (const var& step, Done& done)> run;              // "" = done, else why not
        std::function<void (const String& name)> beginUndo;                   // one undo step for the whole plan
        std::function<bool (const String& name)> undo;                        // undo it if it is still the last one
        std::function<void (bool open, bool working)> state;                  // the top bar's button follows the panel
        std::function<float()> progress;                                      // an async step's progress 0..1 (< 0: none)
        std::function<void()> cancel;                                         // stop the async step
    };
    inline Host& host() { static Host h; return h; }

    //==========================================================================
    struct Step { Done d; String why; int state = 0; float age = 0; };       // 0 waiting, 1 done, 2 not done
    struct Msg  { bool me = false; String text, sub; std::vector<Step> steps; bool error = false; float age = 0; };

    //==========================================================================
    // the panel (design/max_ai_panel_v3.png): the DAW's own colours; the AI shows in a few movements - the sign's
    // light flows, a light runs along the top edge, "Max AI" shimmers, steps slide in and tick
    class Panel : public Component, private Timer, private TextEditor::Listener
    {
    public:
        std::function<void()> onClose;

        Panel()
        {
            input.setLookAndFeel (&inputLook);
            input.setMultiLine (false);
            input.setReturnKeyStartsNewLine (false);
            input.setFont (FontOptions (15.0f));
            input.setTextToShowWhenEmpty ("Say what you want done...", P().text3);
            input.setColour (TextEditor::backgroundColourId, Colours::transparentBlack);
            input.setColour (TextEditor::outlineColourId, Colours::transparentBlack);
            input.setColour (TextEditor::focusedOutlineColourId, Colours::transparentBlack);
            input.setColour (TextEditor::textColourId, P().text);
            input.setColour (CaretComponent::caretColourId, P().accent2);
            input.setColour (TextEditor::highlightColourId, P().accent.withAlpha (0.35f));
            input.setIndents (0, 0);
            input.addListener (this);
            addAndMakeVisible (input);
            chat.setViewedComponent (&list, false);
            chat.setScrollBarsShown (true, false);
            chat.setScrollBarThickness (6);
            addAndMakeVisible (chat);
            list.owner = this;
            startTimerHz (30);
        }
        ~Panel() override { input.setLookAndFeel (nullptr); }

        void focusInput() { refreshContext(); input.grabKeyboardFocus(); }
        bool isWorking() const { return busy; }

        void visibilityChanged() override { if (host().state) host().state (isVisible(), busy); }

        //======================================================================
        void paint (Graphics& g) override
        {
            const auto& p = P();
            auto r = getLocalBounds().toFloat();
            g.setColour (p.bg1); g.fillRoundedRectangle (r, 14.0f);
            // header
            {
                auto h = r.withHeight ((float) headH);
                Path hp; hp.addRoundedRectangle (h.getX(), h.getY(), h.getWidth(), h.getHeight(), 14.0f, 14.0f, true, true, false, false);
                g.setGradientFill (ColourGradient (p.bg2.brighter (0.03f), 0, h.getY(), p.bg2, 0, h.getBottom(), false)); g.fillPath (hp);
                g.setColour (p.line); g.fillRect (h.getX(), h.getBottom() - 1, h.getWidth(), 1.0f);
            }
            // the sign in its tile: the ring turns, the glow breathes (slowly when idle)
            {
                auto t = tileR;
                const float breathe = busy ? 0.55f + 0.45f * std::sin (phase * 4.0f) : 0.25f + 0.25f * std::pow (std::sin (phase * 0.785f), 8.0f);
                for (int k = 3; k >= 1; --k) { g.setColour (p.accent.withAlpha (0.07f * (float) (4 - k) * (0.6f + breathe))); g.fillRoundedRectangle (t.expanded ((float) k * 2.5f), 13.0f); }
                g.setColour (p.bg0); g.fillRoundedRectangle (t, 11.0f);
                g.setColour (p.line2); g.drawRoundedRectangle (t.reduced (0.5f), 11.0f, 1.0f);
                if (busy)
                {
                    Path ring; ring.addRoundedRectangle (t.reduced (0.5f), 11.0f);
                    const float len = ring.getLength(), a = std::fmod (phase * 0.6f, 1.0f) * len;
                    for (int i = 0; i < 12; ++i)
                    {
                        const auto pt = ring.getPointAlongPath (std::fmod (a + (float) i * 3.0f, len));
                        g.setColour (p.accent2.withAlpha (0.08f * (float) (i + 1))); g.fillEllipse (pt.x - 1.6f, pt.y - 1.6f, 3.2f, 3.2f);
                    }
                }
                MaxAiGlyph::draw (g, t.reduced (7.0f), busy ? phase * 0.9f : -1.0f, p.accent, Colour (0xff9cc6ff));
            }
            // name (shimmers while it works) and the status line
            {
                auto nr = Rectangle<float> (tileR.getRight() + 14, tileR.getY() - 1, 220, 22);
                g.setFont (FontOptions (17.0f, Font::bold));
                if (busy)
                {
                    const double f = std::fmod (phase * 0.7, 1.4) - 0.2;
                    ColourGradient cg (p.text, nr.getX(), 0, p.text, nr.getX() + 70, 0, false);
                    cg.addColour (jlimit (0.01, 0.99, f), Colour (0xff9cc6ff));
                    cg.addColour (jlimit (0.0, 1.0, f - 0.15), p.text); cg.addColour (jlimit (0.0, 1.0, f + 0.15), p.text);
                    g.setGradientFill (cg);
                }
                else g.setColour (p.text);
                g.drawText ("Max AI", nr, Justification::centredLeft);
                auto sr = nr.translated (0, 22).withHeight (18);
                g.setColour (busy ? p.accent2 : p.text3);
                g.fillEllipse (sr.getX(), sr.getCentreY() - 3, 6, 6);
                g.setFont (FontOptions (12.0f));
                g.drawText (statusText(), sr.withTrimmedLeft (11).withWidth (420), Justification::centredLeft);
            }
            // brain switch, clear, close
            {
                g.setColour (p.bg0); g.fillRoundedRectangle (segR, 8.0f);
                g.setColour (p.line2); g.drawRoundedRectangle (segR.reduced (0.5f), 8.0f, 1.0f);
                const char* names[] = { "Claude \xc2\xb7 your plan", "API key", "Offline" };
                for (int i = 0; i < 3; ++i)
                {
                    auto b = segB[(size_t) i];
                    if ((int) brain() == i) { g.setColour (p.bg3); g.fillRoundedRectangle (b.reduced (3), 6.0f); }
                    g.setColour ((int) brain() == i ? p.text : p.text3); g.setFont (FontOptions (12.0f));
                    g.drawText (String (CharPointer_UTF8 (names[i])), b, Justification::centred);
                }
                iconButton (g, clearR, hoverIcon == 0); iconButton (g, closeR, hoverIcon == 1);
                g.setColour (p.text2);
                {   // clear: a circular arrow
                    Path a; const auto c = clearR.getCentre(); a.addCentredArc (c.x, c.y, 6.5f, 6.5f, 0.0f, 0.6f, 5.4f, true);
                    g.strokePath (a, PathStrokeType (1.5f, PathStrokeType::curved, PathStrokeType::rounded));
                    Path h; const auto e = a.getCurrentPosition(); h.addTriangle (e.x - 3.5f, e.y - 2.0f, e.x + 2.0f, e.y - 3.5f, e.x + 0.5f, e.y + 2.5f); g.fillPath (h);
                }
                {   // close: a cross
                    const auto c = closeR.getCentre(); Path x;
                    x.startNewSubPath (c.x - 5, c.y - 5); x.lineTo (c.x + 5, c.y + 5); x.startNewSubPath (c.x + 5, c.y - 5); x.lineTo (c.x - 5, c.y + 5);
                    g.strokePath (x, PathStrokeType (1.5f, PathStrokeType::curved, PathStrokeType::rounded));
                }
            }
            // a light runs along the top edge while it works
            if (busy)
            {
                const float w = r.getWidth() * 0.3f, x = std::fmod (phase * 0.45f, 1.3f) * (r.getWidth() + w) - w;
                ColourGradient cg (p.accent.withAlpha (0.0f), x, 0, p.accent.withAlpha (0.0f), x + w, 0, false);
                cg.addColour (0.5, Colour (0xff9cc6ff)); cg.addColour (0.3, p.accent); cg.addColour (0.7, p.accent);
                g.setGradientFill (cg);
                g.saveState(); g.reduceClipRegion (Rectangle<int> (12, 0, getWidth() - 24, 3));
                g.fillRect (x, 0.0f, w, 2.0f);
                g.setOpacity (0.35f); g.fillRect (x, 0.0f, w, 3.0f);
                g.restoreState();
            }
            // "AI sees"
            {
                auto cr = r.withTrimmedTop ((float) headH).withHeight ((float) ctxH);
                g.setColour (p.bg1.darker (0.12f)); g.fillRect (cr);
                g.setColour (p.line); g.fillRect (cr.getX(), cr.getBottom() - 1, cr.getWidth(), 1.0f);
                g.setColour (p.text3); g.setFont (FontOptions (12.0f));
                g.drawText ("AI sees", cr.withTrimmedLeft (20).withWidth (60), Justification::centredLeft);
                float x = cr.getX() + 74;
                for (int i = 0; i < ctx.size(); ++i)
                {
                    const float w = GlyphArrangement::getStringWidth (Font (FontOptions (12.0f)), ctx[i]) + 20 + (i == 0 && ctxColour.getAlpha() > 0 ? 14.0f : 0.0f);
                    if (x + w > cr.getRight() - 20) break;
                    auto c = Rectangle<float> (x, cr.getCentreY() - 12, w, 24);
                    g.setColour (p.bg2); g.fillRoundedRectangle (c, 6.0f);
                    g.setColour (p.line2.withAlpha (0.6f)); g.drawRoundedRectangle (c.reduced (0.5f), 6.0f, 1.0f);
                    auto tr = c.withTrimmedLeft (10);
                    if (i == 0 && ctxColour.getAlpha() > 0) { g.setColour (ctxColour); g.fillRoundedRectangle (tr.getX(), c.getCentreY() - 4.5f, 9, 9, 2.0f); tr.removeFromLeft (14); }
                    g.setColour (p.text2); g.drawText (ctx[i], tr, Justification::centredLeft);
                    x += w + 8;
                }
            }
            // the right column and the bottom
            if (! sideR.isEmpty()) paintSide (g);
            g.setColour (p.line); g.fillRect (0.0f, (float) bottomY, r.getWidth(), 1.0f);
            if (! sideR.isEmpty()) g.fillRect (sideR.getX() - 1, (float) (headH + ctxH), 1.0f, (float) bottomY - (float) (headH + ctxH));
            // suggestions
            g.setColour (p.text3); g.setFont (FontOptions (11.0f, Font::bold));
            g.drawText (chipsLabel, chipLabelR, Justification::centredLeft);
            for (int i = 0; i < (int) chipR.size(); ++i) chip (g, chipR[(size_t) i], chips[i], hoverChip == i);
            // the input
            {
                const bool f = input.hasKeyboardFocus (true);
                g.setColour (p.bg0); g.fillRoundedRectangle (inputR, 10.0f);
                if (f) { g.setColour (p.accent.withAlpha (0.16f)); g.drawRoundedRectangle (inputR.expanded (2.0f), 12.0f, 3.0f); }
                g.setColour (f || busy ? p.accent : p.line2); g.drawRoundedRectangle (inputR.reduced (0.5f), 10.0f, 1.0f);
                if (busy && input.isEmpty())
                    for (int i = 0; i < 3; ++i)
                    {
                        const float a = 0.35f + 0.65f * (0.5f + 0.5f * std::sin (phase * 6.0f - (float) i * 0.9f));
                        g.setColour (p.accent2.withAlpha (a)); g.fillEllipse (inputR.getX() + 18 + (float) i * 11, inputR.getCentreY() - 3, 6, 6);
                    }
                g.setColour (p.text3.withAlpha (0.8f)); g.setFont (FontOptions (11.5f));
                if (! waiting) g.drawText (String (CharPointer_UTF8 ("\xe2\x8f\x8e send \xc2\xb7 Esc close")), hintR, Justification::centredRight);
                // the mic (voice comes later): dim
                iconButton (g, micR, false);
                {
                    const auto c = micR.getCentre(); g.setColour (p.text3);
                    g.drawRoundedRectangle (c.x - 3, c.y - 7, 6, 10, 3.0f, 1.4f);
                    Path m; m.addCentredArc (c.x, c.y - 1, 6, 6, 0.0f, MathConstants<float>::pi * 0.5f, MathConstants<float>::pi * 1.5f, true);
                    g.strokePath (m, PathStrokeType (1.4f)); g.drawLine (c.x, c.y + 5, c.x, c.y + 8, 1.4f);
                }
                if (waiting)
                {   // Stop: ends the listening render
                    g.setColour (p.red.withAlpha (0.85f)); g.fillRoundedRectangle (sendR, 8.0f);
                    g.setColour (Colours::white); g.fillRoundedRectangle (sendR.withSizeKeepingCentre (12, 12), 2.0f);
                    g.setColour (p.text3); g.setFont (FontOptions (11.5f));
                }
                else
                {
                    const bool can = ! input.isEmpty() && ! busy;
                    g.setColour (can ? p.accent : p.bg3); g.fillRoundedRectangle (sendR, 8.0f);
                    if (can) { g.setColour (p.accent.withAlpha (0.25f)); g.drawRoundedRectangle (sendR.expanded (2), 10.0f, 2.0f); }
                    Path ar; const auto c = sendR.getCentre();
                    ar.startNewSubPath (c.x, c.y + 7); ar.lineTo (c.x, c.y - 7); ar.startNewSubPath (c.x - 6, c.y - 1); ar.lineTo (c.x, c.y - 7); ar.lineTo (c.x + 6, c.y - 1);
                    g.setColour (can ? Colours::white : p.text3); g.strokePath (ar, PathStrokeType (2.2f, PathStrokeType::curved, PathStrokeType::rounded));
                }
            }
            g.setColour (p.line2); g.drawRoundedRectangle (r.reduced (0.5f), 14.0f, 1.0f);
        }

        void resized() override
        {
            auto r = getLocalBounds();
            tileR = Rectangle<float> (20, (float) (headH - 40) / 2, 40, 40);
            {
                auto hr = r.withHeight (headH).reduced (20, 0);
                closeR = hr.removeFromRight (32).withSizeKeepingCentre (32, 32).toFloat();
                hr.removeFromRight (8);
                clearR = hr.removeFromRight (32).withSizeKeepingCentre (32, 32).toFloat();
                hr.removeFromRight (12);
                const float w0 = 128, w1 = 70, w2 = 66;
                segR = hr.removeFromRight ((int) (w0 + w1 + w2 + 6)).withSizeKeepingCentre ((int) (w0 + w1 + w2 + 6), 34).toFloat();
                segB = { segR.withWidth (w0).translated (3, 0), segR.withX (segR.getX() + 3 + w0).withWidth (w1), segR.withX (segR.getX() + 3 + w0 + w1).withWidth (w2) };
            }
            bottomY = getHeight() - bottomH;
            {
                auto b = Rectangle<int> (0, bottomY, getWidth(), bottomH).reduced (20, 12);
                auto row = b.removeFromTop (30);
                chipLabelR = row.removeFromLeft (jmin (180, (int) GlyphArrangement::getStringWidth (Font (FontOptions (11.0f, Font::bold)), chipsLabel) + 14)).toFloat();
                chipR.clear();
                float x = (float) row.getX();
                for (auto& c : chips)
                {
                    const float w = GlyphArrangement::getStringWidth (Font (FontOptions (12.5f)), c) + 40.0f;
                    if (x + w > (float) row.getRight()) break;
                    chipR.push_back ({ x, (float) row.getY(), w, 30.0f }); x += w + 8;
                }
                b.removeFromTop (12);
                inputR = b.removeFromTop (52).toFloat();
                sendR = inputR.withLeft (inputR.getRight() - 46).withSizeKeepingCentre (36, 36);
                micR = sendR.translated (-44, 0);
                hintR = Rectangle<float> (micR.getX() - 176, inputR.getY(), 166, inputR.getHeight());
                input.setBounds (inputR.toNearestInt().withTrimmedLeft (16).withRight ((int) hintR.getX() - 8).withSizeKeepingCentre ((int) hintR.getX() - 8 - (int) inputR.getX() - 16, 24));
            }
            auto main = Rectangle<int> (0, headH + ctxH, getWidth(), bottomY - headH - ctxH);
            const bool withSide = ! sideTracks.empty();
            if (withSide) { sideR = main.removeFromRight (jlimit (360, 560, (int) (main.getWidth() * 0.42f))).toFloat(); }
            else sideR = {};
            chat.setBounds (main.reduced (20, 14));
            list.relayout();
        }

        //======================================================================
        void ask (const String& textIn)
        {
            const auto text = textIn.trim();
            if (text.isEmpty() || busy) return;
            input.clear();
            msgs.push_back ({ true, text, {}, {}, false, 0.0f });
            busy = true; started = Time::getMillisecondCounterHiRes();
            round = 0; request = text; looked.clear();
            if (host().state) host().state (true, true);
            list.relayout(); scrollToEnd();
            send();
        }

        // the request to the brain (again after "inspect" steps, with what they read: up to 3 rounds)
        void send()
        {
            const auto project = host().project ? host().project() : var();
            refreshContext (project);
            const auto b = brain();
            String earlier;   // the earlier turns (short), so "and make it darker" knows what "it" is
            int lastMe = (int) msgs.size() - 1; while (lastMe > 0 && ! msgs[(size_t) lastMe].me) --lastMe;
            for (int i = jmax (0, lastMe - 7); i < lastMe; ++i)
                earlier << (msgs[(size_t) i].me ? "USER: " : "MAX AI: ") << msgs[(size_t) i].text.substring (0, 400) << "\n";
            String user = "PROJECT:\n" + JSON::toString (project, true) + "\n\n" + (earlier.isNotEmpty() ? "EARLIER IN THIS CHAT:\n" + earlier + "\n" : String())
                        + "REQUEST:\n" + request;
            if (! looked.isEmpty())
                user << "\n\nYOUR EARLIER PLAN FOR THIS REQUEST HAS RUN. LOOKED AT:\n" << looked.joinIntoString ("\n\n")
                     << "\n\nNow give the next plan for the same request (the steps still to do). If nothing is left, \"steps\": [].";
            Component::SafePointer<Panel> safe (this);
            if (b == Brain::simple)
            {
                const auto plan = simplePlan (request, project);
                MessageManager::callAsync ([safe, plan] { if (safe != nullptr) safe->gotPlan (plan, {}); });
                return;
            }
            std::thread ([safe, b, user]
            {
                const auto ans = b == Brain::claude ? askClaudeCode (systemPrompt(), user) : askApi (systemPrompt(), user);
                const auto plan = ans.error.isEmpty() ? parsePlan (ans.text) : var();
                const String err = ans.error.isNotEmpty() ? ans.error : plan.isObject() ? String() : "The answer was not a plan: " + ans.text.substring (0, 300);
                MessageManager::callAsync ([safe, plan, err] { if (safe != nullptr) safe->gotPlan (plan, err); });
            }).detach();
        }

        bool keyPressed (const KeyPress& k) override
        {
            if (k == KeyPress::escapeKey) { if (onClose) onClose(); return true; }
            return false;
        }

        void mouseMove (const MouseEvent& e) override
        {
            int h = -1, hb = -1, hi = -1;
            for (int i = 0; i < (int) chipR.size(); ++i) if (chipR[(size_t) i].contains (e.position)) h = i;
            for (int i = 0; i < (int) tryR.size(); ++i) if (tryR[(size_t) i].contains (e.position)) h = 100 + i;
            for (int i = 0; i < (int) btnR.size(); ++i) if (btnR[(size_t) i].contains (e.position)) hb = i;
            if (clearR.contains (e.position)) hi = 0; else if (closeR.contains (e.position)) hi = 1;
            bool seg = false; for (auto& b : segB) seg |= b.contains (e.position);
            if (h != hoverChip || hb != hoverBtn || hi != hoverIcon) { hoverChip = h; hoverBtn = hb; hoverIcon = hi; repaint(); }
            setMouseCursor (h >= 0 || hb >= 0 || hi >= 0 || seg || sendR.contains (e.position) ? MouseCursor::PointingHandCursor : MouseCursor::NormalCursor);
        }
        void mouseExit (const MouseEvent&) override { hoverChip = hoverBtn = hoverIcon = -1; repaint(); }

        void mouseUp (const MouseEvent& e) override
        {
            if (closeR.contains (e.position)) { if (onClose) onClose(); return; }
            if (clearR.contains (e.position) && ! busy) { msgs.clear(); sideTracks.clear(); planTitle = {}; resized(); repaint(); return; }
            if (sendR.contains (e.position)) { if (waiting) { if (host().cancel) host().cancel(); } else ask (input.getText()); return; }
            for (int i = 0; i < 3; ++i) if (segB[(size_t) i].contains (e.position)) { Prefs::S().set ("ai.brain", i); refreshContext(); repaint(); return; }
            for (int i = 0; i < (int) chipR.size(); ++i) if (chipR[(size_t) i].contains (e.position)) { ask (chips[i]); return; }
            for (int i = 0; i < (int) tryR.size(); ++i) if (tryR[(size_t) i].contains (e.position)) { ask (tryNext[i]); return; }
            for (int i = 0; i < (int) btnR.size(); ++i)
                if (btnR[(size_t) i].contains (e.position)) { if (i == 0) keep(); else undoAll(); return; }
            input.grabKeyboardFocus();
        }

    private:
        static constexpr int headH = 68, ctxH = 40, bottomH = 128;

        //======================================================================
        struct InputLook : public LookAndFeel_V4
        {
            void fillTextEditorBackground (Graphics&, int, int, TextEditor&) override {}
            void drawTextEditorOutline (Graphics&, int, int, TextEditor&) override {}
        } inputLook;

        //======================================================================
        // the conversation: your words right in accent, the answer with the sign, its steps on a timeline
        struct List : public Component
        {
            Panel* owner = nullptr;
            std::vector<int> tops;
            static constexpr int stepH = 44;
            int textH (const String& t, float size, int w) const
            {
                AttributedString as; as.setWordWrap (AttributedString::byWord); as.setLineSpacing (3.0f);
                as.append (t, FontOptions (size), Colours::white);
                TextLayout tl; tl.createLayout (as, (float) w); return (int) std::ceil (tl.getHeight());
            }
            int layoutFor (int w)
            {
                int y = 6; tops.clear();
                for (auto& m : owner->msgs)
                {
                    tops.push_back (y);
                    if (m.me) y += textH (m.text, 14.5f, (int) (w * 0.76f) - 28) + 22;
                    else
                    {
                        y += textH (m.text, 14.5f, w - 40) + (m.sub.isNotEmpty() ? 18 : 0);
                        if (! m.steps.empty()) y += 12 + (int) m.steps.size() * (stepH + 9);
                    }
                    y += 16;
                }
                return y;
            }
            void relayout() { const int w = jmax (100, getParentWidth()); setSize (w, jmax (getParentHeight(), layoutFor (w))); repaint(); }
            void paint (Graphics& g) override
            {
                const auto& p = P();
                const int w = getWidth();
                for (size_t i = 0; i < owner->msgs.size() && i < tops.size(); ++i)
                {
                    auto& m = owner->msgs[i];
                    const float slide = (1.0f - jmin (1.0f, m.age / 0.22f)) * 8.0f, fade = jmin (1.0f, m.age / 0.22f);
                    float y = (float) tops[i] + slide;
                    g.setOpacity (1.0f);
                    if (m.me)
                    {
                        AttributedString as; as.setWordWrap (AttributedString::byWord); as.setLineSpacing (3.0f);
                        as.append (m.text, FontOptions (14.5f), Colours::white.withAlpha (fade));
                        TextLayout tl; tl.createLayout (as, (float) ((int) (w * 0.76f) - 28));
                        const float bw = tl.getWidth() + 28.0f;
                        auto b = Rectangle<float> ((float) w - bw - 2, y, bw, tl.getHeight() + 20);
                        g.setColour (p.accent.withAlpha (0.22f * fade)); g.fillRoundedRectangle (b.translated (0, 4).expanded (2), 12.0f);
                        Path bp; bp.addRoundedRectangle (b.getX(), b.getY(), b.getWidth(), b.getHeight(), 12.0f, 12.0f, true, true, true, false);
                        g.setColour (p.accent.withMultipliedAlpha (fade)); g.fillPath (bp);
                        tl.draw (g, b.reduced (14, 10));
                        continue;
                    }
                    // the sign
                    auto av = Rectangle<float> (0, y - 1, 26, 26);
                    g.setColour (p.bg0); g.fillRoundedRectangle (av, 8.0f);
                    g.setColour (p.line2); g.drawRoundedRectangle (av.reduced (0.5f), 8.0f, 1.0f);
                    MaxAiGlyph::draw (g, av.reduced (4.0f), -1.0f, p.accent, Colour (0xff9cc6ff), false);
                    AttributedString as; as.setWordWrap (AttributedString::byWord); as.setLineSpacing (3.0f);
                    as.append (m.text, FontOptions (14.5f), (m.error ? Colour (0xffff5c6a) : p.text).withMultipliedAlpha (fade));
                    TextLayout tl; tl.createLayout (as, (float) (w - 40));
                    tl.draw (g, Rectangle<float> (38, y + 2, (float) w - 40, tl.getHeight() + 2));
                    y += tl.getHeight() + 2;
                    if (m.sub.isNotEmpty()) { g.setColour (p.text3); g.setFont (FontOptions (11.5f)); g.drawText (m.sub, Rectangle<float> (38, y + 2, (float) w - 40, 16), Justification::centredLeft); y += 18; }
                    if (m.steps.empty()) continue;
                    y += 12;
                    // the timeline
                    const float lineX = 13.0f;
                    g.setColour (p.line2); g.fillRect (lineX - 1, y, 2.0f, (float) m.steps.size() * (stepH + 9) - 9);
                    for (auto& s : m.steps)
                    {
                        const float sl = (1.0f - jmin (1.0f, s.age / 0.25f)) * 6.0f, sa = s.state == 0 && s.age <= 0 ? 0.45f : jmin (1.0f, 0.45f + s.age / 0.25f);
                        auto row = Rectangle<float> (38, y + sl, (float) w - 40, (float) stepH);
                        const bool run = s.state == 0;
                        g.setColour ((run ? p.bg2.interpolatedWith (p.accent, 0.10f) : p.bg2).withMultipliedAlpha (sa)); g.fillRoundedRectangle (row, 8.0f);
                        g.setColour ((run ? p.accent : p.line2).withMultipliedAlpha (sa)); g.drawRoundedRectangle (row.reduced (0.5f), 8.0f, 1.0f);
                        // the dot on the line
                        auto dot = Rectangle<float> (lineX - 7, row.getCentreY() - 7, 14, 14);
                        g.setColour (p.bg1); g.fillEllipse (dot.expanded (2));
                        if (s.state == 1) { g.setColour (p.green); g.fillEllipse (dot.reduced (2)); g.drawEllipse (dot.expanded (0.5f), 1.0f); }
                        else if (s.state == 2) { g.setColour (p.red); g.fillEllipse (dot.reduced (1)); }
                        else
                        {
                            g.setColour (p.accent.withAlpha (0.35f + 0.3f * std::sin (owner->phase * 6.0f))); g.fillEllipse (dot.expanded (2.5f));
                            g.setColour (p.bg1); g.fillEllipse (dot.reduced (1)); g.setColour (p.accent); g.drawEllipse (dot.reduced (1), 2.0f);
                        }
                        // the kind tile
                        auto kt = Rectangle<float> (row.getX() + 10, row.getCentreY() - 13, 26, 26);
                        g.setColour (p.bg3.withAlpha (0.6f)); g.fillRoundedRectangle (kt, 6.0f);
                        g.setColour (Colour (0xff9cc6ff)); g.setFont (FontOptions (11.0f, Font::bold));
                        g.drawText (kindGlyph (s.d.kind), kt, Justification::centred);
                        auto tr = row.withTrimmedLeft (48).withTrimmedRight (14);
                        // right: from -> to (or why not)
                        String right = s.state == 2 ? s.why : s.state == 0 ? String ("...") : String();
                        float rw = 0;
                        if (s.state == 1 && s.d.to.isNotEmpty())
                        {
                            const Font fTo (FontOptions (12.5f, Font::bold)), fFrom (FontOptions (12.0f));
                            const String fromT = s.d.from.isNotEmpty() ? s.d.from + String (CharPointer_UTF8 (" \xe2\x86\x92 ")) : String();
                            const float wTo = GlyphArrangement::getStringWidth (fTo, s.d.to), wFrom = GlyphArrangement::getStringWidth (fFrom, fromT);
                            rw = jmin (tr.getWidth() * 0.6f, wTo + wFrom + 4);
                            auto rr = tr.removeFromRight (rw);
                            g.setColour (p.text); g.setFont (fTo); g.drawText (s.d.to, rr.removeFromRight (wTo + 2), Justification::centredRight, true);
                            g.setColour (p.text3); g.setFont (fFrom); g.drawText (fromT, rr, Justification::centredRight, true);
                        }
                        else if (right.isNotEmpty())
                        {
                            g.setColour (s.state == 2 ? Colour (0xffff8a94) : p.text3); g.setFont (FontOptions (12.0f));
                            rw = jmin (tr.getWidth() * 0.55f, GlyphArrangement::getStringWidth (Font (FontOptions (12.0f)), right) + 6);
                            g.drawText (right, tr.removeFromRight (rw), Justification::centredRight, true);
                        }
                        g.setColour (p.text2.withMultipliedAlpha (sa)); g.setFont (FontOptions (13.5f));
                        g.drawText (s.d.label + (s.d.track.isNotEmpty() && s.d.kind != "name" ? String (CharPointer_UTF8 (" \xc2\xb7 ")) + s.d.track : String()), tr, Justification::centredLeft, true);
                        y += stepH + 9;
                    }
                }
            }
            static String kindGlyph (const String& k)
            {
                if (k == "name") return "Aa";  if (k == "fader") return "dB"; if (k == "pan") return "LR"; if (k == "mute") return "M";
                if (k == "solo") return "S";   if (k == "plugin") return "FX"; if (k == "track") return "+";  if (k == "tempo") return "BPM";
                if (k == "marker") return String (CharPointer_UTF8 ("\xe2\x96\xbc")); if (k == "transport") return String (CharPointer_UTF8 ("\xe2\x96\xb6"));
                if (k == "colour") return String (CharPointer_UTF8 ("\xe2\x97\x8f"));
                if (k == "look") return String (CharPointer_UTF8 ("\xe2\x97\x89")); if (k == "music") return String (CharPointer_UTF8 ("\xe2\x99\xaa")); if (k == "param") return String (CharPointer_UTF8 ("\xe2\x97\x94"));
                return String (CharPointer_UTF8 ("\xe2\x8c\x98"));
            }
        };

        //======================================================================
        // the right column: what changed, track by track
        struct TrackChange { String name, was; int count = 0; bool fader = false; float fromDb = 0, toDb = 0; StringArray plugins, added; Colour colour; };

        void buildSide()
        {
            sideTracks.clear();
            if (msgs.empty() || msgs.back().me) return;
            const auto project = host().project ? host().project() : var();
            int from = (int) msgs.size() - 1; while (from > 0 && ! msgs[(size_t) from].me) --from;
            std::vector<Step> all;
            for (size_t i = (size_t) from; i < msgs.size(); ++i) for (auto& x : msgs[i].steps) all.push_back (x);
            for (auto& s : all)
            {
                if (s.state != 1 || s.d.track.isEmpty() || s.d.kind == "look") continue;
                const String now = s.d.kind == "name" ? s.d.to : s.d.track;
                TrackChange* tc = nullptr;
                for (auto& t : sideTracks) if (t.name == now || (s.d.kind == "name" && t.name == s.d.from)) tc = &t;
                if (tc == nullptr) { sideTracks.push_back ({}); tc = &sideTracks.back(); tc->name = now; }
                tc->count++;
                if (s.d.kind == "name") { tc->was = s.d.from; tc->name = s.d.to; }
                if (s.d.kind == "fader") { if (! tc->fader) tc->fromDb = (float) s.d.from.getDoubleValue(); tc->fader = true; tc->toDb = (float) s.d.to.getDoubleValue(); }
                if (s.d.kind == "plugin" && s.d.label.startsWith ("Add")) tc->added.add (s.d.to);
            }
            if (auto* arr = project.getProperty ("tracks", var()).getArray())
                for (auto& t : sideTracks)
                    for (auto& v : *arr)
                        if (v.getProperty ("name", var()).toString() == t.name)
                        {
                            if (auto* pl = v.getProperty ("plugins", var()).getArray()) for (auto& x : *pl) t.plugins.add (x.toString());
                            t.colour = Colour::fromString (v.getProperty ("colour", var()).toString());
                        }
            // what to try next: about the first track changed
            tryNext.clear();
            if (! sideTracks.empty())
            {
                const auto n = sideTracks.front().name;
                const bool vox = n.containsIgnoreCase ("vox") || n.containsIgnoreCase ("vocal") || n.containsIgnoreCase ("vokal");
                if (vox) { tryNext.add ("Tame the esses on " + n); tryNext.add ("Add Max Voice to " + n); }
                else { tryNext.add ("Bring " + n + " up 1 dB"); tryNext.add ("Pan " + n + " a little left"); }
            }
        }

        void paintSide (Graphics& g)
        {
            const auto& p = P();
            auto r = sideR;
            g.setColour (p.bg1.darker (0.08f)); g.fillRect (r);
            r = r.reduced (20, 16);
            auto heading = [&] (const String& t) { g.setColour (p.text3); g.setFont (FontOptions (11.0f, Font::bold)); g.drawText (t, r.removeFromTop (16), Justification::centredLeft); r.removeFromTop (8); };
            heading ("WHAT CHANGED");
            for (auto& t : sideTracks)
            {
                const float h = 52.0f + (t.fader ? 30.0f : 0.0f) + (t.plugins.isEmpty() && t.added.isEmpty() ? 0.0f : 38.0f);
                if (r.getHeight() < h + 120) break;
                auto c = r.removeFromTop (h); r.removeFromTop (10);
                g.setColour (p.bg2); g.fillRoundedRectangle (c, 10.0f);
                g.setColour (p.line2.withAlpha (0.7f)); g.drawRoundedRectangle (c.reduced (0.5f), 10.0f, 1.0f);
                auto in = c.reduced (14, 12);
                auto top = in.removeFromTop (30);
                g.setColour (t.colour.getAlpha() > 0 ? t.colour : p.accent); g.fillRoundedRectangle (top.removeFromLeft (4), 2.0f); top.removeFromLeft (10);
                const String badge = String (t.count) + (t.count == 1 ? " CHANGE" : " CHANGES");
                const float bw = GlyphArrangement::getStringWidth (Font (FontOptions (10.5f, Font::bold)), badge) + 14;
                auto br = top.removeFromRight (bw).withSizeKeepingCentre (bw, 20);
                g.setColour (p.accent.withAlpha (0.16f)); g.fillRoundedRectangle (br, 4.0f);
                g.setColour (p.accent.withAlpha (0.55f)); g.drawRoundedRectangle (br.reduced (0.5f), 4.0f, 1.0f);
                g.setColour (Colour (0xff9cc6ff)); g.setFont (FontOptions (10.5f, Font::bold)); g.drawText (badge, br, Justification::centred);
                g.setColour (p.text); g.setFont (FontOptions (14.0f, Font::bold));
                g.drawText (t.name, top.withHeight (t.was.isEmpty() ? 30.0f : 17.0f), Justification::centredLeft, true);
                if (t.was.isNotEmpty()) { g.setColour (p.text3); g.setFont (FontOptions (11.5f)); g.drawText ("was " + t.was, top.withTrimmedTop (17), Justification::centredLeft, true); }
                if (t.fader)
                {
                    in.removeFromTop (8);
                    auto fr = in.removeFromTop (22);
                    g.setColour (p.text3); g.setFont (FontOptions (12.0f)); g.drawText ("Fader", fr.removeFromLeft (44), Justification::centredLeft);
                    const String val = String (t.toDb, 1) + " dB";
                    g.setColour (p.text); g.setFont (FontOptions (12.5f, Font::bold)); g.drawText (val, fr.removeFromRight (64), Justification::centredRight);
                    fr.removeFromRight (8);
                    auto bar = fr.withSizeKeepingCentre (fr.getWidth(), 8);
                    auto pos = [] (float db) { return jlimit (0.0f, 1.0f, (db + 60.0f) / 72.0f); };
                    g.setColour (p.bg0); g.fillRoundedRectangle (bar, 4.0f);
                    g.setColour (p.bg4.withAlpha (0.6f)); g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * pos (t.fromDb)), 4.0f);
                    g.setGradientFill (ColourGradient (p.accent.darker (0.3f), bar.getX(), 0, p.accent, bar.getRight(), 0, false));
                    g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * pos (t.toDb)), 4.0f);
                    const float kx = bar.getX() + bar.getWidth() * pos (t.toDb);
                    g.setColour (p.accent.withAlpha (0.5f)); g.fillRoundedRectangle (kx - 4, bar.getY() - 6, 8, 20, 3.0f);
                    g.setColour (p.text); g.fillRoundedRectangle (kx - 2, bar.getY() - 4, 4, 16, 2.0f);
                }
                if (! t.plugins.isEmpty() || ! t.added.isEmpty())
                {
                    in.removeFromTop (10);
                    auto sr = in.removeFromTop (26);
                    float x = sr.getX();
                    StringArray all = t.plugins; for (auto& a : t.added) all.addIfNotAlreadyThere (a);
                    for (auto& pl : all)
                    {
                        const bool isNew = t.added.contains (pl);
                        const String lbl = (isNew ? "+ " : "") + pl;
                        const float w = GlyphArrangement::getStringWidth (Font (FontOptions (11.5f)), lbl) + 18;
                        if (x + w > sr.getRight()) break;
                        auto s = Rectangle<float> (x, sr.getY(), w, 26);
                        const float glow = isNew ? jmax (0.0f, 1.0f - sideAge / 1.6f) : 0.0f;
                        if (isNew) { g.setColour (p.accent.withAlpha (0.12f + 0.3f * glow)); g.fillRoundedRectangle (s.expanded (2 + 3 * glow), 7.0f); }
                        g.setColour (isNew ? p.accent.withAlpha (0.22f) : p.bg3.withAlpha (0.5f)); g.fillRoundedRectangle (s, 5.0f);
                        g.setColour (isNew ? p.accent : p.line2); g.drawRoundedRectangle (s.reduced (0.5f), 5.0f, 1.0f);
                        g.setColour (isNew ? p.text : p.text2); g.setFont (FontOptions (11.5f)); g.drawText (lbl, s, Justification::centred);
                        x += w + 6;
                    }
                }
            }
            // try next
            tryR.clear();
            if (! tryNext.isEmpty() && r.getHeight() > 140)
            {
                r.removeFromTop (6); heading ("TRY NEXT");
                for (int i = 0; i < tryNext.size(); ++i)
                {
                    const float w = jmin (r.getWidth(), GlyphArrangement::getStringWidth (Font (FontOptions (12.5f)), tryNext[i]) + 40.0f);
                    auto c = r.removeFromTop (30).withWidth (w); r.removeFromTop (8);
                    tryR.push_back (c);
                    chip (g, c, tryNext[i], hoverChip == 100 + i);
                }
            }
            // Keep / Undo all
            btnR.clear();
            auto br = Rectangle<float> (sideR.getX() + 20, sideR.getBottom() - 20 - 38, sideR.getWidth() - 40, 38);
            const char* names[] = { "Keep", "Undo all" };
            const char* keys[] = { "\xe2\x8f\x8e", "" };
            float x = br.getX();
            for (int i = 0; i < 2; ++i)
            {
                const float w = i == 0 ? 92.0f : 104.0f;
                auto b = Rectangle<float> (x, br.getY(), w, 38); x += w + 10;
                btnR.push_back (b);
                const bool off = i == 1 && undone;
                if (i == 0) { g.setColour (p.accent.withAlpha (0.3f)); g.fillRoundedRectangle (b.translated (0, 3), 8.0f); g.setColour (p.accent.brighter (hoverBtn == 0 ? 0.12f : 0.0f)); }
                else g.setColour (p.bg3.brighter (hoverBtn == 1 ? 0.08f : 0.0f));
                g.fillRoundedRectangle (b, 8.0f);
                g.setColour (off ? p.text3 : (i == 0 ? Colours::white : p.text)); g.setFont (FontOptions (13.0f, Font::bold));
                auto tb = b.reduced (14, 0);
                if (*keys[i]) { g.setColour (Colour (0xffcfe2ff)); g.setFont (FontOptions (11.0f)); g.drawText (String (CharPointer_UTF8 (keys[i])), tb.removeFromRight (14), Justification::centredRight); g.setColour (Colours::white); g.setFont (FontOptions (13.0f, Font::bold)); }
                g.drawText (names[i], tb, i == 0 ? Justification::centredLeft : Justification::centred);
            }
            g.setColour (p.text3); g.setFont (FontOptions (11.5f));
            g.drawText ("Only Max Studio's own steps ran", Rectangle<float> (x + 6, br.getY(), sideR.getRight() - 20 - x - 6, 38), Justification::centredRight, true);
        }

        //======================================================================
        void gotPlan (const var& plan, const String& err)
        {
            if (err.isNotEmpty() || ! plan.isObject())
            {
                busy = false;
                if (host().state) host().state (true, false);
                msgs.push_back ({ false, err.isNotEmpty() ? err : "No answer.", {}, {}, true, 0.0f });
                list.relayout(); scrollToEnd(); repaint();
                return;
            }
            Msg m; m.text = plan.getProperty ("say", var()).toString().trim();
            if (m.text.isEmpty()) m.text = "Done.";
            pending.clear();
            if (auto* st = plan.getProperty ("steps", var()).getArray())
                for (auto& s : *st) { pending.push_back (s); Step x; x.d = describe (s); x.age = -0.2f; m.steps.push_back (x); }
            if (! m.steps.empty()) m.sub = String ((int) m.steps.size()) + (m.steps.size() == 1 ? " step" : " steps") + String (CharPointer_UTF8 (" \xc2\xb7 one Undo"));
            msgs.push_back (m);
            if (round == 0 || planTitle.isEmpty()) planTitle = plan.getProperty ("title", var()).toString().trim();
            if (planTitle.isEmpty()) planTitle = "Change";
            looked.clear();
            next = 0; stepTick = 0; undone = false;
            if (! pending.empty() && round == 0 && host().beginUndo) host().beginUndo ("Max AI: " + planTitle);   // later rounds: the same Undo
            if (pending.empty())
            {
                busy = false; if (host().state) host().state (true, false);
                if (round > 0) { buildSide(); sideAge = 0.0f; refreshContext(); }
            }
            list.relayout(); scrollToEnd(); repaint();
        }

        // a step's line before it ran
        static Done describe (const var& s)
        {
            Done d;
            const auto k = s.getProperty ("do", var()).toString();
            d.track = s.getProperty ("track", var()).toString();
            if (k == "volume" || k == "volumeBy") { d.kind = "fader"; d.label = "Fader"; }
            else if (k == "pan") { d.kind = "pan"; d.label = "Pan"; }
            else if (k == "mute") { d.kind = "mute"; d.label = "Mute"; }
            else if (k == "solo") { d.kind = "solo"; d.label = "Solo"; }
            else if (k == "rename") { d.kind = "name"; d.label = "Track name"; }
            else if (k == "colour" || k == "color") { d.kind = "colour"; d.label = "Colour"; }
            else if (k == "addPlugin") { d.kind = "plugin"; d.label = "Add plug-in"; d.to = s.getProperty ("plugin", var()).toString(); }
            else if (k == "removePlugin") { d.kind = "plugin"; d.label = "Remove plug-in"; }
            else if (k == "bypass") { d.kind = "plugin"; d.label = "Bypass"; }
            else if (k == "addTrack") { d.kind = "track"; d.label = "New track"; d.track = {}; }
            else if (k == "tempo") { d.kind = "tempo"; d.label = "Tempo"; }
            else if (k == "marker") { d.kind = "marker"; d.label = "Marker"; }
            else if (k == "play" || k == "stop" || k == "goto") { d.kind = "transport"; d.label = k == "play" ? "Play" : k == "stop" ? "Stop" : "Go to bar"; }
            else if (k == "select") { d.kind = "track"; d.label = "Select"; }
            else if (k == "sidechain") { d.kind = "plugin"; d.label = "Sidechain"; }
            else if (k == "measure") { d.kind = "look"; d.label = "Measure"; }
            else if (k == "listen") { d.kind = "look"; d.label = "Listen"; }
            else if (k == "findPreset") { d.kind = "look"; d.label = "Find preset: " + s.getProperty ("query", var()).toString(); }
            else if (k == "openWindow") { d.kind = "plugin"; d.label = "Open window"; }
            else if (k == "findSamples") { d.kind = "look"; d.label = "Find samples: " + s.getProperty ("query", var()).toString(); }
            else if (k == "placeSample" || k == "rackSample") { d.kind = "music"; d.label = k == "placeSample" ? "Place sample" : "Step Rack sample"; }
            else if (k == "send") { d.kind = "fader"; d.label = "Send to " + s.getProperty ("to", var()).toString(); }
            else if (k == "automate") { d.kind = "param"; d.label = "Automation"; }
            else if (k == "balance") { d.kind = "fader"; d.label = "Mix balance"; }
            else if (k == "audioToMidi") { d.kind = "music"; d.label = "Audio to MIDI"; }
            else if (k == "placeMidi") { d.kind = "music"; d.label = "MIDI clip"; }
            else if (k == "master") { d.kind = "fader"; d.label = "Master"; }
            else if (k == "timeSig") { d.kind = "tempo"; d.label = "Time signature"; }
            else if (k == "recArm") { d.kind = "track"; d.label = "Record arm"; }
            else if (k == "deleteTrack") { d.kind = "track"; d.label = "Delete track"; }
            else if (k == "setting") { d.kind = "param"; d.label = "Setting: " + s.getProperty ("name", var()).toString(); }
            else if (k == "clip") { d.kind = "track"; d.label = "Clip: " + s.getProperty ("op", var()).toString(); }
            else if (k == "cycle") { d.kind = "transport"; d.label = "Cycle"; }
            else if (k == "stems") { d.kind = "music"; d.label = "Stem Splitter"; }
            else if (k == "key" || k == "songForm" || k == "beat" || k == "chords" || k == "bass" || k == "melody")
            { d.kind = "music"; d.label = k == "key" ? "Key" : k == "songForm" ? "Song form" : k == "beat" ? "Drum beat" : k == "chords" ? "Chords" : k == "bass" ? "Bass line" : "Melody"; }
            else if (k == "inspect") { d.kind = "look"; d.label = "Look at"; d.to = s.getProperty ("plugin", var()).toString(); }
            else if (k == "set") { d.kind = "param"; d.label = s.getProperty ("param", var()).toString(); }
            else if (k == "preset") { d.kind = "plugin"; d.label = "Preset"; d.to = s.getProperty ("name", var()).toString(); }
            else { d.kind = "command"; d.label = s.getProperty ("name", var()).toString(); }
            return d;
        }

        void keep() { sideTracks.clear(); resized(); repaint(); input.grabKeyboardFocus(); }
        void undoAll()
        {
            if (undone || busy) return;
            if (host().undo && host().undo ("Max AI: " + planTitle)) { undone = true; msgs.push_back ({ false, "Undone - the project is as it was.", {}, {}, false, 0.0f }); sideTracks.clear(); resized(); }
            else msgs.push_back ({ false, "Other changes came after it, so it was not undone here: use Edit > Undo.", {}, {}, true, 0.0f });
            list.relayout(); scrollToEnd(); repaint();
        }

        String statusText() const
        {
            if (busy)
            {
                const double sec = (Time::getMillisecondCounterHiRes() - started) / 1000.0;
                if (pending.empty() || msgs.empty() || msgs.back().me) return "Thinking - " + brainName (brain()) + String (CharPointer_UTF8 (" \xc2\xb7 ")) + String (sec, 1) + " s";
                return "Working " + String (CharPointer_UTF8 ("\xc2\xb7 step ")) + String ((int) jmin (next + 1, pending.size())) + " of " + String ((int) pending.size())
                     + String (CharPointer_UTF8 (" \xc2\xb7 ")) + String (sec, 1) + " s";
            }
            return "Ready " + String (CharPointer_UTF8 ("\xc2\xb7 ")) + brainName (brain());
        }

        void refreshContext() { refreshContext (host().project ? host().project() : var()); }
        void refreshContext (const var& project)
        {
            ctx.clear(); ctxColour = {};
            const auto sel = project.getProperty ("selectedTrack", var()).toString();
            if (sel.isNotEmpty())
            {
                ctx.add (sel + String (CharPointer_UTF8 (" \xc2\xb7 selected")));
                if (auto* arr = project.getProperty ("tracks", var()).getArray())
                    for (auto& v : *arr) if (v.getProperty ("name", var()).toString() == sel) ctxColour = Colour::fromString (v.getProperty ("colour", var()).toString());
            }
            const int nt = project.getProperty ("tracks", var()).size();
            ctx.add (String (nt) + (nt == 1 ? " track" : " tracks"));
            String tk = String ((double) project.getProperty ("tempo", var()), 0) + " BPM";
            if (project.getProperty ("key", var()).toString().isNotEmpty()) tk << String (CharPointer_UTF8 (" \xc2\xb7 ")) << project.getProperty ("key", var()).toString();
            if (project.getProperty ("timeSig", var()).toString().isNotEmpty()) tk << String (CharPointer_UTF8 (" \xc2\xb7 ")) << project.getProperty ("timeSig", var()).toString();
            ctx.add (tk);
            const int bar = (int) project.getProperty ("playheadBar", var());
            if (auto* parts = project.getProperty ("songParts", var()).getArray())
                for (auto& pt : *parts)
                    if ((int) pt.getProperty ("bar", var()) <= bar && bar <= (int) pt.getProperty ("endBar", var()))
                        ctx.add (pt.getProperty ("name", var()).toString() + String (CharPointer_UTF8 (" \xc2\xb7 bars ")) + pt.getProperty ("bar", var()).toString()
                                 + String (CharPointer_UTF8 ("\xe2\x80\x93")) + pt.getProperty ("endBar", var()).toString());
            ctx.add ("Playhead bar " + String (bar));
            // the suggestions follow the selection
            chips.clear();
            if (sel.isNotEmpty())
            {
                chipsLabel = "FOR " + sel.toUpperCase();
                chips.add (sel + " 2 dB louder"); chips.add ("Add Max Voice to " + sel); chips.add ("Pan " + sel + " 20 left"); chips.add ("Mute everything but " + sel);
            }
            else
            {
                chipsLabel = "TRY";
                chips.add ("Review my mix"); chips.add ("What does the arrangement need?"); chips.add ("Make a first balance"); chips.add ("Mute everything but drums and bass");
            }
            resized(); repaint();
        }

    public:
        // an async step ended (on the message thread): ok with what it read, or why not
        void stepFinished (bool ok, const String& info, const String& toText, const String& why)
        {
            if (! waiting || msgs.empty() || next >= msgs.back().steps.size()) return;
            waiting = false;
            auto& s = msgs.back().steps[next];
            if (ok) { s.state = 1; s.why = {}; s.d.info = info; if (toText.isNotEmpty()) s.d.to = toText; if (info.isNotEmpty()) looked.add (info); }
            else { s.state = 2; s.why = why; }
            s.age = 0.0f;
            ++next;
            afterStep();
        }
    private:
        void afterStep()
        {
            if (next >= pending.size() && ! looked.isEmpty() && round < 2)
            {
                ++round; pending.clear(); next = 0;          // it looked: ask again with what it read
                send();
            }
            else if (next >= pending.size() && ! pending.empty())
            {
                busy = false;
                if (host().state) host().state (isVisible(), false);
                buildSide(); sideAge = 0.0f;
                refreshContext();
            }
            list.relayout(); scrollToEnd(); repaint();
        }

        void timerCallback() override
        {
            const float dt = 1.0f / 30.0f;
            phase += dt;
            bool moving = busy;
            for (auto& m : msgs) { if (m.age < 1.0f) { m.age += dt; moving = true; } for (auto& s : m.steps) if (s.state != 0 && s.age < 1.0f) { s.age += dt; moving = true; } }
            if (sideAge < 2.0f && ! sideTracks.empty()) { sideAge += dt; moving = true; }
            // the plan's steps, one every 160 ms (the ticks are seen coming)
            if (busy && waiting)
            {
                // an async step (listen): its progress on its row; it ends in stepFinished()
                const float pr = host().progress ? host().progress() : -1.0f;
                if (! msgs.empty() && next < msgs.back().steps.size())
                    msgs.back().steps[next].why = pr >= 0 ? "rendering " + String (roundToInt (pr * 100.0f)) + " %" : String ("rendering");
                moving = true;
            }
            else if (busy && next < pending.size() && ++stepTick >= 5)
            {
                stepTick = 0;
                auto& m = msgs.back();
                auto& s = m.steps[next];
                Done d = s.d;
                const String why = host().run ? host().run (pending[next], d) : String ("not connected");
                if (why.isEmpty() && d.async) { s.d = d; waiting = true; list.relayout(); repaint(); return; }
                if (why.isEmpty()) { s.state = 1; s.d = d; if (d.info.isNotEmpty()) looked.add (d.info); } else { s.state = 2; s.why = why; }
                s.age = 0.0f;
                ++next;
                afterStep();
            }
            // the idle breath of the sign is slow: a light repaint of the header is enough
            if (moving) { repaint(); list.repaint(); }
            else if (((int) (phase * 30.0f)) % 3 == 0) repaint (tileR.expanded (12).toNearestInt());
        }

        void textEditorReturnKeyPressed (TextEditor&) override
        {
            if (input.isEmpty() && ! sideTracks.empty()) { keep(); return; }
            ask (input.getText());
        }
        void textEditorEscapeKeyPressed (TextEditor&) override { if (onClose) onClose(); }
        void textEditorTextChanged (TextEditor&) override { repaint (inputR.toNearestInt().expanded (4)); }
        void focusGained (FocusChangeType) override { repaint(); }

        void scrollToEnd() { chat.setViewPosition (0, jmax (0, list.getHeight() - chat.getHeight())); }

        static void iconButton (Graphics& g, Rectangle<float> r, bool over)
        {
            g.setColour (P().bg3.brighter (over ? 0.08f : 0.0f)); g.fillRoundedRectangle (r, 7.0f);
            g.setColour (P().line2); g.drawRoundedRectangle (r.reduced (0.5f), 7.0f, 1.0f);
        }
        static void chip (Graphics& g, Rectangle<float> c, const String& t, bool over)
        {
            const auto& p = P();
            g.setColour (p.bg2.brighter (over ? 0.06f : 0.0f)); g.fillRoundedRectangle (c, 7.0f);
            g.setColour ((over ? p.accent : p.line2).withAlpha (over ? 0.8f : 0.7f)); g.drawRoundedRectangle (c.reduced (0.5f), 7.0f, 1.0f);
            MaxAiGlyph::draw (g, Rectangle<float> (c.getX() + 9, c.getCentreY() - 8, 16, 16), -1.0f, p.accent2, p.accent2, false);
            g.setColour (p.text2); g.setFont (FontOptions (12.5f)); g.drawText (t, c.withTrimmedLeft (31).withTrimmedRight (8), Justification::centredLeft, true);
        }

        TextEditor input;
        Viewport chat;
        List list;
        std::vector<Msg> msgs;
        std::vector<var> pending; size_t next = 0; int stepTick = 0;
        std::vector<TrackChange> sideTracks; float sideAge = 0;
        StringArray tryNext, ctx, chips;
        String planTitle, chipsLabel { "TRY" };
        Colour ctxColour;
        bool busy = false, undone = false;
        double started = 0;
        int round = 0; String request; StringArray looked;
        bool waiting = false;                                     // an async step (listen) is running
        float phase = 0;
        int bottomY = 0;
        Rectangle<float> tileR, segR, clearR, closeR, inputR, sendR, micR, hintR, sideR, chipLabelR;
        std::array<Rectangle<float>, 3> segB;
        std::vector<Rectangle<float>> chipR, btnR, tryR;
        int hoverChip = -1, hoverBtn = -1, hoverIcon = -1;
    };
}
