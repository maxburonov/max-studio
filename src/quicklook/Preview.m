// Max Studio Quick Look preview (Space on a .maxs project in Finder), as in Logic: the picture of the tracks area
// saved with the project, big, with the project's name and facts (tempo, time signature, key, tracks, length, saved)
// above it. The picture is inside the project file itself (MaxPreviewData.h), so it works on any drive.
#import <Cocoa/Cocoa.h>
#import <Quartz/Quartz.h>
#import "MaxPreviewData.h"

@interface MaxPreviewViewController : NSViewController <QLPreviewingController>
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

    [root addSubview: title]; [root addSubview: sub]; [root addSubview: iv];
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
        [iv.bottomAnchor constraintEqualToAnchor: root.bottomAnchor constant: -10] ]];

    // the window takes the picture's shape
    if (img != nil && img.size.width > 0)
    {
        CGFloat w = 1100, h = w * img.size.height / img.size.width + 66;
        self.preferredContentSize = NSMakeSize (w, MIN (900, MAX (360, h)));
    }
    handler (nil);
}
@end
