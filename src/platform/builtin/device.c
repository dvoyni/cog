// The device calls, shared by every system: queued to the main thread, where each system's cog_system_ calls answer
// them, once base's checks have passed their arguments (api.md, Device and browser; architecture.md, Platform info and
// device; platform.h).
//
// Keep-awake's wish is an atomic any thread sets; the main thread makes the system's state follow it while the engine
// runs.

#include "platform/builtin/platform.h"
#include "cog.h"
#include "core/api.h"

#include <string.h>

void (*cog_url_opener)(const char *url) = cog_system_open_url;

// ---- The device calls, each run on the main thread at the next frame

static void open_queued_url(void *url) {
    cog_url_opener(url);
}

// COG_BROWSER_EXTERNAL changes nothing: the system's browser is the external one.
void platform_open_url(const char *url, uint32_t flags) {
    if (cog_check_url("browser_api->open_url", url, flags))
        platform_loop_queue(open_queued_url, url, strlen(url) + 1);
}

// Whether the game wants keep-awake, an atomic. Queued work runs only in frames, between cog_device_start and
// cog_device_stop, so applying it there always finds the engine running.
static bool keep_awake = true;

static void apply_keep_awake(void *) {
    cog_system_keep_awake(__atomic_load_n(&keep_awake, __ATOMIC_ACQUIRE));
}

void platform_set_keep_awake(bool awake) {
    if (__atomic_exchange_n(&keep_awake, awake, __ATOMIC_ACQ_REL) != awake)
        platform_loop_queue(apply_keep_awake, nullptr, 0);
}

void cog_device_start(void) {
    apply_keep_awake(nullptr);
}

void cog_device_stop(void) {
    cog_system_keep_awake(false);
}

typedef struct vibration {
    float strength, seconds;
} vibration;

static void vibrate_queued(void *data) {
    vibration *v = data;
    cog_system_vibrate(v->strength, v->seconds);
}

void platform_vibrate(float strength, float seconds) {
    if (cog_check_vibration("platform_api->vibrate", strength, seconds))
        platform_loop_queue(vibrate_queued, &(vibration){strength, seconds}, sizeof(vibration));
}
