// The device calls on headless platform, which reach no system: their arguments are checked, so that a bad one fails as
// on builtin, and nothing is done (architecture.md, Headless platform; headless.h).

#include "platform/headless/headless.h"
#include "cog.h"

void cog_platform_headless_open_url(const char *url, uint32_t flags) {
    (void)cog_check_url("browser_api->open_url", url, flags);
}

void cog_platform_headless_set_keep_awake(bool) {}

void cog_platform_headless_vibrate(float strength, float seconds) {
    (void)cog_check_vibration("platform_api->vibrate", strength, seconds);
}
