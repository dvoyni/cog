// Errors and the version: the calling thread's last error, failing at the call and found later, and each message
// logged at most once a second (api.md, Errors and version; architecture.md, Errors).

#include "core/builtin/core.h"
#include "cog.h"
#include "core/api.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// The longest message kept, terminator included; a longer one is cut to fit.
constexpr size_t message_size = 1024;

static thread_local char last_error[message_size];

// How many distinct messages the limiter keeps at once. Past that, the one logged longest ago makes room, and the
// repeats counted for it are dropped.
constexpr int kept_count = 64;

// How long a message logged is not logged again, in seconds: one, short by less than a clock counting in steps, such as
// 1/60 s each, may round by.
constexpr double quiet_time = 1 - 1e-6;

// A message the limiter logged, by its hash: when, and the repeats since.
struct logged {
    uint64_t hash;
    double at;
    uint32_t repeats;
    bool used;
};

static cog_mutex logged_mutex;
static struct logged logged[kept_count];

// The clock the repeats are counted by, atomic, since any thread may fail.
static double (*error_clock)(void) = core_get_time;

// FNV-1a.
static uint64_t hash_of(const char *message) {
    uint64_t hash = 14695981039346656037ull;
    for (const char *c = message; *c; c++) hash = (hash ^ (unsigned char)*c) * 1099511628211ull;
    return hash;
}

// The entry for hash: its own, else an unused one or the one logged longest ago, made over to hash unused.
static struct logged *entry_for(uint64_t hash) {
    struct logged *oldest = &logged[0];
    for (struct logged *e = logged; e < logged + kept_count; e++) {
        if (e->used && e->hash == hash) return e;
        if (!e->used) {
            oldest = e;
            break;
        }
        if (e->at < oldest->at) oldest = e;
    }
    *oldest = (struct logged){.hash = hash};
    return oldest;
}

void cog_report_error(const char *message, bool at_call, double now) {
    if (at_call) snprintf(last_error, sizeof last_error, "%s", message);

    uint64_t hash = hash_of(message);
    core_mutex_lock(&logged_mutex);
    struct logged *e = entry_for(hash);
    bool log = !e->used || now - e->at >= quiet_time;
    uint32_t repeats = e->repeats;
    if (log)
        *e = (struct logged){.hash = hash, .at = now, .used = true};
    else
        e->repeats++;
    core_mutex_unlock(&logged_mutex);

    if (!log) return;
    if (repeats == 0)
        core_log(COG_LOG_ERROR, "%s", message);
    else
        core_log(COG_LOG_ERROR, "%s (repeated %u %s)", message, repeats, repeats == 1 ? "time" : "times");
}

// Formats "<call>: <fmt's text>", or fmt's text alone for a NULL call, and reports it now.
static void fail(const char *call, const char *fmt, va_list args) {
    char message[message_size];
    int prefix = call ? snprintf(message, sizeof message, "%s: ", call) : 0;
    if (prefix >= 0 && (size_t)prefix < sizeof message)
        vsnprintf(message + prefix, sizeof message - (size_t)prefix, fmt, args);
    cog_report_error(message, call != nullptr, __atomic_load_n(&error_clock, __ATOMIC_RELAXED)());
}

void core_fail_at_call(const char *call, const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    fail(call, fmt, args);
    va_end(args);
}

void core_fail_later(const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    fail(nullptr, fmt, args);
    va_end(args);
}

#if defined(__wasm__)
// cog.js's: stops the frames and shows the page's failure message.
[[clang::import_module("cog"), clang::import_name("stop_engine")]] void cog_web_stop_engine(void);
#endif

void core_fail_engine(const char *fmt, ...) {
    char message[message_size];
    va_list args;
    va_start(args, fmt);
    vsnprintf(message, sizeof message, fmt, args);
    va_end(args);
    core_log(COG_LOG_ERROR, "%s", message);
#if defined(__wasm__)
    cog_web_stop_engine();
    __builtin_trap();
#elif defined(__ANDROID__)
    // Without the static destructors, in which Mali's Vulkan driver crashes while the device it made lives.
    fflush(nullptr);
    _Exit(1);
#else
    exit(1);
#endif
}

void cog_forget_logged_errors(void) {
    core_mutex_lock(&logged_mutex);
    memset(logged, 0, sizeof logged);
    core_mutex_unlock(&logged_mutex);
}

void cog_count_errors_by(double (*clock)(void)) {
    __atomic_store_n(&error_clock, clock ? clock : core_get_time, __ATOMIC_RELAXED);
    cog_forget_logged_errors();
}

const char *core_get_last_error(void) {
    return last_error;
}

int core_get_version(void) {
    return COG_VERSION;
}
