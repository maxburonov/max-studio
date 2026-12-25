#pragma once
// included from MaxAI.h (after the prompts and Host)
#include <sys/stat.h>
#include <deque>
#include <string_view>

//==============================================================================
// Max AI's live bridge (user 2026-12-25 02:46, "mcp ni ham qo'sh"): one Claude Code session for the whole request, and
// Max Studio's own steps are its tools. Two parts:
//   - Server: a small MCP server inside the app (JSON-RPC over HTTP). It listens on 127.0.0.1 only, on a free port, and
//     only while a request runs; every call needs the secret made for that request. A tool call goes to the message
//     thread (the Panel runs the step as before) and its result goes back at once.
//   - Session: the "claude -p" process. Its output is read line by line while it runs (so a long answer can not fill
//     the pipe and stop it), and it can be stopped at any time.
namespace MaxAI
{
namespace Bridge
{
    inline var obj (std::initializer_list<std::pair<const char*, var>> kv)
    {
        auto o = std::make_unique<DynamicObject>();
        for (auto& p : kv) o->setProperty (p.first, p.second);
        return var (o.release());
    }

    //==========================================================================
    // the tools
    inline var tools()
    {
        auto str  = [] (const char* d) { return obj ({ { "type", "string" }, { "description", d } }); };
        auto num  = [] (const char* d) { return obj ({ { "type", "number" }, { "description", d } }); };
        auto boo  = [] (const char* d) { return obj ({ { "type", "boolean" }, { "description", d } }); };
        auto list = [] (const var& items, const char* d) { return obj ({ { "type", "array" }, { "items", items }, { "description", d } }); };
        const var name = str ("a track: its exact name, or its number n from the project");
        Array<var> out;
        auto tool = [&out] (const char* n, const char* d, const var& props, StringArray need, bool readOnly)
        {
            Array<var> req; for (auto& s : need) req.add (s);
            out.add (obj ({ { "name", n }, { "description", d },
                            { "inputSchema", obj ({ { "type", "object" }, { "properties", props }, { "required", req } }) },
                            { "annotations", obj ({ { "readOnlyHint", readOnly }, { "destructiveHint", false }, { "openWorldHint", false } }) } }));
        };
        tool ("project", "The project as it is now: tempo, key, tracks, levels, plug-ins, clips, song parts, facts.", obj ({}), {}, true);
        tool ("run", "Run steps in Max Studio, in order. Each step is {\"do\": \"<action>\", ...} from the action list. Stops at the first step that fails and says "
                     "why; the steps after it are not run. Put steps that belong together in one call.",
              obj ({ { "steps", list (obj ({ { "type", "object" }, { "properties", obj ({ { "do", str ("the action") } }) }, { "required", Array<var> { "do" } }, { "additionalProperties", true } }), "the steps") } }),
              { "steps" }, false);
        tool ("listen", "Render some bars and measure them: LUFS, peak, crest, 7 bands, stereo.",
              obj ({ { "tracks", list (name, "none = the whole mix") }, { "fromBar", num ("first bar") }, { "toBar", num ("last bar") }, { "part", str ("a song part's name, instead of bars") } }), {}, true);
        tool ("compare", "Render T and S for the same bars and set the numbers side by side, with a likeness in %.",
              obj ({ { "tracks", list (name, "the part that was made") }, { "against", list (name, "its stem") }, { "fromBar", num ("first bar") }, { "toBar", num ("last bar") } }),
              { "tracks", "against", "fromBar", "toBar" }, true);
        tool ("read_notes", "The MIDI notes of a track as [pitch, start beat from the song start, length in beats, velocity].", obj ({ { "track", name } }), { "track" }, true);
        tool ("write_notes", "Write a MIDI part. Bar n starts at beat (n-1)*4 in 4/4.",
              obj ({ { "track", str ("an instrument track, or \"new\"") },
                     { "notes", list (list (obj ({ { "type", "number" } }), "[pitch, start beat, length in beats, velocity]"), "the notes") },
                     { "replace", boo ("true: the track's MIDI clips are taken off first; with fromBar / toBar only the notes of those bars") },
                     { "fromBar", num ("first bar that is written again") }, { "toBar", num ("last bar that is written again") } }), { "track", "notes" }, false);
        tool ("read_song", "Read all the stems on the arrangement as a song: grid, key, chords bar by bar, sections, every part's notes with how far to trust them. Changes nothing. "
                           "The first step of every rebuild.", obj ({ { "tracks", list (name, "only these stems; none = all") } }), {}, true);
        tool ("align_stems", "Move all the audio clips together so that the stems' bar lines fall on the project's.", obj ({}), {}, false);
        tool ("read_part", "The notes of a part that read_song found, bar by bar.", obj ({ { "part", str ("its name from read_song") }, { "fromBar", num ("first bar") }, { "toBar", num ("last bar") } }), { "part" }, true);
        tool ("write_part", "Write a part that read_song found as MIDI on a track (no bars = the whole song). Much safer than typing its notes.",
              obj ({ { "part", str ("its name from read_song") }, { "track", str ("an instrument track, or \"new\"") }, { "name", str ("the new track's name") }, { "fromBar", num ("first bar") }, { "toBar", num ("last bar") },
                     { "transpose", num ("semitones") }, { "replace", boo ("default true: the track's notes in those bars are taken out first; false: added to what is there") } }), { "part", "track" }, false);
        tool ("check_part", "Compare the notes on a track with a stem, bar by bar: 0-100 and the weak bars.", obj ({ { "track", name }, { "against", list (name, "the stem or stems it plays") } }), { "track", "against" }, true);
        tool ("pick_sound", "Choose a track's sound by ear: the part is played with the user's library sounds and the nearest to the stem goes on the track, level matched. \"choice\" takes another one of the last list.",
              obj ({ { "track", name }, { "part", str ("the part's name from read_song") }, { "query", str ("style words, e.g. analog synth bass") }, { "choice", num ("2 .. 6: another one of the last list") } }), { "track" }, false);
        tool ("drum_kit", "Put a drum kit on a track, chosen by ear from the drum stem, with a layered kick tuned to the key.",
              obj ({ { "track", str ("the drum part's track, or \"new\"") }, { "stem", str ("the drum stem's track") }, { "style", str ("the song's style") } }), { "track", "stem" }, false);
        tool ("groove", "The hits of a drum stem as numbers: counts, positions in the bar, timing against the grid, strength.",
              obj ({ { "track", name }, { "fromBar", num ("first bar") }, { "toBar", num ("last bar") } }), { "track" }, true);
        tool ("inspect", "A plug-in's parameters (name, value, range) and presets.", obj ({ { "track", name }, { "plugin", str ("a plug-in on that track") } }), { "track", "plugin" }, true);
        tool ("find_preset", "Search a plug-in's presets by words (name, category, and sound words when its sounds were learned).",
              obj ({ { "track", name }, { "plugin", str ("a plug-in on that track") }, { "query", str ("words") } }), { "track", "plugin", "query" }, true);
        tool ("find_samples", "Search the user's own sound library.",
              obj ({ { "query", str ("words") }, { "kind", str ("loop, shot or midi") }, { "bpm", num ("tempo") }, { "key", str ("key, e.g. am") }, { "max", num ("how many") } }), { "query" }, true);
        tool ("measure", "How loud each audio track really is.", obj ({}), {}, true);
        return var (out);
    }

    // a tool call as steps of the action list; an empty array: "project"; not an array: unknown tool / wrong arguments
    inline var stepsOf (const String& tool, const var& args)
    {
        static const std::map<String, const char*> one { { "listen", "listen" }, { "compare", "compare" }, { "read_notes", "notes" }, { "write_notes", "notes" }, { "groove", "groove" }, { "read_song", "readSong" }, { "align_stems", "alignStems" }, { "read_part", "readPart" }, { "write_part", "writePart" },
                                                          { "check_part", "checkPart" }, { "pick_sound", "pickSound" }, { "drum_kit", "drumKit" },
                                                          { "inspect", "inspect" }, { "find_preset", "findPreset" }, { "find_samples", "findSamples" }, { "measure", "measure" } };
        if (tool == "project") return Array<var>();
        if (tool == "run")
        {
            auto s = args.getProperty ("steps", var());
            if (s.isString()) s = JSON::parse (s.toString());
            if (s.getArray() == nullptr || s.size() == 0) return {};
            for (auto& x : *s.getArray()) if (! x.isObject() || x.getProperty ("do", var()).toString().isEmpty()) return {};
            return s;
        }
        const auto it = one.find (tool);
        if (it == one.end()) return {};
        auto st = std::make_unique<DynamicObject>();
        st->setProperty ("do", it->second);
        if (auto* o = args.getDynamicObject())
            for (auto& p : o->getProperties()) if (p.name.toString() != "do") st->setProperty (p.name, p.value);
        if (tool == "write_notes" && st->getProperty ("notes").getArray() == nullptr) return {};
        if (tool == "read_notes") st->removeProperty ("notes");
        return Array<var> { var (st.release()) };
    }

    //==========================================================================
    class Server : private Thread
    {
    public:
        using Reply = std::function<void (const String& text, bool isError)>;
        std::function<void (const String& tool, const var& args, Reply)> onCall;      // set before start(); called on the message thread

        Server() : Thread ("Max AI bridge") {}
        ~Server() override { stop(); }

        bool start()
        {
            uint8 raw[24] {};
            {
                FileInputStream r (File ("/dev/urandom"));
                if (! r.openedOk() || r.read (raw, sizeof (raw)) != (int) sizeof (raw)) return false;
            }
            secret = String::toHexString (raw, (int) sizeof (raw), 0);
            if (! listener.createListener (0, "127.0.0.1")) return false;
            port = listener.getBoundPort();
            if (port <= 0) return false;
            live = std::make_shared<Live>(); live->owner = this;
            return startThread();
        }
        void stop()
        {
            if (live != nullptr) { live->open = false; live->owner = nullptr; }       // (message thread: no call can come in after this)
            signalThreadShouldExit();
            listener.close();
            stopThread (4000);
            for (int i = 0; i < 400 && live != nullptr && live->connections.load() > 0; ++i) Thread::sleep (10);
            live = nullptr;
        }

        // the file "claude --mcp-config" reads; only the user can read it (it holds the secret)
        File writeConfig() const
        {
            const auto f = File::createTempFile (".json");
            if (! f.create()) return {};
            ::chmod (f.getFullPathName().toRawUTF8(), 0600);
            const auto v = obj ({ { "mcpServers", obj ({ { "maxstudio", obj ({ { "type", "http" }, { "url", "http://127.0.0.1:" + String (port) + "/mcp" }, { "timeout", 3600000 },
                                    { "headers", obj ({ { "Authorization", "Bearer " + secret } }) } }) } }) } });
            FileOutputStream o (f);
            if (! o.openedOk()) return {};
            o.writeText (JSON::toString (v), false, false, nullptr);
            return f;
        }

    private:
        struct Live { std::atomic<bool> open { true }; std::atomic<int> connections { 0 }; Server* owner = nullptr; };       // owner: message thread only
        struct Wait { WaitableEvent done; CriticalSection lock; String text; bool error = false; };

        void run() override
        {
            while (! threadShouldExit())
            {
                std::unique_ptr<StreamingSocket> s (listener.waitForNextConnection());
                if (s == nullptr) { if (threadShouldExit()) break; Thread::sleep (20); continue; }
                if (threadShouldExit()) break;
                if (live->connections.load() >= 16) continue;
                ++live->connections;
                std::thread ([sock = std::shared_ptr<StreamingSocket> (std::move (s)), l = live, key = secret] { serve (*sock, l, key); --l->connections; }).detach();
            }
        }

        static bool send (StreamingSocket& s, const String& t)
        {
            const char* p = t.toRawUTF8(); int left = (int) t.getNumBytesAsUTF8();
            while (left > 0)
            {
                const int n = s.write (p, jmin (left, 65536));
                if (n <= 0) return false;
                p += n; left -= n;
            }
            return true;
        }
        static void answer (StreamingSocket& s, const String& status, const String& body = {})
        {
            send (s, "HTTP/1.1 " + status + "\r\nContent-Type: application/json\r\nContent-Length: " + String ((int64) body.getNumBytesAsUTF8()) + "\r\nConnection: close\r\n\r\n" + body);
        }
        static String rpc (const var& id, const char* what, const var& v) { return JSON::toString (obj ({ { "jsonrpc", "2.0" }, { "id", id }, { what, v } }), true); }

        static void serve (StreamingSocket& s, std::shared_ptr<Live> live, const String& key)
        {
            // the request: headers, then Content-Length bytes
            MemoryBlock in; int head = -1; int64 need = -1;
            const auto t0 = Time::getMillisecondCounter();
            char buf[16384];
            while (live->open)
            {
                if (Time::getMillisecondCounter() - t0 > 30000) return;
                const int ready = s.waitUntilReady (true, 200);
                if (ready < 0) return;
                if (ready == 0) continue;
                const int n = s.read (buf, (int) sizeof (buf), false);
                if (n <= 0) return;
                in.append (buf, (size_t) n);
                if (in.getSize() > 32 * 1024 * 1024) { answer (s, "413 Payload Too Large"); return; }
                if (head < 0)
                {
                    const std::string_view v ((const char*) in.getData(), in.getSize());
                    const auto p = v.find ("\r\n\r\n");
                    if (p == std::string_view::npos) { if (in.getSize() > 65536) return; continue; }
                    head = (int) p;
                }
                if (need < 0)
                {
                    StringArray lines; lines.addLines (String::fromUTF8 ((const char*) in.getData(), head));
                    String auth, origin; int64 len = 0;
                    for (int i = 1; i < lines.size(); ++i)
                    {
                        const auto k = lines[i].upToFirstOccurrenceOf (":", false, false).trim().toLowerCase(), v = lines[i].fromFirstOccurrenceOf (":", false, false).trim();
                        if (k == "authorization") auth = v; else if (k == "origin") origin = v; else if (k == "content-length") len = v.getLargeIntValue();
                    }
                    if (origin.isNotEmpty()) { answer (s, "403 Forbidden"); return; }                     // a web page has no business here
                    if (auth != "Bearer " + key) { answer (s, "403 Forbidden"); return; }
                    if (lines[0].startsWith ("DELETE ")) { answer (s, "200 OK"); return; }
                    if (! lines[0].startsWith ("POST ")) { answer (s, "405 Method Not Allowed"); return; }
                    if (len <= 0 || len > 32 * 1024 * 1024) { answer (s, "400 Bad Request"); return; }
                    need = len;
                }
                if ((int64) in.getSize() >= head + 4 + need) break;
            }
            if (! live->open || need < 0) return;
            const auto m = JSON::parse (String::fromUTF8 ((const char*) in.getData() + head + 4, (int) need));
            const auto method = m.getProperty ("method", var()).toString();
            const auto params = m.getProperty ("params", var());
            if (method.isEmpty()) { answer (s, "400 Bad Request"); return; }
            if (! m.hasProperty ("id")) { answer (s, "202 Accepted"); return; }                               // a notification
            const var id = m.getProperty ("id", var());
            if (method == "initialize")
            {
                auto ver = params.getProperty ("protocolVersion", var()).toString(); if (ver.isEmpty()) ver = "2025-06-18";
                answer (s, "200 OK", rpc (id, "result", obj ({ { "protocolVersion", ver }, { "capabilities", obj ({ { "tools", obj ({}) } }) },
                                                               { "serverInfo", obj ({ { "name", "maxstudio" }, { "version", ProjectInfo::versionString } }) } })));
            }
            else if (method == "ping") answer (s, "200 OK", rpc (id, "result", obj ({})));
            else if (method == "tools/list") answer (s, "200 OK", rpc (id, "result", obj ({ { "tools", tools() } })));
            else if (method == "tools/call")
            {
                // the answer is an event stream: it starts at once and a line every 10 s keeps it open while a long step runs
                if (! send (s, "HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\nCache-Control: no-cache\r\nConnection: close\r\n\r\n: working\n\n")) return;
                auto w = std::make_shared<Wait>();
                MessageManager::callAsync ([live, w, name = params.getProperty ("name", var()).toString(), args = params.getProperty ("arguments", var())]
                {
                    auto reply = [w] (const String& t, bool e) { { const ScopedLock sl (w->lock); w->text = t; w->error = e; } w->done.signal(); };
                    if (live->owner != nullptr && live->owner->onCall) live->owner->onCall (name, args, reply); else reply ("Max Studio closed this request.", true);
                });
                int ticks = 0;
                while (! w->done.wait (200))
                {
                    if (! live->open) return;
                    if (++ticks % 50 == 0 && ! send (s, ": working\n\n")) return;
                }
                String text; bool err; { const ScopedLock sl (w->lock); text = w->text; err = w->error; }
                send (s, "event: message\ndata: " + rpc (id, "result", obj ({ { "content", Array<var> { obj ({ { "type", "text" }, { "text", text } }) } }, { "isError", err } })) + "\n\n");
            }
            else answer (s, "200 OK", rpc (id, "error", obj ({ { "code", -32601 }, { "message", "Method not found" } })));
        }

        StreamingSocket listener;
        std::shared_ptr<Live> live;
        String secret; int port = 0;
    };

    //==========================================================================
    // Claude Code, running for one request. The callbacks come on the message thread; none after the Session is gone.
    class Session
    {
    public:
        std::function<void (const String&)> onText;                                   // a sentence of Claude's between the tools
        std::function<void (const String&)> onNote;                                   // for the status line ("trying again ...")
        std::function<void (const String& error, const String& sessionId, const String& finalText)> onEnd;

        ~Session() { stop(); }

        bool start (const StringArray& args)
        {
            st->owner = this;
            if (! st->cp.start (args, ChildProcess::wantStdOut | ChildProcess::wantStdErr)) return false;
            st->last = Time::getMillisecondCounter();
            std::thread ([s = st] { read (s); }).detach();
            return true;
        }
        void stop() { st->owner = nullptr; st->stopped = true; st->cp.kill(); }
        uint32 quietMs() const { return Time::getMillisecondCounter() - st->last.load(); }
        void touch() { st->last = Time::getMillisecondCounter(); }

    private:
        struct State { ChildProcess cp; Session* owner = nullptr; std::atomic<bool> stopped { false }; std::atomic<uint32> last { 0 }; };      // owner: message thread only
        std::shared_ptr<State> st = std::make_shared<State>();

        static void post (const std::shared_ptr<State>& s, std::function<void (Session&)> f)
        {
            MessageManager::callAsync ([s, f = std::move (f)] { if (s->owner != nullptr) f (*s->owner); });
        }
        static void read (std::shared_ptr<State> s)
        {
            MemoryOutputStream line; String other, error, sid, result; bool ended = false;
            auto take = [&]
            {
                const auto t = String::fromUTF8 ((const char*) line.getData(), (int) line.getDataSize()).trim(); line.reset();
                if (t.isEmpty()) return;
                const auto v = t.startsWithChar ('{') ? JSON::parse (t) : var();
                if (! v.isObject()) { if (other.length() < 2000) other << t << "\n"; return; }
                const auto type = v.getProperty ("type", var()).toString();
                if (v.hasProperty ("session_id")) sid = v.getProperty ("session_id", var()).toString();
                if (type == "assistant")
                {
                    String said;
                    if (auto* c = v.getProperty ("message", var()).getProperty ("content", var()).getArray())
                        for (auto& x : *c) if (x.getProperty ("type", var()).toString() == "text") said << x.getProperty ("text", var()).toString();
                    said = said.trim();
                    if (said.isNotEmpty() && ! v.hasProperty ("error")) post (s, [said] (Session& o) { if (o.onText) o.onText (said); });
                }
                else if (type == "system" && v.getProperty ("subtype", var()).toString() == "api_retry")
                {
                    const auto n = v.getProperty ("attempt", var()).toString();
                    post (s, [n] (Session& o) { if (o.onNote) o.onNote ("Claude is busy - trying again (" + n + ")"); });
                }
                else if (type == "system" && v.getProperty ("subtype", var()).toString() == "init")
                {
                    if (auto* m = v.getProperty ("mcp_servers", var()).getArray())
                        for (auto& x : *m) if (x.getProperty ("status", var()).toString() == "failed") error = "Claude Code could not reach Max Studio's tools. Ask again; if it stays, update Claude Code.";
                }
                else if (type == "result")
                {
                    ended = true;
                    result = v.getProperty ("result", var()).toString();
                    const auto sub = v.getProperty ("subtype", var()).toString();
                    if ((bool) v.getProperty ("is_error", false) || sub.startsWith ("error")) error = "Claude Code: " + (result.isNotEmpty() ? result : sub);
                }
            };
            char c;
            while (s->cp.readProcessOutput (&c, 1) == 1)          // (one byte at a time: a larger read waits until the block is full)
            {
                if (c == '\n') { s->last = Time::getMillisecondCounter(); take(); }
                else line.writeByte (c);
            }
            take();
            if (! ended && error.isEmpty()) error = other.isNotEmpty() ? "Claude Code: " + other.trim().substring (0, 300) : String ("Claude Code ended without an answer.");
            if (error.containsIgnoreCase ("/login") || error.containsIgnoreCase ("not logged in") || error.containsIgnoreCase ("authenticat"))
                error = "Claude is not signed in: Settings > Max AI > \"Sign in with Claude\" (the browser opens), then ask again. Or type an API key there. (Claude Code said: "
                      + error.replace ("Claude Code: ", "").substring (0, 160) + ")";
            if (! s->stopped) post (s, [error, sid, result] (Session& o) { if (o.onEnd) o.onEnd (error, sid, result); });
        }
    };

    inline StringArray command (const File& exe, const File& config, const String& system, const String& user, const String& resume)
    {
        const auto home = File::getSpecialLocation (File::userHomeDirectory);
        StringArray a { "/bin/sh", "-c", "exec \"$@\" < /dev/null", "sh",                         // (nothing to read: else it waits 3 s for it)
                        "/usr/bin/env", "-u", "ANTHROPIC_API_KEY",
                        "PATH=" + home.getChildFile (".local/bin").getFullPathName() + ":/opt/homebrew/bin:/usr/local/bin:/usr/bin:/bin",
                        // a long step (learn the sounds, stems) must not be moved to the background: its result would be lost
                        "CLAUDE_CODE_MCP_AUTO_BACKGROUND_MS=0", "CLAUDE_CODE_MCP_TOOL_IDLE_TIMEOUT=0", "ENABLE_TOOL_SEARCH=false", "MAX_MCP_OUTPUT_TOKENS=100000",
                        exe.getFullPathName(), "-p", user, "--system-prompt", system, "--output-format", "stream-json", "--verbose", "--include-partial-messages",
                        "--model", Prefs::choice ("ai.model") == 1 ? "opus" : "sonnet",
                        "--strict-mcp-config", "--mcp-config", config.getFullPathName(), "--setting-sources=", "--tools=", "--disable-slash-commands",
                        "--permission-mode", "dontAsk", "--allowedTools", "mcp__maxstudio" };
        if (resume.isNotEmpty()) { a.add ("--resume"); a.add (resume); }
        return a;
    }
}
}
