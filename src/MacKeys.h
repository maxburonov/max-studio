#pragma once
#include <functional>
#include <chrono>

// macOS: sees every key press of the app before it is delivered, even the ones that go
// into a plugin's own window (which never reach JUCE). The handler gets the hardware key
// code (top-row digits and numpad digits are different keys) and returns true to swallow it.
struct MacKeyEvent { int keyCode = 0; bool alt = false, cmd = false, shift = false, ctrl = false, numpad = false; bool repeat = false; double time = 0; void* nsEvent = nullptr; bool typing = false; };   // time: seconds since boot; nsEvent: the NSEvent (Mac); typing: a native text field has the keyboard (2026-12-26)

#if defined (__APPLE__)
void maxInstallKeyMonitor (std::function<bool (const MacKeyEvent&)> handler);
// the window's title bar in a colour of ours (the top bar's), dark or light title text (as Logic's grey window)
void maxSetTitleBar (void* nativeView, unsigned int argb, bool darkAppearance);
// (2026-11-25, TODO 370) glass: the window becomes see-through and a blurred copy of what is behind it (the system's own
// vibrancy) is put under our drawing; the title bar is transparent, the three window dots stay the system's. Our content must
// not paint an opaque background (Glass::Window paints only a tint). Safe to call twice on one window.
void maxSetGlass (void* nativeView, bool darkAppearance);
// the same blur for a borderless pop-up window (a menu, a tooltip, an alert): only a rounded rectangle, `inset` points in from
// every edge (the window keeps its own transparent margin and drawn shadow), `radius` points round. Safe to call twice.
void maxSetGlassPane (void* nativeView, float inset, float radius);
// the key / mouse state straight from the window server: works even while a plugin holds the mouse in its own
// tracking loop (e.g. holding a band's "listen" button in an EQ), when no key event reaches the app
bool maxIsKeyDown (int keyCode);
bool maxIsMouseDown();
double maxUptime();          // seconds since boot (the clock of key events, the same in every process)
void maxJobDone();           // a short system sound and one jump of the Dock icon
bool maxFrontIsUs();         // Max Studio or one of its Intel plugin helpers is the frontmost app
// a thread that watches Space in the window server (every 4 ms). A new press while the left mouse button is held
// (a plugin's own mouse loop, e.g. an EQ band's "listen" button) calls onPress(when) on the main thread - inside
// whatever run-loop mode the plugin's loop runs, so it arrives even while that loop is going. log() gets a line
// for every Space down / up the thread sees (diagnostics)
void maxStartSpaceWatcher (std::function<void (double)> onPress, std::function<void (const char*)> log);
// (2026-11-13) a key press handed straight to the plugin's own view under the mouse (a plug-in docked in our window,
// e.g. Melodyne's ARA panel: its F1..F7 tools), not to our shortcuts; false when no plug-in view is under the mouse
bool maxSendKeyToPluginViewUnderMouse (void* nsEvent);
// (2026-11-17, Quick FX pictures) a picture of a rectangle of one of our own windows (the one nativeView is in; x y w h in
// screen points, top-left origin), written as PNG; false when it can't be taken. The window server's own image, so plug-in
// views drawn with Metal / OpenGL come out too
bool maxSnapshotWindowRect (void* nativeView, int x, int y, int w, int h, const char* pngPath);
// (2026-12-26, app-13) the Mac does not go to sleep while a song plays, records or renders, also with another app in front
void maxKeepAwake (bool on);
#else
inline void maxKeepAwake (bool) {}
inline bool maxSnapshotWindowRect (void*, int, int, int, int, const char*) { return false; }
inline bool maxSendKeyToPluginViewUnderMouse (void*) { return false; }
inline void maxStartSpaceWatcher (std::function<void (double)>, std::function<void (const char*)>) {}
inline void maxInstallKeyMonitor (std::function<bool (const MacKeyEvent&)>) {}
inline void maxSetTitleBar (void*, unsigned int, bool) {}
inline void maxSetGlass (void*, bool) {}
inline void maxSetGlassPane (void*, float, float) {}
inline bool maxIsKeyDown (int) { return false; }
inline bool maxIsMouseDown() { return false; }
inline double maxUptime() { return std::chrono::duration<double> (std::chrono::steady_clock::now().time_since_epoch()).count(); }
inline void maxJobDone() {}
inline bool maxFrontIsUs() { return true; }
#endif

// F1..F12 (mac virtual key codes)
inline bool macIsFunctionKey (int keyCode)
{
    switch (keyCode) { case 122: case 120: case 99: case 118: case 96: case 97: case 98: case 100: case 101: case 109: case 103: case 111: return true; default: return false; }
}

// top-row digit for a mac virtual key code (-1 = not a top-row digit)
inline int macTopRowDigit (int keyCode)
{
    switch (keyCode)
    {
        case 18: return 1; case 19: return 2; case 20: return 3; case 21: return 4; case 23: return 5;
        case 22: return 6; case 26: return 7; case 28: return 8; case 25: return 9; case 29: return 0;
        default: return -1;
    }
}
