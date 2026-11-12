#import <AppKit/AppKit.h>
#include "MacKeys.h"
#include <unistd.h>
#include <thread>
#include <memory>
#include <string>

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
                        (f & NSEventModifierFlagNumericPad) != 0,
                        (bool) [e isARepeat], (double) [e timestamp], (__bridge void*) e };
        return gKeyHandler (k) ? nil : e;
    }];
}

bool maxSendKeyToPluginViewUnderMouse (void* nsEvent)
{
    NSEvent* e = (__bridge NSEvent*) nsEvent;
    NSWindow* w = e != nil ? [e window] : nil;
    if (w == nil) w = [NSApp keyWindow];
    if (w == nil || [w contentView] == nil) return false;
    NSView* content = [w contentView];
    const NSPoint inWindow = [w mouseLocationOutsideOfEventStream];
    NSView* sup = [content superview];
    NSView* hit = [content hitTest: sup != nil ? [sup convertPoint: inWindow fromView: nil] : inWindow];
    // the deepest view that is not one of JUCE's own (JUCE's views' class names start with "JUCE")
    for (NSView* v = hit; v != nil && v != content; v = [v superview])
    {
        if ([NSStringFromClass ([v class]) hasPrefix: @"JUCE"]) return false;     // our own component: not a plug-in
        if ([v acceptsFirstResponder])
        {
            [w makeFirstResponder: v];
            [v keyDown: e];
            return true;
        }
    }
    return false;
}

bool maxIsKeyDown (int keyCode)
{
    return CGEventSourceKeyState (kCGEventSourceStateCombinedSessionState, (CGKeyCode) keyCode);
}

bool maxIsMouseDown()
{
    return CGEventSourceButtonState (kCGEventSourceStateCombinedSessionState, kCGMouseButtonLeft);
}

double maxUptime() { return [[NSProcessInfo processInfo] systemUptime]; }

void maxStartSpaceWatcher (std::function<void (double)> onPress, std::function<void (const char*)> log)
{
    static bool started = false;
    if (started) return;
    started = true;
    auto press = std::make_shared<std::function<void (double)>> (std::move (onPress));
    auto lg = std::make_shared<std::function<void (const char*)>> (std::move (log));
    std::thread ([press, lg]
    {
        bool was = false;
        for (;;)
        {
            usleep (4000);
            const bool down = CGEventSourceKeyState (kCGEventSourceStateCombinedSessionState, (CGKeyCode) 49);
            if (down == was) continue;
            was = down;
            const bool mouse = CGEventSourceButtonState (kCGEventSourceStateCombinedSessionState, kCGMouseButtonLeft);
            const double t = [[NSProcessInfo processInfo] systemUptime];
            CFRunLoopRef main = CFRunLoopGetMain();
            CFStringRef mode = CFRunLoopCopyCurrentMode (main);
            char modeName[128] = "(not running)";
            if (mode != nullptr) CFStringGetCString (mode, modeName, sizeof (modeName), kCFStringEncodingUTF8);
            char line[256];
            snprintf (line, sizeof (line), "watcher: space %s, mouse %s, main loop mode %s", down ? "DOWN" : "up", mouse ? "held" : "free", modeName);
            auto text = std::make_shared<std::string> (line);
            const bool fire = down && mouse;
            CFRunLoopPerformBlock (main, mode != nullptr ? (CFTypeRef) mode : (CFTypeRef) kCFRunLoopCommonModes, ^{
                if (*lg) (*lg) (text->c_str());
                if (fire && *press) (*press) (t);
            });
            CFRunLoopWakeUp (main);
            if (mode != nullptr) CFRelease (mode);
        }
    }).detach();
}

bool maxFrontIsUs()
{
    NSRunningApplication* front = [[NSWorkspace sharedWorkspace] frontmostApplication];
    if (front == nil) return false;
    if ([front processIdentifier] == getpid()) return true;
    NSString* path = [[front executableURL] path];
    return path != nil && [path hasSuffix: @"/Max Bridge"];
}

void maxSetTitleBar (void* nativeView, unsigned int argb, bool darkAppearance)
{
    NSView* view = (NSView*) nativeView;
    NSWindow* w = view != nil ? [view window] : nil;
    if (w == nil) return;
    w.titlebarAppearsTransparent = YES;           // the title bar shows the window's own colour
    w.titleVisibility = NSWindowTitleHidden;      // no "Max Studio - Untitled" text: one even strip, as Logic
    if (@available (macOS 11.0, *)) w.titlebarSeparatorStyle = NSTitlebarSeparatorStyleNone;
    w.backgroundColor = [NSColor colorWithSRGBRed: ((argb >> 16) & 255) / 255.0 green: ((argb >> 8) & 255) / 255.0
                                              blue: (argb & 255) / 255.0 alpha: 1.0];
    w.appearance = [NSAppearance appearanceNamed: darkAppearance ? NSAppearanceNameDarkAqua : NSAppearanceNameAqua];
}
