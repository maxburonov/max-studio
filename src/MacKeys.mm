#import <AppKit/AppKit.h>
#include "MacKeys.h"
#include <unistd.h>
#include <thread>
#include <memory>
#include <string>
#include <dlfcn.h>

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
                        (bool) [e isARepeat], (double) [e timestamp], (__bridge void*) e,
                        (bool) [[[e window] firstResponder] isKindOfClass: [NSText class]] };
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

void maxJobDone()
{
    [[NSSound soundNamed: @"Glass"] play];
    [NSApp requestUserAttention: NSInformationalRequest];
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

void maxSetGlass (void* nativeView, bool darkAppearance)
{
    NSView* view = (NSView*) nativeView;
    NSWindow* w = view != nil ? [view window] : nil;
    if (w == nil) return;
    w.opaque = NO;
    w.backgroundColor = [NSColor clearColor];
    w.titlebarAppearsTransparent = YES;
    if (@available (macOS 11.0, *)) w.titlebarSeparatorStyle = NSTitlebarSeparatorStyleNone;
    w.appearance = [NSAppearance appearanceNamed: darkAppearance ? NSAppearanceNameDarkAqua : NSAppearanceNameAqua];
    // the window's frame view holds the content view (JUCE's); the blur goes into the same frame view, BELOW the content view,
    // so JUCE's drawing stays on top of it (a subview of JUCE's own view would cover our drawing)
    NSView* content = w.contentView;
    NSView* frame = content != nil ? content.superview : nil;
    if (frame == nil) return;
    for (NSView* v in frame.subviews)
        if ([v.identifier isEqualToString: @"MaxGlassBackdrop"]) return;        // already done
    NSVisualEffectView* fx = [[NSVisualEffectView alloc] initWithFrame: frame.bounds];
    fx.identifier = @"MaxGlassBackdrop";
    fx.material = NSVisualEffectMaterialHUDWindow;
    fx.blendingMode = NSVisualEffectBlendingModeBehindWindow;
    fx.state = NSVisualEffectStateActive;
    fx.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
    [frame addSubview: fx positioned: NSWindowBelow relativeTo: content];
    [fx release];                                 // (c10-19: the window's frame view holds it)
}

void maxSetGlassPane (void* nativeView, float inset, float radius)
{
    NSView* view = (NSView*) nativeView;
    NSWindow* w = view != nil ? [view window] : nil;
    if (w == nil) return;
    w.opaque = NO;
    w.backgroundColor = [NSColor clearColor];
    w.appearance = [NSAppearance appearanceNamed: NSAppearanceNameDarkAqua];
    NSView* content = w.contentView;
    NSView* frame = content != nil ? content.superview : nil;
    if (frame == nil) return;
    for (NSView* v in frame.subviews)
        if ([v.identifier isEqualToString: @"MaxGlassPane"]) return;
    NSVisualEffectView* fx = [[NSVisualEffectView alloc] initWithFrame: NSInsetRect (frame.bounds, inset, inset)];
    fx.identifier = @"MaxGlassPane";
    fx.material = NSVisualEffectMaterialHUDWindow;
    fx.blendingMode = NSVisualEffectBlendingModeBehindWindow;
    fx.state = NSVisualEffectStateActive;
    fx.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
    fx.wantsLayer = YES;
    fx.layer.cornerRadius = radius;
    fx.layer.masksToBounds = YES;
    [frame addSubview: fx positioned: NSWindowBelow relativeTo: content];
    [fx release];
}

// CGWindowListCreateImage is looked up at run time: newer SDKs mark it obsolete (ScreenCaptureKit replaces it), but it
// still pictures the app's own windows; if it is gone, the view draws itself into a bitmap instead (blank for Metal views)
bool maxSnapshotWindowRect (void* nativeView, int x, int y, int w, int h, const char* pngPath)
{
    NSView* view = (NSView*) nativeView;
    NSWindow* win = view != nil ? [view window] : nil;
    if (win == nil || w <= 0 || h <= 0 || pngPath == nullptr) return false;
    using Fn = CGImageRef (*) (CGRect, uint32_t, uint32_t, uint32_t);
    static Fn fn = (Fn) dlsym (RTLD_DEFAULT, "CGWindowListCreateImage");
    NSBitmapImageRep* rep = nil;
    if (fn != nullptr)
    {
        // kCGWindowListOptionIncludingWindow = 1 << 3, kCGWindowImageBoundsIgnoreFraming = 1 << 0
        CGImageRef img = fn (CGRectMake (x, y, w, h), 1u << 3, (uint32_t) [win windowNumber], 1u << 0);
        if (img != nullptr) { rep = [[[NSBitmapImageRep alloc] initWithCGImage: img] autorelease]; CGImageRelease (img); }      // (2026-12-26, c10-19: it was never released)
    }
    if (rep == nil)
    {
        NSView* content = [win contentView];
        if (content == nil || [[NSScreen screens] count] == 0) return false;
        // (c10-19) only the rectangle asked for: x, y count down from the top of the main screen, AppKit up from its bottom
        const CGFloat screenH = NSHeight ([[[NSScreen screens] objectAtIndex: 0] frame]);
        const NSRect inWindow = [win convertRectFromScreen: NSMakeRect (x, screenH - y - h, w, h)];
        const NSRect part = NSIntersectionRect ([content convertRect: inWindow fromView: nil], [content bounds]);
        if (NSIsEmptyRect (part)) return false;
        rep = [content bitmapImageRepForCachingDisplayInRect: part];
        if (rep == nil) return false;
        [content cacheDisplayInRect: part toBitmapImageRep: rep];
    }
    NSData* png = [rep representationUsingType: NSBitmapImageFileTypePNG properties: @{}];
    return png != nil && [png writeToFile: [NSString stringWithUTF8String: pngPath] atomically: YES];
}

// Main thread. (The screen may go dark; only the sleep of the machine, and App Nap, are held off.)
void maxKeepAwake (bool on)
{
    static id<NSObject> token = nil;
    if (on == (token != nil)) return;
    if (on)
        token = [[[NSProcessInfo processInfo] beginActivityWithOptions: NSActivityUserInitiated reason: @"Playing, recording or rendering"] retain];
    else
    {
        [[NSProcessInfo processInfo] endActivity: token];
        [token release];
        token = nil;
    }
}
