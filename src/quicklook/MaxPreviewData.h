// Reads what Max Studio saves for Quick Look: a <MAXPREVIEW .../> element at the end of the project file (a picture
// of the tracks area as PNG (JPEG in older saves) in base64, plus tempo, key, time signature, tracks, length, when it was saved).
// Older projects kept a PNG in the extended attribute "uz.max.maxstudio.preview-image": read as a fallback.
#import <Cocoa/Cocoa.h>
#include <sys/xattr.h>

static NSString* MaxUnescape (NSString* s)
{
    s = [s stringByReplacingOccurrencesOfString: @"&quot;" withString: @"\""];
    s = [s stringByReplacingOccurrencesOfString: @"&apos;" withString: @"'"];
    s = [s stringByReplacingOccurrencesOfString: @"&lt;" withString: @"<"];
    s = [s stringByReplacingOccurrencesOfString: @"&gt;" withString: @">"];
    return [s stringByReplacingOccurrencesOfString: @"&amp;" withString: @"&"];
}

// the element's attributes, or nil
static NSDictionary<NSString*, NSString*>* MaxReadPreview (NSURL* url)
{
    NSData* d = [NSData dataWithContentsOfURL: url options: NSDataReadingMappedIfSafe error: nil];
    if (d == nil) return nil;
    NSData* tag = [@"<MAXPREVIEW " dataUsingEncoding: NSUTF8StringEncoding];
    NSRange r = [d rangeOfData: tag options: NSDataSearchBackwards range: NSMakeRange (0, d.length)];
    if (r.location == NSNotFound) return nil;
    NSRange rest = NSMakeRange (r.location, d.length - r.location);
    NSRange end = [d rangeOfData: [@"/>" dataUsingEncoding: NSUTF8StringEncoding] options: 0 range: rest];
    if (end.location == NSNotFound) return nil;
    NSString* el = [[NSString alloc] initWithData: [d subdataWithRange: NSMakeRange (r.location, end.location - r.location)] encoding: NSUTF8StringEncoding];
    if (el == nil) return nil;
    NSMutableDictionary* out = [NSMutableDictionary dictionary];
    NSRegularExpression* re = [NSRegularExpression regularExpressionWithPattern: @"([A-Za-z]+)=\"([^\"]*)\"" options: 0 error: nil];
    for (NSTextCheckingResult* m in [re matchesInString: el options: 0 range: NSMakeRange (0, el.length)])
        out[[el substringWithRange: [m rangeAtIndex: 1]]] = MaxUnescape ([el substringWithRange: [m rangeAtIndex: 2]]);
    return out;
}

static NSImage* MaxPreviewImage (NSURL* url, NSDictionary* info)
{
    NSString* b64 = info[@"image"];
    if (b64.length > 0)
    {
        NSData* jpg = [[NSData alloc] initWithBase64EncodedString: b64 options: NSDataBase64DecodingIgnoreUnknownCharacters];
        if (jpg != nil) { NSImage* img = [[NSImage alloc] initWithData: jpg]; if (img != nil) return img; }
    }
    const char* path = url.fileSystemRepresentation;
    ssize_t n = getxattr (path, "uz.max.maxstudio.preview-image", NULL, 0, 0, 0);
    if (n <= 0) return nil;
    NSMutableData* png = [NSMutableData dataWithLength: (NSUInteger) n];
    if (getxattr (path, "uz.max.maxstudio.preview-image", png.mutableBytes, (size_t) n, 0, 0) != n) return nil;
    return [[NSImage alloc] initWithData: png];
}

// "120 BPM · 4/4 · Cm · 12 tracks · 3:45 · saved 5 Nov 2026, 06:50"
static NSString* MaxPreviewFacts (NSDictionary* info)
{
    NSMutableArray* parts = [NSMutableArray array];
    if ([info[@"tempo"] length]) [parts addObject: [NSString stringWithFormat: @"%@ BPM", info[@"tempo"]]];
    if ([info[@"sig"] length]) [parts addObject: info[@"sig"]];
    if ([info[@"key"] length]) [parts addObject: info[@"key"]];
    if (info[@"tracks"] != nil) { int t = [info[@"tracks"] intValue]; [parts addObject: [NSString stringWithFormat: t == 1 ? @"%d track" : @"%d tracks", t]]; }
    if (info[@"length"] != nil) { int s = (int) lround ([info[@"length"] doubleValue]); [parts addObject: [NSString stringWithFormat: @"%d:%02d", s / 60, s % 60]]; }
    if ([info[@"saved"] length])
    {
        NSDate* when = [NSDate dateWithTimeIntervalSince1970: [info[@"saved"] doubleValue] / 1000.0];
        if ([info[@"saved"] doubleValue] > 0) [parts addObject: [@"saved " stringByAppendingString: [NSDateFormatter localizedStringFromDate: when dateStyle: NSDateFormatterMediumStyle timeStyle: NSDateFormatterShortStyle]]];
    }
    return [parts componentsJoinedByString: @"  ·  "];
}
