// A loader's work in pieces, core_api->resource_run and resource_alloc: every piece called, on the workers at once where
// there are some, pieces and reads begun by pieces, the budget, the files' bytes and the shared memory kept until the
// last of the work ends, and nothing left after a failure, an unload midway or a reload, by the bytes allocated and the
// files released, the progress event, and a run that ends with pieces waiting. Files come from a game file system of
// the test's own, which spoils a file's bytes as it is released. Background work runs on the main thread, a frame's
// step at a time, but where a test says otherwise.

// threads.h's nanosleep, which glibc declares under -std=c23 only when asked, before the first header.
#define _DEFAULT_SOURCE

#include "metrics.h"
#include "test.h"

#include "cog.h"
#include "core/builtin/core.h"
#include "core/threads.h"
#include "core/builtin/resources.h"

#include <stdatomic.h>
#include <stdio.h>
#include <string.h>

// ---- files whose bytes are spoiled once released

constexpr int file_capacity = 64;

static struct {
    cog_fs_request requests[file_capacity];
    char *bytes[file_capacity];
    int read, released;
} files;

// Answers with the path itself as the file's bytes.
static void files_read(void *, cog_fs_request request, const char *path) {
    int i = files.read++;
    files.requests[i] = request;
    files.bytes[i] = core_api->alloc(strlen(path) + 1);
    strcpy(files.bytes[i], path);
    fs_api->complete_read(request, COG_FS_OK, (cog_bytes){files.bytes[i], strlen(path)});
}

static void files_stat(void *, cog_fs_request request, const char *) {
    fs_api->complete_stat(request, COG_FS_NOT_FOUND, (cog_fs_entry){});
}

static void files_list(void *, cog_fs_request request, const char *) {
    fs_api->complete_list(request, COG_FS_NOT_FOUND, nullptr, 0);
}

static void files_release(void *, cog_fs_request request) {
    for (int i = 0; i < files.read; i++) {
        if (files.requests[i].id != request.id || !files.bytes[i]) continue;
        core_api->free(files.bytes[i]);
        files.bytes[i] = nullptr;
        files.released++;
    }
}

static bool is_text(cog_bytes bytes, const char *text) {
    return bytes.size == strlen(text) && memcmp(bytes.ptr, text, bytes.size) == 0;
}

// ---- a loader that splits its work every way there is

// What the pieces of one load share, from resource_alloc.
typedef struct level {
    cog_bytes file, extra;
    uint32_t zero[64];
} level;

static struct {
    int loads, pieces, extras, wrong; // calls, and those that found something not as it should be
    int stop_after;                   // the piece that sets the budget to 0, so the frame's step ends after it; 0 for none
    int fail_at;                      // the piece that fails the id; 0 for none
} split;

static void check_piece(const level *l, cog_resource res) {
    split.pieces++;
    if (!is_text(l->file, "split/a")) split.wrong++;
    if (split.pieces == split.stop_after) core_api->set_background_budget(0);
    if (split.pieces == split.fail_at) core_api->resource_fail(res, "a piece failed");
}

static void read_extra_in_piece(void *payload, cog_resource res, uint32_t index) {
    level *l = payload;
    check_piece(l, res);
    split.extras++;
    if (!is_text(l->extra, "split.extra")) split.wrong++;
    if (index == 0) core_api->data_create(res, l->extra);
}

static void split_extra(void *payload, cog_resource res, cog_file_state, cog_bytes data) {
    level *l = payload;
    l->extra = data;
    core_api->resource_run(res, read_extra_in_piece, l, 3);
}

static void run_inner_piece(void *payload, cog_resource res, uint32_t) {
    check_piece(payload, res);
}

// The first reads another file, split in turn once it is there, and the second runs more pieces.
static void run_outer_piece(void *payload, cog_resource res, uint32_t index) {
    level *l = payload;
    check_piece(l, res);
    if (index == 0) fs_api->resource_read(res, "split.extra", split_extra, l);
    else if (index == 1) core_api->resource_run(res, run_inner_piece, l, 3);
}

static void split_level(void *, cog_resource res, const char *, cog_bytes file, cog_bytes, bool) {
    split.loads++;
    level *l = core_api->resource_alloc(res, sizeof *l);
    for (int i = 0; i < 64; i++) split.wrong += l->zero[i] != 0;
    l->file = file;
    core_api->resource_run(res, run_outer_piece, l, 4);
}

constexpr int pieces_of_level = 4 + 3 + 3;

static double read_still_clock(void) {
    return 0;
}

static void step(void) {
    cog_job_run_background(read_still_clock);
}

// Runs frames' steps until every file read is released, which the last of the work does.
static void step_until_released(void) {
    core_api->set_background_budget(1);
    do step();
    while (files.released < files.read);
}

// Loads the level until its piece number stop_after has run, the rest waiting.
static void load_part(int stop_after) {
    memset(&split, 0, sizeof split);
    split.stop_after = stop_after;
    load("split/a");
    while (split.pieces < stop_after) step();
    step();
    CHECK_EQ_INT(stop_after, split.pieces); // a budget of 0 runs none
    CHECK_EQ_INT(COG_RESOURCE_PENDING, core_api->get_resource_state("split/a"));
}

static void load_whole(void) {
    memset(&split, 0, sizeof split);
    load("split/a");
    step_until_released();
    CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state("split/a"));
    CHECK_EQ_INT(pieces_of_level, split.pieces);
    CHECK_EQ_INT(3, split.extras);
    CHECK(is_text(core_api->data_get("split/a"), "split.extra"));
    unload("split/a");
}

// A failure in each piece: those not begun are dropped.
static void fail_each(void) {
    for (int at = 1; at <= pieces_of_level; at++) {
        memset(&split, 0, sizeof split);
        split.fail_at = at;
        cog_forget_logged_errors(); // the same one within a second is only counted
        hear("\"split/a\": a piece failed");
        load("split/a");
        step_until_released();
        CHECK_EQ_INT(1, errors_heard(1));
        CHECK_EQ_INT(COG_RESOURCE_FAILED, core_api->get_resource_state("split/a"));
        CHECK_EQ_INT(at, split.pieces);
        CHECK_EQ_INT(0, split.wrong);
        unload("split/a");
    }
}

// An unload after each piece, then one with the id loaded again while the old pieces still wait.
static void unload_each(void) {
    for (int after = 1; after < pieces_of_level; after++) {
        load_part(after);
        unload("split/a");
        step_until_released();
        CHECK_EQ_INT(after, split.pieces);
        CHECK_EQ_INT(0, split.wrong);

        load_part(after);
        unload("split/a");
        load("split/a");
        step_until_released();
        CHECK_EQ_INT(2, split.loads);
        CHECK_EQ_INT(after + pieces_of_level, split.pieces);
        CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state("split/a"));
        CHECK_EQ_INT(0, split.wrong);
        unload("split/a");
    }
}

// A reload asked for midway waits for the pieces, then splits the work again, as one of an id ready does.
static void reload_midway(void) {
    load_part(2);
    core_api->resource_reload("split/a");
    step_until_released();
    while (core_api->get_resource_state("split/a") == COG_RESOURCE_PENDING) step();
    core_api->resource_reload("split/a");
    step_until_released();
    CHECK_EQ_INT(COG_RESOURCE_READY, core_api->get_resource_state("split/a"));
    CHECK_EQ_INT(3, split.loads);
    CHECK_EQ_INT(3 * pieces_of_level, split.pieces);
    CHECK_EQ_INT(0, split.wrong);
    unload("split/a");
}

// Holds its worker until each of them has an item, so that all have started.
static bool meet_workers(void *arrived, uint32_t) {
    ++*(_Atomic uint32_t *)arrived;
    while (*(_Atomic uint32_t *)arrived < core_api->job_get_worker_count()) sleep_a_little();
    return true;
}

// Waits for every worker to start, since each frees what it was started with only then.
static void start_every_worker(void) {
    static _Atomic uint32_t arrived;
    cog_job job = core_api->job_run(meet_workers, &arrived, core_api->job_get_worker_count(), COG_JOB_HIGH);
    while (!core_api->job_is_done(job)) sleep_a_little();
    core_api->job_release(job);
}

TEST_CHILD(leaves_nothing_of_its_pieces) {
    test_register_headless();
    cog_core_metrics_register();
    test_get_apis();
    start_every_worker();
    cog_job_keep_background_on_main(true);
    fs_api->unmount(fs_api->get_default());
    fs_api->mount_read_only(
        fs_api->create(&(cog_fs_reader){files_read, files_stat, files_list, files_release, nullptr}, nullptr), "", 0);
    core_api->loader_register("split/*", COG_LOADER_READ_FILE, split_level, nullptr);
    static void (*const cases[])(void) = {load_whole, fail_each, unload_each, reload_midway};
    // What is kept for good, such as the tables of handles, is there after the first of each.
    for (int i = 0; i < 4; i++) {
        files.read = files.released = 0;
        cases[i]();
    }
    for (int i = 0; i < 4; i++) {
        double before = count_bytes();
        files.read = files.released = 0;
        cases[i]();
        CHECK_EQ_FLOAT(before, count_bytes(), 0);
    }
}

#define CHECK_CHILD_PASSED(name)                                                                                       \
    do {                                                                                                               \
        struct test_child child;                                                                                       \
        SPAWN(name, &child);                                                                                           \
        CHECK_EQ_STR("", child.output);                                                                                \
        CHECK_EQ_INT(0, child.exit_code);                                                                              \
    } while (0)

TEST(pieces_keep_their_file_and_memory_until_the_last_and_leave_nothing_done_failed_unloaded_or_reloaded) {
    CHECK_CHILD_PASSED(leaves_nothing_of_its_pieces);
}

// ---- many pieces at once

constexpr uint32_t part_count = 200;
static _Atomic uint32_t part_calls[part_count];

// Each creates a resource of its own under the id and takes memory of its own.
static void create_part(void *payload, cog_resource res, uint32_t index) {
    part_calls[index]++;
    uint32_t *own = core_api->resource_alloc(res, sizeof *own);
    *own += index;
    char id[32];
    snprintf(id, sizeof id, "%s#%u", (const char *)payload, index);
    core_api->data_create(core_api->resource_id(id), (cog_bytes){own, sizeof *own});
}

static void split_parts(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    core_api->resource_run(res, create_part, "parts/a", part_count);
}

TEST(each_piece_is_called_once_from_whichever_threads_there_are_and_creates_under_its_id) {
    memset(part_calls, 0, sizeof part_calls);
    core_api->loader_register("parts/*", 0, split_parts, nullptr);
    load("parts/a");
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("parts/a"));
    for (uint32_t i = 0; i < part_count; i++) {
        char id[32];
        snprintf(id, sizeof id, "parts/a#%u", i);
        cog_bytes data = core_api->data_get(id);
        CHECK_EQ_UINT(1, part_calls[i]);
        CHECK(data.size == sizeof i && memcmp(data.ptr, &i, sizeof i) == 0);
    }
    unload("parts/a");
    forget_loader("parts/*");
}

// ---- the budget and the progress

static double now; // moved by each piece

static double read_moved_clock(void) {
    return now;
}

static void take_a_second(void *, cog_resource res, uint32_t index) {
    now += 1;
    char id[32];
    snprintf(id, sizeof id, "slow/a#%u", index);
    if (index < 2) core_api->data_create(core_api->resource_id(id), (cog_bytes){"x", 1});
    if (index == 0) core_api->resource_run(res, take_a_second, nullptr, 0); // nothing, silently
}

static void split_slowly(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    core_api->resource_run(res, take_a_second, nullptr, 6);
}

static float heard_progress;
static bool heard_loading;

static void hear_progress(void *, bool loading, float progress) {
    heard_loading = loading;
    heard_progress = progress;
}

// Runs a frame's background step, with a budget of its own.
static void run_frame_of_pieces(void) {
    cog_job_renew_background_budget();
    cog_job_run_background(read_moved_clock);
}

TEST(pieces_keep_to_the_frames_budget_and_count_in_the_progress_with_what_they_create) {
    cog_job_keep_background_on_main(true);
    core_api->on_resource_progress(nullptr, nullptr);
    cog_resource_deliver_progress(); // what earlier tests left
    core_api->on_resource_progress(hear_progress, nullptr);
    core_api->loader_register("slow/*", 0, split_slowly, nullptr);
    core_api->set_background_budget(2);
    load("slow/a");
    run_frame_of_pieces();
    CHECK_EQ_FLOAT(2, now, 0);
    // Done: two pieces and their two resources, of the id, its six pieces and those resources.
    cog_resource_deliver_progress();
    CHECK(heard_loading);
    CHECK_EQ_FLOAT(4.0f / 9, heard_progress, 1e-6f);
    run_frame_of_pieces();
    CHECK_EQ_FLOAT(4, now, 0);
    cog_resource_deliver_progress();
    CHECK_EQ_FLOAT(6.0f / 9, heard_progress, 1e-6f);
    // Unloaded, it takes the pieces still waiting with it, at once.
    unload("slow/a");
    cog_resource_deliver_progress();
    CHECK(!heard_loading);
    run_frame_of_pieces();
    CHECK_EQ_FLOAT(4, now, 0);
    core_api->on_resource_progress(nullptr, nullptr);
    core_api->set_background_budget(0.004f);
    forget_loader("slow/*");
    cog_job_keep_background_on_main(false);
}

// ---- misuse

static void run_with_no_function(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    core_api->resource_run(res, nullptr, nullptr, 1);
    core_api->data_create(res, (cog_bytes){"x", 1});
}

TEST(outside_the_ids_work_or_with_no_function_nothing_is_run_nor_allocated_and_the_last_error_is_set) {
    EXPECT_ERROR("core_api->resource_run: \"odd/b\" splits its work only from its id's loader, its callbacks or its pieces");
    EXPECT_ERROR("core_api->resource_alloc: \"odd/b\" allocates only from its id's loader, its callbacks or its pieces");
    EXPECT_ERROR("core_api->resource_run: fn is NULL");
    cog_resource res = core_api->resource_id("odd/b");
    core_api->resource_run(res, take_a_second, nullptr, 1);
    CHECK(strstr(core_api->get_last_error(), "core_api->resource_run: \"odd/b\" splits") != nullptr);
    CHECK(core_api->resource_alloc(res, 8) == nullptr);
    CHECK(strstr(core_api->get_last_error(), "core_api->resource_alloc: \"odd/b\" allocates") != nullptr);
    core_api->loader_register("odd/*", 0, run_with_no_function, nullptr);
    load("odd/a");
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("odd/a"));
    unload("odd/a");
    forget_loader("odd/*");
}

// ---- under cog_test_run

static int count_steps(void) {
    int steps = 0;
    load("parts/a");
    while (core_api->get_resource_state("parts/a") == COG_RESOURCE_PENDING && platform_api->test_step()) steps++;
    unload("parts/a");
    return steps;
}

static void stop_at_first(void *, cog_resource, uint32_t) {
    core_api->set_background_budget(0);
}

static void split_and_stop(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    core_api->resource_alloc(res, 100);
    core_api->data_create(res, (cog_bytes){"x", 1}); // workers may still end the work once the run has ended
    core_api->resource_run(res, stop_at_first, nullptr, part_count);
}

// Loads twice in the same steps, then ends with pieces waiting.
static void load_and_leave(void) {
    core_api->loader_register("parts/*", 0, split_parts, nullptr);
    int steps = count_steps();
    CHECK_EQ_INT(steps, count_steps());
    core_api->loader_register("left/*", 0, split_and_stop, nullptr);
    load("left/a");
    for (int i = 0; i < 3; i++) CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_RESOURCE_PENDING, core_api->get_resource_state("left/a"));
}

static int run_steps(void *) {
    load_and_leave();
    return 7;
}

TEST_CHILD(ends_with_pieces_waiting) {
    test_register_headless();
    test_get_apis();
    core_api->set_log_level(COG_LOG_WARN);
    CHECK_EQ_INT(7, cog_test_run(&(cog_test_desc){0}, run_steps, nullptr));
}

TEST(a_test_run_loads_in_the_same_steps_every_time_and_ends_cleanly_with_pieces_waiting) {
    CHECK_CHILD_PASSED(ends_with_pieces_waiting);
}
