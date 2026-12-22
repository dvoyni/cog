// The device calls' arguments, checked alike whatever answers the calls: a URL's scheme and its flags, and a
// vibration's strength and time (api.md, browser and platform's Device; architecture.md, Platform info and device;
// base.h).

#include "platform/builtin/base/base.h"
#include "cog.h"
#include "core/api.h"

#include <inttypes.h>
#include <math.h>
#include <string.h>

// Whether url starts with a scheme and its colon, as RFC 3986 has it: a letter, then letters, digits, "+", "-" and
// ".". One letter alone is a Windows drive, as in "C:\Windows", so a scheme takes two or more.
static bool has_scheme(const char *url) {
    size_t length = strspn(url, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789+-.");
    bool letter_first = (*url >= 'a' && *url <= 'z') || (*url >= 'A' && *url <= 'Z');
    return letter_first && length >= 2 && url[length] == ':';
}

bool cog_check_url(const char *call, const char *url, uint32_t flags) {
    if (!url || !*url) {
        core_api->fail_at_call(call, "url is %s", url ? "empty" : "NULL");
        return false;
    }
    // Windows' ShellExecuteW would run a bare path as a program.
    if (!has_scheme(url)) {
        core_api->fail_at_call(call, "url \"%s\" has no scheme, such as https:", url);
        return false;
    }
    if (flags & ~(uint32_t)COG_BROWSER_EXTERNAL) {
        core_api->fail_at_call(call, "flags 0x%" PRIx32 " has flags no COG_BROWSER_* names", flags);
        return false;
    }
    return true;
}

bool cog_check_vibration(const char *call, float strength, float seconds) {
    if (!(strength >= 0 && strength <= 1)) {
        core_api->fail_at_call(call, "strength is %g, not from 0 to 1", (double)strength);
        return false;
    }
    if (!(seconds >= 0 && isfinite(seconds))) {
        core_api->fail_at_call(call, "seconds is %g, not 0 or more", (double)seconds);
        return false;
    }
    return true;
}
