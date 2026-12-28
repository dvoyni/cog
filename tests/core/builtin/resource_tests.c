// Resources through core's private header: handles reserved by id, loaders registered by pattern, requests run as
// background job items, gets that load on first use, creates into handles, sub-ids, an id's readiness and failure,
// reference counts, CPU data, dependencies, progress and reloads. A test resource type, whose create, get, use, update
// and destroy stand in for the modules', and which can be marked lost, makes what the loaders create. Each test uses
// ids of its own, which stay for the life of the program, and removes the loaders it registered.

// threads.h's nanosleep and sysconf, which glibc declares under -std=c23 only when asked, before the first header.
#define _DEFAULT_SOURCE

#include "test.h"

#include "cog.h"
#include "core/builtin/core.h"
#include "core/threads.h"
#include "core/builtin/resources.h"

#include <stdio.h>
#include <string.h>

// ---- the test resource type

static _Atomic int made, destroyed;

static void destroy_test(void *object) {
    destroyed++;
    core_api->free(object);
}

static const cog_resource_type test_type = {.name = "test", .destroy = destroy_test};
static const cog_resource_type widget_type = {.name = "widget", .destroy = destroy_test};

// Creates a resource of type in state into res, and gives what the create returns. The object is a word holding
// its own number, which the last create gave, in last_made.
static _Atomic(void *) last_made;

static uint64_t create_as(cog_resource res, const cog_resource_type *type, cog_resource_state state) {
    int *object = core_api->alloc(sizeof *object);
    *object = ++made;
    last_made = object;
    return core_api->resource_put(res, type, object, state, "test_create");
}

static uint64_t test_create(cog_resource res) {
    return create_as(res, &test_type, COG_RESOURCE_READY);
}

static cog_resource test_get(const char *id) {
    return core_api->resource_get(id, &test_type, "test_get", nullptr);
}

// What a module's call does with a handle: its object, NULL when it cannot be used.
static int *test_use(uint64_t handle) {
    return core_api->resource_object(handle, &test_type, "test_use", nullptr, nullptr);
}

static cog_resource_state test_state(uint64_t handle) {
    cog_resource_state state;
    core_api->resource_object(handle, &test_type, "test_state", &state, nullptr);
    return state;
}

// ---- loaders that note their calls

enum { max_loaders = 8 };

// What each noting loader, by its index, was called with.
static struct {
    cog_mutex lock;
    int calls[max_loaders];
    char id[max_loaders][64];
    uint64_t res[max_loaders];
    uint32_t thread[max_loaders];
    bool had_file, reload;
} noted;

static void forget_calls(void) {
    core_api->mutex_lock(&noted.lock);
    memset(noted.calls, 0, sizeof noted.calls);
    memset(noted.id, 0, sizeof noted.id);
    noted.had_file = noted.reload = false;
    core_api->mutex_unlock(&noted.lock);
}

static int calls_of(int loader) {
    core_api->mutex_lock(&noted.lock);
    int calls = noted.calls[loader];
    core_api->mutex_unlock(&noted.lock);
    return calls;
}

// Notes the call under its payload's index, then creates the id's resource.
static void note(void *payload, cog_resource res, const char *id, cog_bytes file, cog_bytes, bool reload) {
    int i = (int)(intptr_t)payload;
    core_api->mutex_lock(&noted.lock);
    noted.calls[i]++;
    snprintf(noted.id[i], sizeof noted.id[i], "%s", id);
    noted.res[i] = res.id;
    noted.thread[i] = core_api->job_get_thread_index();
    noted.had_file |= file.ptr || file.size;
    noted.reload |= reload;
    core_api->mutex_unlock(&noted.lock);
    test_create(res);
}

static bool is_set(const void *flag) {
    return *(const _Atomic bool *)flag;
}

// Loads id with fn and payload as the loader for pattern, hearing the errors that start with the quoted id, and gives
// the state it settled in; then unloads it and forgets the loader. heard has the errors.
static cog_resource_state load_hearing(const char *pattern, cog_resource_loader_fn fn, void *payload, const char *id) {
    static char quoted[64];
    snprintf(quoted, sizeof quoted, "\"%s\"", id);
    core_api->loader_register(pattern, 0, fn, payload);
    hear(quoted);
    load(id);
    cog_resource_state state = settle(id);
    errors_heard(1);
    forget_loader(pattern);
    unload(id);
    return state;
}

// ---- patterns

// architecture.md's table, each pattern's loader noting under its row.
static const char *const table[] = {"*.png", "levels/*.json", "*.json", "ui/logo.png", "gen/noise_*", "*"};
enum { table_rows = sizeof table / sizeof table[0] };

static void register_table(cog_resource_loader_fn fn) {
    for (int i = 0; i < table_rows; i++) core_api->loader_register(table[i], 0, fn, (void *)(intptr_t)i);
}

TEST(with_architectures_table_registered_each_id_reaches_the_loader_the_table_names) {
    static const struct {
        const char *id;
        int row;
    } cases[] = {
        {"table/hero.png", 0},       {"table/deep/dir/tile.png", 0}, {"levels/1.json", 1}, {"table/config.json", 2},
        {"ui/logo.png", 3},          {"gen/noise_256", 4},           {"table/readme.txt", 5},
        {"table/levels/x.json", 2}, // levels/ is a prefix: under another folder it is any JSON
    };
    enum { case_count = sizeof cases / sizeof cases[0] };
    forget_calls();
    register_table(note);
    int wrong = 0;
    for (int i = 0; i < case_count; i++) {
        int before = calls_of(cases[i].row);
        load(cases[i].id);
        if (settle(cases[i].id) != COG_RESOURCE_READY || calls_of(cases[i].row) != before + 1 ||
            strcmp(noted.id[cases[i].row], cases[i].id) != 0) {
            printf("  %s did not reach %s\n", cases[i].id, table[cases[i].row]);
            wrong++;
        }
        unload(cases[i].id);
    }
    register_table(nullptr);
    restore_builtin_loader();
    CHECK_EQ_INT(0, wrong);
}

TEST(two_equally_specific_patterns_log_one_error_naming_the_id_and_the_later_ones_loader_runs) {
    forget_calls();
    core_api->loader_register("tie/*", 0, note, (void *)0);
    core_api->loader_register("*.tie", 0, note, (void *)1);
    hear("\"tie/a.tie\"");
    load("tie/a.tie");
    cog_resource_state state = settle("tie/a.tie");
    core_api->on_log(nullptr, nullptr);
    unload("tie/a.tie");
    forget_loader("tie/*");
    forget_loader("*.tie");
    CHECK_EQ_INT(COG_RESOURCE_READY, state);
    CHECK_EQ_INT(0, calls_of(0));
    CHECK_EQ_INT(1, calls_of(1));
    CHECK_EQ_INT(1, heard.count);
    CHECK_EQ_STR("\"tie/a.tie\": loader patterns \"tie/*\" and \"*.tie\" match it equally well; \"*.tie\", registered "
                 "later, loads it",
                 heard.last);
}

TEST(registering_a_pattern_again_replaces_its_loader_and_makes_it_the_later_registration) {
    forget_calls();
    core_api->loader_register("again/*", 0, note, (void *)0);
    core_api->loader_register("*.again", 0, note, (void *)1);
    core_api->loader_register("again/*", 0, note, (void *)2);
    EXPECT_ERROR("\"again/a.again\": loader patterns \"*.again\" and \"again/*\"");
    load("again/a.again");
    cog_resource_state state = settle("again/a.again");
    unload("again/a.again");
    forget_loader("again/*");
    forget_loader("*.again");
    CHECK_EQ_INT(COG_RESOURCE_READY, state);
    CHECK_EQ_INT(0, calls_of(0));
    CHECK_EQ_INT(0, calls_of(1));
    CHECK_EQ_INT(1, calls_of(2));
}

TEST(a_better_pattern_registered_mid_request_does_not_move_it_and_a_null_fn_removes_a_loader) {
    forget_calls();
    core_api->loader_register("mid/*", 0, note, (void *)0);
    load("mid/x.dat");
    core_api->loader_register("mid/x.*", 0, note, (void *)1);
    cog_resource_state moved = settle("mid/x.dat");
    forget_loader("mid/x.*");
    forget_loader("mid/*");
    CHECK_EQ_INT(COG_RESOURCE_READY, moved);
    CHECK_EQ_INT(1, calls_of(0));
    CHECK_EQ_INT(0, calls_of(1));
    unload("mid/x.dat");

    EXPECT_ERROR("\"mid/y.dat\": no loader's pattern matches it");
    forget_loader("*");
    load("mid/y.dat");
    restore_builtin_loader();
    CHECK_EQ_INT(COG_RESOURCE_FAILED, core_api->get_resource_state("mid/y.dat"));
    CHECK_EQ_INT(1, calls_of(0));
    unload("mid/y.dat");
}

TEST(a_null_pattern_does_nothing_and_sets_the_last_error) {
    EXPECT_ERROR("core_api->loader_register: pattern is NULL");
    core_api->loader_register(nullptr, 0, note, nullptr);
    CHECK(strstr(core_api->get_last_error(), "core_api->loader_register: pattern is NULL") != nullptr);
}

// ---- requests

static struct {
    cog_resource_request *work;
    _Atomic bool returned;
} held;

static void create_and_hold(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    test_create(res);
    held.work = cog_resource_work_hold();
    held.returned = true;
}

// Loads id with create_and_hold as the loader for pattern, until the loader has returned, then forgets the loader.
static void load_holding(const char *pattern, const char *id) {
    held.work = nullptr;
    held.returned = false;
    core_api->loader_register(pattern, 0, create_and_hold, nullptr);
    load(id);
    run_until(is_set, &held.returned);
    forget_loader(pattern);
}

TEST(a_loader_runs_once_as_a_background_item_with_the_ids_handle_and_the_id) {
    forget_calls();
    core_api->loader_register("once/*", 0, note, (void *)0);
    load("once/a");
    // Without workers, only a frame's background step runs it.
    if (core_api->job_get_worker_count() == 0) CHECK_EQ_INT(0, calls_of(0));
    cog_resource_state state = settle("once/a");
    forget_loader("once/*");
    CHECK_EQ_INT(COG_RESOURCE_READY, state);
    CHECK_EQ_INT(1, calls_of(0));
    CHECK_EQ_STR("once/a", noted.id[0]);
    CHECK_EQ_UINT(test_get("once/a").id, noted.res[0]);
    CHECK(noted.res[0] != 0);
    CHECK(!noted.had_file);
    CHECK(!noted.reload);
    // On a worker where there are some, else on the main thread's background step.
    if (core_api->job_get_worker_count() != 0) CHECK(noted.thread[0] != 0);
    cog_job_run_background(nullptr);
    CHECK_EQ_INT(1, calls_of(0));
    unload("once/a");
}

TEST(an_id_reads_pending_until_its_loader_and_the_work_held_open_have_returned_then_ready) {
    load_holding("held/*", "held/a");
    CHECK(held.returned);
    CHECK(held.work != nullptr);
    cog_job_run_background(nullptr);
    CHECK_EQ_INT(COG_RESOURCE_PENDING, core_api->get_resource_state("held/a"));
    cog_resource_work_done(held.work);
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("held/a"));
    unload("held/a");
}

TEST(outside_any_requests_work_nothing_is_held) {
    CHECK(cog_resource_work_hold() == nullptr);
    cog_resource_work_done(nullptr);
}

// ---- failing an id

static void fail_twice(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    core_api->resource_fail(res, "bad data at byte %d", 12);
    core_api->resource_fail(res, "bad data again");
}

static void create_nothing(void *, cog_resource, const char *, cog_bytes, cog_bytes, bool) {}

TEST(a_loader_calling_cog_resource_fail_fails_the_id_logged_once_starting_with_the_id) {
    CHECK_EQ_INT(COG_RESOURCE_FAILED, load_hearing("fail/*", fail_twice, nullptr, "fail/a"));
    CHECK_EQ_INT(1, heard.count);
    CHECK_EQ_STR("\"fail/a\": bad data at byte 12", heard.last);
}

TEST(a_loader_returning_having_created_nothing_fails_the_id_logged_once_starting_with_the_id) {
    CHECK_EQ_INT(COG_RESOURCE_FAILED, load_hearing("empty/*", create_nothing, nullptr, "empty/a"));
    CHECK_EQ_INT(1, heard.count);
    CHECK_EQ_STR("\"empty/a\": its loader created nothing", heard.last);
}

TEST(failing_handle_0_is_silent_and_a_stale_handle_sets_the_last_error) {
    core_api->resource_fail((cog_resource){}, "nothing");
    EXPECT_ERROR("core_api->resource_fail: resource 0x00000000000000ff is stale");
    core_api->resource_fail((cog_resource){0xff}, "nothing");
    CHECK(strstr(core_api->get_last_error(), "core_api->resource_fail: resource 0x00000000000000ff is stale") != nullptr);
}

TEST(failing_an_id_not_loaded_does_nothing_silently) {
    core_api->loader_register("failnot/*", 0, note, (void *)0);
    cog_resource res = test_get("failnot/a");
    cog_resource_state state = settle("failnot/a");
    forget_loader("failnot/*");
    CHECK_EQ_INT(COG_RESOURCE_READY, state);
    unload("failnot/a");
    core_api->resource_fail(res, "too late");
    CHECK_EQ_INT(COG_RESOURCE_FAILED, core_api->get_resource_state("failnot/a"));
}

// ---- gets

TEST(a_get_of_an_id_not_loaded_gives_its_handle_at_once_the_same_every_time_and_starts_one_request) {
    forget_calls();
    core_api->loader_register("get/*", 0, note, (void *)0);
    cog_resource first = test_get("get/a");
    CHECK(first.id != 0);
    CHECK_EQ_UINT(first.id, test_get("get/a").id);
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("get/a"));
    CHECK_EQ_UINT(first.id, test_get("get/a").id);
    cog_job_run_background(nullptr);
    CHECK_EQ_INT(1, calls_of(0));
    CHECK_EQ_UINT(first.id, noted.res[0]);
    CHECK(test_get("get/b").id != first.id);
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("get/b"));
    forget_loader("get/*");
    unload("get/a");
    unload("get/b");
}

TEST(a_get_of_a_null_id_gives_0_and_sets_the_last_error_naming_the_call) {
    EXPECT_ERROR("test_get: id is NULL");
    CHECK_EQ_UINT(0, test_get(nullptr).id);
    CHECK(strstr(core_api->get_last_error(), "test_get: id is NULL") != nullptr);
}

// ---- counts

TEST(an_id_loaded_twice_runs_its_loader_once_and_stays_loaded_until_unloaded_twice) {
    forget_calls();
    core_api->loader_register("twice/*", 0, note, (void *)0);
    const char *ids[] = {"twice/a", "twice/a"};
    core_api->resources_load(ids, 2);
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("twice/a"));
    unload("twice/a");
    CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state("twice/a"));
    unload("twice/a");
    CHECK_EQ_INT(COG_RESOURCE_FAILED, core_api->get_resource_state("twice/a"));
    forget_loader("twice/*");
    CHECK_EQ_INT(1, calls_of(0));
}

TEST(a_get_that_started_the_load_counts_as_one_and_later_gets_add_nothing) {
    forget_calls();
    core_api->loader_register("got/*", 0, note, (void *)0);
    test_get("got/a");
    load("got/a");
    test_get("got/a");
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("got/a"));
    unload("got/a");
    CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state("got/a"));
    unload("got/a");
    CHECK_EQ_INT(COG_RESOURCE_FAILED, core_api->get_resource_state("got/a"));

    // Loaded first, a get adds nothing.
    load("got/b");
    test_get("got/b");
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("got/b"));
    unload("got/b");
    CHECK_EQ_INT(COG_RESOURCE_FAILED, core_api->get_resource_state("got/b"));
    forget_loader("got/*");
    CHECK_EQ_INT(2, calls_of(0));
}

#if !defined(__wasm__)
static volatile uint32_t gate_open;
static _Atomic uint32_t at_gate;

static bool held_at_gate(void *, uint32_t) {
    at_gate++;
    while (!__atomic_load_n(&gate_open, __ATOMIC_SEQ_CST)) sleep_ms(1);
    return true;
}
#endif

// Runs body while every worker is held at a gate, so a loader's item it starts waits until it has returned: workers
// take high-priority items first.
static void with_workers_held(void (*body)(void)) {
#if defined(__wasm__)
    body();
#else
    uint32_t workers = core_api->job_get_worker_count();
    gate_open = 0;
    at_gate = 0;
    cog_job gate = core_api->job_run(held_at_gate, nullptr, workers, COG_JOB_HIGH);
    while (at_gate < workers) sleep_ms(1);
    body();
    __atomic_store_n(&gate_open, 1, __ATOMIC_SEQ_CST);
    core_api->job_wait(gate);
    core_api->job_release(gate);
    CHECK_EQ_UINT(workers, at_gate);
#endif
}

static void load_then_unload_early(void) {
    load("early/a");
    unload("early/a");
}

TEST(an_id_unloaded_to_0_before_its_loader_starts_is_never_called_and_loads_again_later) {
    forget_calls();
    core_api->loader_register("early/*", 0, note, (void *)0);
    with_workers_held(load_then_unload_early);
    cog_job_run_background(nullptr);
    CHECK_EQ_INT(0, calls_of(0));
    CHECK_EQ_INT(COG_RESOURCE_FAILED, core_api->get_resource_state("early/a"));

    // Loading it again starts a request of its own; the dropped one never calls the loader.
    load("early/a");
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("early/a"));
    forget_loader("early/*");
    CHECK_EQ_INT(1, calls_of(0));
    unload("early/a");
}

static _Atomic bool unloaded_first;

static void unload_then_create(void *, cog_resource res, const char *id, cog_bytes, cog_bytes, bool) {
    unload(id);
    unloaded_first = core_api->get_resource_state(id) == COG_RESOURCE_FAILED;
    test_create(res);
    core_api->resource_fail(res, "dropped, so never logged");
}

static bool some_destroyed(const void *) {
    return destroyed > 0;
}

TEST(a_resource_a_running_loader_creates_after_its_id_is_unloaded_to_0_is_dropped_silently) {
    made = destroyed = 0;
    unloaded_first = false;
    core_api->loader_register("drop/*", 0, unload_then_create, nullptr);
    load("drop/a");
    run_until(some_destroyed, nullptr);
    forget_loader("drop/*");
    CHECK(unloaded_first);
    CHECK_EQ_INT(1, made);
    CHECK_EQ_INT(1, destroyed);
    CHECK(test_use(core_api->resource_id("drop/a").id) == nullptr);
    CHECK_EQ_INT(COG_RESOURCE_FAILED, core_api->get_resource_state("drop/a"));
}

TEST(unloading_an_id_not_loaded_does_nothing_sets_the_last_error_and_logs) {
    EXPECT_ERROR("core_api->resources_unload: \"never/a\" is not loaded");
    unload("never/a");
    CHECK(strstr(core_api->get_last_error(), "core_api->resources_unload: \"never/a\" is not loaded") != nullptr);
    CHECK_EQ_INT(COG_RESOURCE_FAILED, core_api->get_resource_state("never/a"));
}

TEST(null_ids_with_a_count_do_nothing_set_the_last_error_and_log) {
    EXPECT_ERROR("core_api->resources_load: ids is NULL with a count of 2");
    EXPECT_ERROR("core_api->resources_unload: ids is NULL with a count of 3");
    core_api->resources_load(nullptr, 2);
    CHECK(strstr(core_api->get_last_error(), "core_api->resources_load: ids is NULL") != nullptr);
    core_api->resources_unload(nullptr, 3);
    CHECK(strstr(core_api->get_last_error(), "core_api->resources_unload: ids is NULL") != nullptr);
    core_api->resources_load(nullptr, 0);
    core_api->resources_unload(nullptr, 0);
}

TEST(an_id_never_loaded_reads_failed_unlogged) {
    CHECK_EQ_INT(COG_RESOURCE_FAILED, core_api->get_resource_state("never/b"));
}

TEST(with_the_built_in_loader_removed_an_id_no_loader_matches_reads_failed_and_is_logged) {
    EXPECT_ERROR("\"nomatch/a\": no loader's pattern matches it");
    forget_loader("*");
    CHECK(test_get("nomatch/a").id != 0);
    restore_builtin_loader();
    CHECK_EQ_INT(COG_RESOURCE_FAILED, core_api->get_resource_state("nomatch/a"));
    unload("nomatch/a");
}

TEST(cog_ids_are_always_loaded_and_ready_and_never_requested) {
    forget_calls();
    core_api->loader_register("cog:*", 0, note, (void *)0);
    CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state("cog:textures/white"));
    CHECK(test_get("cog:textures/white").id != 0);
    load("cog:textures/white");
    unload("cog:textures/white");
    unload("cog:textures/white");
    cog_job_run_background(nullptr);
    CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state("cog:textures/white"));
    forget_loader("cog:*");
    CHECK_EQ_INT(0, calls_of(0));
}

// ---- handles reserved by id

TEST(cog_resource_id_gives_one_handle_per_id_the_same_through_a_load_and_an_unload_and_loads_nothing) {
    forget_calls();
    core_api->loader_register("rid/*", 0, note, (void *)0);
    cog_resource first = core_api->resource_id("rid/a");
    CHECK(first.id != 0);
    CHECK_EQ_UINT(first.id, core_api->resource_id("rid/a").id);
    CHECK_EQ_INT(0, calls_of(0));
    CHECK_EQ_INT(COG_RESOURCE_FAILED, core_api->get_resource_state("rid/a"));

    load("rid/a");
    CHECK_EQ_UINT(first.id, core_api->resource_id("rid/a").id);
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("rid/a"));
    CHECK_EQ_UINT(first.id, noted.res[0]);
    CHECK_EQ_UINT(first.id, core_api->resource_id("rid/a").id);
    unload("rid/a");
    CHECK_EQ_UINT(first.id, core_api->resource_id("rid/a").id);
    CHECK_EQ_UINT(first.id, test_get("rid/a").id);
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("rid/a"));
    forget_loader("rid/*");
    unload("rid/a");
    CHECK(core_api->resource_id("rid/b").id != first.id);
}

TEST(cog_new_resource_id_gives_a_new_handle_on_each_call) {
    cog_resource a = core_api->new_resource_id(), b = core_api->new_resource_id();
    CHECK(a.id != 0);
    CHECK(b.id != 0);
    CHECK(a.id != b.id);
    CHECK(a.id != core_api->resource_id("new/a").id);
}

TEST(cog_resource_id_of_a_null_id_gives_0_and_sets_the_last_error) {
    EXPECT_ERROR("core_api->resource_id: id is NULL");
    CHECK_EQ_UINT(0, core_api->resource_id(nullptr).id);
    CHECK(strstr(core_api->get_last_error(), "core_api->resource_id: id is NULL") != nullptr);
}

// ---- creates into handles

// What a loader saw of its creates: what each returned, and the last error its thread had after.
static struct {
    uint64_t returned[2];
    char error[256];
} saw;

static void forget_saw(void) {
    memset(&saw, 0, sizeof saw);
}

static void note_error(void) {
    snprintf(saw.error, sizeof saw.error, "%s", core_api->get_last_error());
}

static void create_and_note(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    saw.returned[0] = test_create(res);
}

TEST(a_loaders_create_into_its_ids_handle_returns_that_handle_which_the_types_get_gives) {
    forget_saw();
    core_api->loader_register("kind/*", 0, create_and_note, nullptr);
    cog_resource res = test_get("kind/a");
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("kind/a"));
    forget_loader("kind/*");
    CHECK_EQ_UINT(res.id, saw.returned[0]);
    CHECK_EQ_UINT(res.id, test_get("kind/a").id);
    CHECK(test_use(res.id) != nullptr);
    CHECK_EQ_INT(COG_RESOURCE_READY, test_state(res.id));

    EXPECT_ERROR("widget_get: \"kind/a\" holds a test, not a widget");
    CHECK_EQ_UINT(0, core_api->resource_get("kind/a", &widget_type, "widget_get", nullptr).id);
    CHECK(strstr(core_api->get_last_error(), "widget_get: \"kind/a\" holds a test, not a widget") != nullptr);
    unload("kind/a");
}

static void create_twice(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    saw.returned[0] = test_create(res);
    saw.returned[1] = create_as(res, &widget_type, COG_RESOURCE_READY);
    note_error();
}

static void create_into_another_id(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    test_create(res);
    saw.returned[0] = test_create(core_api->resource_id("refuse/other"));
    note_error();
}

static void create_into_unmanaged(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    test_create(res);
    saw.returned[0] = test_create(core_api->new_resource_id());
    note_error();
}

// Loads id with fn as its loader, and gives the state it settled in.
static cog_resource_state load_with(const char *pattern, cog_resource_loader_fn fn, const char *id) {
    core_api->loader_register(pattern, 0, fn, nullptr);
    load(id);
    cog_resource_state state = settle(id);
    forget_loader(pattern);
    return state;
}

TEST(a_create_into_a_handle_holding_a_resource_returns_0_sets_the_last_error_and_keeps_the_first) {
    forget_saw();
    destroyed = 0;
    EXPECT_ERROR("test_create: \"refuse/twice\" holds a test already");
    CHECK_EQ_INT(COG_RESOURCE_READY, load_with("refuse/twice", create_twice, "refuse/twice"));
    CHECK_EQ_UINT(core_api->resource_id("refuse/twice").id, saw.returned[0]);
    CHECK_EQ_UINT(0, saw.returned[1]);
    CHECK_EQ_STR("test_create: \"refuse/twice\" holds a test already", saw.error);
    CHECK_EQ_INT(1, destroyed);
    CHECK(test_use(saw.returned[0]) != nullptr);
    unload("refuse/twice");
}

TEST(a_loaders_create_into_another_ids_handle_returns_0_and_sets_the_last_error) {
    forget_saw();
    EXPECT_ERROR("test_create: \"refuse/other\" is not \"refuse/a\" or one of its sub-ids, whose loader is running");
    CHECK_EQ_INT(COG_RESOURCE_READY, load_with("refuse/a", create_into_another_id, "refuse/a"));
    CHECK_EQ_UINT(0, saw.returned[0]);
    CHECK(strstr(saw.error, "\"refuse/other\" is not \"refuse/a\"") != nullptr);
    CHECK(test_use(core_api->resource_id("refuse/other").id) == nullptr);
    unload("refuse/a");
}

TEST(a_loaders_create_into_an_unmanaged_handle_returns_0_and_sets_the_last_error) {
    forget_saw();
    EXPECT_ERROR("is unmanaged, and \"refuse/b\"'s loader creates only into its id's handle and its sub-ids'");
    CHECK_EQ_INT(COG_RESOURCE_READY, load_with("refuse/b", create_into_unmanaged, "refuse/b"));
    CHECK_EQ_UINT(0, saw.returned[0]);
    CHECK(strstr(saw.error, "test_create: resource 0x") != nullptr);
    unload("refuse/b");
}

// A loader's create, and a part of it, as an atlas's texture is, put into a handle from core_api->new_resource_id.
static void create_with_a_part(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    test_create(res);
    cog_resource part = core_api->new_resource_id();
    int *object = core_api->alloc(sizeof *object);
    *object = ++made;
    saw.returned[0] = core_api->resource_put_part(part, &test_type, object, COG_RESOURCE_READY, "test_create_part");
    saw.returned[1] = part.id;
}

TEST(a_loaders_part_goes_into_an_unmanaged_handle_and_stays_until_its_owner_destroys_it) {
    forget_saw();
    CHECK_EQ_INT(COG_RESOURCE_READY, load_with("part/a", create_with_a_part, "part/a"));
    CHECK(saw.returned[0] != 0);
    CHECK_EQ_UINT(saw.returned[1], saw.returned[0]);
    CHECK(core_api->resource_managed(core_api->resource_id("part/a").id));
    CHECK(!core_api->resource_managed(saw.returned[0]));
    unload("part/a");
    CHECK(test_use(saw.returned[0]) != nullptr);
    core_api->resource_destroy(saw.returned[0], &test_type, "test_destroy");
    CHECK(!core_api->resource_managed(saw.returned[0]));
    CHECK(!core_api->resource_managed(0));
}

TEST(a_create_from_outside_any_ids_work_into_an_ids_handle_returns_0_and_sets_the_last_error) {
    destroyed = 0;
    cog_resource res = core_api->resource_id("refuse/c");
    EXPECT_ERROR("test_create: \"refuse/c\" is an id's handle, which only its loader creates into");
    CHECK_EQ_UINT(0, test_create(res));
    CHECK(strstr(core_api->get_last_error(), "test_create: \"refuse/c\" is an id's handle") != nullptr);
    CHECK_EQ_INT(1, destroyed);
    CHECK(test_use(res.id) == nullptr);
}

TEST(a_refused_cog_data_create_does_nothing) {
    cog_resource res = core_api->new_resource_id();
    CHECK_EQ_UINT(res.id, test_create(res));
    int *object = test_use(res.id);
    int value = 7;
    EXPECT_ERROR("core_api->data_create: resource 0x");
    EXPECT_ERROR("core_api->data_create: \"refuse/data\" is an id's handle");
    core_api->data_create(res, COG_BYTES(value));
    CHECK(strstr(core_api->get_last_error(), "holds a test already") != nullptr);
    CHECK_EQ_PTR(object, test_use(res.id));
    core_api->data_create(core_api->resource_id("refuse/data"), COG_BYTES(value));
    CHECK(test_use(core_api->resource_id("refuse/data").id) == nullptr);
    core_api->resource_destroy(res.id, &test_type, "test_destroy");
}

TEST(a_create_into_a_stale_handle_returns_0_and_into_handle_0_silently) {
    cog_resource res = core_api->new_resource_id();
    core_api->resource_destroy(res.id, &test_type, "test_destroy");
    EXPECT_ERROR("test_create: resource 0x");
    CHECK_EQ_UINT(0, test_create(res));
    CHECK(strstr(core_api->get_last_error(), "is stale") != nullptr);
    CHECK_EQ_UINT(0, test_create((cog_resource){}));
}

// ---- sub-ids

// Creates resources in state into the id's handle and its sub-ids #a and #b, noting the handles it created into and
// their objects.
static _Atomic uint64_t container_handles[3];
static _Atomic(void *) container_objects[3];
static _Atomic int container_calls;

// The handle of a container's id, for i 0, or of its sub-id #a or #b, for 1 and 2.
static cog_resource container_handle(const char *id, int i) {
    static const char *const labels[3] = {"", "#a", "#b"};
    char sub[64];
    snprintf(sub, sizeof sub, "%s%s", id, labels[i]);
    return core_api->resource_id(sub);
}

static void create_three(cog_resource res, const char *id, cog_resource_state state) {
    for (int i = 0; i < 3; i++) {
        container_handles[i] = create_as(i ? container_handle(id, i) : res, &test_type, state);
        container_objects[i] = last_made;
    }
    container_calls++;
}

static void create_container(void *, cog_resource res, const char *id, cog_bytes, cog_bytes, bool) {
    create_three(res, id, COG_RESOURCE_READY);
}

TEST(a_loaders_creates_into_sub_ids_are_their_gets_and_a_sub_ids_state_is_its_ids) {
    container_calls = 0;
    core_api->loader_register("box/*", 0, create_container, nullptr);
    load("box/1");
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("box/1"));
    CHECK_EQ_UINT(test_get("box/1").id, container_handles[0]);
    CHECK_EQ_UINT(test_get("box/1#a").id, container_handles[1]);
    CHECK_EQ_UINT(test_get("box/1#b").id, container_handles[2]);
    CHECK(container_handles[1] != container_handles[2]);
    CHECK(test_use(container_handles[1]) != nullptr);
    CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state("box/1#a"));
    CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state("box/1#never"));
    unload("box/1");
    CHECK_EQ_INT(COG_RESOURCE_FAILED, core_api->get_resource_state("box/1#a"));
    forget_loader("box/*");
    CHECK_EQ_INT(1, container_calls);
}

TEST(getting_a_sub_id_loads_its_id_and_unloading_it_unloads_its_id) {
    container_calls = 0;
    forget_calls();
    core_api->loader_register("box/*", 0, create_container, nullptr);
    cog_resource sub = test_get("box/2#a");
    CHECK(sub.id != 0);
    CHECK(sub.id != core_api->resource_id("box/2").id);
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("box/2#a"));
    CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state("box/2"));
    CHECK_EQ_UINT(sub.id, container_handles[1]);
    unload("box/2#b");
    CHECK_EQ_INT(COG_RESOURCE_FAILED, core_api->get_resource_state("box/2"));
    forget_loader("box/*");
    CHECK_EQ_INT(1, container_calls);
}

static void create_sub_only(void *, cog_resource, const char *id, cog_bytes, cog_bytes, bool) {
    char sub[64];
    snprintf(sub, sizeof sub, "%s#only", id);
    test_create(core_api->resource_id(sub));
}

TEST(an_ids_sub_id_counts_as_created_under_it) {
    CHECK_EQ_INT(COG_RESOURCE_READY, load_with("subonly/*", create_sub_only, "subonly/a"));
    unload("subonly/a");
}

// ---- readiness and failure

static _Atomic bool pending_created;

static void create_pending(void *, cog_resource res, const char *id, cog_bytes, cog_bytes, bool) {
    create_three(res, id, COG_RESOURCE_PENDING);
    pending_created = true;
}

// Loads id with create_pending as its loader, until its loader has returned.
static void load_pending(const char *pattern, const char *id) {
    pending_created = false;
    core_api->loader_register(pattern, 0, create_pending, nullptr);
    load(id);
    run_until(is_set, &pending_created);
    forget_loader(pattern);
}

TEST(an_id_stays_pending_while_a_resource_is_pending_and_turns_ready_once_the_last_is) {
    load_pending("pend/*", "pend/a");
    CHECK(pending_created);
    uint64_t handles[3] = {container_handles[0], container_handles[1], container_handles[2]};
    CHECK_EQ_INT(COG_RESOURCE_PENDING, core_api->get_resource_state("pend/a"));
    CHECK_EQ_INT(COG_RESOURCE_PENDING, test_state(handles[1]));
    core_api->resource_ready(handles[0], container_objects[0]);
    core_api->resource_ready(handles[2], container_objects[2]);
    CHECK_EQ_INT(COG_RESOURCE_PENDING, core_api->get_resource_state("pend/a"));
    CHECK_EQ_INT(COG_RESOURCE_READY, test_state(handles[2]));
    // A report for an object the handle does not hold changes nothing.
    core_api->resource_ready(handles[1], container_objects[0]);
    CHECK_EQ_INT(COG_RESOURCE_PENDING, core_api->get_resource_state("pend/a"));
    core_api->resource_ready(handles[1], container_objects[1]);
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("pend/a"));
    CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state("pend/a#a"));
    unload("pend/a");
}

TEST(a_resource_failing_after_its_id_is_ready_fails_the_id_logged_once_and_destroys_all_it_created) {
    load_pending("late/*", "late/a");
    uint64_t handles[3] = {container_handles[0], container_handles[1], container_handles[2]};
    for (int i = 0; i < 3; i++) core_api->resource_ready(handles[i], container_objects[i]);
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("late/a"));
    destroyed = 0;
    hear("\"late/a");
    core_api->resource_failed(handles[1], container_objects[1], "bad data at %d", 3);
    core_api->resource_failed(handles[2], container_objects[2], "bad again");
    core_api->resource_fail((cog_resource){handles[0]}, "and again");
    core_api->on_log(nullptr, nullptr);
    CHECK_EQ_INT(1, heard.count);
    CHECK_EQ_STR("\"late/a#a\": test: bad data at 3", heard.last);
    CHECK_EQ_INT(COG_RESOURCE_FAILED, core_api->get_resource_state("late/a"));
    CHECK_EQ_INT(COG_RESOURCE_FAILED, core_api->get_resource_state("late/a#b"));
    CHECK_EQ_INT(3, destroyed);
    for (int i = 0; i < 3; i++) {
        CHECK(test_use(handles[i]) == nullptr);
        CHECK_EQ_INT(COG_RESOURCE_FAILED, test_state(handles[i]));
    }
    unload("late/a");
}

static _Atomic bool failed_returned;

static void create_then_fail(void *, cog_resource res, const char *id, cog_bytes, cog_bytes, bool) {
    char sub[64];
    snprintf(sub, sizeof sub, "%s#a", id);
    test_create(core_api->resource_id(sub));
    core_api->resource_fail(res, "wrong");
    // Created after the id failed, so dropped.
    saw.returned[0] = test_create(res);
    failed_returned = true;
}

TEST(an_id_its_loader_fails_has_everything_it_created_destroyed_and_later_creates_dropped) {
    forget_saw();
    destroyed = 0;
    failed_returned = false;
    CHECK_EQ_INT(COG_RESOURCE_FAILED, load_hearing("failall/*", create_then_fail, nullptr, "failall/a"));
    // The id fails, and its error is logged, before the loader's thread destroys what it created and the dropped create
    // returns.
    run_until(is_set, &failed_returned);
    CHECK_EQ_INT(1, heard.count);
    CHECK_EQ_STR("\"failall/a\": wrong", heard.last);
    CHECK_EQ_INT(2, destroyed);
    CHECK_EQ_UINT(core_api->resource_id("failall/a").id, saw.returned[0]);
    CHECK(test_use(core_api->resource_id("failall/a#a").id) == nullptr);
}

TEST(failing_an_unmanaged_handle_does_nothing_and_sets_the_last_error) {
    cog_resource res = core_api->new_resource_id();
    EXPECT_ERROR("core_api->resource_fail: resource 0x");
    core_api->resource_fail(res, "no id");
    CHECK(strstr(core_api->get_last_error(), "is unmanaged: only an id fails") != nullptr);
}

// ---- unloading

TEST(unloading_destroys_an_ids_resources_and_its_sub_ids_whose_handles_then_do_nothing_and_loading_again_fills_them) {
    core_api->loader_register("box/*", 0, create_container, nullptr);
    load("box/3");
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("box/3"));
    uint64_t first[3] = {container_handles[0], container_handles[1], container_handles[2]};
    destroyed = 0;
    unload("box/3");
    CHECK_EQ_INT(3, destroyed);
    // The harness fails the test on any error these log.
    for (int i = 0; i < 3; i++) {
        CHECK(test_use(first[i]) == nullptr);
        CHECK_EQ_INT(COG_RESOURCE_FAILED, test_state(first[i]));
        core_api->resource_destroy(first[i], &test_type, "test_destroy");
    }
    load("box/3");
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("box/3"));
    forget_loader("box/*");
    for (int i = 0; i < 3; i++) {
        CHECK_EQ_UINT(first[i], container_handles[i]);
        CHECK(test_use(first[i]) != nullptr);
    }
    unload("box/3");
}

TEST(an_empty_handle_of_a_loading_id_reads_pending) {
    load_holding("hold2/*", "hold2/a");
    CHECK_EQ_INT(COG_RESOURCE_PENDING, test_state(core_api->resource_id("hold2/a#later").id));
    cog_resource_work_done(held.work);
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("hold2/a"));
    CHECK_EQ_INT(COG_RESOURCE_FAILED, test_state(core_api->resource_id("hold2/a#later").id));
    unload("hold2/a");
}

// ---- managed and unmanaged resources

TEST(an_unmanaged_resource_survives_unloads_and_once_destroyed_its_handle_is_stale) {
    cog_resource res = core_api->new_resource_id();
    CHECK_EQ_INT(COG_RESOURCE_FAILED, test_state(res.id));
    CHECK_EQ_UINT(res.id, test_create(res));
    CHECK_EQ_INT(COG_RESOURCE_READY, test_state(res.id));
    core_api->loader_register("box/*", 0, create_container, nullptr);
    load("box/4");
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("box/4"));
    unload("box/4");
    forget_loader("box/*");
    CHECK(test_use(res.id) != nullptr);

    destroyed = 0;
    core_api->resource_destroy(res.id, &test_type, "test_destroy");
    CHECK_EQ_INT(1, destroyed);
    EXPECT_ERROR("test_use: resource 0x");
    EXPECT_ERROR("test_destroy: resource 0x");
    EXPECT_ERROR("test_state: resource 0x");
    CHECK(test_use(res.id) == nullptr);
    CHECK(strstr(core_api->get_last_error(), "is stale") != nullptr);
    core_api->resource_destroy(res.id, &test_type, "test_destroy");
    CHECK_EQ_INT(COG_RESOURCE_FAILED, test_state(res.id));
    CHECK_EQ_INT(1, destroyed);
    core_api->resource_destroy(0, &test_type, "test_destroy");
    CHECK(test_use(0) == nullptr);
}

TEST(destroying_an_ids_resource_does_nothing_and_sets_the_last_error) {
    core_api->loader_register("keep/*", 0, note, (void *)0);
    cog_resource res = test_get("keep/a");
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("keep/a"));
    forget_loader("keep/*");
    EXPECT_ERROR("test_destroy: \"keep/a\" is an id's resource, destroyed only when its id is unloaded");
    core_api->resource_destroy(res.id, &test_type, "test_destroy");
    CHECK(test_use(res.id) != nullptr);
    unload("keep/a");
}

TEST(a_use_of_a_handle_holding_another_type_gives_null_and_sets_the_last_error) {
    cog_resource res = core_api->new_resource_id();
    create_as(res, &widget_type, COG_RESOURCE_READY);
    EXPECT_ERROR("test_use: resource 0x");
    EXPECT_ERROR("test_destroy: resource 0x");
    CHECK(test_use(res.id) == nullptr);
    CHECK(strstr(core_api->get_last_error(), "holds a widget, not a test") != nullptr);
    core_api->resource_destroy(res.id, &test_type, "test_destroy");
    CHECK(core_api->resource_object(res.id, &widget_type, "widget_use", nullptr, nullptr) != nullptr);
    core_api->resource_destroy(res.id, &widget_type, "widget_destroy");
}

TEST(a_destroy_of_no_type_takes_whatever_the_handle_holds_and_one_that_holds_nothing) {
    cog_resource held = core_api->new_resource_id(), empty = core_api->new_resource_id();
    create_as(held, &widget_type, COG_RESOURCE_READY);
    core_api->resource_destroy(held.id, nullptr, "destroy");
    core_api->resource_destroy(empty.id, nullptr, "destroy");
    CHECK(!core_api->resource_object(held.id, &widget_type, nullptr, nullptr, nullptr));
    CHECK(!core_api->resource_put(empty, &widget_type, nullptr, COG_RESOURCE_READY, nullptr));
}

// A read with a NULL call, as a background item makes, reads a stale handle and one holding another type as FAILED and
// fails nothing; with a call, the same reads fail it.
TEST(a_read_with_a_null_call_of_a_stale_handle_or_one_holding_another_type_reads_failed_and_logs_nothing) {
    cog_resource stale = core_api->new_resource_id(), widget = core_api->new_resource_id();
    create_as(stale, &test_type, COG_RESOURCE_READY);
    core_api->resource_destroy(stale.id, &test_type, "test_destroy");
    create_as(widget, &widget_type, COG_RESOURCE_READY);
    char before[256];
    snprintf(before, sizeof before, "%s", core_api->get_last_error());
    cog_resource_state state = COG_RESOURCE_READY;
    CHECK(core_api->resource_object(stale.id, &test_type, nullptr, &state, nullptr) == nullptr);
    CHECK_EQ_INT(COG_RESOURCE_FAILED, state);
    state = COG_RESOURCE_READY;
    CHECK(core_api->resource_object(widget.id, &test_type, nullptr, &state, nullptr) == nullptr);
    CHECK_EQ_INT(COG_RESOURCE_FAILED, state);
    CHECK_EQ_STR(before, core_api->get_last_error());

    EXPECT_ERROR("test_state: resource 0x");
    CHECK_EQ_INT(COG_RESOURCE_FAILED, test_state(stale.id));
    CHECK(strstr(core_api->get_last_error(), "test_state: resource 0x") != nullptr);
    CHECK(strstr(core_api->get_last_error(), "is stale") != nullptr);
    EXPECT_ERROR("test_state: resource 0x");
    CHECK_EQ_INT(COG_RESOURCE_FAILED, test_state(widget.id));
    CHECK(strstr(core_api->get_last_error(), "holds a widget, not a test") != nullptr);
    core_api->resource_destroy(widget.id, &widget_type, "widget_destroy");
}

// Why a module's call refuses handle, as a play of a failed sound is refused: "" where the read logged why itself, and
// "not FAILED" for a handle that does not read FAILED.
static char refused[COG_RESOURCE_WHY_SIZE];

static const char *why_refused(uint64_t handle) {
    cog_resource_state state;
    core_api->resource_object_why(handle, &test_type, "test_use", &state, refused);
    return state == COG_RESOURCE_FAILED ? refused : "not FAILED";
}

TEST(a_read_refused_for_an_ids_handle_reading_failed_gives_why_not_loaded_failed_or_holding_nothing) {
    core_api->loader_register("refuse/bad", 0, fail_twice, nullptr);
    hear("\"refuse/bad\"");
    load("refuse/bad");
    CHECK_EQ_INT(COG_RESOURCE_FAILED, settle("refuse/bad"));
    CHECK_EQ_INT(1, errors_heard(1));
    forget_loader("refuse/bad");
    core_api->loader_register("refuse/good", 0, note, (void *)0);
    load("refuse/good");
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("refuse/good"));
    forget_loader("refuse/good");
    CHECK_EQ_STR("\"refuse/never\" is not loaded", why_refused(core_api->resource_id("refuse/never").id));
    CHECK_EQ_STR("\"refuse/bad\" failed", why_refused(core_api->resource_id("refuse/bad").id));
    CHECK_EQ_STR("\"refuse/good#never\" holds no test", why_refused(core_api->resource_id("refuse/good#never").id));
    unload("refuse/bad");
    unload("refuse/good");
}

TEST(a_read_refused_for_an_unmanaged_handle_reading_failed_gives_why_and_for_0_stale_or_another_type_nothing) {
    cog_resource res = core_api->new_resource_id(), widget = core_api->new_resource_id();
    char holds_no[64], failed[64];
    snprintf(holds_no, sizeof holds_no, "resource 0x%016llx holds no test", (unsigned long long)res.id);
    snprintf(failed, sizeof failed, "test 0x%016llx failed", (unsigned long long)res.id);
    CHECK_EQ_STR(holds_no, why_refused(res.id));
    create_as(res, &test_type, COG_RESOURCE_PENDING);
    EXPECT_ERROR(": no pixels");
    core_api->resource_failed(res.id, last_made, "no pixels");
    CHECK_EQ_STR(failed, why_refused(res.id));
    CHECK_EQ_STR("", why_refused(0));
    create_as(widget, &widget_type, COG_RESOURCE_READY);
    EXPECT_ERROR("holds a widget, not a test");
    CHECK_EQ_STR("", why_refused(widget.id));
    core_api->resource_destroy(res.id, &test_type, "test_destroy");
    EXPECT_ERROR("is stale");
    CHECK_EQ_STR("", why_refused(res.id));
    core_api->resource_destroy(widget.id, &widget_type, "widget_destroy");
}

TEST(an_unmanaged_resource_failing_is_logged_with_its_handle_and_kept_reading_failed) {
    cog_resource res = core_api->new_resource_id();
    create_as(res, &test_type, COG_RESOURCE_PENDING);
    void *object = last_made;
    char expected[64];
    snprintf(expected, sizeof expected, "test 0x%016llx: no pixels", (unsigned long long)res.id);
    hear("test 0x");
    core_api->resource_failed(res.id, object, "no pixels");
    core_api->resource_failed(res.id, object, "no pixels again");
    core_api->on_log(nullptr, nullptr);
    CHECK_EQ_INT(1, heard.count);
    CHECK_EQ_STR(expected, heard.last);
    CHECK_EQ_PTR(object, test_use(res.id));
    CHECK_EQ_INT(COG_RESOURCE_FAILED, test_state(res.id));
    core_api->resource_destroy(res.id, &test_type, "test_destroy");
}

// ---- CPU data

static const char hello[] = "hello, data";

static void create_data_and_hold(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    core_api->data_create(res, (cog_bytes){hello, sizeof hello});
    held.work = cog_resource_work_hold();
    held.returned = true;
}

TEST(cog_data_get_gives_empty_bytes_at_once_the_copied_bytes_once_ready_and_empty_again_after_an_unload) {
    held.work = nullptr;
    held.returned = false;
    core_api->loader_register("data/*", 0, create_data_and_hold, nullptr);
    cog_bytes bytes = core_api->data_get("data/a");
    CHECK(bytes.ptr == nullptr);
    CHECK_EQ_UINT(0, bytes.size);
    run_until(is_set, &held.returned);
    CHECK_EQ_UINT(0, core_api->data_get("data/a").size);
    cog_resource_work_done(held.work);
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("data/a"));
    bytes = core_api->data_get("data/a");
    CHECK_EQ_UINT(sizeof hello, bytes.size);
    CHECK(bytes.ptr != hello);
    CHECK(memcmp(bytes.ptr, hello, sizeof hello) == 0);

    EXPECT_ERROR("test_get: \"data/a\" holds a data, not a test");
    CHECK_EQ_UINT(0, test_get("data/a").id);

    unload("data/a");
    held.returned = false;
    bytes = core_api->data_get("data/a");
    CHECK(bytes.ptr == nullptr);
    CHECK_EQ_UINT(0, bytes.size);
    run_until(is_set, &held.returned);
    forget_loader("data/*");
    cog_resource_work_done(held.work);
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("data/a"));
    unload("data/a");
}

TEST(cog_data_create_copies_empty_bytes_and_refuses_a_null_pointer_with_a_size) {
    cog_resource res = core_api->new_resource_id();
    core_api->data_create(res, (cog_bytes){});
    EXPECT_ERROR("core_api->data_create: data.ptr is NULL with a size of 4");
    cog_resource other = core_api->new_resource_id();
    core_api->data_create(other, (cog_bytes){nullptr, 4});
    CHECK(strstr(core_api->get_last_error(), "data.ptr is NULL") != nullptr);
    EXPECT_ERROR("core_api->data_create: resource 0x");
    core_api->data_create(res, (cog_bytes){hello, 1});
    CHECK(strstr(core_api->get_last_error(), "holds a data already") != nullptr);
}

// ---- dependencies

// A loader that gets each id of its payload, a NULL-ended list, then creates the id's resource, counting its returns.
static _Atomic int gets_returned;

static void get_then_create(void *payload, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    for (const char *const *id = payload; *id; id++) test_get(*id);
    test_create(res);
    gets_returned++;
}

static bool gets_returned_at_least(const void *count) {
    return gets_returned >= *(const int *)count;
}

// Runs frames until count get_then_create loaders have returned: one whose id fails as it gets reads FAILED while it
// still runs, and the create it drops is destroyed on its thread, which a later test's count would otherwise see.
static void until_gets_returned(int count) {
    run_until(gets_returned_at_least, &count);
}

// Loaders whose ids stay pending until the test makes them ready: each creates a pending resource, noted under its
// payload's index.
static struct {
    _Atomic uint64_t handle;
    _Atomic(void *) object;
} gated[2];

static void create_gated(void *payload, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    int i = (int)(intptr_t)payload;
    int *object = core_api->alloc(sizeof *object);
    gated[i].object = object;
    gated[i].handle = core_api->resource_put(res, &test_type, object, COG_RESOURCE_PENDING, "test_create");
}

static bool both_gated(const void *) {
    return gated[0].handle && gated[1].handle;
}

static bool first_gated(const void *) {
    return gated[0].handle;
}

static void open_gate(int i) {
    core_api->resource_ready(gated[i].handle, gated[i].object);
}

// A test resource made from two others, as a module's create taking them: pending until both are, then ready, or
// failed with either. Its wait is a background item, run again until neither part is pending.
typedef struct made_from {
    uint64_t handle;
    void *object;
    uint64_t parts[2];
} made_from;

static bool wait_for_parts(void *payload, uint32_t) {
    made_from *m = payload;
    cog_resource_state states[2] = {test_state(m->parts[0]), test_state(m->parts[1])};
    if (states[0] == COG_RESOURCE_PENDING || states[1] == COG_RESOURCE_PENDING) return false;
    if (states[0] == COG_RESOURCE_READY && states[1] == COG_RESOURCE_READY)
        core_api->resource_ready(m->handle, m->object);
    else
        core_api->resource_failed(m->handle, m->object, "a part failed");
    core_api->free(m);
    return true;
}

static const char *const pair_parts[] = {"pair/b", "pair/c"};
static _Atomic uint64_t pair_got[2];
static _Atomic bool pair_returned;

static void create_from_pair(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    made_from *m = core_api->alloc(sizeof *m);
    for (int i = 0; i < 2; i++) pair_got[i] = m->parts[i] = test_get(pair_parts[i]).id;
    m->object = core_api->alloc(sizeof(int));
    m->handle = core_api->resource_put(res, &test_type, m->object, COG_RESOURCE_PENDING, "test_create");
    core_api->job_release(core_api->job_run(wait_for_parts, m, 1, COG_JOB_BACKGROUND));
    pair_returned = true;
}

TEST(a_loader_getting_two_ids_has_their_handles_at_once_and_a_resource_made_from_them_is_ready_once_both_are) {
    memset(gated, 0, sizeof gated);
    pair_returned = false;
    core_api->loader_register("pair/a", 0, create_from_pair, nullptr);
    core_api->loader_register("pair/b", 0, create_gated, (void *)0);
    core_api->loader_register("pair/c", 0, create_gated, (void *)1);
    load("pair/a");
    run_until(is_set, &pair_returned);
    CHECK_EQ_UINT(core_api->resource_id("pair/b").id, pair_got[0]);
    CHECK_EQ_UINT(core_api->resource_id("pair/c").id, pair_got[1]);
    run_until(both_gated, nullptr);
    CHECK_EQ_INT(COG_RESOURCE_PENDING, core_api->get_resource_state("pair/a"));
    open_gate(0);
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("pair/b"));
    CHECK_EQ_INT(COG_RESOURCE_PENDING, core_api->get_resource_state("pair/a"));
    open_gate(1);
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("pair/a"));
    forget_loader("pair/a");
    forget_loader("pair/b");
    forget_loader("pair/c");
    unload("pair/a");
}

// Ids a and b of prefix getting c, whose loader notes its calls under 0: loaded in that order, then unloaded first in
// the order given, then second. c stays ready until both are unloaded, and its loader runs once.
static void share(const char *prefix, bool a_unloaded_first) {
    static char ids[3][32];
    static const char *gets[2] = {ids[2], nullptr};
    for (int i = 0; i < 3; i++) snprintf(ids[i], sizeof ids[i], "%s/%c", prefix, 'a' + i);
    forget_calls();
    core_api->loader_register(ids[0], 0, get_then_create, gets);
    core_api->loader_register(ids[1], 0, get_then_create, gets);
    core_api->loader_register(ids[2], 0, note, (void *)0);
    load(ids[0]);
    CHECK_EQ_INT(COG_RESOURCE_READY, settle(ids[0]));
    CHECK_EQ_INT(COG_RESOURCE_READY, settle(ids[2]));
    load(ids[1]);
    CHECK_EQ_INT(COG_RESOURCE_READY, settle(ids[1]));
    CHECK_EQ_INT(1, calls_of(0));
    const char *first = ids[a_unloaded_first ? 0 : 1], *second = ids[a_unloaded_first ? 1 : 0];
    int *c = test_use(core_api->resource_id(ids[2]).id);
    unload(first);
    CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state(ids[2]));
    CHECK_EQ_PTR(c, test_use(core_api->resource_id(ids[2]).id));
    unload(second);
    CHECK_EQ_INT(COG_RESOURCE_FAILED, core_api->get_resource_state(ids[2]));
    CHECK(test_use(core_api->resource_id(ids[2]).id) == nullptr);
    CHECK_EQ_INT(1, calls_of(0));
    for (int i = 0; i < 3; i++) forget_loader(ids[i]);
}

TEST(two_ids_depending_on_a_third_share_it_loaded_once_until_both_are_unloaded_the_first_getter_unloaded_first) {
    share("share1", true);
}

TEST(two_ids_depending_on_a_third_share_it_loaded_once_until_both_are_unloaded_the_second_getter_unloaded_first) {
    share("share2", false);
}

static const char *const rel_gets[] = {"rel/b", "rel/c", nullptr};

TEST(unloading_a_dependent_unloads_a_dependency_held_by_nothing_else_with_its_resources_and_keeps_one_the_game_holds) {
    core_api->loader_register("rel/a", 0, get_then_create, (void *)rel_gets);
    core_api->loader_register("rel/*", 0, note, (void *)0);
    load("rel/c");
    load("rel/a");
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("rel/a"));
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("rel/b"));
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("rel/c"));
    destroyed = 0;
    unload("rel/a");
    CHECK_EQ_INT(2, destroyed);
    CHECK_EQ_INT(COG_RESOURCE_FAILED, core_api->get_resource_state("rel/b"));
    CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state("rel/c"));
    CHECK(test_use(core_api->resource_id("rel/c").id) != nullptr);
    unload("rel/c");
    forget_loader("rel/a");
    forget_loader("rel/*");
}

// Gets "twice/b" twice and loads it twice, its sub-id included, then creates.
static void depend_repeatedly(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    static const char *const ids[] = {"twice/b", "twice/b#x"};
    test_get("twice/b");
    test_get("twice/b");
    core_api->resources_load(ids, 2);
    test_create(res);
}

TEST(a_dependency_got_and_loaded_many_times_is_held_once_and_released_with_its_dependent) {
    core_api->loader_register("twice/a", 0, depend_repeatedly, nullptr);
    core_api->loader_register("twice/b", 0, note, (void *)0);
    load("twice/a");
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("twice/a"));
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("twice/b"));
    unload("twice/a");
    CHECK_EQ_INT(COG_RESOURCE_FAILED, core_api->get_resource_state("twice/b"));
    forget_loader("twice/a");
    forget_loader("twice/b");
}

// Loads "drop/b", then unloads it, then creates.
static void load_then_unload(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    load("drop/b");
    unload("drop/b");
    test_create(res);
}

TEST(a_loader_unloading_its_dependency_releases_it_and_its_dependent_holds_it_no_more) {
    core_api->loader_register("drop/a", 0, load_then_unload, nullptr);
    core_api->loader_register("drop/b", 0, note, (void *)0);
    load("drop/b");
    load("drop/a");
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("drop/a"));
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("drop/b"));
    unload("drop/a");
    // The game's reference is the one left.
    CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state("drop/b"));
    unload("drop/b");
    CHECK_EQ_INT(COG_RESOURCE_FAILED, core_api->get_resource_state("drop/b"));
    forget_loader("drop/a");
    forget_loader("drop/b");
}

static const char *const cycle_a_gets[] = {"cycle/b", nullptr};
static const char *const cycle_b_gets[] = {"cycle/a", nullptr};

TEST(when_as_loader_gets_b_and_bs_gets_a_b_fails_with_one_error_naming_the_cycle_and_a_is_ready) {
    core_api->loader_register("cycle/a", 0, get_then_create, (void *)cycle_a_gets);
    core_api->loader_register("cycle/b", 0, get_then_create, (void *)cycle_b_gets);
    gets_returned = 0;
    hear("\"cycle/");
    load("cycle/a");
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("cycle/a"));
    CHECK_EQ_INT(COG_RESOURCE_FAILED, settle("cycle/b"));
    CHECK_EQ_INT(1, errors_heard(1));
    until_gets_returned(2);
    CHECK_EQ_STR("\"cycle/b\": depending on \"cycle/a\" would close a cycle: \"cycle/b\" -> \"cycle/a\" -> \"cycle/b\"",
                 heard.last);
    // b's failure destroyed what it created; a still holds it, until a goes.
    CHECK(test_use(core_api->resource_id("cycle/b").id) == nullptr);
    unload("cycle/a");
    CHECK_EQ_INT(COG_RESOURCE_FAILED, core_api->get_resource_state("cycle/a"));
    forget_loader("cycle/a");
    forget_loader("cycle/b");
}

static const char *const self_gets[] = {"self/a", nullptr};
TEST(an_id_getting_itself_fails_with_one_error_naming_the_cycle) {
    gets_returned = 0;
    CHECK_EQ_INT(COG_RESOURCE_FAILED, load_hearing("self/a", get_then_create, (void *)self_gets, "self/a"));
    until_gets_returned(1);
    CHECK_EQ_INT(1, heard.count);
    CHECK_EQ_STR("\"self/a\": depending on \"self/a\" would close a cycle: \"self/a\" -> \"self/a\"", heard.last);
}

// A container's loader getting its own sub-ids, before and after creating into them, and loading and unloading one:
// each get gives the sub-id's handle, noted in order.
static _Atomic uint64_t own_got[2];

static void get_own_sub_ids(void *, cog_resource res, const char *id, cog_bytes, cog_bytes, bool) {
    char sub[64];
    snprintf(sub, sizeof sub, "%s#a", id);
    own_got[0] = test_get(sub).id;
    create_three(res, id, COG_RESOURCE_READY);
    own_got[1] = test_get(sub).id;
    const char *subs[] = {sub};
    core_api->resources_load(subs, 1);
    core_api->resources_unload(subs, 1);
}

TEST(a_loader_getting_loading_or_unloading_its_own_sub_ids_gets_their_handles_and_holds_nothing_unlogged) {
    core_api->loader_register("own/*", 0, get_own_sub_ids, nullptr);
    load("own/a");
    // The harness fails the test on any error logged.
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("own/a"));
    CHECK_EQ_UINT(core_api->resource_id("own/a#a").id, own_got[0]);
    CHECK_EQ_UINT(container_handles[1], own_got[1]);
    unload("own/a");
    // Nothing else held it.
    CHECK_EQ_INT(COG_RESOURCE_FAILED, core_api->get_resource_state("own/a"));
    forget_loader("own/*");
}

static const char *const long_a_gets[] = {"long/b", nullptr};
static const char *const long_b_gets[] = {"long/c", nullptr};
static const char *const long_c_gets[] = {"long/a", nullptr};

TEST(a_longer_cycle_fails_the_id_closing_it_naming_every_id_in_it) {
    core_api->loader_register("long/a", 0, get_then_create, (void *)long_a_gets);
    core_api->loader_register("long/b", 0, get_then_create, (void *)long_b_gets);
    core_api->loader_register("long/c", 0, get_then_create, (void *)long_c_gets);
    gets_returned = 0;
    hear("\"long/");
    load("long/a");
    // Each id is loaded by the loader before it, so it is settled only once that one is.
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("long/a"));
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("long/b"));
    CHECK_EQ_INT(COG_RESOURCE_FAILED, settle("long/c"));
    CHECK_EQ_INT(1, errors_heard(1));
    CHECK_EQ_STR("\"long/c\": depending on \"long/a\" would close a cycle: "
                 "\"long/c\" -> \"long/a\" -> \"long/b\" -> \"long/c\"",
                 heard.last);
    until_gets_returned(3);
    unload("long/a");
    CHECK_EQ_INT(COG_RESOURCE_FAILED, core_api->get_resource_state("long/b"));
    CHECK_EQ_INT(COG_RESOURCE_FAILED, core_api->get_resource_state("long/c"));
    forget_loader("long/a");
    forget_loader("long/b");
    forget_loader("long/c");
}

static _Atomic int waits_ended;

static void create_after_wait(void *, cog_resource res, const bool *failed, uint32_t) {
    if (!failed[0]) test_create(res);
    waits_ended++;
}

static void wait_for_gated(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    static const char *const ids[] = {"waitpend/b"};
    core_api->resources_wait(res, ids, 1, create_after_wait, nullptr);
}

static bool has_waited_twice(const void *) {
    return waits_ended >= 2;
}

TEST(a_wait_is_not_held_up_by_a_resource_still_pending_and_a_reload_waits_again_holding_nothing_more) {
    memset(gated, 0, sizeof gated);
    waits_ended = 0;
    core_api->loader_register("waitpend/a", 0, wait_for_gated, nullptr);
    core_api->loader_register("waitpend/b", 0, create_gated, (void *)0);
    load("waitpend/a");
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("waitpend/a"));
    CHECK_EQ_INT(COG_RESOURCE_PENDING, core_api->get_resource_state("waitpend/b"));
    core_api->resource_reload("waitpend/a");
    run_until(has_waited_twice, nullptr);
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("waitpend/a"));
    unload("waitpend/a");
    CHECK_EQ_INT(COG_RESOURCE_FAILED, core_api->get_resource_state("waitpend/b"));
    forget_loader("waitpend/a");
    forget_loader("waitpend/b");
}

// ---- progress

// The events delivered, in order.
static struct {
    int count;
    bool loading[16];
    float progress[16];
} events;

static void record_progress(void *payload, bool loading, float progress) {
    CHECK_EQ_PTR(&events, payload);
    if (events.count < 16) {
        events.loading[events.count] = loading;
        events.progress[events.count] = progress;
    }
    events.count++;
}

// Delivers progress as an update would, giving how many events it delivered.
static int deliver(void) {
    int before = events.count;
    cog_resource_deliver_progress();
    return events.count - before;
}

// Records the events from here on, with no gate open. What earlier tests left in flight is delivered to no one first.
static void record_events(void) {
    core_api->on_resource_progress(nullptr, nullptr);
    cog_resource_deliver_progress();
    memset(&events, 0, sizeof events);
    memset(gated, 0, sizeof gated);
    core_api->on_resource_progress(record_progress, &events);
}

static const char *const progress_gets[] = {"prog/dep", nullptr};

TEST(while_ids_load_each_update_delivers_one_value_from_0_to_1_then_one_with_loading_false_then_nothing) {
    record_events();
    CHECK_EQ_INT(0, deliver());
    core_api->loader_register("prog/a", 0, get_then_create, (void *)progress_gets);
    core_api->loader_register("prog/dep", 0, create_gated, (void *)0);
    load("prog/a");
    CHECK_EQ_INT(1, deliver());
    CHECK(events.loading[0]);
    CHECK(events.progress[0] >= 0 && events.progress[0] < 1);
    // a is done; its dependency, still pending, counts too.
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("prog/a"));
    run_until(first_gated, nullptr);
    CHECK_EQ_INT(1, deliver());
    CHECK(events.loading[1]);
    CHECK_EQ_FLOAT(0.5f, events.progress[1], 0);
    CHECK_EQ_INT(1, deliver());
    CHECK_EQ_FLOAT(0.5f, events.progress[2], 0);
    open_gate(0);
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("prog/dep"));
    CHECK_EQ_INT(1, deliver());
    CHECK(!events.loading[3]);
    CHECK_EQ_FLOAT(1, events.progress[3], 0);
    CHECK_EQ_INT(0, deliver());
    CHECK_EQ_INT(0, deliver());
    unload("prog/a");
    CHECK_EQ_INT(0, deliver());
    core_api->on_resource_progress(nullptr, nullptr);
    forget_loader("prog/a");
    forget_loader("prog/dep");
}

TEST(a_load_started_and_finished_between_two_updates_delivers_only_loading_false) {
    record_events();
    core_api->loader_register("quick/*", 0, note, (void *)0);
    load("quick/a");
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("quick/a"));
    CHECK_EQ_INT(1, deliver());
    CHECK(!events.loading[0]);
    CHECK_EQ_FLOAT(1, events.progress[0], 0);
    CHECK_EQ_INT(0, deliver());
    unload("quick/a");
    core_api->on_resource_progress(nullptr, nullptr);
    forget_loader("quick/*");
}

TEST(an_id_unloaded_or_failing_while_loading_counts_as_done) {
    record_events();
    core_api->loader_register("gone/a", 0, create_gated, (void *)0);
    EXPECT_ERROR("\"gone/none\": no loader's pattern matches it");
    forget_loader("*");
    load("gone/a");
    load("gone/none");
    restore_builtin_loader();
    run_until(first_gated, nullptr);
    CHECK_EQ_INT(1, deliver());
    CHECK(events.loading[0]);
    // gone/none, of both ids and the resource gone/a still waits for.
    CHECK_EQ_FLOAT(1.0f / 3, events.progress[0], 1e-6f);
    unload("gone/a");
    CHECK_EQ_INT(1, deliver());
    CHECK(!events.loading[1]);
    unload("gone/none");
    core_api->on_resource_progress(nullptr, nullptr);
    forget_loader("gone/a");
}

TEST(after_the_callback_is_removed_no_event_is_delivered) {
    record_events();
    core_api->on_resource_progress(nullptr, nullptr);
    core_api->loader_register("silent/*", 0, note, (void *)0);
    load("silent/a");
    CHECK_EQ_INT(0, deliver());
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("silent/a"));
    CHECK_EQ_INT(0, deliver());
    CHECK_EQ_INT(0, events.count);
    unload("silent/a");
    forget_loader("silent/*");
}

// ---- reloading

// Marks handle's test resource lost, as a module does with what a lost device held.
static void test_lose(uint64_t handle) {
    core_api->resource_lost(handle, test_use(handle));
}

// The objects in the handles of id and its sub-ids #a and #b.
static void objects_of(const char *id, void *objects[3]) {
    for (int i = 0; i < 3; i++) objects[i] = test_use(container_handle(id, i).id);
}

// What reloading loaders saw: each call's reload flag, the handle given, and its sub-ids' gets inside it.
static struct {
    _Atomic int calls;
    _Atomic bool reload[4];
    _Atomic uint64_t res[4], got[4][2];
} reloads;

static void forget_reloads(void) {
    memset(&reloads, 0, sizeof reloads);
}

// Notes its call and its sub-ids' gets, then creates them as create_three does: in the order #b, #a, the id on a
// reload when its payload says so, in create_three's otherwise.
static void reload_container(void *payload, cog_resource res, const char *id, cog_bytes, cog_bytes, bool reload) {
    int call = reloads.calls;
    if (call < 4) {
        char sub[64];
        reloads.reload[call] = reload;
        reloads.res[call] = res.id;
        for (int i = 0; i < 2; i++) {
            snprintf(sub, sizeof sub, "%s#%c", id, 'a' + i);
            reloads.got[call][i] = test_get(sub).id;
        }
    }
    if (reload && payload) {
        test_create(container_handle(id, 2));
        test_create(container_handle(id, 1));
        test_create(res);
    } else {
        create_three(res, id, COG_RESOURCE_READY);
    }
    reloads.calls++;
}

static bool loader_called_twice(const void *) {
    return reloads.calls >= 2;
}

// Reloads id and runs frames until its loader has been called again and the id has settled, giving its state.
static cog_resource_state reload_and_settle(const char *id) {
    core_api->resource_reload(id);
    run_until(loader_called_twice, nullptr);
    return settle(id);
}

TEST(reloading_a_loaded_id_calls_its_loader_with_the_same_handle_and_reload_true_and_gets_keep_their_handles) {
    forget_reloads();
    core_api->loader_register("rl/*", 0, reload_container, nullptr);
    load("rl/a");
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("rl/a"));
    uint64_t before[3];
    for (int i = 0; i < 3; i++) before[i] = container_handle("rl/a", i).id;
    void *objects[3];
    objects_of("rl/a", objects);
    core_api->resource_reload("rl/a");
    // Without workers, only a frame's background step runs the reload.
    if (core_api->job_get_worker_count() == 0) CHECK_EQ_INT(COG_RESOURCE_PENDING, core_api->get_resource_state("rl/a"));
    CHECK_EQ_UINT(before[1], test_get("rl/a#a").id);
    run_until(loader_called_twice, nullptr);
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("rl/a"));
    CHECK_EQ_INT(2, reloads.calls);
    CHECK(!reloads.reload[0]);
    CHECK(reloads.reload[1]);
    CHECK_EQ_UINT(before[0], reloads.res[1]);
    CHECK_EQ_UINT(before[1], reloads.got[1][0]);
    CHECK_EQ_UINT(before[2], reloads.got[1][1]);
    CHECK_EQ_UINT(before[0], test_get("rl/a").id);
    CHECK_EQ_UINT(before[2], test_get("rl/a#b").id);
    // Nothing was lost, so each resource is the one first made.
    void *after[3];
    objects_of("rl/a", after);
    for (int i = 0; i < 3; i++) CHECK_EQ_PTR(objects[i], after[i]);
    unload("rl/a");
    CHECK_EQ_INT(COG_RESOURCE_FAILED, core_api->get_resource_state("rl/a"));
    forget_loader("rl/*");
}

TEST(a_reload_makes_lost_resources_again_in_their_handles_and_keeps_live_ones_dropping_their_creates_data) {
    forget_reloads();
    core_api->loader_register("lost/*", 0, reload_container, nullptr);
    load("lost/a");
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("lost/a"));
    void *objects[3];
    objects_of("lost/a", objects);
    test_lose(core_api->resource_id("lost/a#a").id);
    CHECK_EQ_INT(COG_RESOURCE_PENDING, test_state(core_api->resource_id("lost/a#a").id));
    made = destroyed = 0;
    CHECK_EQ_INT(COG_RESOURCE_READY, reload_and_settle("lost/a"));
    void *after[3];
    objects_of("lost/a", after);
    CHECK_EQ_PTR(objects[0], after[0]);
    CHECK_EQ_PTR(objects[2], after[2]);
    CHECK(after[1] != nullptr && after[1] != objects[1]);
    CHECK_EQ_INT(COG_RESOURCE_READY, test_state(core_api->resource_id("lost/a#a").id));
    // Three made; the lost one and the two live ones' new data destroyed.
    CHECK_EQ_INT(3, made);
    CHECK_EQ_INT(3, destroyed);
    unload("lost/a");
    forget_loader("lost/*");
}

TEST(reloading_the_lost_requests_again_only_the_ids_holding_a_lost_resource) {
    forget_reloads();
    forget_calls();
    core_api->loader_register("lostall/a", 0, reload_container, nullptr);
    core_api->loader_register("lostall/b", 0, note, (void *)0);
    load("lostall/a");
    load("lostall/b");
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("lostall/a"));
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("lostall/b"));
    void *objects[3];
    objects_of("lostall/a", objects);
    test_lose(core_api->resource_id("lostall/a#b").id);
    core_api->resource_reload_lost();
    run_until(loader_called_twice, nullptr);
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("lostall/a"));
    CHECK_EQ_INT(2, reloads.calls);
    CHECK_EQ_INT(1, calls_of(0));
    CHECK(test_use(core_api->resource_id("lostall/a#b").id) != objects[2]);
    unload("lostall/a");
    unload("lostall/b");
    forget_loader("lostall/a");
    forget_loader("lostall/b");
}

static bool loader_called_again(const void *) {
    return calls_of(0) == 2;
}

TEST(an_embedded_id_is_made_at_once_by_its_own_loader_kept_for_good_and_made_again_by_it_once_lost) {
    forget_calls();
    static const char id[] = "cog:test/embedded";
    // A pattern matching it is never asked.
    core_api->loader_register("cog:*", 0, note, (void *)1);
    core_api->resource_embed(id, note, (void *)0);
    CHECK_EQ_INT(1, calls_of(0));
    CHECK_EQ_UINT(core_api->resource_id(id).id, noted.res[0]);
    CHECK(!noted.reload);
    void *object = test_use(core_api->resource_id(id).id);
    CHECK(object != nullptr);
    CHECK_EQ_INT(COG_RESOURCE_READY, test_state(core_api->resource_id(id).id));
    // Embedding it again, getting, loading and unloading it change nothing.
    core_api->resource_embed(id, note, (void *)2);
    CHECK_EQ_UINT(core_api->resource_id(id).id, test_get(id).id);
    load(id);
    unload(id);
    unload(id);
    cog_job_run_background(nullptr);
    CHECK(test_use(core_api->resource_id(id).id) == object);
    // Lost, it is reloaded by its own loader into the same handle.
    test_lose(core_api->resource_id(id).id);
    core_api->resource_reload_lost();
    run_until(loader_called_again, nullptr);
    while (test_state(core_api->resource_id(id).id) == COG_RESOURCE_PENDING) cog_job_run_background(nullptr);
    CHECK_EQ_INT(COG_RESOURCE_READY, test_state(core_api->resource_id(id).id));
    CHECK(test_use(core_api->resource_id(id).id) != object);
    CHECK(noted.reload);
    CHECK_EQ_INT(0, calls_of(1));
    CHECK_EQ_INT(0, calls_of(2));
    forget_loader("cog:*");
}

TEST(a_reload_creating_its_sub_ids_in_another_order_keeps_every_handle_and_resource) {
    forget_reloads();
    core_api->loader_register("order/*", 0, reload_container, (void *)1);
    load("order/a");
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("order/a"));
    uint64_t handles_before[3];
    for (int i = 0; i < 3; i++) handles_before[i] = container_handle("order/a", i).id;
    void *objects[3];
    objects_of("order/a", objects);
    test_lose(handles_before[2]);
    CHECK_EQ_INT(COG_RESOURCE_READY, reload_and_settle("order/a"));
    CHECK_EQ_UINT(handles_before[0], test_get("order/a").id);
    CHECK_EQ_UINT(handles_before[1], test_get("order/a#a").id);
    CHECK_EQ_UINT(handles_before[2], test_get("order/a#b").id);
    void *after[3];
    objects_of("order/a", after);
    CHECK_EQ_PTR(objects[0], after[0]);
    CHECK_EQ_PTR(objects[1], after[1]);
    // The lost one is made again in its own handle, the first the reload created into.
    CHECK(after[2] != nullptr && after[2] != objects[2]);
    unload("order/a");
    forget_loader("order/*");
}

// Creates the id and its sub-id #a, and #b too unless reloading; with a payload, #b as a widget when reloading.
static void reload_missing(void *payload, cog_resource res, const char *id, cog_bytes, cog_bytes, bool reload) {
    test_create(res);
    test_create(container_handle(id, 1));
    if (!reload)
        test_create(container_handle(id, 2));
    else if (payload)
        create_as(container_handle(id, 2), &widget_type, COG_RESOURCE_READY);
    reloads.calls++;
}

// Loads id with reload_missing and payload as its loader, then reloads it hearing the errors naming its #b, and
// checks the id failed with all it held.
static void reload_failing(const char *id, void *payload) {
    char sub[64];
    snprintf(sub, sizeof sub, "%s#b", id);
    forget_reloads();
    core_api->loader_register(id, 0, reload_missing, payload);
    load(id);
    CHECK_EQ_INT(COG_RESOURCE_READY, settle(id));
    static char quoted[64];
    snprintf(quoted, sizeof quoted, "\"%s\"", sub);
    hear(quoted);
    CHECK_EQ_INT(COG_RESOURCE_FAILED, reload_and_settle(id));
    CHECK_EQ_INT(1, errors_heard(1));
    CHECK_EQ_INT(COG_RESOURCE_FAILED, test_state(core_api->resource_id(sub).id));
    CHECK(test_use(core_api->resource_id(sub).id) == nullptr);
    CHECK(test_use(core_api->resource_id(id).id) == nullptr);
    unload(id);
    forget_loader(id);
}

TEST(a_reload_not_creating_one_of_its_resources_again_logs_one_error_naming_its_id_and_the_id_fails) {
    reload_failing("miss/a", nullptr);
    CHECK_EQ_STR("\"miss/a#b\": its reload did not create its test again", heard.last);
}

TEST(a_reload_creating_one_of_its_resources_with_another_type_logs_one_error_naming_its_id_and_the_id_fails) {
    reload_failing("type/a", (void *)1);
    CHECK_EQ_STR("\"type/a#b\": its reload created a widget where its test was", heard.last);
}

// Gets "deps/b", loads "deps/c", loads and unloads "deps/d", then creates.
static void depend_each_way(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    test_get("deps/b");
    load("deps/c");
    load("deps/d");
    unload("deps/d");
    test_create(res);
    reloads.calls++;
}

TEST(dependency_gets_loads_and_unloads_during_a_reload_leave_every_reference_count_unchanged) {
    forget_reloads();
    forget_calls();
    core_api->loader_register("deps/a", 0, depend_each_way, nullptr);
    core_api->loader_register("deps/*", 0, note, (void *)0);
    load("deps/d");
    load("deps/a");
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("deps/a"));
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("deps/b"));
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("deps/c"));
    // Loaded first but settled by nothing else, so its loader's call is counted only once it has.
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("deps/d"));
    // The harness fails the test on any error logged, such as an unload of an id not loaded.
    CHECK_EQ_INT(COG_RESOURCE_READY, reload_and_settle("deps/a"));
    CHECK_EQ_INT(3, calls_of(0));
    // One unload each ends what one load each began.
    unload("deps/a");
    CHECK_EQ_INT(COG_RESOURCE_FAILED, core_api->get_resource_state("deps/a"));
    CHECK_EQ_INT(COG_RESOURCE_FAILED, core_api->get_resource_state("deps/b"));
    CHECK_EQ_INT(COG_RESOURCE_FAILED, core_api->get_resource_state("deps/c"));
    CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state("deps/d"));
    unload("deps/d");
    CHECK_EQ_INT(COG_RESOURCE_FAILED, core_api->get_resource_state("deps/d"));
    forget_loader("deps/a");
    forget_loader("deps/*");
}

TEST(a_reload_shows_in_the_progress_event_from_loading_to_loading_false) {
    record_events();
    core_api->loader_register("rprog/a", 0, create_gated, (void *)0);
    load("rprog/a");
    run_until(first_gated, nullptr);
    open_gate(0);
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("rprog/a"));
    CHECK_EQ_INT(1, deliver());
    CHECK(!events.loading[0]);
    // Lost, so the reload makes it again, pending until the gate opens.
    test_lose(gated[0].handle);
    gated[0].handle = 0;
    core_api->resource_reload("rprog/a");
    CHECK_EQ_INT(1, deliver());
    CHECK(events.loading[1]);
    CHECK_EQ_FLOAT(0, events.progress[1], 0);
    run_until(first_gated, nullptr);
    CHECK_EQ_INT(COG_RESOURCE_PENDING, core_api->get_resource_state("rprog/a"));
    CHECK_EQ_INT(1, deliver());
    CHECK(events.loading[2]);
    open_gate(0);
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("rprog/a"));
    CHECK_EQ_INT(1, deliver());
    CHECK(!events.loading[3]);
    CHECK_EQ_FLOAT(1, events.progress[3], 0);
    CHECK_EQ_INT(0, deliver());
    unload("rprog/a");
    core_api->on_resource_progress(nullptr, nullptr);
    forget_loader("rprog/a");
}

static void fail_counted(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    reloads.calls++;
    core_api->resource_fail(res, "no data");
}

TEST(requesting_a_reload_of_an_id_not_loaded_or_failed_does_nothing) {
    forget_calls();
    core_api->loader_register("idle/*", 0, note, (void *)0);
    core_api->resource_reload("idle/never");
    load("idle/a");
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("idle/a"));
    unload("idle/a");
    core_api->resource_reload("idle/a");
    core_api->resource_reload("idle/a#sub");
    core_api->resource_reload("cog:textures/white");
    core_api->resource_reload(nullptr);
    CHECK_EQ_INT(1, calls_of(0));
    CHECK_EQ_INT(COG_RESOURCE_FAILED, core_api->get_resource_state("idle/a"));
    CHECK_EQ_INT(COG_RESOURCE_FAILED, core_api->get_resource_state("idle/never"));
    forget_loader("idle/*");
    // A failed id holds nothing to make again.
    forget_reloads();
    core_api->loader_register("idle/f", 0, fail_counted, nullptr);
    hear("\"idle/f\"");
    load("idle/f");
    CHECK_EQ_INT(COG_RESOURCE_FAILED, settle("idle/f"));
    CHECK_EQ_INT(1, errors_heard(1));
    CHECK_EQ_STR("\"idle/f\": no data", heard.last);
    core_api->resource_reload("idle/f");
    CHECK_EQ_INT(1, reloads.calls);
    unload("idle/f");
    forget_loader("idle/f");
}

// A sub-id requested again from its own loader's first run, as a device lost while it runs: the reload waits for the
// work's end, then runs once.
static void reload_itself(void *, cog_resource res, const char *id, cog_bytes, cog_bytes, bool reload) {
    if (!reload) {
        char sub[64];
        snprintf(sub, sizeof sub, "%s#x", id);
        core_api->resource_reload(sub);
        core_api->resource_reload(id);
    }
    test_create(res);
    reloads.calls++;
}

TEST(a_reload_requested_while_the_ids_loader_runs_runs_once_after_its_work) {
    forget_reloads();
    core_api->loader_register("mid/*", 0, reload_itself, nullptr);
    load("mid/a");
    run_until(loader_called_twice, nullptr);
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("mid/a"));
    CHECK_EQ_INT(2, reloads.calls);
    unload("mid/a");
    forget_loader("mid/*");
}

static void load_then_reload_soon(void) {
    load("soon/a");
    core_api->resource_reload("soon/a");
}

TEST(a_reload_requested_before_the_ids_loader_starts_adds_nothing) {
    forget_calls();
    core_api->loader_register("soon/*", 0, note, (void *)0);
    with_workers_held(load_then_reload_soon);
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("soon/a"));
    CHECK_EQ_INT(1, calls_of(0));
    CHECK(!noted.reload);
    unload("soon/a");
    forget_loader("soon/*");
}

// Updates to test resources, as a module makes them: held while their handle reads reloading, and applied after its
// reload's create, in order. Each applied update is noted with the object it reached.
static struct {
    cog_mutex lock;
    struct {
        uint64_t handle;
        int value;
    } held[8];
    int held_count;
    struct {
        void *object;
        int value;
    } applied[8];
    int applied_count;
} updates;

static void apply_update(void *object, int value) {
    if (updates.applied_count < 8)
        updates.applied[updates.applied_count++] = (typeof(updates.applied[0])){object, value};
}

// What a module's update does with a handle: its object, and whether to hold the update for it.
static int *test_use_for_update(uint64_t handle, bool *reloading) {
    return core_api->resource_object(handle, &test_type, "test_update", nullptr, reloading);
}

static void test_update(uint64_t handle, int value) {
    core_api->mutex_lock(&updates.lock);
    bool reloading;
    int *object = test_use_for_update(handle, &reloading);
    if (reloading) {
        if (updates.held_count < 8) updates.held[updates.held_count++] = (typeof(updates.held[0])){handle, value};
    } else {
        apply_update(object, value);
    }
    core_api->mutex_unlock(&updates.lock);
}

static bool test_reloading(uint64_t handle) {
    bool reloading;
    test_use_for_update(handle, &reloading);
    return reloading;
}

// The test type's create, applying the updates held for its handle once it has landed, in order.
static uint64_t test_create_applying(cog_resource res) {
    core_api->mutex_lock(&updates.lock);
    uint64_t got = test_create(res);
    int kept = 0;
    for (int i = 0; i < updates.held_count; i++) {
        if (updates.held[i].handle == res.id)
            apply_update(test_use(res.id), updates.held[i].value);
        else
            updates.held[kept++] = updates.held[i];
    }
    updates.held_count = kept;
    core_api->mutex_unlock(&updates.lock);
    return got;
}

static _Atomic bool held_while_reloading;

// Creates the id and its sub-id #a; on a reload, first updates both, as the update might while the loader runs.
static void reload_updated(void *, cog_resource res, const char *id, cog_bytes, cog_bytes, bool reload) {
    char sub[64];
    snprintf(sub, sizeof sub, "%s#a", id);
    cog_resource a = core_api->resource_id(sub);
    if (reload) {
        test_update(res.id, 2);
        test_update(a.id, 3);
        test_update(res.id, 4);
        held_while_reloading = test_reloading(res.id) && test_reloading(a.id) &&
                               updates.applied_count == 1 && updates.held_count == 3;
    }
    test_create_applying(res);
    test_create_applying(a);
    reloads.calls++;
}

TEST(while_an_id_reloads_an_update_to_its_resource_is_held_and_applied_after_the_reloads_create_in_order) {
    forget_reloads();
    memset(&updates, 0, sizeof updates);
    held_while_reloading = false;
    core_api->loader_register("upd/*", 0, reload_updated, nullptr);
    load("upd/a");
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("upd/a"));
    uint64_t root = core_api->resource_id("upd/a").id, sub = core_api->resource_id("upd/a#a").id;
    void *first_root = test_use(root), *first_sub = test_use(sub);
    test_update(root, 1);
    // The id's resource is lost and made again; its sub-id's stays.
    test_lose(root);
    CHECK_EQ_INT(COG_RESOURCE_READY, reload_and_settle("upd/a"));
    CHECK(held_while_reloading);
    CHECK(!test_reloading(root));
    CHECK(!test_reloading(sub));
    test_update(root, 5);
    void *made_again = test_use(root);
    CHECK(made_again != first_root);
    CHECK_EQ_PTR(first_sub, test_use(sub));
    CHECK_EQ_INT(5, updates.applied_count);
    CHECK_EQ_INT(0, updates.held_count);
    const struct {
        void *object;
        int value;
    } want[5] = {{first_root, 1}, {made_again, 2}, {made_again, 4}, {first_sub, 3}, {made_again, 5}};
    for (int i = 0; i < 5; i++) {
        CHECK_EQ_PTR(want[i].object, updates.applied[i].object);
        CHECK_EQ_INT(want[i].value, updates.applied[i].value);
    }
    unload("upd/a");
    forget_loader("upd/*");
}

TEST(a_create_into_an_unmanaged_handle_marked_lost_puts_its_resource_in_place_and_a_second_is_refused) {
    cog_resource res = core_api->new_resource_id();
    CHECK_EQ_UINT(res.id, test_create(res));
    void *first = test_use(res.id);
    test_lose(res.id);
    CHECK_EQ_INT(COG_RESOURCE_PENDING, test_state(res.id));
    destroyed = 0;
    CHECK_EQ_UINT(res.id, test_create(res));
    CHECK_EQ_INT(1, destroyed);
    CHECK(test_use(res.id) != first);
    CHECK_EQ_INT(COG_RESOURCE_READY, test_state(res.id));
    EXPECT_ERROR("holds a test already");
    CHECK_EQ_UINT(0, test_create(res));
    core_api->resource_destroy(res.id, &test_type, "test_destroy");
}

TEST(cog_data_get_gives_the_kept_data_while_its_id_reloads) {
    held.work = nullptr;
    held.returned = false;
    core_api->loader_register("kept/*", 0, create_data_and_hold, nullptr);
    load("kept/a");
    run_until(is_set, &held.returned);
    cog_resource_work_done(held.work);
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("kept/a"));
    cog_bytes before = core_api->data_get("kept/a");
    CHECK_EQ_UINT(sizeof hello, before.size);
    // The reload's work stays open until the test ends it.
    held.returned = false;
    core_api->resource_reload("kept/a");
    run_until(is_set, &held.returned);
    CHECK_EQ_INT(COG_RESOURCE_PENDING, core_api->get_resource_state("kept/a"));
    CHECK_EQ_PTR(before.ptr, core_api->data_get("kept/a").ptr);
    cog_resource_work_done(held.work);
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("kept/a"));
    CHECK_EQ_PTR(before.ptr, core_api->data_get("kept/a").ptr);
    unload("kept/a");
    forget_loader("kept/*");
}
