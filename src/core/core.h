// core's private header: what core offers the other modules. Every cog source includes it, so it checks the build's promises too.

#ifndef COG_CORE_H
#define COG_CORE_H

// What build.zig promises every cog source, checked where they compile.

static_assert(__STDC_VERSION__ >= 202311L, "cog's sources are C23");

#if defined(__wasm__) && !defined(COG_SINGLE_THREAD)
#error "the web build is always single-threaded"
#endif

#include <stdint.h>

// Errors (architecture.md, Errors). Each distinct message is logged at COG_LOG_ERROR at most once a second by core's
// clock; the repeats in between are counted, and its next log carries "(repeated N times)".
//
// cog_fail_at_call reports a call that fails at the call: the message, "<call>: <fmt's text>", names what the call
// was given, and becomes the calling thread's last error, every time. cog_fail_later reports a failure found later,
// whose message starts with the id or path; it sets no last error, since no call failed.

[[gnu::format(printf, 2, 3)]] void cog_fail_at_call(const char *call, const char *fmt, ...);
[[gnu::format(printf, 1, 2)]] void cog_fail_later(const char *fmt, ...);

// What both do with their formatted message, at now, in seconds on core's clock, which tests give.
void cog_report_error(const char *message, bool at_call, double now);

// Forgets when each message was last logged and its repeats, so each is logged at its next failure: for the test
// harness, between tests.
void cog_forget_logged_errors(void);

// Parking threads on a 32-bit word, for the mutex and idle workers: a futex on Linux and Android, WaitOnAddress on
// Windows, a table of condition variables keyed by address on Apple. Native only: the web has no threads to park.
//
// cog_wait parks the calling thread while *address holds expected. It may also return for no reason, so the caller
// reads the word again. cog_wake_one and cog_wake_all wake one, or every, thread parked on address.

void cog_wait(volatile uint32_t *address, uint32_t expected);
void cog_wake_one(volatile uint32_t *address);
void cog_wake_all(volatile uint32_t *address);

#endif // COG_CORE_H
