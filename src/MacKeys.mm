#import <AppKit/AppKit.h>
#include "MacKeys.h"

static std::function<bool (const MacKeyEvent&)> gKeyHandler;

void maxInstallKeyMonitor (std::function<bool (const MacKeyEvent&)> handler)
{
    static id monitor = nil;
    gKeyHandler = std::move (handler);
    if (monitor != nil) return;
    monitor = [NSEvent addLocalMonitorForEventsMatchingMask: NSEventMaskKeyDown
                                                    handler: ^NSEvent* (NSEvent* e)
    {
        if (! gKeyHandler) return e;
        auto f = [e modifierFlags];
        MacKeyEvent k { (int) [e keyCode],
                        (f & NSEventModifierFlagOption) != 0,
                        (f & NSEventModifierFlagCommand) != 0,
                        (f & NSEventModifierFlagShift) != 0,
                        (f & NSEventModifierFlagControl) != 0,
                        (f & NSEventModifierFlagNumericPad) != 0 };
        return gKeyHandler (k) ? nil : e;
    }];
}

bool maxIsKeyDown (int keyCode)
{
    return CGEventSourceKeyState (kCGEventSourceStateCombinedSessionState, (CGKeyCode) keyCode);
}

bool maxIsMouseDown()
{
    return CGEventSourceButtonState (kCGEventSourceStateCombinedSessionState, kCGMouseButtonLeft);
}
