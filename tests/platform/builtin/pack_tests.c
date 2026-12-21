// Packs: the format's reader through platform's private header; memory packs, and pack file systems loading on first
// use over a game file system, through cog.h.

#include "test.h"

#include "cog.h"
#include "core/builtin/core.h"
#include "platform/builtin/platform.h"

#include <stdio.h>
#include <string.h>

// ---- writing packs, as cogtool would, unaligned

typedef struct item {
    const char *path;
    const char *data;
} item;

static uint8_t *put_u32(uint8_t *at, uint32_t value) {
    at[0] = (uint8_t)value;
    at[1] = (uint8_t)(value >> 8);
    at[2] = (uint8_t)(value >> 16);
    at[3] = (uint8_t)(value >> 24);
    return at + 4;
}

// Writes a pack of items into out, in their order, and gives its size.
static size_t write_pack(uint8_t *out, const item *items, uint32_t count) {
    size_t table = 4;
    for (uint32_t i = 0; i < count; i++) table += 12 + strlen(items[i].path);
    uint8_t *at = put_u32(out, count);
    uint32_t offset = (uint32_t)table;
    for (uint32_t i = 0; i < count; i++) {
        size_t length = strlen(items[i].path);
        at = put_u32(at, (uint32_t)length);
        memcpy(at, items[i].path, length);
        at = put_u32(put_u32(at + length, offset), (uint32_t)strlen(items[i].data));
        offset += (uint32_t)strlen(items[i].data);
    }
    for (uint32_t i = 0; i < count; i++) {
        memcpy(out + table, items[i].data, strlen(items[i].data));
        table += strlen(items[i].data);
    }
    return table;
}

#define WRITE_PACK(out, items) write_pack((out), (items), sizeof(items) / sizeof *(items))

// Nested paths, out of order.
static const item nested[] = {
    {"levels/2.txt", "two!"},
    {"a.txt", "alpha"},
    {"levels/1.txt", "one"},
    {"levels/boss/3.txt", "three"},
    {"levels/boss/4.txt", "four"},
    {"levels.txt", "list of levels"},
};

static bool bytes_are(cog_bytes data, const char *expected) {
    return data.size == strlen(expected) && memcmp(data.ptr, expected, data.size) == 0;
}

// ---- the reader

TEST(pack_read_gives_files_sorted_by_path_pointing_into_the_pack) {
    static uint8_t bytes[512];
    size_t size = WRITE_PACK(bytes, nested);
    cog_pack_toc toc;
    char reason[cog_pack_reason_size];
    CHECK(cog_pack_read((cog_bytes){bytes, size}, &toc, reason));
    CHECK_EQ_UINT(6, toc.count);
    const char *sorted[] = {"a.txt", "levels.txt", "levels/1.txt", "levels/2.txt", "levels/boss/3.txt",
                            "levels/boss/4.txt"};
    for (uint32_t i = 0; i < toc.count; i++) {
        CHECK_EQ_UINT(strlen(sorted[i]), toc.files[i].path_length);
        CHECK(memcmp(sorted[i], toc.files[i].path, toc.files[i].path_length) == 0);
        CHECK((const uint8_t *)toc.files[i].path > bytes && (const uint8_t *)toc.files[i].path < bytes + size);
        CHECK((const uint8_t *)toc.files[i].data.ptr >= bytes &&
              (const uint8_t *)toc.files[i].data.ptr + toc.files[i].data.size <= bytes + size);
    }
    CHECK(bytes_are(toc.files[1].data, "list of levels"));
    core_api->free(toc.files);
}

TEST(pack_read_of_an_empty_pack_has_no_files) {
    uint8_t bytes[4] = {};
    cog_pack_toc toc;
    char reason[cog_pack_reason_size];
    CHECK(cog_pack_read((cog_bytes){bytes, 4}, &toc, reason));
    CHECK_EQ_UINT(0, toc.count);
    core_api->free(toc.files);
}

// Whether reading the pack fails with a reason that contains text.
static bool refused(const uint8_t *bytes, size_t size, const char *text) {
    cog_pack_toc toc = {.count = 99};
    char reason[cog_pack_reason_size] = "";
    bool ok = cog_pack_read((cog_bytes){bytes, size}, &toc, reason);
    if (!ok && strstr(reason, text) && toc.files == nullptr && toc.count == 0) return true;
    printf("    read %s, reason \"%s\", not \"%s\"\n", ok ? "succeeded" : "failed", reason, text);
    if (ok) core_api->free(toc.files);
    return false;
}

static bool path_refused(const char *path, const char *text) {
    static uint8_t bytes[256];
    item items[] = {{"fine.txt", "x"}, {path, "data"}};
    return refused(bytes, WRITE_PACK(bytes, items), text);
}

TEST(pack_read_refuses_truncated_packs) {
    static uint8_t bytes[512];
    size_t size = WRITE_PACK(bytes, nested);
    CHECK(refused(bytes, 3, "too short"));
    CHECK(refused(bytes, 0, "too short"));
    // A count bigger than the table could hold, and a table cut short in a path and in a file's numbers.
    put_u32(bytes, 1000);
    CHECK(refused(bytes, size, "cut off"));
    put_u32(bytes, 1);
    CHECK(refused(bytes, 4 + 4 + 12 + 2, "cut off at file 0"));
    CHECK(refused(bytes, 4 + 4 + 12 + 4 + 2, "cut off at file 0"));
}

TEST(pack_read_refuses_data_past_the_pack_end) {
    static uint8_t bytes[256];
    item items[] = {{"a.txt", "alpha"}};
    size_t size = WRITE_PACK(bytes, items);
    // Its data ends at the pack's end: one byte less cuts it.
    CHECK(refused(bytes, size - 1, "run past"));
    // An offset past the end, and a size that wraps 32 bits from its offset.
    size_t numbers = 4 + 4 + strlen("a.txt");
    put_u32(bytes + numbers, (uint32_t)size + 1);
    CHECK(refused(bytes, size, "run past"));
    put_u32(bytes + numbers, 10);
    put_u32(bytes + numbers + 4, UINT32_MAX);
    CHECK(refused(bytes, size, "run past"));
}

TEST(pack_read_refuses_paths_that_are_not_relative_and_clean) {
    CHECK(path_refused("../up.txt", "contains \"..\""));
    CHECK(path_refused("a/../b", "contains \"..\""));
    CHECK(path_refused("/abs.txt", "starts with \"/\""));
    CHECK(path_refused("", "is empty"));
    CHECK(path_refused("dir/", "ends with \"/\""));
    CHECK(path_refused("a//b", "empty component"));
}

TEST(pack_read_refuses_a_path_twice_or_a_file_that_is_a_directory_too) {
    CHECK(path_refused("fine.txt", "\"fine.txt\" appears twice"));
    // A file whose path, with "/", begins another's, past a name that sorts between them.
    static uint8_t bytes[256];
    item items[] = {{"a/b", "1"}, {"a", "2"}, {"a.txt", "3"}};
    CHECK(refused(bytes, WRITE_PACK(bytes, items), "\"a\" is a file and a directory"));
}

// ---- memory packs

// The packs of the running test, and begin, below, which every test that mounts calls first.
static cog_fs packs[2];
static void begin(void);

static const char *entries_text(cog_file f) {
    static char text[256];
    uint32_t count = 99;
    const cog_fs_entry *entries = platform_api->file_get_entries(f, &count);
    text[0] = '\0';
    for (uint32_t i = 0; i < count; i++) {
        size_t n = strlen(text);
        if (entries[i].is_directory)
            snprintf(text + n, sizeof text - n, "%s%s/", i ? " " : "", entries[i].name);
        else
            snprintf(text + n, sizeof text - n, "%s%s:%llu", i ? " " : "", entries[i].name,
                     (unsigned long long)entries[i].size);
    }
    return text;
}

// Whether a read of path is ready with the bytes at expected, the very pointer, holding text.
static bool reads_at(const char *path, const void *expected, const char *text) {
    cog_file f = platform_api->file_read(path);
    cog_bytes data = platform_api->file_get_data(f);
    bool ok = platform_api->file_poll(f) == COG_FILE_READY && data.ptr == expected && bytes_are(data, text);
    platform_api->file_close(f);
    return ok;
}

// What a stat of path answers: "missing", "dir", or the file's size.
static const char *stat_text(const char *path) {
    static char text[32];
    cog_file f = platform_api->file_stat(path);
    cog_file_state state = platform_api->file_poll(f);
    cog_fs_entry info = platform_api->file_get_info(f);
    if (state == COG_FILE_READY && info.is_directory) snprintf(text, sizeof text, "dir");
    else if (state == COG_FILE_READY) snprintf(text, sizeof text, "%llu", (unsigned long long)info.size);
    else if (state == COG_FILE_NOT_FOUND) snprintf(text, sizeof text, "missing");
    else snprintf(text, sizeof text, "state %d", state);
    platform_api->file_close(f);
    return text;
}

// What a list of path answers: its entries, "missing", or its state.
static const char *list_text(const char *path) {
    static char text[256];
    cog_file f = platform_api->file_list(path);
    cog_file_state state = platform_api->file_poll(f);
    if (state == COG_FILE_READY) snprintf(text, sizeof text, "%s", entries_text(f));
    else if (state == COG_FILE_NOT_FOUND) snprintf(text, sizeof text, "missing");
    else snprintf(text, sizeof text, "state %d", state);
    platform_api->file_close(f);
    return text;
}

// Where path's data sits in a pack written from items.
static const void *data_in(const uint8_t *bytes, size_t size, const char *path) {
    cog_pack_toc toc;
    char reason[cog_pack_reason_size];
    if (!cog_pack_read((cog_bytes){bytes, size}, &toc, reason)) return nullptr;
    const void *at = nullptr;
    for (uint32_t i = 0; i < toc.count; i++)
        if (toc.files[i].path_length == strlen(path) && memcmp(toc.files[i].path, path, strlen(path)) == 0)
            at = toc.files[i].data.ptr;
    core_api->free(toc.files);
    return at;
}

TEST(a_memory_pack_reads_pointers_into_the_pack_stats_and_lists_its_nested_paths) {
    static uint8_t bytes[512];
    size_t size = WRITE_PACK(bytes, nested);
    begin();
    cog_fs fs = packs[0] = platform_api->fs_create_memory((cog_bytes){bytes, size});
    CHECK(fs.id != 0);
    platform_api->fs_mount_read_only(fs, "data", 0);

    CHECK(reads_at("data/a.txt", data_in(bytes, size, "a.txt"), "alpha"));
    CHECK(reads_at("data/levels/boss/4.txt", data_in(bytes, size, "levels/boss/4.txt"), "four"));
    CHECK_EQ_STR("5", stat_text("data/a.txt"));
    CHECK_EQ_STR("14", stat_text("data/levels.txt"));
    CHECK_EQ_STR("dir", stat_text("data"));
    CHECK_EQ_STR("dir", stat_text("data/levels"));
    CHECK_EQ_STR("dir", stat_text("data/levels/boss"));
    CHECK_EQ_STR("missing", stat_text("data/level"));
    CHECK_EQ_STR("missing", stat_text("data/levels/boss/3"));

    // Each name once, a directory with no size.
    CHECK_EQ_STR("a.txt:5 levels/ levels.txt:14", list_text("data"));
    CHECK_EQ_STR("1.txt:3 2.txt:4 boss/", list_text("data/levels/"));
    CHECK_EQ_STR("3.txt:5 4.txt:4", list_text("data/levels/boss"));
    CHECK_EQ_STR("missing", list_text("data/a.txt"));
    CHECK_EQ_STR("missing", list_text("data/nothing"));

    // A directory is not a file to read.
    cog_file f = platform_api->file_read("data/levels");
    CHECK_EQ_INT(COG_FILE_NOT_FOUND, platform_api->file_poll(f));
    platform_api->file_close(f);
}

TEST(an_empty_memory_pack_lists_its_root_empty_and_has_nothing_else) {
    static uint8_t bytes[4] = {};
    begin();
    packs[0] = platform_api->fs_create_memory((cog_bytes){bytes, 4});
    platform_api->fs_mount_read_only(packs[0], "empty", 0);
    CHECK_EQ_STR("", list_text("empty"));
    CHECK_EQ_STR("dir", stat_text("empty"));
    CHECK_EQ_STR("missing", stat_text("empty/a"));
}

// Whether a memory pack of size bytes is refused, logged, with the last error holding text.
static bool memory_refused(const uint8_t *bytes, size_t size, const char *text) {
    cog_fs fs = platform_api->fs_create_memory((cog_bytes){bytes, size});
    if (fs.id == 0 && strstr(core_api->get_last_error(), "platform_api->fs_create_memory: the pack is malformed") &&
        strstr(core_api->get_last_error(), text))
        return true;
    printf("    created 0x%016llx, last error \"%s\"\n", (unsigned long long)fs.id, core_api->get_last_error());
    platform_api->fs_destroy(fs);
    return false;
}

TEST(a_memory_pack_truncated_past_its_end_or_with_a_bad_path_is_refused_and_logged) {
    EXPECT_ERROR("platform_api->fs_create_memory: the pack is malformed");
    static uint8_t bytes[512];
    size_t size = WRITE_PACK(bytes, nested);
    CHECK(memory_refused(bytes, 2, "too short"));
    CHECK(memory_refused(bytes, 30, "cut off"));
    CHECK(memory_refused(bytes, size - 1, "run past"));

    item up[] = {{"../save.dat", "x"}};
    CHECK(memory_refused(bytes, WRITE_PACK(bytes, up), "contains \"..\""));
    item absolute[] = {{"/etc/passwd", "x"}};
    CHECK(memory_refused(bytes, WRITE_PACK(bytes, absolute), "starts with \"/\""));
}

// ---- a game file system holding pack files, answering later when asked to

constexpr int held_capacity = 16;

typedef struct held {
    cog_fs_request request;
    bool stat; // a stat, else a read
    char path[64];
} held;

typedef struct game_fs {
    cog_fs fs;
    const char *names[4]; // its files
    cog_bytes contents[4];
    int count;
    bool later; // holds reads and stats for answer_held
    cog_mutex mutex;
    char asked[256]; // each path read or stat, after a space
    held held[held_capacity];
    int held_count;
    int releases;
} game_fs;

static void game_answer(game_fs *g, cog_fs_request request, bool stat, const char *path) {
    int found = -1;
    for (int i = 0; i < g->count; i++)
        if (strcmp(g->names[i], path) == 0) found = i;
    cog_fs_result result = found >= 0 ? COG_FS_OK : COG_FS_NOT_FOUND;
    if (stat) platform_api->fs_complete_stat(request, result, (cog_fs_entry){.size = found >= 0 ? g->contents[found].size : 0});
    else platform_api->fs_complete_read(request, result, found >= 0 ? g->contents[found] : (cog_bytes){});
}

static void game_ask(game_fs *g, cog_fs_request request, bool stat, const char *path) {
    core_api->mutex_lock(&g->mutex);
    size_t n = strlen(g->asked);
    snprintf(g->asked + n, sizeof g->asked - n, " %s", path);
    bool hold = g->later && g->held_count < held_capacity;
    if (hold) {
        held *h = &g->held[g->held_count++];
        *h = (held){request, stat, ""};
        snprintf(h->path, sizeof h->path, "%s", path);
    }
    core_api->mutex_unlock(&g->mutex);
    if (!hold) game_answer(g, request, stat, path);
}

static void game_read(void *payload, cog_fs_request request, const char *path) {
    game_ask(payload, request, false, path);
}

static void game_stat(void *payload, cog_fs_request request, const char *path) {
    game_ask(payload, request, true, path);
}

static void game_list(void *, cog_fs_request request, const char *) {
    platform_api->fs_complete_list(request, COG_FS_NOT_FOUND, nullptr, 0);
}

static void game_release(void *payload, cog_fs_request) {
    game_fs *g = payload;
    core_api->mutex_lock(&g->mutex);
    g->releases++;
    core_api->mutex_unlock(&g->mutex);
}

static const cog_fs_reader game_reader = {game_read, game_stat, game_list, game_release, nullptr};

// Answers the requests g holds, oldest first, as it would have at once.
static void answer_held(game_fs *g) {
    core_api->mutex_lock(&g->mutex);
    held requests[held_capacity];
    int count = g->held_count;
    memcpy(requests, g->held, sizeof requests);
    g->held_count = 0;
    core_api->mutex_unlock(&g->mutex);
    for (int i = 0; i < count; i++) game_answer(g, requests[i].request, requests[i].stat, requests[i].path);
}

static int releases(game_fs *g) {
    core_api->mutex_lock(&g->mutex);
    int n = g->releases;
    core_api->mutex_unlock(&g->mutex);
    return n;
}

// The game file system of the running test.
static game_fs game;

// Destroys the running test's file systems, so their mounts never reach another test.
static void end(void) {
    for (int i = 0; i < 2; i++) platform_api->fs_destroy(packs[i]);
    platform_api->fs_destroy(game.fs);
    memset(&game, 0, sizeof game);
    memset(packs, 0, sizeof packs);
}

// Unmounts the default mount, a disk at the root, so the test's own mounts are the only ones, whichever tests ran
// before, and destroys the test's file systems once it ends.
static void begin(void) {
    platform_api->fs_unmount(platform_api->fs_get_default());
    test_at_end(end);
}

// The game file system at the root with priority 0, answering later when asked to; game_holds gives it files.
static void make_game(bool later) {
    game.later = later;
    game.fs = platform_api->fs_create(&game_reader, &game);
    platform_api->fs_mount_read_only(game.fs, "", 0);
}

// Gives the game file system the file name with data.
static void game_holds(const char *name, const uint8_t *data, size_t size) {
    game.names[game.count] = name;
    game.contents[game.count++] = (cog_bytes){data, size};
}

// ---- pack file systems

TEST(a_pack_file_system_at_the_root_loads_on_the_first_operation_and_operations_wait_for_it) {
    begin();
    static uint8_t bytes[512];
    size_t size = WRITE_PACK(bytes, nested);
    make_game(true);
    game_holds("assets.pack", bytes, size);
    packs[0] = platform_api->fs_create_pack("assets.pack");
    CHECK(packs[0].id != 0);
    platform_api->fs_mount_read_only(packs[0], "", 1);
    CHECK_EQ_STR("", game.asked); // mounting reads nothing

    // The first read loads it, past the pack itself; the operations meanwhile wait.
    cog_file read = platform_api->file_read("levels/1.txt");
    cog_file stat = platform_api->file_stat("levels/boss");
    cog_file list = platform_api->file_list("levels");
    CHECK_EQ_STR(" assets.pack", game.asked);
    CHECK_EQ_INT(COG_FILE_PENDING, platform_api->file_poll(read));
    CHECK_EQ_INT(COG_FILE_PENDING, platform_api->file_poll(stat));
    CHECK_EQ_INT(COG_FILE_PENDING, platform_api->file_poll(list));

    answer_held(&game);
    CHECK_EQ_STR(" assets.pack", game.asked); // read once, and the pack answered the rest
    CHECK_EQ_INT(COG_FILE_READY, platform_api->file_poll(read));
    // The very bytes the game file system handed over: the read kept open, not copied.
    cog_bytes data = platform_api->file_get_data(read);
    CHECK(data.ptr == data_in(bytes, size, "levels/1.txt") && bytes_are(data, "one"));
    CHECK_EQ_INT(COG_FILE_READY, platform_api->file_poll(stat));
    CHECK(platform_api->file_get_info(stat).is_directory);
    CHECK_EQ_INT(COG_FILE_READY, platform_api->file_poll(list));
    CHECK_EQ_STR("1.txt:3 2.txt:4 boss/", entries_text(list));
    platform_api->file_close(read);
    platform_api->file_close(stat);
    platform_api->file_close(list);

    // Loaded: answered at once, as a memory pack, and what it lacks goes to the mounts beneath.
    CHECK(reads_at("levels/boss/3.txt", data_in(bytes, size, "levels/boss/3.txt"), "three"));
    CHECK_EQ_STR("14", stat_text("levels.txt"));
    game.later = false;
    char size_text[32];
    snprintf(size_text, sizeof size_text, "%zu", size);
    CHECK_EQ_STR(size_text, stat_text("assets.pack"));
    CHECK_EQ_STR(" assets.pack assets.pack", game.asked);
}

// Counts the messages logged that hold the text it is given, keeping the last.
typedef struct counted {
    const char *text;
    int count;
    char last[256];
} counted;

static void count_messages(void *payload, cog_log_level, const char *message) {
    counted *c = payload;
    if (!strstr(message, c->text)) return;
    c->count++;
    snprintf(c->last, sizeof c->last, "%s", message);
}

// Every operation under a pack that fails to load fails, no mount beneath it asked, with the reason logged once.
static void fails_every_operation(const char *reason) {
    counted c = {"\"assets.pack\": the pack failed to load", 0, ""};
    core_api->on_log(count_messages, &c);
    packs[0] = platform_api->fs_create_pack("assets.pack");
    platform_api->fs_mount_read_only(packs[0], "", 1);
    cog_file read = platform_api->file_read("levels/1.txt");
    cog_file stat = platform_api->file_stat("levels");
    answer_held(&game);
    CHECK_EQ_INT(COG_FILE_FAILED, platform_api->file_poll(read));
    CHECK_EQ_INT(COG_FILE_FAILED, platform_api->file_poll(stat));
    platform_api->file_close(read);
    platform_api->file_close(stat);
    // Later operations fail too, logging nothing more of the pack even once the limiter forgets.
    cog_forget_logged_errors();
    game.later = false;
    CHECK_EQ_STR("state 3", stat_text("on-the-game-fs.txt"));
    CHECK_EQ_STR("state 3", list_text("levels"));
    read = platform_api->file_read("on-the-game-fs.txt");
    CHECK_EQ_INT(COG_FILE_FAILED, platform_api->file_poll(read));
    platform_api->file_close(read);
    CHECK_EQ_STR(" assets.pack", game.asked); // only the pack's own read reached it
    CHECK_EQ_INT(1, c.count);
    CHECK_EQ_STR(reason, c.last);
}

TEST(a_pack_whose_file_is_missing_fails_every_operation_under_it_logged_once) {
    begin();
    static const uint8_t other[] = "game's own";
    make_game(true);
    game_holds("on-the-game-fs.txt", other, sizeof other - 1);
    fails_every_operation("\"assets.pack\": the pack failed to load: no mount has it");
}

TEST(a_pack_whose_file_is_malformed_fails_every_operation_under_it_logged_once) {
    begin();
    static uint8_t bytes[512];
    size_t size = WRITE_PACK(bytes, nested);
    static const uint8_t other[] = "game's own";
    make_game(true);
    game_holds("assets.pack", bytes, size - 1);
    game_holds("on-the-game-fs.txt", other, sizeof other - 1);
    fails_every_operation(
        "\"assets.pack\": the pack failed to load: \"levels.txt\"'s 14 bytes at 170 run past the pack's 183");
    // The failed load let go of the pack's bytes at once.
    CHECK_EQ_INT(1, releases(&game));
}

TEST(two_pack_file_systems_at_the_root_each_load_from_the_mount_beneath_without_waiting_on_the_other) {
    begin();
    static uint8_t a[256], b[256];
    item in_a[] = {{"a.txt", "in a"}};
    item in_b[] = {{"b.txt", "in b"}};
    size_t a_size = WRITE_PACK(a, in_a), b_size = WRITE_PACK(b, in_b);
    make_game(true);
    game_holds("a.pack", a, a_size);
    game_holds("b.pack", b, b_size);
    packs[0] = platform_api->fs_create_pack("a.pack");
    packs[1] = platform_api->fs_create_pack("b.pack");
    platform_api->fs_mount_read_only(packs[0], "", 2);
    platform_api->fs_mount_read_only(packs[1], "", 1);

    // A's load skips B: B is not asked, and so does not load and wait on A.
    cog_file f = platform_api->file_read("b.txt");
    CHECK_EQ_STR(" a.pack", game.asked);
    answer_held(&game);
    // A answered not found, so the read went on to B, whose load skips A.
    CHECK_EQ_STR(" a.pack b.pack", game.asked);
    CHECK_EQ_INT(COG_FILE_PENDING, platform_api->file_poll(f));
    answer_held(&game);
    CHECK_EQ_INT(COG_FILE_READY, platform_api->file_poll(f));
    CHECK(bytes_are(platform_api->file_get_data(f), "in b"));
    platform_api->file_close(f);
    CHECK(reads_at("a.txt", a + 4 + 12 + 5, "in a"));
}

TEST(destroying_a_pack_file_system_frees_its_pack_once_its_reads_are_released) {
    begin();
    static uint8_t bytes[512];
    size_t size = WRITE_PACK(bytes, nested);
    make_game(false);
    game_holds("assets.pack", bytes, size);
    packs[0] = platform_api->fs_create_pack("assets.pack");
    platform_api->fs_mount_read_only(packs[0], "", 1);
    cog_file f = platform_api->file_read("a.txt");
    CHECK_EQ_INT(COG_FILE_READY, platform_api->file_poll(f));

    // Unmounted at once; the pack's read is held while a read hands out pointers into it.
    platform_api->fs_destroy(packs[0]);
    packs[0] = (cog_fs){};
    CHECK_EQ_STR("missing", stat_text("a.txt"));
    CHECK_EQ_INT(0, releases(&game));
    CHECK(bytes_are(platform_api->file_get_data(f), "alpha"));
    platform_api->file_close(f);
    CHECK_EQ_INT(1, releases(&game));
}

TEST(destroying_a_pack_file_system_while_it_loads_completes_its_operations_then_frees_it) {
    begin();
    static uint8_t bytes[512];
    size_t size = WRITE_PACK(bytes, nested);
    make_game(true);
    game_holds("assets.pack", bytes, size);
    packs[0] = platform_api->fs_create_pack("assets.pack");
    platform_api->fs_mount_read_only(packs[0], "", 1);
    cog_file f = platform_api->file_stat("a.txt");
    platform_api->fs_destroy(packs[0]);
    packs[0] = (cog_fs){};
    answer_held(&game);
    CHECK_EQ_INT(COG_FILE_READY, platform_api->file_poll(f));
    CHECK_EQ_UINT(5, platform_api->file_get_info(f).size);
    platform_api->file_close(f);
    CHECK_EQ_INT(1, releases(&game));
}

TEST(a_pack_file_system_destroyed_unused_reads_nothing) {
    begin();
    make_game(false);
    packs[0] = platform_api->fs_create_pack("assets.pack");
    platform_api->fs_mount_read_only(packs[0], "", 1);
    platform_api->fs_destroy(packs[0]);
    packs[0] = (cog_fs){};
    CHECK_EQ_STR("", game.asked);
}

TEST(a_pack_path_with_dots_or_a_leading_slash_is_refused) {
    EXPECT_ERROR("platform_api->fs_create_pack: \"../assets.pack\": paths may not contain \"..\"");
    EXPECT_ERROR("platform_api->fs_create_pack: \"/assets.pack\": paths may not start with \"/\"");
    CHECK_EQ_UINT(0, platform_api->fs_create_pack("../assets.pack").id);
    CHECK(strstr(core_api->get_last_error(), "may not contain \"..\""));
    CHECK_EQ_UINT(0, platform_api->fs_create_pack("/assets.pack").id);
    CHECK(strstr(core_api->get_last_error(), "may not start with \"/\""));
}
