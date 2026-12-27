// Loaders registered through core's api: core's own for every other id, a game's before cog_test_run and from jobs
// after it, each registration arriving at a wrapper of core, gfx's and audio's among them, and those two refused before
// core. Resources' own tests check the rules by which a pattern wins. Each test's body runs in a SPAWNed child, a fresh
// process, since the registry has no reset, those running the engine on headless.

#include "test.h"

#include "cog.h"
#include "core/builtin/core.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

// What a child wrote when it passed: nothing, cog's console included, so nothing was logged.
#define CHECK_CHILD_PASSED(name)                                                                                       \
    do {                                                                                                               \
        struct test_child child;                                                                                       \
        SPAWN(name, &child);                                                                                           \
        CHECK_EQ_STR("", child.output);                                                                                \
        CHECK_EQ_INT(0, child.exit_code);                                                                              \
    } while (0)

TEST_CHILD(matches_without_and_with_core) {
    cog_loader loader;
    char tie[256] = "";
    CHECK(!cog_match_loader("a.txt", &loader, tie, sizeof tie));
    cog_core_builtin_register();
    CHECK(cog_match_loader("a.txt", &loader, tie, sizeof tie));
    CHECK(loader.fn == cog_data_load);
    CHECK_EQ_UINT(COG_LOADER_READ_FILE, loader.flags);
    CHECK_EQ_STR("", tie);
}

TEST(core_s_register_function_registers_the_loader_of_every_other_id_and_before_it_there_is_none) {
    CHECK_CHILD_PASSED(matches_without_and_with_core);
}

// Which loader each id reached: its payload, or -1 for none yet.
enum { loader_ids = 64 };

static _Atomic int reached[loader_ids];

// Notes its payload for the id's last character's index into reached, "a" 0 on, and creates the id as CPU data.
static void note_loader(void *payload, cog_resource res, const char *id, cog_bytes, cog_bytes, bool) {
    reached[id[strlen(id) - 1] - 'a'] = (int)(intptr_t)payload;
    core_api->data_create(res, (cog_bytes){"x", 1});
}

// Runs frames' background steps, which the workers do where there are some, until id is no longer pending, however
// long that takes, and gives its state.
static cog_resource_state settle(const char *id) {
    cog_resource_state state;
    while ((state = core_api->get_resource_state(id)) == COG_RESOURCE_PENDING) cog_job_run_background(nullptr);
    return state;
}

// Loads id and gives the loader's payload it reached once it settled ready, or -1.
static int load_payload(const char *id) {
    reached[id[strlen(id) - 1] - 'a'] = -1;
    core_api->resources_load(&id, 1);
    int by = settle(id) == COG_RESOURCE_READY ? reached[id[strlen(id) - 1] - 'a'] : -1;
    core_api->resources_unload(&id, 1);
    return by;
}

static void check_loading_early(void) {
    CHECK_EQ_INT(1, load_payload("early/a"));
    CHECK_EQ_INT(2, load_payload("early/x.dat/b"));
}

static int body_loading_early(void *) {
    check_loading_early();
    return 0;
}

TEST_CHILD(registers_loaders_early) {
    test_register_headless();
    test_get_apis();
    core_api->loader_register("early/*", 0, note_loader, (void *)1);
    core_api->loader_register("early/x.dat/*", 0, note_loader, (void *)2);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){0}, body_loading_early, nullptr));
}

// What a child running the engine wrote when it passed: cog's start line alone, so nothing else was logged.
#define CHECK_RUNNING_CHILD_PASSED(name)                                                                               \
    do {                                                                                                               \
        struct test_child child;                                                                                       \
        SPAWN(name, &child);                                                                                           \
        CHECK(strncmp(child.output, "INFO: cog ", strlen("INFO: cog ")) == 0);                                        \
        CHECK_EQ_PTR(child.output + strlen(child.output) - 1, strchr(child.output, '\n'));                             \
        CHECK_EQ_INT(0, child.exit_code);                                                                              \
    } while (0)

TEST(loaders_registered_before_cog_test_run_load_their_ids_after_the_most_specific_winning) {
    CHECK_RUNNING_CHILD_PASSED(registers_loaders_early);
}

// Each item registers, or removes, the loader of "jobs/<letter>*" with its index as payload.
static bool register_in_item(void *, uint32_t index) {
    char pattern[16];
    snprintf(pattern, sizeof pattern, "jobs/%c*", 'a' + (int)index);
    core_api->loader_register(pattern, 0, note_loader, (void *)(intptr_t)(index + 1));
    return true;
}

static bool remove_in_item(void *, uint32_t index) {
    char pattern[16];
    snprintf(pattern, sizeof pattern, "jobs/%c*", 'a' + (int)index);
    core_api->loader_register(pattern, 0, nullptr, nullptr);
    return true;
}

static void run_items(bool (*fn)(void *, uint32_t)) {
    cog_job job = core_api->job_run(fn, nullptr, 26, COG_JOB_HIGH);
    core_api->job_wait(job);
    core_api->job_release(job);
}

static void check_registering_from_jobs(void) {
    core_api->loader_register("jobs/*", 0, note_loader, (void *)100);
    run_items(register_in_item);
    char id[16];
    for (int i = 0; i < 26; i++) {
        snprintf(id, sizeof id, "jobs/%c/%c", 'a' + i, 'a' + i);
        CHECK_EQ_INT(i + 1, load_payload(id));
    }
    run_items(remove_in_item);
    for (int i = 0; i < 26; i++) {
        snprintf(id, sizeof id, "jobs/%c/again/%c", 'a' + i, 'a' + i);
        CHECK_EQ_INT(100, load_payload(id));
    }
}

static int body_registering_from_jobs(void *) {
    check_registering_from_jobs();
    return 0;
}

TEST_CHILD(registers_loaders_from_jobs) {
    test_register_headless();
    test_get_apis();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){0}, body_registering_from_jobs, nullptr));
}

TEST(loaders_registered_and_removed_from_jobs_after_cog_test_run_load_their_ids) {
    CHECK_RUNNING_CHILD_PASSED(registers_loaders_from_jobs);
}

// ---- a wrapper of core seeing each registration arrive

static const cog_core_api *wrapped_core;
static cog_core_api loaders_wrapper;

// The patterns that arrived, each after a space, in order.
static char arrived[256];

static void note_registration(const char *pattern, uint32_t flags, cog_resource_loader_fn fn, void *payload) {
    size_t length = strlen(arrived);
    snprintf(arrived + length, sizeof arrived - length, " %s", pattern);
    wrapped_core->loader_register(pattern, flags, fn, payload);
}

static void *wrap_loaders(void *, const void *current, uint32_t *out_version) {
    (void)out_version; // current's, which the wrapper reports as it is
    wrapped_core = current;
    loaders_wrapper = *wrapped_core;
    loaders_wrapper.loader_register = note_registration;
    return &loaders_wrapper;
}

// Checks that id is loaded by a loader that flags and payload were registered with, not by core's own.
static void check_handed_on(const char *id, uint32_t flags, void *payload) {
    cog_loader loader;
    char tie[256] = "";
    CHECK(cog_match_loader(id, &loader, tie, sizeof tie));
    CHECK(loader.fn != cog_data_load);
    CHECK_EQ_UINT(flags, loader.flags);
    CHECK_EQ_PTR(payload, loader.payload);
}

TEST_CHILD(registers_through_a_wrapped_core) {
    cog_core_builtin_register();
    cog_api_register(COG_CORE_API, wrap_loaders, nullptr);
    test_get_apis();
    cog_platform_headless_register();
    cog_gfx_headless_register();
    CHECK_EQ_STR(" *.png *.jpg *.jpeg *.webp *.ktx2 *.wgsl *.ttf *.otf *.bin", arrived);
    arrived[0] = '\0';
    cog_audio_headless_register();
    CHECK_EQ_STR(" *.opus *.ogg *.mp3 *.wav", arrived);
    arrived[0] = '\0';
    core_api->loader_register("levels/*", 0, note_loader, (void *)7);
    CHECK_EQ_STR(" levels/*", arrived);
    check_handed_on("a.png", COG_LOADER_READ_FILE | COG_LOADER_READ_TRAITS, nullptr);
    check_handed_on("a.wav", COG_LOADER_READ_FILE | COG_LOADER_READ_TRAITS, nullptr);
    check_handed_on("levels/a", 0, (void *)7);
}

TEST(a_wrapper_of_core_sees_gfxs_audios_and_a_games_registrations_and_hands_each_on) {
    CHECK_CHILD_PASSED(registers_through_a_wrapped_core);
}

// ---- before core

// The line core's reach writes, where the console takes it: the web's writes none before its abort.
static void check_core_missing(struct test_child *child) {
    CHECK(child->aborted);
#if !defined(__wasm__)
    CHECK_EQ_STR("FATAL: cog requires " COG_CORE_API ", which is not registered: compose first, with "
                 "cog_plugin_register_builtins()\n",
                 child->output);
#endif
}

TEST_CHILD(registers_gfx_before_core) {
    cog_gfx_headless_register();
    puts("went on without core");
}

TEST_CHILD(registers_audio_before_core) {
    cog_audio_headless_register();
    puts("went on without core");
}

TEST(registering_gfx_or_audio_before_core_stops_at_once_saying_core_is_missing) {
    struct test_child child;
    SPAWN(registers_gfx_before_core, &child);
    check_core_missing(&child);
    SPAWN(registers_audio_before_core, &child);
    check_core_missing(&child);
}
