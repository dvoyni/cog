// What macOS's and iOS's keyboards share: a key's label, from what the layout types on it with no modifier
// (architecture.md, Input). CoreFoundation upper-cases it as Foundation's uppercaseString does, by Unicode's own
// mapping, whatever the locale.

#include "platform/builtin/platform.h"

#include <CoreFoundation/CoreFoundation.h>

void cog_apple_label_key(const char *typed, cog_key_label label) {
    label[0] = 0;
    CFStringRef string = CFStringCreateWithCString(nullptr, typed, kCFStringEncodingUTF8);
    if (!string) return;
    CFMutableStringRef upper = CFStringCreateMutableCopy(nullptr, 0, string);
    CFStringUppercase(upper, nullptr);
    // A character whose capital is longer, as ß's SS, keeps its own.
    CFStringRef kept = CFStringGetLength(upper) == CFStringGetLength(string) ? upper : string;
    if (!CFStringGetCString(kept, label, sizeof(cog_key_label), kCFStringEncodingUTF8)) label[0] = 0;
    CFRelease(upper);
    CFRelease(string);
}
