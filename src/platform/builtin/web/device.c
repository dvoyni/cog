// Platform info and the device calls on the web, where the browser tells little (architecture.md, Platform info and
// device): the user's OS and its version as the user agent gives them, the cores its hardware concurrency, the total
// RAM its device memory where it offers one, and the locale its preferred language; the device, the CPU and the RAM
// available stay unknown. A URL opens in a new page at the next input giving user activation, through cog.js's
// next-input hook; keep-awake is the screen wake lock while the page is visible; vibrate is the browser's, for the
// duration alone, where it has one.

#include "platform/builtin/platform.h"
#include "platform/builtin/web/web.h"

#include <math.h>
#include <stdint.h>
#include <string.h>

// cog.js's: the user's OS and its version, the browser's preferred language, each written into its size bytes,
// terminated, and left as they are where the browser does not tell; the hardware concurrency; and the device memory
// in bytes, 0 where the browser offers none.
COG_JS("read_user_os") void cog_web_read_user_os(char *name, size_t name_size, char *version, size_t version_size);
COG_JS("read_preferred_language") void cog_web_read_preferred_language(char *locale, size_t size);
COG_JS("hardware_concurrency") uint32_t cog_web_hardware_concurrency(void);
COG_JS("device_memory") double cog_web_device_memory(void);

// cog.js's: opens the URL, length bytes, in a new page at the next input giving user activation, in place of one still
// waiting.
COG_JS("open_url_at_next_input") void cog_web_open_url_at_next_input(const char *url, size_t length);

// cog.js's: holds the screen wake lock while the page is visible, or releases it.
COG_JS("keep_screen_awake") void cog_web_keep_screen_awake(bool awake);

// cog.js's: the browser's vibrate for the milliseconds given, where it has one.
COG_JS("vibrate") void cog_web_vibrate(double milliseconds);

void cog_system_read_info(cog_system_info *info) {
    cog_web_read_user_os(info->os_name, sizeof info->os_name, info->os_version, sizeof info->os_version);
    cog_web_read_preferred_language(info->locale, sizeof info->locale);
    info->cpu_cores = cog_web_hardware_concurrency();
    info->ram_total = (uint64_t)cog_web_device_memory();
}

uint64_t cog_system_ram_available(void) {
    return 0;
}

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
