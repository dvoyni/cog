// Logging: levels, a replaceable sink and the console, Android's log through platform's backend, and COG_LOG_FATAL's
// abort (api.md, Logging; architecture.md, Errors).

#include "core/core.h"
#include "platform/platform.h"
#include "cog.h"

#include <stdarg.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>

// The longest line written, prefix and newline included; a longer message is cut to fit.
constexpr size_t line_size = 2048;

static const char *const level_names[] = {"TRACE", "DEBUG", "INFO", "WARN", "ERROR", "FATAL"};

static atomic_int min_level = COG_LOG_INFO;

#if defined(__wasm__)
// cog.js's: writes length bytes of UTF-8 from line to the browser's console, at the method of level's severity. On the
// web, stderr would import WASI.
[[clang::import_module("cog"), clang::import_name("console")]] void cog_web_console(cog_log_level level,
                                                                                    const char *line, size_t length);
#endif

// The sink and its payload, swapped together under the lock and called outside it.
static atomic_flag sink_lock = ATOMIC_FLAG_INIT;
static cog_log_fn sink;
static void *sink_payload;

static bool valid(cog_log_level level) {
    return level >= COG_LOG_TRACE && level <= COG_LOG_FATAL;
}

static void lock(void) {
    while (atomic_flag_test_and_set_explicit(&sink_lock, memory_order_acquire)) {}
}

static void unlock(void) {
    atomic_flag_clear_explicit(&sink_lock, memory_order_release);
}

void cog_set_log_level(cog_log_level min) {
    if (valid(min)) atomic_store_explicit(&min_level, min, memory_order_relaxed);
}

void cog_on_log(cog_log_fn fn, void *payload) {
    lock();
    sink = fn;
    sink_payload = payload;
    unlock();
}

void cog_log(cog_log_level level, const char *fmt, ...) {
    if (!fmt || !valid(level) || (int)level < atomic_load_explicit(&min_level, memory_order_relaxed))
        return;

    // The console's line, "LEVEL: message\n", formatted once; the sink gets the message alone.
    char line[line_size];
    int prefix = snprintf(line, sizeof line, "%s: ", level_names[level]);
    char *message = line + prefix;
    va_list args;
    va_start(args, fmt);
    size_t room = sizeof line - (size_t)prefix - 1;
    int written = vsnprintf(message, room, fmt, args);
    va_end(args);
    size_t length = written < 0 ? 0 : (size_t)written < room ? (size_t)written : room - 1;
    message[length] = '\0';

    lock();
    cog_log_fn fn = sink;
    void *payload = sink_payload;
    unlock();

    if (fn) {
        fn(payload, level, message);
    } else {
#if defined(__wasm__)
        cog_web_console(level, line, (size_t)prefix + length);
#elif defined(__ANDROID__)
        // logcat shows the level as the entry's priority.
        cog_android_log_write(level, message, length);
#else
        // One write per line, so lines from several threads never interleave.
        message[length] = '\n';
        fwrite(line, 1, (size_t)prefix + length + 1, stderr);
#endif
    }

    if (level == COG_LOG_FATAL) abort();
}
