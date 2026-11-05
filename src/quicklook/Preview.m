// Max Studio Quick Look preview (Space on a .maxs project in Finder), as in Logic: the picture of the tracks
// saved with the project, big, with the project's name and facts (tempo, time signature, key, tracks, length, saved)
// above it, and a player for the first 30 s of the mix under it. The sound starts by itself only in the Space window:
// Finder also uses this preview, small, in its column view / gallery / preview pane when a project is just selected,
// and there it stays silent (its player can still be clicked). All of it is inside the project
// file itself (MaxPreviewData.h), so it works on any drive and survives copying and sending.
#import <Cocoa/Cocoa.h>
#import <Quartz/Quartz.h>
#import <AVKit/AVKit.h>
#import <AVFoundation/AVFoundation.h>
#import "MaxPreviewData.h"

@interface MaxPreviewViewController : NSViewController <QLPreviewingController>
@property (strong) AVPlayer* player;
@property (strong) NSURL* audioURL;
@property BOOL autoPlayed;
@property (strong) NSTimer* sizeWatch;
@end

@implementation MaxPreviewViewController

- (void) loadView
{
    NSView* v = [[NSView alloc] initWithFrame: NSMakeRect (0, 0, 1100, 680)];
    v.wantsLayer = YES;
    v.layer.backgroundColor = [NSColor colorWithCalibratedRed: 0.105 green: 0.11 blue: 0.12 alpha: 1].CGColor;
    self.view = v;
    self.preferredContentSize = NSMakeSize (1100, 680);
}

- (void) preparePreviewOfFileAtURL: (NSURL*) url completionHandler: (void (^)(NSError*)) handler
{
    NSView* root = self.view;
    for (NSView* s in [root.subviews copy]) [s removeFromSuperview];

    NSDictionary* info = MaxReadPreview (url);
    NSImage* img = MaxPreviewImage (url, info);

    NSTextField* title = [NSTextField labelWithString: url.URLByDeletingPathExtension.lastPathComponent];
    title.font = [NSFont systemFontOfSize: 17 weight: NSFontWeightSemibold];
    title.textColor = [NSColor colorWithWhite: 0.95 alpha: 1];
    title.lineBreakMode = NSLineBreakByTruncatingTail;
    title.translatesAutoresizingMaskIntoConstraints = NO;

    NSString* facts = info != nil ? MaxPreviewFacts (info) : @"";
    if (img == nil) facts = @"No picture yet - open the project in Max Studio and save it once";
    NSTextField* sub = [NSTextField labelWithString: facts.length > 0 ? facts : @"Max Studio project"];
    sub.font = [NSFont monospacedDigitSystemFontOfSize: 12 weight: NSFontWeightRegular];
    sub.textColor = [NSColor colorWithWhite: 0.62 alpha: 1];
    sub.lineBreakMode = NSLineBreakByTruncatingTail;
    sub.translatesAutoresizingMaskIntoConstraints = NO;

    NSImageView* iv = [[NSImageView alloc] init];
    iv.imageScaling = NSImageScaleProportionallyUpOrDown;
    iv.imageAlignment = NSImageAlignTop;
    iv.translatesAutoresizingMaskIntoConstraints = NO;
    iv.wantsLayer = YES;
    iv.layer.cornerRadius = 6;
    iv.layer.masksToBounds = YES;
    iv.image = img != nil ? img : [[NSWorkspace sharedWorkspace] iconForFile: url.path];

    // the sound: decoded into our own temporary folder, then played at once
    NSData* audio = nil;
    if ([info[@"audio"] length] > 0) audio = [[NSData alloc] initWithBase64EncodedString: info[@"audio"] options: NSDataBase64DecodingIgnoreUnknownCharacters];
    if (audio == nil)
    {
        const char* path = url.fileSystemRepresentation;
        ssize_t n = getxattr (path, "uz.max.maxstudio.preview-audio", NULL, 0, 0, 0);
        if (n > 0) { NSMutableData* d = [NSMutableData dataWithLength: (NSUInteger) n]; if (getxattr (path, "uz.max.maxstudio.preview-audio", d.mutableBytes, (size_t) n, 0, 0) == n) audio = d; }
    }
    AVPlayerView* pv = [[AVPlayerView alloc] init];
    pv.controlsStyle = AVPlayerViewControlsStyleInline;
    pv.translatesAutoresizingMaskIntoConstraints = NO;
    if (audio != nil)
    {
        NSURL* tmp = [[NSURL fileURLWithPath: NSTemporaryDirectory()] URLByAppendingPathComponent: [NSString stringWithFormat: @"maxpreview-%@.flac", [NSUUID UUID].UUIDString]];
        if ([audio writeToURL: tmp atomically: YES]) { self.audioURL = tmp; self.player = [AVPlayer playerWithURL: tmp]; pv.player = self.player; }
    }
    const CGFloat playerH = self.player != nil ? 44 : 0;
    if (self.player == nil && img != nil)
        sub.stringValue = [sub.stringValue stringByAppendingString: @"   \u00B7   no sound saved yet (save in Max Studio, wait a few seconds while nothing plays)"];

    [root addSubview: title]; [root addSubview: sub]; [root addSubview: iv]; [root addSubview: pv];
    [NSLayoutConstraint activateConstraints: @[
        [title.topAnchor constraintEqualToAnchor: root.topAnchor constant: 14],
        [title.leadingAnchor constraintEqualToAnchor: root.leadingAnchor constant: 16],
        [title.trailingAnchor constraintLessThanOrEqualToAnchor: root.trailingAnchor constant: -16],
        [sub.topAnchor constraintEqualToAnchor: title.bottomAnchor constant: 2],
        [sub.leadingAnchor constraintEqualToAnchor: title.leadingAnchor],
        [sub.trailingAnchor constraintLessThanOrEqualToAnchor: root.trailingAnchor constant: -16],
        [iv.topAnchor constraintEqualToAnchor: sub.bottomAnchor constant: 10],
        [iv.leadingAnchor constraintEqualToAnchor: root.leadingAnchor constant: 10],
        [iv.trailingAnchor constraintEqualToAnchor: root.trailingAnchor constant: -10],
        [iv.bottomAnchor constraintEqualToAnchor: pv.topAnchor constant: playerH > 0 ? -8 : 0],
        [pv.leadingAnchor constraintEqualToAnchor: root.leadingAnchor constant: 10],
        [pv.trailingAnchor constraintEqualToAnchor: root.trailingAnchor constant: -10],
        [pv.bottomAnchor constraintEqualToAnchor: root.bottomAnchor constant: -10],
        [pv.heightAnchor constraintEqualToConstant: playerH] ]];

    // the window takes the picture's shape
    if (img != nil && img.size.width > 0)
    {
        CGFloat w = 1100, h = w * img.size.height / img.size.width + 66 + (playerH > 0 ? playerH + 8 : 0);
        self.preferredContentSize = NSMakeSize (w, MIN (900, MAX (360, h)));
    }
    self.autoPlayed = NO;
    handler (nil);
    [self watchSize];
}

// Space opens a big panel; Finder's own preview of a selected file is a narrow column. Only the big one plays.
- (void) playIfBig
{
    if (self.player == nil || self.autoPlayed) return;
    const NSSize sz = self.view.bounds.size;
    if (sz.width >= 560 && sz.height >= 300) { self.autoPlayed = YES; [self.player play]; }
}

// The view first comes at its own size and is fitted to its place a moment later, and a Quick Look extension is
// not always told when it appears: so for 3 s after the preview is ready its size is looked at every 0.15 s
// and the sound starts as soon as it is the big Space window.
- (void) watchSize
{
    [self.sizeWatch invalidate];
    if (self.player == nil) return;
    __block int ticks = 0;
    __weak MaxPreviewViewController* me = self;
    self.sizeWatch = [NSTimer scheduledTimerWithTimeInterval: 0.15 repeats: YES block: ^(NSTimer* t)
    {
        MaxPreviewViewController* s = me;
        if (s == nil || s.autoPlayed || ++ticks > 20) { [t invalidate]; return; }
        [s playIfBig];
    }];
}

- (void) viewDidAppear { [super viewDidAppear]; [self playIfBig]; }

- (void) viewWillDisappear
{
    [self.sizeWatch invalidate];
    [self.player pause];
    if (self.audioURL != nil) [[NSFileManager defaultManager] removeItemAtURL: self.audioURL error: nil];
    [super viewWillDisappear];
}
@end
