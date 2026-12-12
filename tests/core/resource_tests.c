// Resources through core's private header: loaders registered by pattern, requests run as background job items, gets
// that load on first use, failing an id, and reference counts. A test resource type, whose create and get stand in
// for the modules', makes what the loaders create. Each test uses ids of its own, which stay for the life of the
// program, and removes the loaders it registered.

// threads.h's nanosleep and sysconf, which glibc declares under -std=c23 only when asked, before the first header.
#define _DEFAULT_SOURCE

#include "test.h"

#include "cog.h"
#include "core/core.h"
#include "core/threads.h"

#include <stdio.h>
#include <string.h>

// ---- the test resource type

static _Atomic int made, dropped;

static void test_create(cog_resource res) {
    if (cog_resource_created(res))
        made++;
    else
        dropped++;
}

static cog_resource test_get(const char *id) {
    return cog_resource_get(id, "test_get");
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
    cog_mutex_lock(&noted.lock);
    memset(noted.calls, 0, sizeof noted.calls);
    memset(noted.id, 0, sizeof noted.id);
    noted.had_file = noted.reload = false;
    cog_mutex_unlock(&noted.lock);
}

static int calls_of(int loader) {
    cog_mutex_lock(&noted.lock);
    int calls = noted.calls[loader];
    cog_mutex_unlock(&noted.lock);
    return calls;
}

// Notes the call under its payload's index, then creates the id's resource.
static void note(void *payload, cog_resource res, const char *id, cog_bytes file, bool reload) {
    int i = (int)(intptr_t)payload;
    cog_mutex_lock(&noted.lock);
    noted.calls[i]++;
    snprintf(noted.id[i], sizeof noted.id[i], "%s", id);
    noted.res[i] = res.id;
    noted.thread[i] = cog_job_get_thread_index();
    noted.had_file |= file.ptr || file.size;
    noted.reload |= reload;
    cog_mutex_unlock(&noted.lock);
    test_create(res);
}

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

static bool is_set(const void *flag) {
    return *(const _Atomic bool *)flag;
}

static void forget_loader(const char *pattern) {
    cog_on_resource_request(pattern, false, nullptr, nullptr);
}

static void load(const char *id) {
    cog_resources_load(&id, 1);
}

static void unload(const char *id) {
    cog_resources_unload(&id, 1);
}

// What a test's own sink heard: how many errors whose message starts with `prefix`, and the last of them. The
// harness's sink comes back when the test ends.
static struct {
    const char *prefix;
    _Atomic int count;
    char last[256];
} heard;

static void record(void *, cog_log_level level, const char *message) {
    if (level != COG_LOG_ERROR || strncmp(message, heard.prefix, strlen(heard.prefix)) != 0) return;
    heard.count++;
    snprintf(heard.last, sizeof heard.last, "%s", message);
}

static void hear(const char *prefix) {
    heard.prefix = prefix;
    heard.count = 0;
    heard.last[0] = '\0';
    cog_on_log(record, nullptr);
}

static bool heard_some(const void *) {
    return heard.count > 0;
}

// Loads id with fn as the loader for pattern, hearing the errors that start with the quoted id until one comes, and
// gives the state it settled in; then unloads it and forgets the loader.
static cog_resource_state load_hearing(const char *pattern, cog_resource_loader_fn fn, const char *id) {
    static char quoted[64];
    snprintf(quoted, sizeof quoted, "\"%s\"", id);
    cog_on_resource_request(pattern, false, fn, nullptr);
    hear(quoted);
    load(id);
    cog_resource_state state = settle(id);
    run_until(heard_some, nullptr);
    cog_on_log(nullptr, nullptr);
    forget_loader(pattern);
    unload(id);
    return state;
}

// ---- patterns

// architecture.md's table, each pattern's loader noting under its row.
static const char *const table[] = {"*.png", "levels/*.json", "*.json", "ui/logo.png", "gen/noise_*", "*"};
enum { table_rows = sizeof table / sizeof table[0] };

static void register_table(cog_resource_loader_fn fn) {
    for (int i = 0; i < table_rows; i++) cog_on_resource_request(table[i], false, fn, (void *)(intptr_t)i);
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
    CHECK_EQ_INT(0, wrong);
}

TEST(two_equally_specific_patterns_log_one_error_naming_the_id_and_the_later_ones_loader_runs) {
    forget_calls();
    cog_on_resource_request("tie/*", false, note, (void *)0);
    cog_on_resource_request("*.tie", false, note, (void *)1);
    hear("\"tie/a.tie\"");
    load("tie/a.tie");
    cog_resource_state state = settle("tie/a.tie");
    cog_on_log(nullptr, nullptr);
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
    cog_on_resource_request("again/*", false, note, (void *)0);
    cog_on_resource_request("*.again", false, note, (void *)1);
    cog_on_resource_request("again/*", false, note, (void *)2);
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
    cog_on_resource_request("mid/*", false, note, (void *)0);
    load("mid/x.dat");
    cog_on_resource_request("mid/x.*", false, note, (void *)1);
    cog_resource_state moved = settle("mid/x.dat");
    forget_loader("mid/x.*");
    forget_loader("mid/*");
    CHECK_EQ_INT(COG_RESOURCE_READY, moved);
    CHECK_EQ_INT(1, calls_of(0));
    CHECK_EQ_INT(0, calls_of(1));
    unload("mid/x.dat");

    EXPECT_ERROR("\"mid/y.dat\": no loader's pattern matches it");
    load("mid/y.dat");
    CHECK_EQ_INT(COG_RESOURCE_FAILED, cog_get_resource_state("mid/y.dat"));
    CHECK_EQ_INT(1, calls_of(0));
    unload("mid/y.dat");
}

TEST(a_null_pattern_does_nothing_and_sets_the_last_error) {
    EXPECT_ERROR("cog_on_resource_request: pattern is NULL");
    cog_on_resource_request(nullptr, false, note, nullptr);
    CHECK(strstr(cog_get_last_error(), "cog_on_resource_request: pattern is NULL") != nullptr);
}

// ---- requests

static struct {
    cog_resource_request *work;
    _Atomic bool returned;
} held;

static void create_and_hold(void *, cog_resource res, const char *, cog_bytes, bool) {
    test_create(res);
    held.work = cog_resource_work_hold();
    held.returned = true;
}

TEST(a_loader_runs_once_as_a_background_item_with_the_ids_handle_and_the_id) {
    forget_calls();
    cog_on_resource_request("once/*", false, note, (void *)0);
    load("once/a");
    // Without workers, only a frame's background step runs it.
    if (cog_job_get_worker_count() == 0) CHECK_EQ_INT(0, calls_of(0));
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
    if (cog_job_get_worker_count() != 0) CHECK(noted.thread[0] != 0);
    cog_job_run_background(nullptr);
    CHECK_EQ_INT(1, calls_of(0));
    unload("once/a");
}

TEST(an_id_reads_pending_until_its_loader_and_the_work_held_open_have_returned_then_ready) {
    held.work = nullptr;
    held.returned = false;
    cog_on_resource_request("held/*", false, create_and_hold, nullptr);
    load("held/a");
    run_until(is_set, &held.returned);
    forget_loader("held/*");
    CHECK(held.returned);
    CHECK(held.work != nullptr);
    cog_job_run_background(nullptr);
    CHECK_EQ_INT(COG_RESOURCE_PENDING, cog_get_resource_state("held/a"));
    cog_resource_work_done(held.work);
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("held/a"));
    unload("held/a");
}

TEST(outside_any_requests_work_nothing_is_held_and_a_create_is_kept) {
    CHECK(cog_resource_work_hold() == nullptr);
    cog_resource_work_done(nullptr);
    CHECK(cog_resource_created((cog_resource){0xff}));
}

// ---- failing an id

static void fail_twice(void *, cog_resource res, const char *, cog_bytes, bool) {
    cog_resource_fail(res, "bad data at byte %d", 12);
    cog_resource_fail(res, "bad data again");
}

static void create_nothing(void *, cog_resource, const char *, cog_bytes, bool) {}

TEST(a_loader_calling_cog_resource_fail_fails_the_id_logged_once_starting_with_the_id) {
    CHECK_EQ_INT(COG_RESOURCE_FAILED, load_hearing("fail/*", fail_twice, "fail/a"));
    CHECK_EQ_INT(1, heard.count);
    CHECK_EQ_STR("\"fail/a\": bad data at byte 12", heard.last);
}

TEST(a_loader_returning_having_created_nothing_fails_the_id_logged_once_starting_with_the_id) {
    CHECK_EQ_INT(COG_RESOURCE_FAILED, load_hearing("empty/*", create_nothing, "empty/a"));
    CHECK_EQ_INT(1, heard.count);
    CHECK_EQ_STR("\"empty/a\": its loader created nothing", heard.last);
}

TEST(failing_handle_0_is_silent_and_a_stale_handle_sets_the_last_error) {
    cog_resource_fail((cog_resource){}, "nothing");
    EXPECT_ERROR("cog_resource_fail: resource 0x00000000000000ff is stale");
    cog_resource_fail((cog_resource){0xff}, "nothing");
    CHECK(strstr(cog_get_last_error(), "cog_resource_fail: resource 0x00000000000000ff is stale") != nullptr);
}

TEST(failing_an_id_not_loaded_does_nothing_silently) {
    cog_on_resource_request("failnot/*", false, note, (void *)0);
    cog_resource res = test_get("failnot/a");
    cog_resource_state state = settle("failnot/a");
    forget_loader("failnot/*");
    CHECK_EQ_INT(COG_RESOURCE_READY, state);
    unload("failnot/a");
    cog_resource_fail(res, "too late");
    CHECK_EQ_INT(COG_RESOURCE_FAILED, cog_get_resource_state("failnot/a"));
}

// ---- gets

TEST(a_get_of_an_id_not_loaded_gives_its_handle_at_once_the_same_every_time_and_starts_one_request) {
    forget_calls();
    cog_on_resource_request("get/*", false, note, (void *)0);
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
    CHECK(strstr(cog_get_last_error(), "test_get: id is NULL") != nullptr);
}

// ---- counts

TEST(an_id_loaded_twice_runs_its_loader_once_and_stays_loaded_until_unloaded_twice) {
    forget_calls();
    cog_on_resource_request("twice/*", false, note, (void *)0);
    const char *ids[] = {"twice/a", "twice/a"};
    cog_resources_load(ids, 2);
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("twice/a"));
    unload("twice/a");
    CHECK_EQ_INT(COG_RESOURCE_READY, cog_get_resource_state("twice/a"));
    unload("twice/a");
    CHECK_EQ_INT(COG_RESOURCE_FAILED, cog_get_resource_state("twice/a"));
    forget_loader("twice/*");
    CHECK_EQ_INT(1, calls_of(0));
}

TEST(a_get_that_started_the_load_counts_as_one_and_later_gets_add_nothing) {
    forget_calls();
    cog_on_resource_request("got/*", false, note, (void *)0);
    test_get("got/a");
    load("got/a");
    test_get("got/a");
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("got/a"));
    unload("got/a");
    CHECK_EQ_INT(COG_RESOURCE_READY, cog_get_resource_state("got/a"));
    unload("got/a");
    CHECK_EQ_INT(COG_RESOURCE_FAILED, cog_get_resource_state("got/a"));

    // Loaded first, a get adds nothing.
    load("got/b");
    test_get("got/b");
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("got/b"));
    unload("got/b");
    CHECK_EQ_INT(COG_RESOURCE_FAILED, cog_get_resource_state("got/b"));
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

TEST(an_id_unloaded_to_0_before_its_loader_starts_is_never_called_and_loads_again_later) {
    forget_calls();
    cog_on_resource_request("early/*", false, note, (void *)0);
#if defined(__wasm__)
    load("early/a");
    unload("early/a");
#else
    // Workers take high-priority items first, so holding them all keeps the loader's item waiting.
    uint32_t workers = cog_job_get_worker_count();
    gate_open = 0;
    at_gate = 0;
    cog_job gate = cog_job_run(held_at_gate, nullptr, workers, COG_JOB_HIGH);
    for (int i = 0; i < 5000 && at_gate < workers; i++) sleep_ms(1);
    load("early/a");
    unload("early/a");
    __atomic_store_n(&gate_open, 1, __ATOMIC_SEQ_CST);
    cog_job_wait(gate);
    cog_job_release(gate);
    CHECK_EQ_UINT(workers, at_gate);
#endif
    cog_job_run_background(nullptr);
    CHECK_EQ_INT(0, calls_of(0));
    CHECK_EQ_INT(COG_RESOURCE_FAILED, cog_get_resource_state("early/a"));

    // Loading it again starts a request of its own; the dropped one never calls the loader, given time to.
    load("early/a");
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("early/a"));
    for (int i = 0; i < 20; i++) {
        cog_job_run_background(nullptr);
        sleep_a_little();
    }
    forget_loader("early/*");
    CHECK_EQ_INT(1, calls_of(0));
    unload("early/a");
}

static _Atomic bool unloaded_first;

static void unload_then_create(void *, cog_resource res, const char *id, cog_bytes, bool) {
    unload(id);
    unloaded_first = cog_get_resource_state(id) == COG_RESOURCE_FAILED;
    test_create(res);
    cog_resource_fail(res, "dropped, so never logged");
}

static bool some_dropped(const void *) {
    return dropped > 0;
}

TEST(a_resource_a_running_loader_creates_after_its_id_is_unloaded_to_0_is_dropped_silently) {
    made = dropped = 0;
    unloaded_first = false;
    cog_on_resource_request("drop/*", false, unload_then_create, nullptr);
    load("drop/a");
    run_until(some_dropped, nullptr);
    forget_loader("drop/*");
    CHECK(unloaded_first);
    CHECK_EQ_INT(1, dropped);
    CHECK_EQ_INT(0, made);
    CHECK_EQ_INT(COG_RESOURCE_FAILED, cog_get_resource_state("drop/a"));
}

TEST(unloading_an_id_not_loaded_does_nothing_sets_the_last_error_and_logs) {
    EXPECT_ERROR("cog_resources_unload: \"never/a\" is not loaded");
    unload("never/a");
    CHECK(strstr(cog_get_last_error(), "cog_resources_unload: \"never/a\" is not loaded") != nullptr);
    CHECK_EQ_INT(COG_RESOURCE_FAILED, cog_get_resource_state("never/a"));
}

TEST(null_ids_with_a_count_do_nothing_set_the_last_error_and_log) {
    EXPECT_ERROR("cog_resources_load: ids is NULL with a count of 2");
    EXPECT_ERROR("cog_resources_unload: ids is NULL with a count of 3");
    cog_resources_load(nullptr, 2);
    CHECK(strstr(cog_get_last_error(), "cog_resources_load: ids is NULL") != nullptr);
    cog_resources_unload(nullptr, 3);
    CHECK(strstr(cog_get_last_error(), "cog_resources_unload: ids is NULL") != nullptr);
    cog_resources_load(nullptr, 0);
    cog_resources_unload(nullptr, 0);
}

TEST(an_id_never_loaded_reads_failed_unlogged) {
    CHECK_EQ_INT(COG_RESOURCE_FAILED, cog_get_resource_state("never/b"));
}

TEST(an_id_no_loader_matches_reads_failed_and_is_logged) {
    EXPECT_ERROR("\"nomatch/a\": no loader's pattern matches it");
    CHECK(test_get("nomatch/a").id != 0);
    CHECK_EQ_INT(COG_RESOURCE_FAILED, cog_get_resource_state("nomatch/a"));
    unload("nomatch/a");
}

TEST(cog_ids_are_always_loaded_and_ready_and_never_requested) {
    forget_calls();
    cog_on_resource_request("cog:*", false, note, (void *)0);
    CHECK_EQ_INT(COG_RESOURCE_READY, cog_get_resource_state("cog:textures/white"));
    CHECK(test_get("cog:textures/white").id != 0);
    load("cog:textures/white");
    unload("cog:textures/white");
    unload("cog:textures/white");
    cog_job_run_background(nullptr);
    CHECK_EQ_INT(COG_RESOURCE_READY, cog_get_resource_state("cog:textures/white"));
    forget_loader("cog:*");
    CHECK_EQ_INT(0, calls_of(0));
}
