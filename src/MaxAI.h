#pragma once
// included from Main.cpp (after AiLook.h, SettingsCore.h)

//==============================================================================
// Max AI (user 2026-11-18 01:58 / 02:14, design/max_ai_panel.png): say what you want, it is done in the project.
// Part 1: commands. The request and a short picture of the project (tracks, levels, plug-ins, song parts, the
// commands and plug-ins there are) go to the brain; it answers with a plan in JSON - a few steps from a fixed list
// (volume, pan, mute, add a plug-in, run a command ...). Max Studio checks and runs each step itself, all of them in
// one undo step ("Undo all"). The brain never runs code here: only the listed steps exist.
// The brain (Settings > Max AI):
//   - Claude Code on this Mac, signed in with the user's own Claude plan (personal use; it counts against the plan's
//     limits; ANTHROPIC_API_KEY is taken out of its environment so it never bills an API key by accident)
//   - Claude with the user's own API key (billed to that key)
//   - Simple: offline, a handful of plain commands understood without any model ("vox -3 db", "mute drums", "tempo 120")
namespace MaxAI
{
    namespace C = AiLook::C;

    //==========================================================================
    // the brain
    enum class Brain { claude = 0, apiKey = 1, simple = 2 };
    inline Brain brain() { return (Brain) jlimit (0, 2, Prefs::choice ("ai.brain")); }
    inline String brainName (Brain b)
    {
        return b == Brain::claude ? String ("Claude - your plan") : b == Brain::apiKey ? String ("Claude - API key") : String ("Simple - offline");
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

    struct Answer { String text, error; };

    // Claude Code, headless: one prompt in, one JSON result out; no tools, no session saved, no MCP servers
    inline Answer askClaudeCode (const String& system, const String& user)
    {
        const auto exe = findClaude();
        if (! exe.existsAsFile())
            return { {}, "Claude Code is not on this Mac. Install it (claude.com/code), open Terminal, run \"claude\" once and sign in "
                         "with your Claude plan - then ask again. Or pick another brain in Settings > Max AI." };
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
            return { {}, "Claude Code is not signed in: open Terminal, run \"claude\" and sign in with your Claude plan, then ask again." };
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
 {"do":"addPlugin","track":T,"plugin":"<a name from PLUGINS>"}
 {"do":"removePlugin","track":T,"plugin":"<a plug-in on that track>"}
 {"do":"bypass","track":T,"plugin":"<a plug-in on that track>","on":true}
 {"do":"tempo","bpm":120}
 {"do":"marker","bar":17,"name":"Chorus"}
 {"do":"play"}   {"do":"stop"}   {"do":"goto","bar":9}
 {"do":"command","name":"<a name from COMMANDS>"}   any menu command, run on the current selection

Rules:
- Only tracks, plug-ins and commands listed in PROJECT exist. Never invent them. If the request is unclear or needs
  something not in the list, ask in "say" with "steps": [].
- Keep plans small and exact: the fewest steps that do what was asked. Do not change anything not asked for.
- A question about the project (no change wanted): answer in "say", "steps": [].
- Numbers the user gives are kept exactly. Bars count from 1.
- "say" is plain text, short, friendly, no markdown.)MAXAI");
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
    struct Host
    {
        std::function<var()> project;                                         // tracks, plug-ins, parts, commands ...
        std::function<String (const var& step, String& done)> run;            // "" = ok (done: what happened), else why not
        std::function<void (const String& name)> beginUndo;                   // one undo step for the whole plan
        std::function<bool (const String& name)> undo;                        // undo it if it is still the last one
    };
    inline Host& host() { static Host h; return h; }

    //==========================================================================
    struct Step { String text, detail; int state = 0; };                     // 0 waiting, 1 done, 2 not done
    struct Msg  { bool me = false; String text; std::vector<Step> steps; bool error = false; };

    //==========================================================================
    // the panel (glass, from the bottom of the window)
    class Panel : public Component, private Timer, private TextEditor::Listener
    {
    public:
        std::function<void()> onClose;

        Panel()
        {
            setWantsKeyboardFocus (false);
            input.setMultiLine (false);
            input.setReturnKeyStartsNewLine (false);
            input.setFont (FontOptions (15.5f));
            input.setTextToShowWhenEmpty ("Say what you want done...", C::text3);
            input.setColour (TextEditor::backgroundColourId, Colours::transparentBlack);
            input.setColour (TextEditor::outlineColourId, Colours::transparentBlack);
            input.setColour (TextEditor::focusedOutlineColourId, Colours::transparentBlack);
            input.setColour (TextEditor::textColourId, C::text);
            input.setColour (CaretComponent::caretColourId, C::cyan);
            input.setIndents (2, 0);
            input.addListener (this);
            addAndMakeVisible (input);
            chat.setViewedComponent (&list, false);
            chat.setScrollBarsShown (true, false);
            chat.setScrollBarThickness (6);
            addAndMakeVisible (chat);
            list.owner = this;
            startTimerHz (30);
        }

        void focusInput() { input.grabKeyboardFocus(); }

        void paint (Graphics& g) override
        {
            auto r = getLocalBounds().toFloat().reduced (1.0f);
            // shadow and glass
            {
                DropShadow (Colours::black.withAlpha (0.7f), 60, { 0, 24 }).drawForRectangle (g, getLocalBounds().reduced (30));
                ColourGradient bg (Colour (0xf01a162c), r.getX(), r.getY(), Colour (0xf50e0e16), r.getX(), r.getBottom(), false);
                g.setGradientFill (bg); g.fillRoundedRectangle (r, 22.0f);
                // two soft lights
                g.setGradientFill (ColourGradient (C::violet.withAlpha (0.28f), r.getX() + 120, r.getY() - 40, Colours::transparentBlack, r.getX() + 520, r.getY() + 320, true));
                g.fillRoundedRectangle (r, 22.0f);
                g.setGradientFill (ColourGradient (C::cyan.withAlpha (0.12f), r.getRight() - 160, r.getBottom() + 60, Colours::transparentBlack, r.getRight() - 560, r.getBottom() - 300, true));
                g.fillRoundedRectangle (r, 22.0f);
                // the border: violet - cyan - magenta, slowly turning while it works
                const float sh = busy ? std::sin (phase * 0.7f) * 0.25f : 0.0f;
                ColourGradient b (C::violet, r.getX(), r.getY(), C::magenta, r.getRight(), r.getBottom(), false);
                b.addColour (jlimit (0.05, 0.95, 0.4 + sh), C::cyan);
                g.setGradientFill (b); g.drawRoundedRectangle (r, 22.0f, 1.6f);
            }
            // header: the orb, the name, the brain, close
            auto orb = Rectangle<float> (26, 20, 44, 44);
            {
                const float pulse = busy ? 0.5f + 0.5f * std::sin (phase * 3.0f) : 0.0f;
                g.setColour (C::violet.withAlpha (0.35f + 0.3f * pulse)); g.fillEllipse (orb.expanded (8 + 5 * pulse));
                g.setColour (C::cyan.withAlpha (0.55f)); g.drawEllipse (orb.expanded (5), 1.4f);
                ColourGradient og (Colours::white, orb.getX() + 15, orb.getY() + 13, Colour (0xff2a1066), orb.getRight(), orb.getBottom(), true);
                og.addColour (0.12, Colour (0xffb8a4ff)); og.addColour (0.45, C::violet);
                g.setGradientFill (og); g.fillEllipse (orb);
            }
            g.setGradientFill (ColourGradient (Colour (0xffb39dff), 84, 0, C::cyan, 170, 0, false));
            g.setFont (FontOptions (20.0f, Font::bold)); g.drawText ("Max AI", 84, 20, 200, 26, Justification::left);
            g.setColour (C::text2); g.setFont (FontOptions (12.0f));
            g.drawText (busy ? "Thinking..." : "Says it, does it - all of it on one Undo", 84, 44, 360, 18, Justification::left);
            auto pills = getLocalBounds().removeFromTop (84).reduced (26, 22).toFloat();
            closeR = pills.removeFromRight (40).withSizeKeepingCentre (34, 34);
            pill (g, closeR, String (CharPointer_UTF8 ("\xc3\x97")), true);
            pills.removeFromRight (10);
            brainR = pills.removeFromRight (pillW (brainName (brain())));
            pill (g, brainR, brainName (brain()), true);
            pills.removeFromRight (10);
            if (contextLine.isNotEmpty()) pill (g, pills.removeFromRight (pillW (contextLine)), contextLine, false);

            // the result card
            if (! cardR.isEmpty()) paintCard (g);
            // suggestions
            g.setFont (FontOptions (12.0f));
            for (int i = 0; i < (int) chipR.size(); ++i)
            {
                auto c = chipR[(size_t) i];
                g.setColour (Colours::white.withAlpha (hoverChip == i ? 0.10f : 0.05f)); g.fillRoundedRectangle (c, c.getHeight() / 2);
                g.setColour (Colours::white.withAlpha (0.09f)); g.drawRoundedRectangle (c, c.getHeight() / 2, 1.0f);
                g.setColour (C::text2); g.drawText (String (CharPointer_UTF8 ("\xe2\x9c\xa6 ")) + chips[i], c, Justification::centred);
            }
            // the input box
            g.setColour (Colour (0xc006060c)); g.fillRoundedRectangle (inputR, 16.0f);
            g.setColour (C::violet.withAlpha (input.hasKeyboardFocus (true) ? 0.75f : 0.45f)); g.drawRoundedRectangle (inputR, 16.0f, 1.3f);
            g.setColour (C::violet.withAlpha (0.10f)); g.drawRoundedRectangle (inputR.expanded (3), 18.0f, 3.0f);
            // the little wave (moves while it thinks)
            for (int i = 0; i < 7; ++i)
            {
                const float h = busy ? 6.0f + 18.0f * std::abs (std::sin (phase * 4.0f + i * 0.9f)) : (float) (6 + (i * 7 % 5) * 4);
                auto bar = Rectangle<float> (inputR.getX() + 20 + i * 6.0f, inputR.getCentreY() - h / 2, 3.0f, h);
                g.setGradientFill (ColourGradient (C::cyan, 0, bar.getY(), C::violet, 0, bar.getBottom(), false)); g.fillRoundedRectangle (bar, 1.5f);
            }
            // send
            g.setGradientFill (ColourGradient (C::violet, sendR.getX(), sendR.getY(), C::magenta, sendR.getRight(), sendR.getBottom(), false));
            g.setOpacity (input.isEmpty() || busy ? 0.45f : 1.0f);
            g.fillRoundedRectangle (sendR, 12.0f);
            g.setOpacity (1.0f);
            Path ar; const auto c = sendR.getCentre();
            ar.startNewSubPath (c.x, c.y + 8); ar.lineTo (c.x, c.y - 8); ar.startNewSubPath (c.x - 7, c.y - 1); ar.lineTo (c.x, c.y - 8); ar.lineTo (c.x + 7, c.y - 1);
            g.setColour (Colours::white); g.strokePath (ar, PathStrokeType (2.4f, PathStrokeType::curved, PathStrokeType::rounded));
        }

        void resized() override
        {
            auto r = getLocalBounds().reduced (26, 0);
            r.removeFromTop (88);
            auto bottom = r.removeFromBottom (20);
            ignoreUnused (bottom);
            inputR = r.removeFromBottom (60).toFloat();
            sendR = inputR.withLeft (inputR.getRight() - 52).reduced (10).withSizeKeepingCentre (40, 40);
            input.setBounds (inputR.toNearestInt().withTrimmedLeft (74).withTrimmedRight (60).withSizeKeepingCentre (inputR.toNearestInt().getWidth() - 134, 26));
            r.removeFromBottom (12);
            auto chipRow = r.removeFromBottom (30);
            chipR.clear();
            {
                Font f (FontOptions (12.0f)); float x = (float) chipRow.getX();
                for (auto& c : chips)
                {
                    const float w = GlyphArrangement::getStringWidth (f, String (CharPointer_UTF8 ("\xe2\x9c\xa6 ")) + c) + 26.0f;
                    if (x + w > chipRow.getRight()) break;
                    chipR.push_back ({ x, (float) chipRow.getY(), w, 30.0f }); x += w + 8;
                }
            }
            r.removeFromBottom (12);
            const bool withCard = cardTitle.isNotEmpty();
            if (withCard) { cardR = r.removeFromRight (jmax (360, (int) (r.getWidth() * 0.44f))).toFloat(); r.removeFromRight (22); }
            else cardR = {};
            chat.setBounds (r);
            list.relayout();
        }

        void ask (const String& textIn)
        {
            const auto text = textIn.trim();
            if (text.isEmpty() || busy) return;
            input.clear();
            msgs.push_back ({ true, text, {}, false });
            busy = true;
            list.relayout(); scrollToEnd();
            const auto project = host().project ? host().project() : var();
            contextLine = String (project.getProperty ("tracks", var()).size()) + " tracks"
                        + (project.getProperty ("selectedTrack", var()).toString().isNotEmpty() ? " - selected: " + project.getProperty ("selectedTrack", var()).toString() : String());
            const auto b = brain();
            // the earlier turns (short) so "and make it darker" knows what "it" is
            String earlier;
            for (size_t i = msgs.size() > 7 ? msgs.size() - 7 : 0; i + 1 < msgs.size(); ++i)
                earlier << (msgs[i].me ? "USER: " : "MAX AI: ") << msgs[i].text.substring (0, 400) << "\n";
            const String user = "PROJECT:\n" + JSON::toString (project, true) + "\n\n" + (earlier.isNotEmpty() ? "EARLIER IN THIS CHAT:\n" + earlier + "\n" : String())
                              + "REQUEST:\n" + text;
            Component::SafePointer<Panel> safe (this);
            if (b == Brain::simple)
            {
                const auto plan = simplePlan (text, project);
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
            int h = -1;
            for (int i = 0; i < (int) chipR.size(); ++i) if (chipR[(size_t) i].contains (e.position)) h = i;
            int hb = -1;
            for (int i = 0; i < (int) btnR.size(); ++i) if (btnR[(size_t) i].contains (e.position)) hb = i;
            if (h != hoverChip || hb != hoverBtn) { hoverChip = h; hoverBtn = hb; repaint(); }
            setMouseCursor (h >= 0 || hb >= 0 || closeR.contains (e.position) || sendR.contains (e.position) || brainR.contains (e.position)
                                ? MouseCursor::PointingHandCursor : MouseCursor::NormalCursor);
        }

        void mouseUp (const MouseEvent& e) override
        {
            if (closeR.contains (e.position)) { if (onClose) onClose(); return; }
            if (sendR.contains (e.position)) { ask (input.getText()); return; }
            if (brainR.contains (e.position))
            {
                PopupMenu m;
                for (int i = 0; i < 3; ++i) m.addItem (brainName ((Brain) i), true, brain() == (Brain) i, [this, i] { Prefs::S().set ("ai.brain", i); repaint(); });
                m.showMenuAsync (PopupMenu::Options().withTargetScreenArea (localAreaToGlobal (brainR.toNearestInt())));
                return;
            }
            for (int i = 0; i < (int) chipR.size(); ++i) if (chipR[(size_t) i].contains (e.position)) { ask (chips[i]); return; }
            for (int i = 0; i < (int) btnR.size(); ++i)
                if (btnR[(size_t) i].contains (e.position))
                {
                    if (i == 0) { cardTitle = {}; resized(); repaint(); }                              // Keep
                    else if (i == 1 && ! undone)                                                     // Undo all
                    {
                        if (host().undo && host().undo ("Max AI: " + cardTitle)) { undone = true; msgs.push_back ({ false, "Undone - the project is as it was.", {}, false }); }
                        else msgs.push_back ({ false, "Other changes came after it, so it was not undone here: use Edit > Undo.", {}, true });
                        list.relayout(); scrollToEnd(); repaint();
                    }
                    return;
                }
            input.grabKeyboardFocus();
        }

    private:
        //======================================================================
        struct List : public Component
        {
            Panel* owner = nullptr;
            int layoutFor (int w)
            {
                int y = 4;
                tops.clear();
                for (auto& m : owner->msgs)
                {
                    tops.push_back (y);
                    y += textH (m, w) + (m.me ? 24 : 6);
                    if (! m.me) y += (int) m.steps.size() * 40 + (m.steps.empty() ? 0 : 8);
                    y += 14;
                }
                return y;
            }
            static int textH (const Msg& m, int w)
            {
                AttributedString as; as.setWordWrap (AttributedString::byWord); as.setLineSpacing (3.0f);
                as.append (m.text, FontOptions (m.me ? 14.5f : 14.0f), Colours::white);
                TextLayout tl; tl.createLayout (as, (float) (m.me ? (int) (w * 0.82f) - 32 : w - 8));
                return (int) std::ceil (tl.getHeight());
            }
            void relayout() { const int w = jmax (100, getParentWidth()); setSize (w, jmax (getParentHeight(), layoutFor (w))); repaint(); }
            void paint (Graphics& g) override
            {
                const int w = getWidth();
                for (size_t i = 0; i < owner->msgs.size() && i < tops.size(); ++i)
                {
                    auto& m = owner->msgs[i];
                    int y = tops[i];
                    const int h = textH (m, w);
                    if (m.me)
                    {
                        AttributedString as; as.setWordWrap (AttributedString::byWord); as.setLineSpacing (3.0f);
                        as.append (m.text, FontOptions (14.5f), Colours::white);
                        TextLayout tl; tl.createLayout (as, (float) ((int) (w * 0.82f) - 32));
                        const float bw = jmin ((float) (int) (w * 0.82f), tl.getWidth() + 34.0f);
                        auto b = Rectangle<float> ((float) w - bw - 4, (float) y, bw, (float) h + 22);
                        g.setGradientFill (ColourGradient (Colour (0xff5b2fe0), b.getX(), b.getY(), C::violet, b.getRight(), b.getBottom(), false));
                        Path p; p.addRoundedRectangle (b.getX(), b.getY(), b.getWidth(), b.getHeight(), 16.0f, 16.0f, true, true, true, false);
                        g.fillPath (p);
                        tl.draw (g, b.reduced (16, 11));
                        continue;
                    }
                    AttributedString as; as.setWordWrap (AttributedString::byWord); as.setLineSpacing (3.0f);
                    as.append (m.text, FontOptions (14.0f), m.error ? Colour (0xffff5c7a) : Colour (0xffdcdce6));
                    TextLayout tl; tl.createLayout (as, (float) (w - 8));
                    tl.draw (g, Rectangle<float> (2, (float) y, (float) w - 8, (float) h + 2));
                    y += h + 10;
                    for (auto& s : m.steps)
                    {
                        auto row = Rectangle<float> (2, (float) y, (float) w - 10, 34);
                        g.setColour (Colours::white.withAlpha (0.035f)); g.fillRoundedRectangle (row, 10.0f);
                        g.setColour (Colours::white.withAlpha (0.06f)); g.drawRoundedRectangle (row, 10.0f, 1.0f);
                        auto dot = Rectangle<float> (row.getX() + 11, row.getCentreY() - 9, 18, 18);
                        if (s.state == 1)
                        {
                            g.setColour (C::green); g.fillEllipse (dot);
                            Path t; t.startNewSubPath (dot.getX() + 5, dot.getCentreY()); t.lineTo (dot.getX() + 8, dot.getCentreY() + 3.5f); t.lineTo (dot.getX() + 13.5f, dot.getCentreY() - 3.5f);
                            g.setColour (Colour (0xff04140a)); g.strokePath (t, PathStrokeType (2.0f, PathStrokeType::curved, PathStrokeType::rounded));
                        }
                        else if (s.state == 2)
                        {
                            g.setColour (Colour (0xffff3d6a)); g.fillEllipse (dot);
                            g.setColour (Colours::white); g.setFont (FontOptions (12.0f, Font::bold)); g.drawText ("!", dot, Justification::centred);
                        }
                        else
                        {
                            Path arc; arc.addCentredArc (dot.getCentreX(), dot.getCentreY(), 8, 8, owner->phase * 6.0f, 0.0f, 4.4f, true);
                            g.setColour (C::cyan); g.strokePath (arc, PathStrokeType (2.0f));
                        }
                        g.setColour (s.state == 2 ? Colour (0xffff8aa2) : Colour (0xffc9c9d6)); g.setFont (FontOptions (13.0f));
                        auto tr = row.withTrimmedLeft (40).withTrimmedRight (12);
                        const float dw = s.detail.isEmpty() ? 0.0f : jmin (tr.getWidth() * 0.45f, GlyphArrangement::getStringWidth (Font (FontOptions (11.5f)), s.detail) + 8);
                        g.drawText (s.text, tr.withTrimmedRight ((int) dw), Justification::centredLeft, true);
                        if (dw > 0) { g.setColour (C::text3); g.setFont (FontOptions (11.5f)); g.drawText (s.detail, tr.removeFromRight (dw), Justification::centredRight, true); }
                        y += 40;
                    }
                }
            }
            std::vector<int> tops;
        };

        //======================================================================
        void gotPlan (const var& plan, const String& err)
        {
            if (err.isNotEmpty() || ! plan.isObject())
            {
                busy = false;
                msgs.push_back ({ false, err.isNotEmpty() ? err : "No answer.", {}, true });
                list.relayout(); scrollToEnd(); repaint();
                return;
            }
            Msg m; m.text = plan.getProperty ("say", var()).toString().trim();
            if (m.text.isEmpty()) m.text = "Done.";
            pending.clear();
            if (auto* st = plan.getProperty ("steps", var()).getArray())
                for (auto& s : *st) { pending.push_back (s); m.steps.push_back ({ describe (s), {}, 0 }); }
            msgs.push_back (m);
            planTitle = plan.getProperty ("title", var()).toString().trim();
            if (planTitle.isEmpty()) planTitle = "Change";
            changes.clear();
            next = 0;
            if (! pending.empty() && host().beginUndo) host().beginUndo ("Max AI: " + planTitle);
            if (pending.empty()) busy = false;
            list.relayout(); scrollToEnd(); repaint();
        }

        static String describe (const var& s)
        {
            const auto d = s.getProperty ("do", var()).toString();
            const auto t = s.getProperty ("track", var()).toString();
            auto num = [&] (const char* k) { return String ((double) s.getProperty (k, var()), 1); };
            if (d == "volume") return t + ": fader " + num ("db") + " dB";
            if (d == "volumeBy") return t + ": fader by " + num ("db") + " dB";
            if (d == "pan") return t + ": pan " + String ((int) s.getProperty ("pan", var()));
            if (d == "mute") return t + ((bool) s.getProperty ("on", var()) ? ": mute" : ": unmute");
            if (d == "solo") return t + ((bool) s.getProperty ("on", var()) ? ": solo" : ": solo off");
            if (d == "addPlugin") return t + ": add " + s.getProperty ("plugin", var()).toString();
            if (d == "removePlugin") return t + ": remove " + s.getProperty ("plugin", var()).toString();
            if (d == "bypass") return t + ": bypass " + s.getProperty ("plugin", var()).toString();
            if (d == "addTrack") return "New " + s.getProperty ("kind", var()).toString() + " track " + s.getProperty ("name", var()).toString();
            if (d == "rename") return t + " -> " + s.getProperty ("name", var()).toString();
            if (d == "tempo") return "Tempo " + num ("bpm") + " BPM";
            if (d == "command") return s.getProperty ("name", var()).toString();
            return d + (t.isNotEmpty() ? " " + t : String());
        }

        void timerCallback() override
        {
            phase += 1.0f / 30.0f;
            // the plan's steps, one every 140 ms (so the ticks are seen coming)
            if (busy && next < pending.size() && ++stepTick >= 4)
            {
                stepTick = 0;
                auto& m = msgs.back();
                String done;
                const String why = host().run ? host().run (pending[next], done) : String ("not connected");
                auto& s = m.steps[next];
                if (why.isEmpty()) { s.state = 1; if (done.isNotEmpty()) s.text = done; changes.add (s.text); }
                else { s.state = 2; s.detail = why; }
                if (++next >= pending.size())
                {
                    busy = false;
                    if (! changes.isEmpty()) { cardTitle = planTitle; undone = false; resized(); }
                }
                list.relayout(); scrollToEnd();
            }
            if (busy || ! cardTitle.isEmpty()) { repaint(); list.repaint(); }
        }

        void textEditorReturnKeyPressed (TextEditor&) override { ask (input.getText()); }
        void textEditorEscapeKeyPressed (TextEditor&) override { if (onClose) onClose(); }
        void textEditorTextChanged (TextEditor&) override { repaint (sendR.toNearestInt().expanded (2)); }

        void scrollToEnd() { chat.setViewPosition (0, jmax (0, list.getHeight() - chat.getHeight())); }

        static float pillW (const String& t) { return GlyphArrangement::getStringWidth (Font (FontOptions (12.0f)), t) + 24.0f; }
        static void pill (Graphics& g, Rectangle<float> r, const String& t, bool button)
        {
            r = r.withSizeKeepingCentre (r.getWidth(), 32.0f);
            g.setColour (Colours::white.withAlpha (button ? 0.07f : 0.05f)); g.fillRoundedRectangle (r, 16.0f);
            g.setColour (Colours::white.withAlpha (0.09f)); g.drawRoundedRectangle (r, 16.0f, 1.0f);
            g.setColour (Colour (0xffc9c9d6)); g.setFont (FontOptions (12.0f)); g.drawText (t, r, Justification::centred);
        }

        void paintCard (Graphics& g)
        {
            auto r = cardR;
            g.setColour (Colour (0x9908080e)); g.fillRoundedRectangle (r, 18.0f);
            g.setColour (Colours::white.withAlpha (0.08f)); g.drawRoundedRectangle (r, 18.0f, 1.0f);
            r = r.reduced (18);
            auto top = r.removeFromTop (26);
            auto tag = top.removeFromLeft (64).withSizeKeepingCentre (64, 20);
            g.setGradientFill (ColourGradient (C::violet, tag.getX(), 0, C::magenta, tag.getRight(), 0, false)); g.fillRoundedRectangle (tag, 6.0f);
            g.setColour (Colours::white); g.setFont (FontOptions (10.5f, Font::bold)); g.drawText ("DONE - AI", tag, Justification::centred);
            top.removeFromLeft (10);
            g.setColour (C::text); g.setFont (FontOptions (17.0f, Font::bold)); g.drawText (cardTitle, top, Justification::centredLeft, true);
            r.removeFromTop (14);
            g.setFont (FontOptions (13.0f));
            for (auto& c : changes)
            {
                if (r.getHeight() < 90) break;
                auto row = r.removeFromTop (30);
                g.setColour (C::cyan); g.fillEllipse (row.getX() + 2, row.getCentreY() - 3, 6, 6);
                g.setColour (Colour (0xffdcdce6)); g.drawText (c, row.withTrimmedLeft (18), Justification::centredLeft, true);
            }
            // buttons
            auto br = Rectangle<float> (cardR.getX() + 18, cardR.getBottom() - 18 - 40 - 22, cardR.getWidth() - 36, 40);
            btnR.clear();
            const char* names[] = { "Keep", "Undo all" };
            float x = br.getX();
            for (int i = 0; i < 2; ++i)
            {
                const float w = i == 0 ? 78.0f : 100.0f;
                auto b = Rectangle<float> (x, br.getY(), w, 40); x += w + 10;
                btnR.push_back (b);
                if (i == 0) { g.setGradientFill (ColourGradient (C::violet, b.getX(), 0, C::blue, b.getRight(), 0, false)); g.fillRoundedRectangle (b, 10.0f); }
                else
                {
                    g.setColour (Colours::white.withAlpha (hoverBtn == i ? 0.12f : 0.07f)); g.fillRoundedRectangle (b, 10.0f);
                    g.setColour (Colours::white.withAlpha (0.08f)); g.drawRoundedRectangle (b, 10.0f, 1.0f);
                }
                g.setColour (undone && i == 1 ? C::text3 : Colours::white); g.setFont (FontOptions (13.0f, Font::bold)); g.drawText (names[i], b, Justification::centred);
            }
            g.setColour (C::text3); g.setFont (FontOptions (11.5f));
            g.drawText (String (CharPointer_UTF8 ("Only Max Studio's own steps ran \xc2\xb7 one Undo takes all of it back")),
                        Rectangle<float> (cardR.getX() + 18, cardR.getBottom() - 32, cardR.getWidth() - 36, 18), Justification::centredLeft, true);
        }

        TextEditor input;
        Viewport chat;
        List list;
        std::vector<Msg> msgs;
        std::vector<var> pending; size_t next = 0; int stepTick = 0;
        StringArray changes;
        String planTitle, cardTitle, contextLine;
        bool busy = false, undone = false;
        float phase = 0;
        Rectangle<float> inputR, sendR, closeR, brainR, cardR;
        std::vector<Rectangle<float>> chipR, btnR;
        int hoverChip = -1, hoverBtn = -1;
        StringArray chips { "Balance the vocals 2 dB louder", "Mute everything but drums and bass", "Add Max Voice to the lead vocal", "Tempo 120" };
    };
}
