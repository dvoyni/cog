// The device calls, shared by every system: the arguments' checks, a URL's scheme among them, and the device calls
// queued to the main thread, where each system's cog_system_ calls answer them (api.md, Device; architecture.md,
// Platform info and device; platform.h).
//
// Keep-awake's wish is an atomic any thread sets; the main thread makes the system's state follow it while the engine
// runs.

#include "platform/builtin/platform.h"
#include "cog.h"
#include "core/api.h"

#include <math.h>
#include <string.h>

void (*cog_url_opener)(const char *url) = cog_system_open_url;

// ---- The device calls, each run on the main thread at the next frame

static void open_queued_url(void *url) {
    cog_url_opener(url);
}

// Whether url starts with a scheme and its colon, as RFC 3986 has it: a letter, then letters, digits, "+", "-" and
// ".". One letter alone is a Windows drive, as in "C:\Windows", so a scheme takes two or more.
static bool has_scheme(const char *url) {
    size_t length = strspn(url, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789+-.");
    bool letter_first = (*url >= 'a' && *url <= 'z') || (*url >= 'A' && *url <= 'Z');
    return letter_first && length >= 2 && url[length] == ':';
}

void platform_open_url(const char *url) {
    if (!url || !*url) {
        core_api->fail_at_call("platform_api->open_url", "url is %s", url ? "empty" : "NULL");
        return;
    }
    // Windows' ShellExecuteW would run a bare path as a program.
    if (!has_scheme(url)) {
        core_api->fail_at_call("platform_api->open_url", "url \"%s\" has no scheme, such as https:", url);
        return;
    }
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
    if (!(strength >= 0 && strength <= 1)) {
        core_api->fail_at_call("platform_api->vibrate", "strength is %g, not from 0 to 1", (double)strength);
        return;
    }
    if (!(seconds >= 0 && isfinite(seconds))) {
        core_api->fail_at_call("platform_api->vibrate", "seconds is %g, not 0 or more", (double)seconds);
        return;
    }
    platform_loop_queue(vibrate_queued, &(vibration){strength, seconds}, sizeof(vibration));
}
