#pragma once
#include <functional>

// macOS: sees every key press of the app before it is delivered, even the ones that go
// into a plugin's own window (which never reach JUCE). The handler gets the hardware key
// code (top-row digits and numpad digits are different keys) and returns true to swallow it.
struct MacKeyEvent { int keyCode; bool alt, cmd, shift, ctrl, numpad; };

#if defined (__APPLE__)
void maxInstallKeyMonitor (std::function<bool (const MacKeyEvent&)> handler);
// the key / mouse state straight from the window server: works even while a plugin holds the mouse in its own
// tracking loop (e.g. holding a band's "listen" button in an EQ), when no key event reaches the app
bool maxIsKeyDown (int keyCode);
bool maxIsMouseDown();
#else
inline void maxInstallKeyMonitor (std::function<bool (const MacKeyEvent&)>) {}
inline bool maxIsKeyDown (int) { return false; }
inline bool maxIsMouseDown() { return false; }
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
