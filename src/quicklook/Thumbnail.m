// Max Studio Quick Look thumbnail: Finder shows a project as a picture of its arrangement (saved with the project),
// on a document card with the Max Studio badge.
#import <Cocoa/Cocoa.h>
#import <QuickLookThumbnailing/QuickLookThumbnailing.h>
#include <sys/xattr.h>

@interface MaxThumbnailProvider : QLThumbnailProvider
@end

@implementation MaxThumbnailProvider
- (void) provideThumbnailForFileRequest: (QLFileThumbnailRequest*) request completionHandler: (void (^)(QLThumbnailReply*, NSError*)) handler
{
    const char* path = request.fileURL.fileSystemRepresentation;
    ssize_t n = getxattr (path, "uz.max.maxstudio.preview-image", NULL, 0, 0, 0);
    NSImage* img = nil;
    if (n > 0)
    {
        NSMutableData* d = [NSMutableData dataWithLength: (NSUInteger) n];
        if (getxattr (path, "uz.max.maxstudio.preview-image", d.mutableBytes, (size_t) n, 0, 0) == n) img = [[NSImage alloc] initWithData: d];
    }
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
        // the arrangement, inset
        NSRect pic = NSInsetRect (card, size.width * 0.04, size.width * 0.04);
        pic.size.height -= size.height * 0.12;
        pic.origin.y += size.height * 0.12;
        NSSize is = img.size;
        CGFloat scale = MAX (pic.size.width / is.width, pic.size.height / is.height);
        NSRect src = NSMakeRect (0, is.height - pic.size.height / scale, pic.size.width / scale, pic.size.height / scale);   // the top left
        [NSGraphicsContext saveGraphicsState];
        [[NSBezierPath bezierPathWithRoundedRect: pic xRadius: r * 0.5 yRadius: r * 0.5] addClip];
        [img drawInRect: pic fromRect: src operation: NSCompositingOperationSourceOver fraction: 1.0];
        [NSGraphicsContext restoreGraphicsState];
        // the badge: "MAX STUDIO" under the picture
        NSDictionary* attrs = @{ NSFontAttributeName: [NSFont systemFontOfSize: MAX (6.0, size.height * 0.07) weight: NSFontWeightBold],
                                 NSForegroundColorAttributeName: [NSColor colorWithWhite: 0.85 alpha: 1] };
        [@"MAX STUDIO" drawAtPoint: NSMakePoint (size.width * 0.05, size.height * 0.025) withAttributes: attrs];
        return YES;
    }], nil);
}
@end
