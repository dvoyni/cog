// Frames, loads and loaders for core's resource tests: background steps run as the main loop runs them, until a
// condition holds, the errors a test hears in place of the harness, and the built-in loader put back after a test
// removed it. A test including it includes threads.h before it.

#pragma once

#include "cog.h"
#include "core/core.h"

#include <stdio.h>
#include <string.h>

static void sleep_a_little(void) {
#if !defined(__wasm__)
    sleep_ms(1);
#endif
}

// Runs frames' background steps, which the workers do where there are some, until done(arg) holds, for up to five
// seconds, and gives whether it does.
static bool run_until(bool (*done)(const void *arg), const void *arg) {
    for (int i = 0; i < 5000; i++) {
        cog_job_run_background(nullptr);
        if (done(arg)) return true;
        sleep_a_little();
    }
    return false;
}

static bool is_settled(const void *id) {
    return cog_get_resource_state(id) != COG_RESOURCE_PENDING;
}

// Runs frames until id is no longer pending, for up to five seconds, and gives its state.
static cog_resource_state settle(const char *id) {
    run_until(is_settled, id);
    return cog_get_resource_state(id);
}

// What a test's own sink heard: how many errors whose message starts with `prefix`, the first few of them and the
// last. The harness's sink comes back when the test ends.
enum { heard_kept = 4 };

static struct {
    const char *prefix;
    _Atomic int count;
    char first[heard_kept][256];
    char last[256];
} heard;

static void record(void *, cog_log_level level, const char *message) {
    if (level != COG_LOG_ERROR || strncmp(message, heard.prefix, strlen(heard.prefix)) != 0) return;
    int n = heard.count++;
    if (n < heard_kept) snprintf(heard.first[n], sizeof heard.first[n], "%s", message);
    snprintf(heard.last, sizeof heard.last, "%s", message);
}

static void hear(const char *prefix) {
    heard.prefix = prefix;
    heard.count = 0;
    memset(heard.first, 0, sizeof heard.first);
    heard.last[0] = '\0';
    cog_on_log(record, nullptr);
}

// Whether one of the first errors heard holds text.
static bool heard_one(const char *text) {
    for (int i = 0; i < heard_kept; i++)
        if (strstr(heard.first[i], text)) return true;
    return false;
}

static bool heard_enough(const void *count) {
    return heard.count >= *(const int *)count;
}

// Runs frames until count errors are heard, for up to five seconds, then stops hearing; gives how many came. An error
// found on a worker can be logged after its id settles.
static int errors_heard(int count) {
    run_until(heard_enough, &count);
    cog_on_log(nullptr, nullptr);
    return heard.count;
}

static void forget_loader(const char *pattern) {
    cog_on_resource_request(pattern, false, nullptr, nullptr);
}

// Puts back the built-in "*" loader, which a test removed to have ids no pattern matches.
static void restore_builtin_loader(void) {
    cog_on_resource_request("*", true, cog_data_load, nullptr);
}

static void load(const char *id) {
    cog_resources_load(&id, 1);
}

static void unload(const char *id) {
    cog_resources_unload(&id, 1);
}
