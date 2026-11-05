// Max Studio Quick Look thumbnail: Finder shows a project as a picture of its tracks area (saved inside the project,
// MaxPreviewData.h), on a dark card with the Max Studio name, like Logic's project icons with their picture.
#import <Cocoa/Cocoa.h>
#import <QuickLookThumbnailing/QuickLookThumbnailing.h>
#import "MaxPreviewData.h"

@interface MaxThumbnailProvider : QLThumbnailProvider
@end

@implementation MaxThumbnailProvider
- (void) provideThumbnailForFileRequest: (QLFileThumbnailRequest*) request completionHandler: (void (^)(QLThumbnailReply*, NSError*)) handler
{
    NSImage* img = MaxPreviewImage (request.fileURL, MaxReadPreview (request.fileURL));
    if (img == nil) { handler (nil, nil); return; }      // no picture yet: Finder shows the document icon

    CGSize max = request.maximumSize;
    CGFloat w = max.width, h = max.width * 0.78;
    if (h > max.height) { h = max.height; w = h / 0.78; }
    CGSize size = CGSizeMake (w, h);
    handler ([QLThumbnailReply replyWithContextSize: size currentContextDrawingBlock: ^BOOL {
        NSRect card = NSMakeRect (0, 0, size.width, size.height);
        CGFloat r = size.width * 0.05;
        [[NSColor colorWithCalibratedRed: 0.12 green: 0.13 blue: 0.15 alpha: 1] setFill];
        [[NSBezierPath bezierPathWithRoundedRect: card xRadius: r yRadius: r] fill];
        // the arrangement, inset: its top left (track names + the start of the song) fills the card
        NSRect pic = NSInsetRect (card, size.width * 0.04, size.width * 0.04);
        pic.size.height -= size.height * 0.12;
        pic.origin.y += size.height * 0.12;
        NSSize is = img.size;
        CGFloat scale = MAX (pic.size.width / is.width, pic.size.height / is.height);
        NSRect src = NSMakeRect (0, is.height - pic.size.height / scale, pic.size.width / scale, pic.size.height / scale);
        [NSGraphicsContext saveGraphicsState];
        [[NSBezierPath bezierPathWithRoundedRect: pic xRadius: r * 0.5 yRadius: r * 0.5] addClip];
        [img drawInRect: pic fromRect: src operation: NSCompositingOperationSourceOver fraction: 1.0];
        [NSGraphicsContext restoreGraphicsState];
        NSDictionary* attrs = @{ NSFontAttributeName: [NSFont systemFontOfSize: MAX (6.0, size.height * 0.07) weight: NSFontWeightBold],
                                 NSForegroundColorAttributeName: [NSColor colorWithWhite: 0.85 alpha: 1] };
        [@"MAX STUDIO" drawAtPoint: NSMakePoint (size.width * 0.05, size.height * 0.025) withAttributes: attrs];
        return YES;
    }], nil);
}
@end
