// The device calls on the web (architecture.md, Platform info and device): a URL opens in a new page at the next input
// giving user activation, through cog.js's next-input hook; keep-awake is the screen wake lock while the page is
// visible; vibrate is the browser's, for the duration alone, where it has one.

#include "platform/builtin/platform.h"
#include "platform/builtin/web/web.h"

#include <math.h>
#include <stdint.h>
#include <string.h>

// cog.js's: opens the URL, length bytes, in a new page at the next input giving user activation, in place of one still
// waiting.
COG_JS("open_url_at_next_input") void cog_web_open_url_at_next_input(const char *url, size_t length);

// cog.js's: holds the screen wake lock while the page is visible, or releases it.
COG_JS("keep_screen_awake") void cog_web_keep_screen_awake(bool awake);

// cog.js's: the browser's vibrate for the milliseconds given, where it has one.
COG_JS("vibrate") void cog_web_vibrate(double milliseconds);

void cog_system_open_url(const char *url) {
    cog_web_open_url_at_next_input(url, strlen(url));
}

// cog.js's, as the browser opens no page for a URL, the reason length bytes.
[[clang::export_name("cog_web_url_refused")]] void cog_web_url_refused(size_t length) {
    cog_web_log_refusal("platform_api->open_url", "a new page", length);
}

void cog_system_keep_awake(bool awake) {
    cog_web_keep_screen_awake(awake);
}

// Strength cannot be controlled. The browser takes whole milliseconds up to UINT32_MAX.
void cog_system_vibrate(float, float seconds) {
    cog_web_vibrate(fmin(round(seconds * 1000.0), UINT32_MAX));
}

void cog_system_poll_low_memory(void) {}
