// The machine's info, shared by every system: the strings' storage and the locale tag's form over each system's
// cog_system_read_info (api.md, Platform info; architecture.md, Platform info and device; base.h). The system's answers
// are read once, at the first platform_api->get_platform_info, and kept for good, so the strings one call gives stay
// valid and unchanged whatever thread calls next.

#include "platform/builtin/base/base.h"
#include "cog.h"
#include "core/api.h"

#include <string.h>

static struct {
    cog_mutex lock; // guards reading the system's answers
    bool read;
    cog_system_info system;
} info;

void cog_locale_make_tag(char *locale) {
    locale[strcspn(locale, ".@")] = '\0';
    if (!strcmp(locale, "C") || !strcmp(locale, "POSIX")) locale[0] = '\0';
    for (char *c = locale; *c; c++)
        if (*c == '_') *c = '-';
}

const cog_system_info *cog_system_info_get(void) {
    core_api->mutex_lock(&info.lock);
    if (!info.read) {
        cog_system_read_info(&info.system);
        cog_locale_make_tag(info.system.locale);
        info.read = true;
    }
    core_api->mutex_unlock(&info.lock);
    return &info.system;
}
