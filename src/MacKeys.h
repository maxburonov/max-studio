#pragma once
#include <functional>
#include <chrono>

// macOS: sees every key press of the app before it is delivered, even the ones that go
// into a plugin's own window (which never reach JUCE). The handler gets the hardware key
// code (top-row digits and numpad digits are different keys) and returns true to swallow it.
struct MacKeyEvent { int keyCode = 0; bool alt = false, cmd = false, shift = false, ctrl = false, numpad = false; bool repeat = false; double time = 0; };   // time: seconds since boot

#if defined (__APPLE__)
void maxInstallKeyMonitor (std::function<bool (const MacKeyEvent&)> handler);
// the window's title bar in a colour of ours (the top bar's), dark or light title text (as Logic's grey window)
void maxSetTitleBar (void* nativeView, unsigned int argb, bool darkAppearance);
// the key / mouse state straight from the window server: works even while a plugin holds the mouse in its own
// tracking loop (e.g. holding a band's "listen" button in an EQ), when no key event reaches the app
bool maxIsKeyDown (int keyCode);
bool maxIsMouseDown();
double maxUptime();          // seconds since boot (the clock of key events, the same in every process)
bool maxFrontIsUs();         // Max Studio or one of its Intel plugin helpers is the frontmost app
// a thread that watches Space in the window server (every 4 ms). A new press while the left mouse button is held
// (a plugin's own mouse loop, e.g. an EQ band's "listen" button) calls onPress(when) on the main thread - inside
// whatever run-loop mode the plugin's loop runs, so it arrives even while that loop is going. log() gets a line
// for every Space down / up the thread sees (diagnostics)
void maxStartSpaceWatcher (std::function<void (double)> onPress, std::function<void (const char*)> log);
#else
inline void maxStartSpaceWatcher (std::function<void (double)>, std::function<void (const char*)>) {}
inline void maxInstallKeyMonitor (std::function<bool (const MacKeyEvent&)>) {}
inline void maxSetTitleBar (void*, unsigned int, bool) {}
inline bool maxIsKeyDown (int) { return false; }
inline bool maxIsMouseDown() { return false; }
inline double maxUptime() { return std::chrono::duration<double> (std::chrono::steady_clock::now().time_since_epoch()).count(); }
inline bool maxFrontIsUs() { return true; }
#endif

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
