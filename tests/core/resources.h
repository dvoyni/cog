// Frames, loads and loaders for core's resource tests: background steps run as the main loop runs them, until a
// condition holds or for a count of frames, and the built-in loader put back after a test removed it. A test including
// it includes threads.h before it.

#pragma once

#include "cog.h"
#include "core/core.h"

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

// Runs count frames' background steps, a little apart.
static void run_frames(int count) {
    for (int i = 0; i < count; i++) {
        cog_job_run_background(nullptr);
        sleep_a_little();
    }
}

static bool is_settled(const void *id) {
    return cog_get_resource_state(id) != COG_RESOURCE_PENDING;
}

// Runs frames until id is no longer pending, for up to five seconds, and gives its state.
static cog_resource_state settle(const char *id) {
    run_until(is_settled, id);
    return cog_get_resource_state(id);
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
