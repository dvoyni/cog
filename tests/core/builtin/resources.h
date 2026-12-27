// Frames, loads and loaders for core's resource tests: background steps run as the main loop runs them, until a
// condition holds, the errors a test hears in place of the harness, and the built-in loader put back after a test
// removed it. A test including it includes threads.h before it.

#pragma once

#include "cog.h"
#include "core/builtin/core.h"

#include <stdio.h>
#include <string.h>

static void sleep_a_little(void) {
#if !defined(__wasm__)
    sleep_ms(1);
#endif
}

// Runs frames' background steps, which the workers do where there are some, until done(arg) holds, however long that
// takes.
static void run_until(bool (*done)(const void *arg), const void *arg) {
    while (true) {
        cog_job_run_background(nullptr);
        if (done(arg)) return;
        sleep_a_little();
    }
}

// An id settle waits on, and the state it last read.
typedef struct settling {
    const char *id;
    cog_resource_state state;
} settling;

static bool is_settled(const void *arg) {
    settling *s = (settling *)arg;
    s->state = core_api->get_resource_state(s->id);
    return s->state != COG_RESOURCE_PENDING;
}

// Runs frames until id is no longer pending, however long that takes, and gives the state it read last, which no later
// read can contradict. An id not loaded reads FAILED, so one that a loader gets is settled only once that loader has
// run, such as after its dependent is.
static cog_resource_state settle(const char *id) {
    settling s = {id, COG_RESOURCE_PENDING};
    run_until(is_settled, &s);
    return s.state;
}

// What a test's own sink heard: how many errors whose message starts with `prefix`, the first few of them and the
// last. Workers log too, so the lock guards the messages, and count moves only once a message is written. The
// harness's sink comes back when the test ends.
enum { heard_kept = 4 };

static struct {
    cog_mutex lock;
    const char *prefix;
    _Atomic int count;
    char first[heard_kept][256];
    char last[256];
} heard;

static void record(void *, cog_log_level level, const char *message) {
    if (level != COG_LOG_ERROR || strncmp(message, heard.prefix, strlen(heard.prefix)) != 0) return;
    core_api->mutex_lock(&heard.lock);
    int n = heard.count;
    if (n < heard_kept) snprintf(heard.first[n], sizeof heard.first[n], "%s", message);
    snprintf(heard.last, sizeof heard.last, "%s", message);
    heard.count = n + 1;
    core_api->mutex_unlock(&heard.lock);
}

static void hear(const char *prefix) {
    core_api->mutex_lock(&heard.lock);
    heard.prefix = prefix;
    heard.count = 0;
    memset(heard.first, 0, sizeof heard.first);
    heard.last[0] = '\0';
    core_api->mutex_unlock(&heard.lock);
    core_api->on_log(record, nullptr);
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

// Runs frames until count errors are heard, however long that takes, then stops hearing; gives how many came by then.
// An error found on a worker can be logged after its id settles.
static int errors_heard(int count) {
    run_until(heard_enough, &count);
    core_api->on_log(nullptr, nullptr);
    return heard.count;
}

static void forget_loader(const char *pattern) {
    core_api->loader_register(pattern, 0, nullptr, nullptr);
}

// Puts back the built-in "*" loader, which a test removed to have ids no pattern matches.
static void restore_builtin_loader(void) {
    core_api->loader_register("*", COG_LOADER_READ_FILE, cog_data_load, nullptr);
}

static void load(const char *id) {
    core_api->resources_load(&id, 1);
}

static void unload(const char *id) {
    core_api->resources_unload(&id, 1);
}
