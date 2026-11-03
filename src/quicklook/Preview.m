// Max Studio Quick Look preview (Space on a .maxs project in Finder, like Logic):
// the picture of the arrangement and a player for the first 30 s of the mix, both saved with the project
// (in its extended attributes "uz.max.maxstudio.preview-image" / "...preview-audio" by Max Studio when it saves).
#import <Cocoa/Cocoa.h>
#import <Quartz/Quartz.h>
#import <AVKit/AVKit.h>
#import <AVFoundation/AVFoundation.h>
#include <sys/xattr.h>

static NSData* MaxReadAttr (NSURL* url, const char* name)
{
    const char* path = url.fileSystemRepresentation;
    ssize_t n = getxattr (path, name, NULL, 0, 0, 0);
    if (n <= 0) return nil;
    NSMutableData* d = [NSMutableData dataWithLength: (NSUInteger) n];
    if (getxattr (path, name, d.mutableBytes, (size_t) n, 0, 0) != n) return nil;
    return d;
}

@interface MaxPreviewViewController : NSViewController <QLPreviewingController>
@property (strong) AVPlayer* player;
@property (strong) NSURL* audioURL;
@end

@implementation MaxPreviewViewController

- (void) loadView
{
    NSView* v = [[NSView alloc] initWithFrame: NSMakeRect (0, 0, 900, 560)];
    v.wantsLayer = YES;
    v.layer.backgroundColor = [NSColor colorWithCalibratedRed: 0.11 green: 0.12 blue: 0.13 alpha: 1].CGColor;
    self.view = v;
    self.preferredContentSize = NSMakeSize (900, 560);
}

- (void) preparePreviewOfFileAtURL: (NSURL*) url completionHandler: (void (^)(NSError*)) handler
{
    NSView* root = self.view;
    for (NSView* s in [root.subviews copy]) [s removeFromSuperview];

    // the project's name and what it is
    NSTextField* title = [NSTextField labelWithString: url.URLByDeletingPathExtension.lastPathComponent];
    title.font = [NSFont systemFontOfSize: 20 weight: NSFontWeightSemibold];
    title.textColor = NSColor.whiteColor;
    title.translatesAutoresizingMaskIntoConstraints = NO;
    NSTextField* sub = [NSTextField labelWithString: @"Max Studio project"];
    sub.font = [NSFont systemFontOfSize: 12];
    sub.textColor = [NSColor colorWithWhite: 0.65 alpha: 1];
    sub.translatesAutoresizingMaskIntoConstraints = NO;

    // the arrangement
    NSImageView* iv = [[NSImageView alloc] init];
    iv.imageScaling = NSImageScaleProportionallyUpOrDown;
    iv.translatesAutoresizingMaskIntoConstraints = NO;
    iv.wantsLayer = YES;
    iv.layer.cornerRadius = 8;
    iv.layer.masksToBounds = YES;
    NSData* png = MaxReadAttr (url, "uz.max.maxstudio.preview-image");
    if (png != nil) iv.image = [[NSImage alloc] initWithData: png];
    else iv.image = [[NSWorkspace sharedWorkspace] iconForFile: url.path];

    // the sound: written next to us in our own temporary folder, then played at once
    AVPlayerView* pv = [[AVPlayerView alloc] init];
    pv.controlsStyle = AVPlayerViewControlsStyleInline;
    pv.translatesAutoresizingMaskIntoConstraints = NO;
    NSData* audio = MaxReadAttr (url, "uz.max.maxstudio.preview-audio");
    if (audio != nil)
    {
        NSURL* tmp = [[NSURL fileURLWithPath: NSTemporaryDirectory()] URLByAppendingPathComponent: [NSString stringWithFormat: @"maxpreview-%@.flac", [NSUUID UUID].UUIDString]];
        if ([audio writeToURL: tmp atomically: YES])
        {
            self.audioURL = tmp;
            self.player = [AVPlayer playerWithURL: tmp];
            pv.player = self.player;
        }
    }
    else sub.stringValue = @"Max Studio project  -  no sound preview yet (save it once in Max Studio)";

    [root addSubview: title]; [root addSubview: sub]; [root addSubview: iv]; [root addSubview: pv];
    [NSLayoutConstraint activateConstraints: @[
        [title.topAnchor constraintEqualToAnchor: root.topAnchor constant: 18],
        [title.leadingAnchor constraintEqualToAnchor: root.leadingAnchor constant: 20],
        [title.trailingAnchor constraintLessThanOrEqualToAnchor: root.trailingAnchor constant: -20],
        [sub.topAnchor constraintEqualToAnchor: title.bottomAnchor constant: 2],
        [sub.leadingAnchor constraintEqualToAnchor: title.leadingAnchor],
        [iv.topAnchor constraintEqualToAnchor: sub.bottomAnchor constant: 14],
        [iv.leadingAnchor constraintEqualToAnchor: root.leadingAnchor constant: 20],
        [iv.trailingAnchor constraintEqualToAnchor: root.trailingAnchor constant: -20],
        [iv.bottomAnchor constraintEqualToAnchor: pv.topAnchor constant: -12],
        [pv.leadingAnchor constraintEqualToAnchor: root.leadingAnchor constant: 20],
        [pv.trailingAnchor constraintEqualToAnchor: root.trailingAnchor constant: -20],
        [pv.bottomAnchor constraintEqualToAnchor: root.bottomAnchor constant: -16],
        [pv.heightAnchor constraintEqualToConstant: audio != nil ? 46 : 0] ]];

    if (self.player != nil) [self.player play];
    handler (nil);
}

- (void) viewWillDisappear
{
    [self.player pause];
    if (self.audioURL != nil) [[NSFileManager defaultManager] removeItemAtURL: self.audioURL error: nil];
    [super viewWillDisappear];
}
@end
