// macOS's URL opener, AppKit's NSWorkspace, on the main thread (api.md, browser; architecture.md, Platform info and
// device; platform.h). The rest of macOS's answers are C, in device.c.

#import <AppKit/AppKit.h>

#include "core/api.h"
#include "platform/builtin/platform.h"

void cog_system_open_url(const char *url) {
    NSString *text = [NSString stringWithUTF8String:url];
    NSURL *parsed = text ? [NSURL URLWithString:text] : nil;
    if (!parsed)
        core_api->fail_later("%s: not a URL", url);
    else if (![NSWorkspace.sharedWorkspace openURL:parsed])
        core_api->fail_later("%s: the system browser does not open it", url);
}
