#include "maxscript/Sandbox.h"
#include "maxscript/Api.h"
#include <algorithm>
extern "C++" {
#include "lua.h"
#include "lauxlib.h"
#include "lualib.h"
}
#include <cstdlib>
#include <cstring>

namespace maxscript
{
    namespace
    {
        struct Mem { std::size_t used = 0, limit = 0; };
        void* allocate (void* ud, void* ptr, std::size_t osize, std::size_t nsize)
        {
            auto* m = (Mem*) ud;
            if (nsize == 0) { if (ptr != nullptr) m->used -= osize; std::free (ptr); return nullptr; }
            const std::size_t old = ptr != nullptr ? osize : 0;        // (for a new block osize is a type tag, not a size)
            if (m->used - old + nsize > m->limit) return nullptr;
            void* p = std::realloc (ptr, nsize);
            if (p != nullptr) m->used = m->used - old + nsize;
            return p;
        }

        struct Ctx { Host* host = nullptr; long long left = 0; };          // kept in the state's extra space: every coroutine gets a copy of the pointer
        Ctx& ctx (lua_State* L) { return **(Ctx**) lua_getextraspace (L); }

        void countHook (lua_State* L, lua_Debug*)
        {
            auto& c = ctx (L);
            c.left -= 1000;
            if (c.left <= 0) luaL_error (L, "the script ran too long and was stopped");
        }

        int index1 (lua_State* L, int arg, int count)
        {
            const lua_Integer i = luaL_checkinteger (L, arg);
            if (i < 1 || i > count) luaL_error (L, "no track %d (the project has %d)", (int) i, count);
            return (int) i - 1;
        }

        int l_tracks (lua_State* L)
        {
            const auto list = ctx (L).host->tracks();
            lua_createtable (L, (int) list.size(), 0);
            int n = 0;
            for (auto& t : list)
            {
                lua_createtable (L, 0, 5);
                lua_pushinteger (L, t.index + 1); lua_setfield (L, -2, "index");
                lua_pushlstring (L, t.name.data(), t.name.size()); lua_setfield (L, -2, "name");
                lua_pushnumber (L, t.volumeDb); lua_setfield (L, -2, "volumeDb");
                lua_pushboolean (L, t.mute); lua_setfield (L, -2, "mute");
                lua_pushboolean (L, t.solo); lua_setfield (L, -2, "solo");
                lua_rawseti (L, -2, ++n);
            }
            return 1;
        }
        int trackCount (lua_State* L) { return (int) ctx (L).host->tracks().size(); }

        int l_setTrackName (lua_State* L)
        {
            const int i = index1 (L, 1, trackCount (L)); std::size_t len = 0; const char* s = luaL_checklstring (L, 2, &len);
            lua_pushboolean (L, ctx (L).host->setTrackName (i, std::string (s, len))); return 1;
        }
        int l_setTrackVolumeDb (lua_State* L)
        {
            const int i = index1 (L, 1, trackCount (L));
            lua_pushboolean (L, ctx (L).host->setTrackVolumeDb (i, luaL_checknumber (L, 2))); return 1;
        }
        int l_setTrackMute (lua_State* L)
        {
            const int i = index1 (L, 1, trackCount (L)); luaL_checktype (L, 2, LUA_TBOOLEAN);
            lua_pushboolean (L, ctx (L).host->setTrackMute (i, lua_toboolean (L, 2) != 0)); return 1;
        }
        int l_setTrackSolo (lua_State* L)
        {
            const int i = index1 (L, 1, trackCount (L)); luaL_checktype (L, 2, LUA_TBOOLEAN);
            lua_pushboolean (L, ctx (L).host->setTrackSolo (i, lua_toboolean (L, 2) != 0)); return 1;
        }
        int l_cursor (lua_State* L) { lua_pushnumber (L, ctx (L).host->cursor()); return 1; }
        int l_setCursor (lua_State* L) { lua_pushboolean (L, ctx (L).host->setCursor (luaL_checknumber (L, 1))); return 1; }
        int l_tempo (lua_State* L) { lua_pushnumber (L, ctx (L).host->tempo()); return 1; }
        int l_addMarker (lua_State* L)
        {
            const double t = luaL_checknumber (L, 1); std::size_t len = 0; const char* s = luaL_optlstring (L, 2, "", &len);
            lua_pushboolean (L, ctx (L).host->addMarker (t, std::string (s, len))); return 1;
        }
        int l_log (lua_State* L)
        {
            std::string line;
            const int n = lua_gettop (L);
            for (int i = 1; i <= n; ++i)
            {
                std::size_t len = 0; const char* s = luaL_tolstring (L, i, &len);
                if (i > 1) line += '\t';
                line.append (s, len);
                lua_pop (L, 1);
            }
            ctx (L).host->log (line);
            return 0;
        }


        // --- clips, plug-ins, parameters ---
        int pluginCount (lua_State* L, int track) { return (int) ctx (L).host->plugins (track).size(); }
        int clipCount (lua_State* L, int track) { return (int) ctx (L).host->clips (track).size(); }
        int index2 (lua_State* L, int arg, int count, const char* what, int track)
        {
            const lua_Integer i = luaL_checkinteger (L, arg);
            if (i < 1 || i > count) luaL_error (L, "no %s %d on track %d (it has %d)", what, (int) i, track + 1, count);
            return (int) i - 1;
        }
        void pushStr (lua_State* L, const std::string& s, const char* key) { lua_pushlstring (L, s.data(), s.size()); lua_setfield (L, -2, key); }

        int l_clips (lua_State* L)
        {
            const int t = index1 (L, 1, trackCount (L));
            const auto list = ctx (L).host->clips (t);
            lua_createtable (L, (int) list.size(), 0);
            int n = 0;
            for (auto& c : list)
            {
                lua_createtable (L, 0, 7);
                lua_pushinteger (L, c.index + 1); lua_setfield (L, -2, "index");
                pushStr (L, c.name, "name");
                lua_pushnumber (L, c.start); lua_setfield (L, -2, "start");
                lua_pushnumber (L, c.length); lua_setfield (L, -2, "length");
                lua_pushboolean (L, c.mute); lua_setfield (L, -2, "mute");
                lua_pushnumber (L, c.gainDb); lua_setfield (L, -2, "gainDb");
                lua_pushboolean (L, c.isMidi); lua_setfield (L, -2, "isMidi");
                lua_rawseti (L, -2, ++n);
            }
            return 1;
        }
        // (a clip function: track and clip checked against what the host has, then the call)
        template <typename F> int clipCall (lua_State* L, F f)
        {
            const int t = index1 (L, 1, trackCount (L));
            const int c = index2 (L, 2, clipCount (L, t), "clip", t);
            lua_pushboolean (L, f (*ctx (L).host, t, c)); return 1;
        }
        int l_setClipMute (lua_State* L) { luaL_checktype (L, 3, LUA_TBOOLEAN); const bool b = lua_toboolean (L, 3) != 0; return clipCall (L, [b] (Host& h, int t, int c) { return h.setClipMute (t, c, b); }); }
        int l_setClipGainDb (lua_State* L) { const double d = luaL_checknumber (L, 3); return clipCall (L, [d] (Host& h, int t, int c) { return h.setClipGainDb (t, c, d); }); }
        int l_moveClip (lua_State* L) { const double s = luaL_checknumber (L, 3); return clipCall (L, [s] (Host& h, int t, int c) { return h.moveClip (t, c, s); }); }
        int l_splitClip (lua_State* L) { const double s = luaL_checknumber (L, 3); return clipCall (L, [s] (Host& h, int t, int c) { return h.splitClip (t, c, s); }); }
        int l_deleteClip (lua_State* L) { return clipCall (L, [] (Host& h, int t, int c) { return h.deleteClip (t, c); }); }

        int l_plugins (lua_State* L)
        {
            const int t = index1 (L, 1, trackCount (L));
            const auto list = ctx (L).host->plugins (t);
            lua_createtable (L, (int) list.size(), 0);
            int n = 0;
            for (auto& p : list)
            {
                lua_createtable (L, 0, 3);
                lua_pushinteger (L, p.index + 1); lua_setfield (L, -2, "index");
                pushStr (L, p.name, "name");
                lua_pushboolean (L, p.enabled); lua_setfield (L, -2, "enabled");
                lua_rawseti (L, -2, ++n);
            }
            return 1;
        }
        int l_setPluginEnabled (lua_State* L)
        {
            const int t = index1 (L, 1, trackCount (L));
            const int p = index2 (L, 2, pluginCount (L, t), "plug-in", t);
            luaL_checktype (L, 3, LUA_TBOOLEAN);
            lua_pushboolean (L, ctx (L).host->setPluginEnabled (t, p, lua_toboolean (L, 3) != 0)); return 1;
        }
        int l_params (lua_State* L)
        {
            const int t = index1 (L, 1, trackCount (L));
            const int p = index2 (L, 2, pluginCount (L, t), "plug-in", t);
            const auto list = ctx (L).host->params (t, p);
            lua_createtable (L, (int) list.size(), 0);
            int n = 0;
            for (auto& q : list)
            {
                lua_createtable (L, 0, 4);
                lua_pushinteger (L, q.index + 1); lua_setfield (L, -2, "index");
                pushStr (L, q.name, "name");
                lua_pushnumber (L, q.value); lua_setfield (L, -2, "value");
                pushStr (L, q.text, "text");
                lua_rawseti (L, -2, ++n);
            }
            return 1;
        }
        std::string lower (std::string s) { std::transform (s.begin(), s.end(), s.begin(), [] (unsigned char c) { return (char) std::tolower (c); }); return s; }
        int l_setParam (lua_State* L)
        {
            const int t = index1 (L, 1, trackCount (L));
            const int p = index2 (L, 2, pluginCount (L, t), "plug-in", t);
            const auto list = ctx (L).host->params (t, p);
            int q = -1;
            if (lua_type (L, 3) == LUA_TSTRING)
            {
                std::size_t len = 0; const char* raw = lua_tolstring (L, 3, &len); const std::string want = lower (std::string (raw, len));
                for (auto& item : list) if (lower (item.name) == want) { q = item.index; break; }
                if (q < 0) luaL_error (L, "this plug-in has no parameter named '%s'", want.c_str());
            }
            else
            {
                const lua_Integer i = luaL_checkinteger (L, 3);
                if (i < 1 || i > (lua_Integer) list.size()) luaL_error (L, "no parameter %d (the plug-in has %d)", (int) i, (int) list.size());
                q = list[(std::size_t) i - 1].index;
            }
            const double v = luaL_checknumber (L, 4);
            if (v < 0.0 || v > 1.0) luaL_error (L, "a parameter value is between 0 and 1 (got %f)", v);
            lua_pushboolean (L, ctx (L).host->setParam (t, p, q, v)); return 1;
        }

        struct Dump { std::vector<std::uint8_t> bytes; };
        int writer (lua_State*, const void* p, std::size_t sz, void* ud)
        {
            auto& d = *(Dump*) ud; auto* b = (const std::uint8_t*) p;
            d.bytes.insert (d.bytes.end(), b, b + sz); return 0;
        }

        void openSafe (lua_State* L)
        {
            struct Lib { const char* name; lua_CFunction open; };
            const Lib libs[] = { { LUA_GNAME, luaopen_base }, { LUA_COLIBNAME, luaopen_coroutine }, { LUA_TABLIBNAME, luaopen_table },
                                 { LUA_STRLIBNAME, luaopen_string }, { LUA_MATHLIBNAME, luaopen_math }, { LUA_UTF8LIBNAME, luaopen_utf8 } };
            for (auto& l : libs) { luaL_requiref (L, l.name, l.open, 1); lua_pop (L, 1); }
            for (const char* name : { "dofile", "loadfile", "load", "collectgarbage" }) { lua_pushnil (L); lua_setglobal (L, name); }
            lua_getglobal (L, "string"); lua_pushnil (L); lua_setfield (L, -2, "dump"); lua_pop (L, 1);
            lua_pushcfunction (L, l_log); lua_setglobal (L, "print");

            const luaL_Reg fns[] = { { "tracks", l_tracks }, { "setTrackName", l_setTrackName }, { "setTrackVolumeDb", l_setTrackVolumeDb },
                                     { "setTrackMute", l_setTrackMute }, { "setTrackSolo", l_setTrackSolo }, { "clips", l_clips }, { "setClipMute", l_setClipMute }, { "setClipGainDb", l_setClipGainDb },
                                     { "moveClip", l_moveClip }, { "splitClip", l_splitClip }, { "deleteClip", l_deleteClip }, { "plugins", l_plugins },
                                     { "setPluginEnabled", l_setPluginEnabled }, { "params", l_params }, { "setParam", l_setParam }, { "cursor", l_cursor },
                                     { "setCursor", l_setCursor }, { "tempo", l_tempo }, { "addMarker", l_addMarker }, { "log", l_log }, { nullptr, nullptr } };
            luaL_newlib (L, fns); lua_pushinteger (L, apiVersion); lua_setfield (L, -2, "apiVersion"); lua_setglobal (L, "max");
        }
    }

    RunResult run (const std::string& source, const std::string& scriptName, Host& host, const Limits& limits)
    {
        RunResult r;
        Mem mem; mem.limit = limits.maxMemory;
        lua_State* L = lua_newstate (allocate, &mem);
        if (L == nullptr) { r.error = "Lua could not start"; return r; }
        Ctx c; c.host = &host; c.left = limits.maxInstructions;
        Ctx* cp = &c; std::memcpy (lua_getextraspace (L), &cp, sizeof cp);
        host.beginUndo (scriptName);
        try
        {
            openSafe (L);
            lua_sethook (L, countHook, LUA_MASKCOUNT, 1000);
            const std::string chunk = "=" + scriptName;
            if (luaL_loadbufferx (L, source.data(), source.size(), chunk.c_str(), "t") != LUA_OK || lua_pcall (L, 0, 0, 0) != LUA_OK)
            {
                const char* m = lua_tostring (L, -1);
                r.error = m != nullptr ? m : (mem.used >= mem.limit ? "not enough memory" : "the script failed");
            }
            else r.ok = true;
        }
        catch (...) { r.error = "the script failed"; r.ok = false; }
        host.endUndo (r.ok);
        lua_close (L);
        return r;
    }

    std::vector<std::uint8_t> functionKey (const std::string& source, std::string* error)
    {
        Mem mem; mem.limit = 64u << 20;
        lua_State* L = lua_newstate (allocate, &mem);
        Dump d;
        if (L == nullptr) return {};
        if (luaL_loadbufferx (L, source.data(), source.size(), "=?", "t") != LUA_OK)
        {
            if (error != nullptr) { const char* m = lua_tostring (L, -1); *error = m != nullptr ? m : "does not compile"; }
        }
        else lua_dump (L, writer, &d, 1);
        lua_close (L);
        return std::move (d.bytes);
    }
}

namespace maxscript
{
    Compat checkCompat (const std::string& source)
    {
        Compat c;
        std::string err;
        if (functionKey (source, &err).empty()) { c.ok = false; c.reason = "does not compile: " + err; return c; }
        Host empty;
        Limits lim; lim.maxInstructions = 500'000; lim.maxMemory = 8u << 20;
        const auto r = run (source, "check", empty, lim);
        if (r.ok) return c;
        // the first name Lua says is nil: "(global 'x')", "(field 'x')", "(method 'x')"
        for (const char* kind : { "global", "field", "method" })
        {
            const std::string key = std::string ("(") + kind + " '";
            const auto at = r.error.find (key);
            if (at == std::string::npos) continue;
            const auto from = at + key.size(), to = r.error.find ('\'', from);
            if (to == std::string::npos) continue;
            const std::string name = r.error.substr (from, to - from);
            // names the script may legitimately find nil in its own code are only global / field reads of Max Script's world
            const auto known = apiNames();
            if (std::find (known.begin(), known.end(), name) != known.end()) continue;
            c.ok = false;
            c.reason = std::string ("uses '") + name + "', which Max Script does not have";
            return c;
        }
        return c;
    }
}
