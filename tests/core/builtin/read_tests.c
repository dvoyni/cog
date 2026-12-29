// Loaders' reads through cog.h: loaders given their file and its traits, missing, failed and invalid files failing the
// id, fs_api->resource_read's reads and their callbacks, reads closed by an unload, core_api->resources_wait's waits for
// ids whose files are still read, the built-in "*" loader's CPU data, and reloads reading again. Files come from a game file system mounted alone at the root. Frames' background steps and
// reloads come through core's private header, as the main loop and device loss give them.

// threads.h's nanosleep and sysconf, which glibc declares under -std=c23 only when asked, before the first header.
#define _DEFAULT_SOURCE

#include "test.h"

#include "cog.h"
#include "core/threads.h"
#include "core/builtin/resources.h"
#include "fs_calls.h"
#include "platform_calls.h"

#include <stdio.h>
#include <string.h>

// ---- a game file system, as a game would write one

typedef struct game_file {
    const char *path;
    const char *text;
} game_file;

constexpr int held_capacity = 8;
constexpr int read_capacity = 32;

static struct {
    cog_mutex lock;
    const game_file *files;
    int file_count;
    const char *failing; // a path it answers COG_FS_ERROR
    bool later;          // holds its reads for answer_held instead of answering inside the call
    struct {
        cog_fs_request request;
        char path[64];
    } held[held_capacity];
    int held_count;
    char read[read_capacity][64]; // every path it was asked to read, in order
    int read_count;
    int releases;
} game;

static cog_fs game_fs;

static void answer(cog_fs_request request, const char *path) {
    cog_fs_result result = COG_FS_NOT_FOUND;
    cog_bytes data = {};
    if (game.failing && strcmp(game.failing, path) == 0) result = COG_FS_ERROR;
    for (int i = 0; i < game.file_count && result == COG_FS_NOT_FOUND; i++) {
        if (strcmp(game.files[i].path, path) != 0) continue;
        result = COG_FS_OK;
        data = (cog_bytes){game.files[i].text, strlen(game.files[i].text)};
    }
    fs_api->complete_read(request, result, data);
}

static void game_read(void *, cog_fs_request request, const char *path) {
    core_api->mutex_lock(&game.lock);
    if (game.read_count < read_capacity) snprintf(game.read[game.read_count++], sizeof game.read[0], "%s", path);
    bool hold = game.later && game.held_count < held_capacity;
    if (hold) {
        game.held[game.held_count].request = request;
        snprintf(game.held[game.held_count++].path, sizeof game.held[0].path, "%s", path);
    }
    core_api->mutex_unlock(&game.lock);
    if (!hold) answer(request, path);
}

static void game_stat(void *, cog_fs_request request, const char *) {
    fs_api->complete_stat(request, COG_FS_NOT_FOUND, (cog_fs_entry){});
}

static void game_list(void *, cog_fs_request request, const char *) {
    fs_api->complete_list(request, COG_FS_NOT_FOUND, nullptr, 0);
}

static void game_release(void *, cog_fs_request) {
    core_api->mutex_lock(&game.lock);
    game.releases++;
    core_api->mutex_unlock(&game.lock);
}

static const cog_fs_reader game_reader = {game_read, game_stat, game_list, game_release, nullptr};

// Mounts a new game file system holding files alone at the root, the last test's destroyed and the default unmounted.
static void begin(const game_file *files, int count) {
    fs_api->unmount(fs_api->get_default());
    fs_api->destroy(game_fs);
    core_api->mutex_lock(&game.lock);
    game.files = files;
    game.file_count = count;
    game.failing = nullptr;
    game.later = false;
    game.held_count = game.read_count = game.releases = 0;
    core_api->mutex_unlock(&game.lock);
    game_fs = fs_api->create(&game_reader, nullptr);
    fs_api->mount_read_only(game_fs, "", 0);
}

#define BEGIN(files) begin((files), sizeof(files) / sizeof *(files))

// How many reads of path the file system was asked for.
static int reads_of(const char *path) {
    int n = 0;
    core_api->mutex_lock(&game.lock);
    for (int i = 0; i < game.read_count; i++) n += strcmp(game.read[i], path) == 0;
    core_api->mutex_unlock(&game.lock);
    return n;
}

static int held_count(void) {
    core_api->mutex_lock(&game.lock);
    int n = game.held_count;
    core_api->mutex_unlock(&game.lock);
    return n;
}

// Answers the oldest read held, if any, and gives its path, or "" for none.
static const char *answer_first(void) {
    static char path[64];
    core_api->mutex_lock(&game.lock);
    bool any = game.held_count > 0;
    cog_fs_request request = game.held[0].request;
    snprintf(path, sizeof path, "%s", any ? game.held[0].path : "");
    if (any) memmove(&game.held[0], &game.held[1], (size_t)--game.held_count * sizeof game.held[0]);
    core_api->mutex_unlock(&game.lock);
    if (any) answer(request, path);
    return path;
}

// ---- frames

static bool has_held(const void *count) {
    return held_count() >= *(const int *)count;
}

// Runs frames until the file system holds count reads, however long that takes.
static void until_held(int count) {
    run_until(has_held, &count);
}

static bool bytes_are(cog_bytes bytes, const char *text) {
    return bytes.size == strlen(text) && memcmp(bytes.ptr, text, bytes.size) == 0;
}

// ---- loaders that note their calls

static struct {
    cog_mutex lock;
    int calls, callbacks;
    char file[64];      // the file the loader was given
    char traits[64];    // and its traits
    bool had_traits;    // whose ptr was not NULL
    bool had_file;      // its bytes were not empty
    bool reload;
    char errors[2][128]; // the last errors a loader found after its calls, in turn
    cog_file_state state; // the last callback's
    char data[64];        // and its bytes
} noted;

static void forget(void) {
    core_api->mutex_lock(&noted.lock);
    noted.calls = noted.callbacks = 0;
    noted.file[0] = noted.errors[0][0] = noted.errors[1][0] = noted.data[0] = '\0';
    noted.had_file = noted.reload = false;
    core_api->mutex_unlock(&noted.lock);
}

static int calls(void) {
    core_api->mutex_lock(&noted.lock);
    int n = noted.calls;
    core_api->mutex_unlock(&noted.lock);
    return n;
}

static int callbacks(void) {
    core_api->mutex_lock(&noted.lock);
    int n = noted.callbacks;
    core_api->mutex_unlock(&noted.lock);
    return n;
}

static void note_call(cog_bytes file, bool reload) {
    core_api->mutex_lock(&noted.lock);
    noted.calls++;
    snprintf(noted.file, sizeof noted.file, "%.*s", (int)file.size, (const char *)file.ptr);
    noted.had_file |= file.ptr || file.size;
    noted.reload |= reload;
    core_api->mutex_unlock(&noted.lock);
}

static void note_callback(cog_file_state state, cog_bytes data) {
    core_api->mutex_lock(&noted.lock);
    noted.callbacks++;
    noted.state = state;
    snprintf(noted.data, sizeof noted.data, "%.*s", (int)data.size, (const char *)data.ptr);
    core_api->mutex_unlock(&noted.lock);
}

static void note_error(int turn) {
    core_api->mutex_lock(&noted.lock);
    snprintf(noted.errors[turn], sizeof noted.errors[turn], "%s", core_api->get_last_error());
    core_api->mutex_unlock(&noted.lock);
}

// Notes its call, then makes the file's bytes the id's CPU data.
static void note_and_create(void *, cog_resource res, const char *, cog_bytes file, cog_bytes, bool reload) {
    note_call(file, reload);
    core_api->data_create(res, file);
}

// ---- loaders given their file

TEST(a_read_file_loader_is_called_once_with_its_files_bytes_and_one_without_read_file_gets_none_and_reads_nothing) {
    static const game_file files[] = {{"levels/1.json", "{\"level\": 1}"}, {"gen/noise_256", "never read"}};
    BEGIN(files);
    forget();
    core_api->loader_register("levels/*.json", COG_LOADER_READ_FILE, note_and_create, nullptr);
    load("levels/1.json");
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("levels/1.json"));
    CHECK_EQ_INT(1, calls());
    CHECK_EQ_STR("{\"level\": 1}", noted.file);
    CHECK_EQ_INT(1, reads_of("levels/1.json"));
    CHECK_EQ_INT(0, reads_of("levels/1.json.traits"));
    CHECK(bytes_are(core_api->data_get("levels/1.json"), "{\"level\": 1}"));
    unload("levels/1.json");
    forget_loader("levels/*.json");

    forget();
    core_api->loader_register("gen/noise_*", 0, note_and_create, nullptr);
    load("gen/noise_256");
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("gen/noise_256"));
    CHECK_EQ_INT(1, calls());
    CHECK(!noted.had_file);
    CHECK_EQ_INT(0, reads_of("gen/noise_256"));
    unload("gen/noise_256");
    forget_loader("gen/noise_*");
}

TEST(a_missing_file_a_failed_read_and_an_id_with_dotdot_fail_the_id_logged_without_calling_its_loader) {
    static const game_file files[] = {{"miss/bad", "unread"}};
    BEGIN(files);
    game.failing = "miss/bad";
    forget();
    core_api->loader_register("miss/*", COG_LOADER_READ_FILE, note_and_create, nullptr);
    hear("\"miss/");
    static const char *const ids[] = {"miss/none", "miss/bad", "miss/../x"};
    core_api->resources_load(ids, 3);
    for (int i = 0; i < 3; i++) CHECK_EQ_INT(COG_RESOURCE_FAILED, settle(ids[i]));
    CHECK_EQ_INT(4, errors_heard(4));
    CHECK(heard_one("\"miss/none\": file not found"));
    CHECK(heard_one("\"miss/bad\": a file system failed to read it"));
    CHECK(heard_one("\"miss/bad\": file could not be read"));
    CHECK(heard_one("\"miss/../x\": not a path to read: paths may not contain \"..\""));
    CHECK_EQ_INT(0, calls());
    CHECK_EQ_INT(0, reads_of("miss/../x"));
    core_api->resources_unload(ids, 3);
    forget_loader("miss/*");
}

// ---- fs_api->resource_read

static void second_read(void *, cog_resource res, cog_file_state state, cog_bytes data) {
    note_callback(state, data);
    // The callback decides: a missing file gets a default.
    core_api->data_create(res, state == COG_FILE_READY ? data : (cog_bytes){"default", 7});
}

static void first_read(void *, cog_resource res, cog_file_state state, cog_bytes data) {
    note_callback(state, data);
    fs_api->resource_read(res, "chain/missing", second_read, nullptr);
}

static void read_on(void *, cog_resource res, const char *, cog_bytes file, cog_bytes, bool reload) {
    note_call(file, reload);
    fs_api->resource_read(res, "chain/more", first_read, nullptr);
}

TEST(reads_from_the_loader_and_from_a_callback_keep_the_id_pending_until_both_callbacks_have_returned) {
    static const game_file files[] = {{"chain/a", "a"}, {"chain/more", "more"}};
    BEGIN(files);
    game.later = true;
    forget();
    core_api->loader_register("chain/*", COG_LOADER_READ_FILE, read_on, nullptr);
    load("chain/a");
    until_held(1);
    CHECK_EQ_STR("chain/a", answer_first());
    until_held(1);
    CHECK_EQ_INT(1, calls());
    CHECK_EQ_INT(COG_RESOURCE_PENDING, core_api->get_resource_state("chain/a"));
    CHECK_EQ_STR("chain/more", answer_first());
    until_held(1);
    CHECK_EQ_INT(1, callbacks());
    CHECK_EQ_INT(COG_FILE_READY, noted.state);
    CHECK_EQ_STR("more", noted.data);
    CHECK_EQ_INT(COG_RESOURCE_PENDING, core_api->get_resource_state("chain/a"));
    CHECK_EQ_STR("chain/missing", answer_first());
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("chain/a"));
    CHECK_EQ_INT(2, callbacks());
    CHECK_EQ_INT(COG_FILE_NOT_FOUND, noted.state);
    CHECK(bytes_are(core_api->data_get("chain/a"), "default"));
    unload("chain/a");
    forget_loader("chain/*");
}

static void get_in_callback(void *, cog_resource res, cog_file_state state, cog_bytes data) {
    note_callback(state, data);
    core_api->data_get("depgen/x");
    core_api->data_create(res, data);
}

static void read_then_get(void *, cog_resource res, const char *, cog_bytes file, cog_bytes, bool reload) {
    note_call(file, reload);
    fs_api->resource_read(res, "deps/extra", get_in_callback, nullptr);
}

TEST(a_get_made_in_a_reads_callback_is_a_dependency_of_the_id_released_when_it_is_unloaded) {
    static const game_file files[] = {{"deps/a", "a"}, {"deps/extra", "extra"}};
    BEGIN(files);
    forget();
    core_api->loader_register("deps/*", COG_LOADER_READ_FILE, read_then_get, nullptr);
    core_api->loader_register("depgen/*", 0, note_and_create, nullptr);
    load("deps/a");
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("deps/a"));
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("depgen/x"));
    CHECK(bytes_are(core_api->data_get("deps/a"), "extra"));
    unload("deps/a");
    CHECK_EQ_INT(COG_RESOURCE_FAILED, core_api->get_resource_state("depgen/x"));
    forget_loader("deps/*");
    forget_loader("depgen/*");
}

static cog_resource other_handle;

// Reads with another id's handle, then with a path holding "..", then with handle 0, noting the errors in turn, then
// creates its own.
static void misread(void *, cog_resource res, const char *, cog_bytes file, cog_bytes, bool reload) {
    note_call(file, reload);
    fs_api->resource_read(other_handle, "misuse/file", first_read, nullptr);
    note_error(0);
    fs_api->resource_read(res, "../file", first_read, nullptr);
    fs_api->resource_read((cog_resource){}, "misuse/file", first_read, nullptr);
    note_error(1);
    core_api->data_create(res, file);
}

TEST(cog_resource_read_outside_its_ids_loader_or_with_dotdot_does_nothing_and_sets_the_last_error_and_0_is_ignored) {
    static const game_file files[] = {{"misuse/a", "a"}, {"misuse/file", "file"}};
    BEGIN(files);
    forget();
    other_handle = core_api->resource_id("misuse/other");
    EXPECT_ERROR("fs_api->resource_read: \"misuse/other\" reads files only from its id's loader, its callbacks or its pieces");
    EXPECT_ERROR("fs_api->resource_read: \"../file\": paths may not contain \"..\"");
    fs_api->resource_read(other_handle, "misuse/file", first_read, nullptr);
    CHECK(strstr(core_api->get_last_error(), "fs_api->resource_read: \"misuse/other\" reads files only") != nullptr);
    core_api->loader_register("misuse/*", COG_LOADER_READ_FILE, misread, nullptr);
    load("misuse/a");
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("misuse/a"));
    CHECK_EQ_STR("fs_api->resource_read: \"misuse/other\" reads files only from its id's loader, its callbacks or its pieces",
                 noted.errors[0]);
    // Handle 0 left the last error as the ".." path set it.
    CHECK_EQ_STR("fs_api->resource_read: \"../file\": paths may not contain \"..\"", noted.errors[1]);
    CHECK_EQ_INT(0, callbacks());
    CHECK_EQ_INT(0, reads_of("misuse/file"));
    unload("misuse/a");
    forget_loader("misuse/*");
}

// ---- unloading while reads are pending

static bool has_released(const void *count) {
    core_api->mutex_lock(&game.lock);
    bool released = game.releases >= *(const int *)count;
    core_api->mutex_unlock(&game.lock);
    return released;
}

TEST(unloading_an_id_while_its_file_is_pending_closes_the_read_and_its_loader_is_never_called) {
    static const game_file files[] = {{"pend/a", "a"}};
    BEGIN(files);
    game.later = true;
    forget();
    core_api->loader_register("pend/*", COG_LOADER_READ_FILE, note_and_create, nullptr);
    load("pend/a");
    until_held(1);
    unload("pend/a");
    answer_first();
    // Closed, so the file space releases what it was given.
    run_until(has_released, &(int){1});
    CHECK_EQ_INT(0, calls());
    CHECK_EQ_INT(COG_RESOURCE_FAILED, core_api->get_resource_state("pend/a"));
    forget_loader("pend/*");
}

static void read_more(void *, cog_resource res, const char *, cog_bytes file, cog_bytes, bool reload) {
    note_call(file, reload);
    fs_api->resource_read(res, "pendread/more", second_read, nullptr);
}

TEST(unloading_an_id_while_a_read_is_pending_closes_it_and_its_callback_is_never_called) {
    static const game_file files[] = {{"pendread/a", "a"}, {"pendread/more", "more"}};
    BEGIN(files);
    game.later = true;
    forget();
    core_api->loader_register("pendread/*", COG_LOADER_READ_FILE, read_more, nullptr);
    load("pendread/a");
    until_held(1);
    answer_first();
    until_held(1);
    CHECK_EQ_INT(1, calls());
    unload("pendread/a");
    CHECK_EQ_STR("pendread/more", answer_first());
    // The loader's own file is kept until the read it began has ended.
    run_until(has_released, &(int){2});
    CHECK_EQ_INT(0, callbacks());
    CHECK_EQ_INT(COG_RESOURCE_FAILED, core_api->get_resource_state("pendread/a"));
    forget_loader("pendread/*");
}

// ---- waits for other resources

// The ids each waiting loader waits for, and which had failed when its callback was last called.
static const char *const waited[] = {"wait/made", "wait/none"};
static _Atomic bool had_failed[2];
static _Atomic int waits_ended;

static void note_wait(const bool *failed, uint32_t count) {
    for (uint32_t i = 0; i < count && i < 2; i++) had_failed[i] = failed[i];
    waits_ended++;
}

static bool has_ended_waits(const void *count) {
    return waits_ended >= *(const int *)count;
}

static void create_after_wait(void *, cog_resource res, const bool *failed, uint32_t count) {
    note_wait(failed, count);
    core_api->data_create(res, (cog_bytes){"waited", 6});
}

static void wait_again(void *payload, cog_resource res, const bool *failed, uint32_t count) {
    note_wait(failed, count);
    core_api->resources_wait(res, waited, 1, create_after_wait, payload);
}

static void wait_for_both(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    core_api->resources_wait(res, waited, 2, wait_again, nullptr);
}

TEST(a_wait_is_called_once_every_id_is_made_or_failed_told_which_and_its_ids_are_dependencies) {
    static const game_file files[] = {{"wait/made", "made"}};
    BEGIN(files);
    game.later = true;
    waits_ended = 0;
    EXPECT_ERROR("\"wait/none\": file not found");
    core_api->loader_register("wait/a", 0, wait_for_both, nullptr);
    load("wait/a");
    until_held(2);
    CHECK_EQ_STR("wait/made", answer_first());
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("wait/made"));
    cog_job_run_background(nullptr);
    CHECK_EQ_INT(0, waits_ended);
    CHECK_EQ_INT(COG_RESOURCE_PENDING, core_api->get_resource_state("wait/a"));
    CHECK_EQ_STR("wait/none", answer_first());
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("wait/a"));
    // The first callback, and the one it waited again with.
    CHECK_EQ_INT(2, waits_ended);
    CHECK(!had_failed[0]);
    CHECK(had_failed[1]);
    unload("wait/a");
    CHECK_EQ_INT(COG_RESOURCE_FAILED, core_api->get_resource_state("wait/made"));
    forget_loader("wait/a");
}

static bool may_end_wait;

static void wait_until_told(void *, cog_resource res, const bool *failed, uint32_t count) {
    note_wait(failed, count);
    if (may_end_wait) core_api->data_create(res, (cog_bytes){"waited", 6});
    else core_api->resources_wait(res, waited, 1, wait_until_told, nullptr);
}

static void begin_wait_until_told(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    core_api->resources_wait(res, waited, 1, wait_until_told, nullptr);
}

TEST(a_wait_begun_again_for_what_is_made_already_looks_once_a_round) {
    static const game_file files[] = {{"wait/made", "made"}};
    BEGIN(files);
    waits_ended = 0;
    may_end_wait = false;
    core_api->loader_register("wait/a", 0, begin_wait_until_told, nullptr);
    load("wait/made");
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("wait/made"));
    cog_job_keep_background_on_main(true);
    load("wait/a");
    cog_job_run_background(nullptr);
    CHECK_EQ_INT(1, waits_ended);
    cog_job_run_background(nullptr);
    CHECK_EQ_INT(2, waits_ended);
    may_end_wait = true;
    cog_job_run_background(nullptr);
    CHECK_EQ_INT(3, waits_ended);
    cog_job_keep_background_on_main(false);
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("wait/a"));
    unload("wait/a");
    unload("wait/made");
    forget_loader("wait/a");
}

static void wait_for_one(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    core_api->resources_wait(res, waited, 1, create_after_wait, nullptr);
}

TEST(unloading_an_id_while_it_waits_drops_the_wait_and_loading_it_again_waits_anew) {
    static const game_file files[] = {{"wait/made", "made"}};
    BEGIN(files);
    game.later = true;
    waits_ended = 0;
    core_api->loader_register("wait/a", 0, wait_for_one, nullptr);
    load("wait/a");
    until_held(1);
    unload("wait/a");
    CHECK_EQ_INT(COG_RESOURCE_FAILED, core_api->get_resource_state("wait/made"));
    load("wait/a");
    until_held(2);
    answer_first();
    answer_first();
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("wait/a"));
    CHECK_EQ_INT(1, waits_ended);
    unload("wait/a");
    forget_loader("wait/a");
}

static void fail_if_waited_failed(void *, cog_resource res, const bool *failed, uint32_t count) {
    if (failed[0]) core_api->resource_fail(res, "what it waited for failed");
    note_wait(failed, count);
}

// Waits for its payload, an id.
static void wait_for_payload(void *payload, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    const char *id = payload;
    core_api->resources_wait(res, &id, 1, fail_if_waited_failed, nullptr);
}

TEST(two_ids_waiting_for_each_other_and_one_for_its_own_sub_id_fail_with_the_cycle_logged) {
    static const int both = 2, one = 1;
    core_api->loader_register("ring/a", 0, wait_for_payload, "ring/b");
    core_api->loader_register("ring/b", 0, wait_for_payload, "ring/a");
    core_api->loader_register("ring/self", 0, wait_for_payload, "ring/self#part");
    waits_ended = 0;
    hear("\"ring/");
    load("ring/a");
    CHECK_EQ_INT(COG_RESOURCE_FAILED, settle("ring/a"));
    run_until(has_ended_waits, &both);
    CHECK_EQ_INT(COG_RESOURCE_FAILED, core_api->get_resource_state("ring/b"));
    CHECK_EQ_INT(2, errors_heard(2));
    CHECK(heard_one("\"ring/b\": depending on \"ring/a\" would close a cycle: \"ring/b\" -> \"ring/a\" -> \"ring/b\""));
    CHECK(heard_one("\"ring/a\": what it waited for failed"));
    unload("ring/a");

    waits_ended = 0;
    hear("\"ring/");
    load("ring/self");
    CHECK_EQ_INT(COG_RESOURCE_FAILED, settle("ring/self"));
    run_until(has_ended_waits, &one);
    CHECK_EQ_INT(1, errors_heard(1));
    CHECK(heard_one("would close a cycle: \"ring/self\" -> \"ring/self\""));
    unload("ring/self");
    forget_loader("ring/a");
    forget_loader("ring/b");
    forget_loader("ring/self");
}

TEST(a_wait_outside_its_ids_loader_or_for_a_null_id_does_nothing_and_sets_the_last_error) {
    static const char *const with_null[] = {"wait/made", nullptr};
    cog_resource res = core_api->resource_id("wait/a");
    EXPECT_ERROR("core_api->resources_wait: \"wait/a\" waits for resources only from its id's loader, its callbacks or its pieces");
    EXPECT_ERROR("core_api->resources_wait: ids[1] is NULL");
    core_api->resources_wait(res, waited, 1, create_after_wait, nullptr);
    CHECK(strstr(core_api->get_last_error(), "waits for resources only from") != nullptr);
    core_api->resources_wait(res, with_null, 2, create_after_wait, nullptr);
    CHECK(strstr(core_api->get_last_error(), "ids[1] is NULL") != nullptr);
    CHECK_EQ_INT(COG_RESOURCE_FAILED, core_api->get_resource_state("wait/made"));
}

// ---- the built-in "*" loader

TEST(with_only_the_built_in_loaders_cog_data_get_gives_empty_bytes_at_once_then_the_files_and_empty_after_an_unload) {
    static const game_file files[] = {{"config.txt", "volume=7"}};
    BEGIN(files);
    cog_bytes at_once = core_api->data_get("config.txt");
    CHECK_EQ_UINT(0, at_once.size);
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("config.txt"));
    CHECK(bytes_are(core_api->data_get("config.txt"), "volume=7"));
    CHECK_EQ_INT(1, reads_of("config.txt"));
    unload("config.txt");
    CHECK_EQ_INT(COG_RESOURCE_FAILED, core_api->get_resource_state("config.txt"));
    // The get loads it again, giving empty bytes until it is ready.
    CHECK_EQ_UINT(0, core_api->data_get("config.txt").size);
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("config.txt"));
    unload("config.txt");
}

static void drop_object(void *) {}

// Checks that id, loaded and got as a resource that is no CPU data, says problem.
static void check_got_as_another(const char *id, const char *problem) {
    static const cog_resource_type hat_type = {"hat", drop_object};
    char expected[256];
    snprintf(expected, sizeof expected, "hat_get: %s: no loader is registered for %s", id, problem);
    load(id);
    CHECK_EQ_INT(COG_RESOURCE_READY, settle(id));
    CHECK_EQ_UINT(0, core_api->resource_get(id, &hat_type, "hat_get", nullptr).id);
    CHECK_EQ_STR(expected, core_api->get_last_error());
    unload(id);
}

TEST(a_file_that_fell_to_the_built_in_star_loader_got_as_another_resource_says_no_loader_is_registered_for_it) {
    static const game_file files[] = {{"red.hat", ""}, {"hats.old/red", ""}, {"hero.glb", ""}, {"hero.gltf", ""},
                                      {"gold.material.json", ""}, {"hills.terrain.json", ""}};
    BEGIN(files);
    EXPECT_ERROR("hat_get: red.hat: ");
    EXPECT_ERROR("hat_get: hats.old/red: ");
    EXPECT_ERROR("hat_get: hero.glb: ");
    EXPECT_ERROR("hat_get: hero.gltf: ");
    EXPECT_ERROR("hat_get: gold.material.json: ");
    EXPECT_ERROR("hat_get: hills.terrain.json: ");
    check_got_as_another("red.hat", "*.hat, so it was loaded as plain data");
    check_got_as_another("hats.old/red", "it, so it was loaded as plain data");
    check_got_as_another("hero.glb", "*.glb, so it was loaded as plain data: call cog_plugin_register_builtins_3d");
    check_got_as_another("hero.gltf", "*.gltf, so it was loaded as plain data: call cog_plugin_register_builtins_3d");
    check_got_as_another("gold.material.json",
                         "*.material.json, so it was loaded as plain data: call cog_plugin_register_builtins_3d");
    check_got_as_another("hills.terrain.json",
                         "*.terrain.json, so it was loaded as plain data: call cog_terrain_builtin_register");
}

TEST(a_games_own_star_loader_replaces_the_built_in_one_and_a_more_specific_pattern_wins_over_either) {
    static const game_file files[] = {{"star/a.txt", "a"}, {"special/b.txt", "b"}};
    BEGIN(files);
    core_api->loader_register("special/*", 0, note_and_create, nullptr);
    forget();
    load("special/b.txt");
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("special/b.txt"));
    CHECK_EQ_INT(1, calls());
    CHECK_EQ_INT(0, reads_of("special/b.txt"));
    unload("special/b.txt");

    core_api->loader_register("*", COG_LOADER_READ_FILE, note_and_create, nullptr);
    forget();
    load("star/a.txt");
    load("special/b.txt");
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("star/a.txt"));
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("special/b.txt"));
    CHECK_EQ_INT(2, calls());
    CHECK_EQ_INT(0, reads_of("special/b.txt"));
    CHECK(bytes_are(core_api->data_get("star/a.txt"), "a"));
    unload("star/a.txt");
    unload("special/b.txt");
    forget_loader("special/*");
    restore_builtin_loader();
}

// ---- loaders given their file's traits too

static void note_traits(void *, cog_resource res, const char *, cog_bytes file, cog_bytes traits, bool reload) {
    note_call(file, reload);
    core_api->mutex_lock(&noted.lock);
    snprintf(noted.traits, sizeof noted.traits, "%.*s", (int)traits.size, (const char *)traits.ptr);
    noted.had_traits = traits.ptr;
    core_api->mutex_unlock(&noted.lock);
    core_api->data_create(res, file);
}

static bool has_two_calls(const void *) {
    return calls() >= 2;
}

TEST(a_loader_that_reads_traits_gets_them_beside_its_file_both_asked_for_at_once_and_again_by_a_reload) {
    static const game_file files[] = {{"traits/a", "a"}, {"traits/a.traits", "{}"}};
    BEGIN(files);
    game.later = true;
    forget();
    core_api->loader_register("traits/*", COG_LOADER_READ_FILE | COG_LOADER_READ_TRAITS, note_traits, nullptr);
    load("traits/a");
    until_held(2);
    CHECK_EQ_STR("traits/a", answer_first());
    core_api->mutex_lock(&game.lock);
    game.later = false;
    core_api->mutex_unlock(&game.lock);
    cog_job_run_background(nullptr);
    CHECK_EQ_INT(0, calls());
    CHECK_EQ_STR("traits/a.traits", answer_first());
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("traits/a"));
    CHECK_EQ_STR("a", noted.file);
    CHECK_EQ_STR("{}", noted.traits);
    core_api->resource_reload("traits/a");
    run_until(has_two_calls, nullptr);
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("traits/a"));
    CHECK_EQ_INT(2, reads_of("traits/a.traits"));
    unload("traits/a");
    forget_loader("traits/*");
}

TEST(traits_not_there_are_none_silently_empty_ones_are_not_none_and_ones_not_read_fail_the_id) {
    static const game_file files[] = {
        {"traits/none", "a"}, {"traits/empty", "a"}, {"traits/empty.traits", ""}, {"traits/bad", "a"}};
    BEGIN(files);
    game.failing = "traits/bad.traits";
    core_api->loader_register("traits/*", COG_LOADER_READ_FILE | COG_LOADER_READ_TRAITS, note_traits, nullptr);
    hear("\"traits/");
    static const struct {
        const char *id;
        bool has_traits;
    } loads[] = {{"traits/none", false}, {"traits/empty", true}};
    for (int i = 0; i < 2; i++) {
        forget();
        load(loads[i].id);
        CHECK_EQ_INT(COG_RESOURCE_READY, settle(loads[i].id));
        CHECK_EQ_INT(loads[i].has_traits, noted.had_traits);
        unload(loads[i].id);
    }
    CHECK_EQ_INT(0, heard.count);
    forget();
    load("traits/bad");
    CHECK_EQ_INT(COG_RESOURCE_FAILED, settle("traits/bad"));
    CHECK_EQ_INT(2, errors_heard(2));
    CHECK(heard_one("\"traits/bad.traits\": a file system failed to read it"));
    CHECK(heard_one("\"traits/bad\": its traits, \"traits/bad.traits\", could not be read"));
    CHECK_EQ_INT(0, calls());
    unload("traits/bad");
    forget_loader("traits/*");
}

// ---- reloads

static void reload_read(void *, cog_resource res, cog_file_state state, cog_bytes data) {
    note_callback(state, data);
    core_api->data_create(res, data);
}

static void read_extra(void *, cog_resource res, const char *, cog_bytes file, cog_bytes, bool reload) {
    note_call(file, reload);
    fs_api->resource_read(res, "re/extra", reload_read, nullptr);
}

static bool second_callback(const void *) {
    return callbacks() >= 2;
}

TEST(a_reload_of_an_id_with_read_file_reads_its_file_again_and_its_loaders_reads_run_again) {
    static const game_file files[] = {{"re/a", "a"}, {"re/extra", "extra"}};
    BEGIN(files);
    forget();
    core_api->loader_register("re/*", COG_LOADER_READ_FILE, read_extra, nullptr);
    load("re/a");
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("re/a"));
    CHECK_EQ_INT(1, reads_of("re/a"));
    CHECK_EQ_INT(1, reads_of("re/extra"));
    core_api->resource_reload("re/a");
    run_until(second_callback, nullptr);
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("re/a"));
    CHECK_EQ_INT(2, calls());
    CHECK(noted.reload);
    CHECK_EQ_STR("a", noted.file);
    CHECK_EQ_INT(2, reads_of("re/a"));
    CHECK_EQ_INT(2, reads_of("re/extra"));
    CHECK(bytes_are(core_api->data_get("re/a"), "extra"));
    unload("re/a");
    forget_loader("re/*");
}

// ---- core reaching files and platform through the registry

// A loader's file, its read's and the id's path checked, all through the counting files.
TEST_CHILD(loads_through_counting_files) {
    test_compose_counting_fs();
    static const game_file files[] = {{"re/a", "a"}, {"re/extra", "extra"}};
    BEGIN(files);
    core_api->loader_register("re/*", COG_LOADER_READ_FILE, read_extra, nullptr);
    load("re/a");
    CHECK_EQ_INT(COG_RESOURCE_READY, settle("re/a"));
    CHECK_EQ_INT(1, TEST_FS_CALLS(get_path_problem));
    CHECK_EQ_INT(1, TEST_FS_CALLS(check_path));
    CHECK_EQ_INT(2, TEST_FS_CALLS(read));
    CHECK_EQ_INT(2, TEST_FS_CALLS(get_data));
    CHECK_EQ_INT(2, TEST_FS_CALLS(close));
}

TEST(files_wrapped_after_the_builtins_see_cores_reads_and_path_checks_reach_them) {
    struct test_child child;
    SPAWN(loads_through_counting_files, &child);
    CHECK_EQ_STR("", child.output);
    CHECK_EQ_INT(0, child.exit_code);
}

TEST_CHILD(logs_through_a_counting_platform) {
    test_compose_counting_platform();
    CHECK_EQ_INT(0, TEST_PLATFORM_CALLS(log_write));
    core_api->log(COG_LOG_INFO, "logged through platform");
    CHECK_EQ_INT(1, TEST_PLATFORM_CALLS(log_write));
}

TEST(a_platform_wrapped_after_the_builtins_sees_cores_log_lines_reach_it) {
    struct test_child child;
    SPAWN(logs_through_a_counting_platform, &child);
    CHECK_EQ_STR("INFO: logged through platform\n", child.output);
    CHECK_EQ_INT(0, child.exit_code);
}
