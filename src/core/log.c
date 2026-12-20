// Logging: levels, a replaceable sink and the console, Android's log through platform's backend in an app, iOS's
// unified log beside the console, and COG_LOG_FATAL's abort (api.md, Logging; architecture.md, Errors).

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

void core_set_log_level(cog_log_level min) {
    if (valid(min)) atomic_store_explicit(&min_level, min, memory_order_relaxed);
}

void core_on_log(cog_log_fn fn, void *payload) {
    lock();
    sink = fn;
    sink_payload = payload;
    unlock();
}

#if !defined(__wasm__)
// Writes the console's line, length bytes with room for one more, ending it with "\n": one write per line, so lines
// from several threads never interleave. Windows' C runtime writes a stream with no buffer, as stderr is, and stdout
// where it is no console, in pieces: fwrite an odd length's last byte apart, printf each piece of its format. So there
// the line is written holding stdout's lock too, which printf holds for all its pieces: where both streams reach one
// console or pipe, neither another line nor a printf on another thread splits it, nor it them.
static void write_to_stderr(char *line, size_t length) {
    line[length] = '\n';
#if defined(_WIN32)
    _lock_file(stdout);
#endif
    fwrite(line, 1, length + 1, stderr);
#if defined(_WIN32)
    _unlock_file(stdout);
#endif
}
#endif

// Formats nothing itself: the registered core's vlog does, so a wrapper of vlog alone sees every line, core's own
// included. Got at each line, not kept, so core's errors still log, through core_vlog, before any core is registered,
// as the registry's own may.
void core_log(cog_log_level level, const char *fmt, ...) {
    const cog_core_api *registered = cog_core_api_get();
    va_list args;
    va_start(args, fmt);
    (registered ? registered->vlog : core_vlog)(level, fmt, args);
    va_end(args);
    if (fmt && level == COG_LOG_FATAL) abort(); // whatever a wrapper of vlog did with it; a NULL format logs nothing
}

void core_vlog(cog_log_level level, const char *fmt, va_list args) {
    if (!fmt || !valid(level) || (int)level < atomic_load_explicit(&min_level, memory_order_relaxed))
        return;

    // The console's line, "LEVEL: message\n", formatted once; the sink gets the message alone.
    char line[line_size];
    int prefix = snprintf(line, sizeof line, "%s: ", level_names[level]);
    char *message = line + prefix;
    size_t room = sizeof line - (size_t)prefix - 1;
    int written = vsnprintf(message, room, fmt, args);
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
        // An app writes to logcat, which shows the level as the entry's priority; a plain executable, as run through
        // adb shell, to its stderr.
        if (cog_android_is_app())
            cog_android_log_write(level, message, length);
        else
            write_to_stderr(line, (size_t)prefix + length);
#elif TARGET_OS_IOS
        // The unified log, for Xcode and Console.app, and stderr, for simctl spawn and --console launches.
        cog_ios_log_write(level, line);
        write_to_stderr(line, (size_t)prefix + length);
#else
        write_to_stderr(line, (size_t)prefix + length);
#endif
    }

    if (level == COG_LOG_FATAL) abort();
}
