// The file space: mounts asked by priority, reads, stats and merged listings through them, writes and removes to
// read-write mounts, game file systems completing at once and later, destroying, path checks and stale handles,
// through cog.h, and the writes in flight through platform's private header.

// threads.h's nanosleep, which glibc declares under -std=c23 only when asked, before the first header.
#define _DEFAULT_SOURCE

#include "test.h"

#include "cog.h"
#include "core/threads.h"
#include "platform/builtin/platform.h"

#include <stdio.h>
#include <string.h>

// ---- a game file system, as a game would write one

typedef enum asked_for { asked_read, asked_stat, asked_list, asked_write, asked_remove } asked_for;

// How many requests a file system completing later holds at once; past that, it answers at once.
constexpr int held_capacity = 16;

typedef struct held_request {
    cog_fs_request request;
    asked_for what;
    char path[64];
    cog_bytes data; // a write's
} held_request;

typedef struct test_fs {
    char letter;             // what it adds to asked, the order the mounts were asked in
    const char *file;        // the file it has, by path under its mount, or NULL
    const char *directory;   // a directory it has, or NULL
    const char *listed;      // the directory it lists, or NULL
    const cog_fs_entry *entries;
    uint32_t entry_count;
    bool later;              // holds its requests for answer_held instead of answering inside the call
    bool fails;              // answers every request COG_FS_ERROR
    char content[16];        // every file's bytes: "from " and its letter, or what was last written
    cog_fs fs;
    cog_fs_rw rw;            // a read-write one's handle, instead of fs
    char written[64];        // the path last written, which then becomes its file
    const void *write_data;  // the data the last write was given
    int writes, removes;
    // What it was asked.
    cog_mutex mutex;
    char last_path[64];
    held_request held[held_capacity];
    int held_count;
    int releases, destroys;
    cog_fs_request released;
} test_fs;

// Every mount asked, in order, by letter.
static char asked[64];

// Answers a write, a remove or a list, what reads and stats leave to the rest of answer.
static void answer_change_or_list(test_fs *t, cog_fs_request request, asked_for what, const char *path, cog_bytes data) {
    if (what == asked_list) {
        bool listed = !t->fails && t->listed && strcmp(t->listed, path) == 0;
        platform_api->fs_complete_list(request, t->fails ? COG_FS_ERROR : listed ? COG_FS_OK : COG_FS_NOT_FOUND, t->entries,
                             listed ? t->entry_count : 0);
        return;
    }
    core_api->mutex_lock(&t->mutex);
    bool has = t->file && strcmp(t->file, path) == 0;
    cog_fs_result result = t->fails ? COG_FS_ERROR : what == asked_write || has ? COG_FS_OK : COG_FS_NOT_FOUND;
    if (result == COG_FS_OK && what == asked_write) {
        t->writes++;
        snprintf(t->written, sizeof t->written, "%s", path);
        t->file = t->written;
        snprintf(t->content, sizeof t->content, "%.*s", (int)data.size, (const char *)data.ptr);
    } else if (result == COG_FS_OK) {
        t->removes++;
        t->file = nullptr;
    }
    core_api->mutex_unlock(&t->mutex);
    platform_api->fs_complete(request, result);
}

static void answer(test_fs *t, cog_fs_request request, asked_for what, const char *path, cog_bytes data) {
    if (what != asked_read && what != asked_stat) {
        answer_change_or_list(t, request, what, path, data);
        return;
    }
    bool directory = t->directory && strcmp(t->directory, path) == 0;
    cog_fs_result result = t->fails                                          ? COG_FS_ERROR
                           : (t->file && strcmp(t->file, path) == 0) || (what == asked_stat && directory) ? COG_FS_OK
                                                                               : COG_FS_NOT_FOUND;
    if (what == asked_read) {
        cog_bytes data = result == COG_FS_OK ? (cog_bytes){t->content, strlen(t->content)} : (cog_bytes){};
        platform_api->fs_complete_read(request, result, data);
    } else {
        cog_fs_entry info = {.name = "a name stat leaves out", .is_directory = directory};
        if (result == COG_FS_OK && !directory) info.size = strlen(t->content);
        platform_api->fs_complete_stat(request, result, info);
    }
}

static void ask(test_fs *t, cog_fs_request request, asked_for what, const char *path, cog_bytes data) {
    core_api->mutex_lock(&t->mutex);
    size_t n = strlen(asked);
    if (n + 1 < sizeof asked) {
        asked[n] = t->letter;
        asked[n + 1] = '\0';
    }
    snprintf(t->last_path, sizeof t->last_path, "%s", path);
    bool hold = t->later && t->held_count < held_capacity;
    if (hold) {
        held_request *h = &t->held[t->held_count++];
        *h = (held_request){request, what, "", data};
        snprintf(h->path, sizeof h->path, "%s", path);
    }
    core_api->mutex_unlock(&t->mutex);
    if (hold) return;
    answer(t, request, what, path, data);
}

static void test_read(void *payload, cog_fs_request request, const char *path) {
    ask(payload, request, asked_read, path, (cog_bytes){});
}

static void test_stat(void *payload, cog_fs_request request, const char *path) {
    ask(payload, request, asked_stat, path, (cog_bytes){});
}

static void test_list(void *payload, cog_fs_request request, const char *path) {
    ask(payload, request, asked_list, path, (cog_bytes){});
}

static void test_write(void *payload, cog_fs_request request, const char *path, cog_bytes data) {
    test_fs *t = payload;
    core_api->mutex_lock(&t->mutex);
    t->write_data = data.ptr;
    core_api->mutex_unlock(&t->mutex);
    ask(t, request, asked_write, path, data);
}

static void test_remove(void *payload, cog_fs_request request, const char *path) {
    ask(payload, request, asked_remove, path, (cog_bytes){});
}

static void test_release(void *payload, cog_fs_request request) {
    test_fs *t = payload;
    core_api->mutex_lock(&t->mutex);
    t->releases++;
    t->released = request;
    core_api->mutex_unlock(&t->mutex);
}

static void test_destroy(void *payload) {
    ((test_fs *)payload)->destroys++;
}

static const cog_fs_reader test_reader = {test_read, test_stat, test_list, test_release, test_destroy};
static const cog_fs_writer test_writer = {test_reader, test_write, test_remove};

// Answers the requests t holds, oldest first, as it would have at once.
static void answer_held(test_fs *t) {
    core_api->mutex_lock(&t->mutex);
    held_request held[held_capacity];
    int count = t->held_count;
    memcpy(held, t->held, sizeof held);
    t->held_count = 0;
    core_api->mutex_unlock(&t->mutex);
    for (int i = 0; i < count; i++) answer(t, held[i].request, held[i].what, held[i].path, held[i].data);
}

// Answers the oldest request t holds, if any.
static void answer_first(test_fs *t) {
    core_api->mutex_lock(&t->mutex);
    held_request first = t->held[0];
    bool any = t->held_count > 0;
    if (any) memmove(&t->held[0], &t->held[1], --t->held_count * sizeof *t->held);
    core_api->mutex_unlock(&t->mutex);
    if (any) answer(t, first.request, first.what, first.path, first.data);
}

// The test file systems, each test's own: begin unmounts the default mount, so each test starts from an empty file
// space, and destroys the test's file systems once it ends, so its mounts never reach another test.
constexpr int pool_size = 6;
static test_fs pool[pool_size];
static bool alive[pool_size];

static void destroy(test_fs *t) {
    if (t->rw.id) platform_api->fs_rw_destroy(t->rw);
    else platform_api->fs_destroy(t->fs);
    alive[t - pool] = false;
}

static void end(void) {
    for (int i = 0; i < pool_size; i++)
        if (alive[i]) destroy(&pool[i]);
    memset(pool, 0, sizeof pool);
    memset(alive, 0, sizeof alive);
}

static void begin(void) {
    platform_api->fs_unmount(platform_api->fs_get_default());
    asked[0] = '\0';
    test_at_end(end);
}

static test_fs *make_unmounted(char letter, const char *file) {
    int i = 0;
    while (alive[i]) i++;
    test_fs *t = &pool[i];
    *t = (test_fs){.letter = letter, .file = file};
    snprintf(t->content, sizeof t->content, "from %c", letter);
    alive[i] = true;
    return t;
}

// A new game file system with the letter and the file, mounted read-only at mount_path with priority.
static test_fs *make(char letter, const char *mount_path, int32_t priority, const char *file) {
    test_fs *t = make_unmounted(letter, file);
    t->fs = platform_api->fs_create(&test_reader, t);
    platform_api->fs_mount_read_only(t->fs, mount_path, priority);
    return t;
}

// The same, read-write.
static test_fs *make_rw(char letter, const char *mount_path, int32_t priority, const char *file) {
    test_fs *t = make_unmounted(letter, file);
    t->rw = platform_api->fs_rw_create(&test_writer, t);
    platform_api->fs_mount_read_write(t->rw, mount_path, priority);
    return t;
}

// Makes t list directory, a path under its mount, as entries.
#define LISTS(t, directory, entries_array) \
    ((t)->listed = (directory), (t)->entries = (entries_array), \
     (t)->entry_count = sizeof(entries_array) / sizeof *(entries_array))

static bool data_is(cog_file f, const char *expected) {
    cog_bytes data = platform_api->file_get_data(f);
    return data.size == strlen(expected) && memcmp(data.ptr, expected, data.size) == 0;
}

// A list's entries as text, each its name then "/" for a directory or ":" and its size, separated by spaces.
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

static cog_bytes text_bytes(const char *text) {
    return (cog_bytes){text, strlen(text)};
}

// ---- priority

TEST(root_mounts_at_0_10_and_10_are_asked_the_later_10_first_then_the_earlier_10_then_0) {
    begin();
    make('A', "", 0, nullptr);
    make('B', "", 10, nullptr);
    make('C', "", 10, nullptr);
    cog_file f = platform_api->file_read("missing.txt");
    CHECK(f.id != 0);
    CHECK_EQ_STR("CBA", asked);
    CHECK_EQ_INT(COG_FILE_NOT_FOUND, platform_api->file_poll(f));
    platform_api->file_close(f);
}

TEST(the_first_mount_that_has_the_file_answers_and_those_after_it_are_not_asked) {
    begin();
    make('A', "", 0, "a.txt");
    make('B', "", 10, "a.txt");
    make('C', "", 10, nullptr);
    cog_file f = platform_api->file_read("a.txt");
    CHECK_EQ_STR("CB", asked);
    CHECK_EQ_INT(COG_FILE_READY, platform_api->file_poll(f));
    CHECK(data_is(f, "from B"));
    platform_api->file_close(f);
}

TEST(mounting_a_file_system_again_moves_it_and_makes_it_the_later_mount) {
    begin();
    test_fs *a = make('A', "", 10, "a.txt");
    make('B', "", 10, "a.txt");
    platform_api->fs_mount_read_only(a->fs, "", 10);
    cog_file f = platform_api->file_read("a.txt");
    CHECK_EQ_STR("A", asked);
    CHECK(data_is(f, "from A"));
    platform_api->file_close(f);
    // Moved, not mounted twice: read under its new path only.
    platform_api->fs_mount_read_only(a->fs, "mods", 10);
    asked[0] = '\0';
    f = platform_api->file_read("a.txt");
    CHECK_EQ_STR("B", asked);
    platform_api->file_close(f);
}

TEST(an_unmounted_file_system_is_not_asked) {
    begin();
    test_fs *a = make('A', "", 0, "a.txt");
    platform_api->fs_unmount(a->fs);
    cog_file f = platform_api->file_read("a.txt");
    CHECK_EQ_STR("", asked);
    CHECK_EQ_INT(COG_FILE_NOT_FOUND, platform_api->file_poll(f));
    platform_api->file_close(f);
    platform_api->fs_unmount(a->fs); // not mounted: nothing
}

// ---- mount paths

TEST(a_mount_gets_the_path_under_its_mount_path_matched_by_whole_components) {
    begin();
    test_fs *saves = make('S', "saves", 0, "a");
    cog_file f = platform_api->file_read("saves/a");
    CHECK_EQ_STR("S", asked);
    CHECK_EQ_STR("a", saves->last_path);
    CHECK(data_is(f, "from S"));
    platform_api->file_close(f);

    asked[0] = '\0';
    f = platform_api->file_read("saves2/a");
    CHECK_EQ_STR("", asked);
    CHECK_EQ_INT(COG_FILE_NOT_FOUND, platform_api->file_poll(f));
    platform_api->file_close(f);

    // The mount path itself is its file system's root.
    f = platform_api->file_stat("saves");
    CHECK_EQ_STR("S", asked);
    CHECK_EQ_STR("", saves->last_path);
    platform_api->file_close(f);
}

TEST(a_mount_path_with_a_trailing_slash_covers_the_same_paths) {
    begin();
    test_fs *saves = make('S', "saves/", 0, "slot1.bin");
    cog_file f = platform_api->file_read("saves/slot1.bin");
    CHECK_EQ_STR("slot1.bin", saves->last_path);
    CHECK_EQ_INT(COG_FILE_READY, platform_api->file_poll(f));
    platform_api->file_close(f);
}

TEST(a_path_no_mount_covers_is_not_found_unlogged) {
    begin();
    make('S', "saves", 0, "a");
    cog_file f = platform_api->file_read("assets/a");
    CHECK(f.id != 0);
    CHECK_EQ_STR("", asked);
    CHECK_EQ_INT(COG_FILE_NOT_FOUND, platform_api->file_poll(f));
    platform_api->file_close(f);
}

// ---- results

TEST(a_mounts_error_ends_the_search_and_fails_the_file_logged_with_its_path) {
    begin();
    make('A', "", 0, "a.txt");
    test_fs *b = make('B', "", 10, "a.txt");
    b->fails = true;
    EXPECT_ERROR("\"a.txt\": a file system failed to read it");
    cog_file f = platform_api->file_read("a.txt");
    CHECK_EQ_STR("B", asked);
    CHECK_EQ_INT(COG_FILE_FAILED, platform_api->file_poll(f));
    CHECK_EQ_UINT(0, platform_api->file_get_data(f).size);
    platform_api->file_close(f);
    CHECK_EQ_INT(0, b->releases);
}

TEST(read_data_points_at_the_backends_bytes_until_close_calls_release_once) {
    begin();
    test_fs *a = make('A', "", 0, "a.txt");
    cog_file f = platform_api->file_read("a.txt");
    CHECK_EQ_INT(COG_FILE_READY, platform_api->file_poll(f));
    CHECK_EQ_PTR(a->content, platform_api->file_get_data(f).ptr);
    CHECK_EQ_UINT(6, platform_api->file_get_data(f).size);
    CHECK_EQ_INT(0, a->releases);
    platform_api->file_close(f);
    CHECK_EQ_INT(1, a->releases);
}

TEST(release_gets_the_request_that_handed_the_data_over) {
    begin();
    test_fs *a = make('A', "", 0, "a.txt");
    a->later = true;
    cog_file f = platform_api->file_read("a.txt");
    cog_fs_request request = a->held[0].request;
    answer_held(a);
    platform_api->file_close(f);
    CHECK_EQ_UINT(request.id, a->released.id);
}

TEST(a_stats_info_has_no_name_and_gives_the_kind_and_the_size) {
    begin();
    test_fs *a = make('A', "", 0, "a.txt");
    a->directory = "dir";
    cog_file f = platform_api->file_stat("a.txt");
    CHECK_EQ_INT(COG_FILE_READY, platform_api->file_poll(f));
    cog_fs_entry info = platform_api->file_get_info(f);
    CHECK_EQ_PTR(nullptr, info.name);
    CHECK(!info.is_directory);
    CHECK_EQ_UINT(6, info.size);
    platform_api->file_close(f);

    f = platform_api->file_stat("dir");
    info = platform_api->file_get_info(f);
    CHECK_EQ_PTR(nullptr, info.name);
    CHECK(info.is_directory);
    CHECK_EQ_UINT(0, info.size);
    platform_api->file_close(f);
    // A stat holds no data.
    CHECK_EQ_INT(0, a->releases);
}

TEST(a_stat_is_not_found_where_no_mount_has_the_path) {
    begin();
    make('A', "", 0, "a.txt");
    cog_file f = platform_api->file_stat("b.txt");
    CHECK_EQ_INT(COG_FILE_NOT_FOUND, platform_api->file_poll(f));
    platform_api->file_close(f);
}

TEST(a_reads_data_asked_of_a_stat_and_a_stats_info_of_a_read_fail_the_call) {
    begin();
    make('A', "", 0, "a.txt");
    cog_file read = platform_api->file_read("a.txt");
    cog_file stat = platform_api->file_stat("a.txt");
    EXPECT_ERROR("platform_api->file_get_info: file 0x");
    EXPECT_ERROR("is a read, not a stat");
    cog_fs_entry info = platform_api->file_get_info(read);
    CHECK(!info.is_directory && info.size == 0);
    EXPECT_ERROR("platform_api->file_get_data: file 0x");
    CHECK_EQ_UINT(0, platform_api->file_get_data(stat).size);
    platform_api->file_close(read);
    platform_api->file_close(stat);
}

// ---- completing later

TEST(a_file_is_pending_until_its_backend_completes_later) {
    begin();
    test_fs *a = make('A', "", 0, "a.txt");
    a->later = true;
    cog_file f = platform_api->file_read("a.txt");
    CHECK_EQ_INT(COG_FILE_PENDING, platform_api->file_poll(f));
    CHECK_EQ_UINT(0, platform_api->file_get_data(f).size);
    answer_held(a);
    CHECK_EQ_INT(COG_FILE_READY, platform_api->file_poll(f));
    CHECK(data_is(f, "from A"));
    platform_api->file_close(f);
    CHECK_EQ_INT(1, a->releases);
}

TEST(a_not_found_completed_later_asks_the_next_mount_from_there) {
    begin();
    make('A', "", 0, "a.txt");
    test_fs *b = make('B', "", 10, nullptr);
    b->later = true;
    cog_file f = platform_api->file_read("a.txt");
    CHECK_EQ_STR("B", asked);
    CHECK_EQ_INT(COG_FILE_PENDING, platform_api->file_poll(f));
    answer_held(b);
    CHECK_EQ_STR("BA", asked);
    CHECK(data_is(f, "from A"));
    platform_api->file_close(f);
}

TEST(a_mount_made_while_a_file_is_pending_is_asked_when_it_comes_after_the_one_asked) {
    begin();
    test_fs *b = make('B', "", 10, nullptr);
    b->later = true;
    cog_file f = platform_api->file_read("a.txt");
    make('C', "", 20, "a.txt"); // before B: not asked
    make('A', "", 0, "a.txt");  // after B: asked next
    answer_held(b);
    CHECK_EQ_STR("BA", asked);
    CHECK(data_is(f, "from A"));
    platform_api->file_close(f);
}

TEST(a_pending_file_closed_is_abandoned_and_its_data_released_when_the_backend_completes) {
    begin();
    test_fs *a = make('A', "", 0, "a.txt");
    a->later = true;
    cog_file f = platform_api->file_read("a.txt");
    platform_api->file_close(f);
    CHECK_EQ_INT(0, a->releases);
    answer_held(a);
    CHECK_EQ_INT(1, a->releases);
}

TEST(a_pending_file_closed_and_then_not_found_asks_no_further_mount) {
    begin();
    make('A', "", 0, "a.txt");
    test_fs *b = make('B', "", 10, nullptr);
    b->later = true;
    cog_file f = platform_api->file_read("a.txt");
    platform_api->file_close(f);
    answer_held(b);
    CHECK_EQ_STR("B", asked);
}

TEST(a_pending_file_closed_and_then_failed_is_still_logged) {
    begin();
    test_fs *a = make('A', "", 0, "a.txt");
    a->later = true;
    a->fails = true;
    cog_file f = platform_api->file_stat("a.txt");
    platform_api->file_close(f);
    EXPECT_ERROR("\"a.txt\": a file system failed to stat it");
    answer_held(a);
}

TEST(a_completion_of_the_other_kind_does_nothing_and_fails_the_call) {
    begin();
    test_fs *a = make('A', "", 0, "a.txt");
    a->later = true;
    cog_file f = platform_api->file_read("a.txt");
    EXPECT_ERROR("platform_api->fs_complete_stat: request 0x");
    EXPECT_ERROR("is a read's");
    platform_api->fs_complete_stat(a->held[0].request, COG_FS_OK, (cog_fs_entry){});
    CHECK_EQ_INT(COG_FILE_PENDING, platform_api->file_poll(f));
    answer_held(a);
    CHECK_EQ_INT(COG_FILE_READY, platform_api->file_poll(f));
    platform_api->file_close(f);
}

TEST(a_result_that_is_no_cog_fs_result_does_nothing_and_fails_the_call) {
    begin();
    test_fs *a = make('A', "", 0, "a.txt");
    a->later = true;
    cog_file f = platform_api->file_read("a.txt");
    EXPECT_ERROR("platform_api->fs_complete_read: result 7 is not a cog_fs_result");
    platform_api->fs_complete_read(a->held[0].request, (cog_fs_result)7, (cog_bytes){});
    CHECK_EQ_INT(COG_FILE_PENDING, platform_api->file_poll(f));
    answer_held(a);
    platform_api->file_close(f);
}

// ---- lists

static const cog_fs_entry a_entries[] = {{"x.txt", false, 1}, {"shared", false, 2}, {"dir", true, 0}, {"saves", false, 4}};
static const cog_fs_entry b_entries[] = {{"shared", true, 0}, {"y.txt", false, 3}};

TEST(a_list_over_two_mounts_gives_each_name_once_the_higher_mounts_on_a_clash_and_mount_paths_as_directories) {
    begin();
    test_fs *a = make('A', "", 0, nullptr);
    LISTS(a, "", a_entries);
    test_fs *b = make('B', "", 10, nullptr);
    LISTS(b, "", b_entries);
    make('S', "saves", 5, nullptr);  // above A's file "saves", so a directory
    make('D', "deep/er", 5, nullptr); // its first component
    cog_file f = platform_api->file_list("");
    CHECK_EQ_STR("BA", asked);
    CHECK_EQ_INT(COG_FILE_READY, platform_api->file_poll(f));
    CHECK_EQ_STR("deep/ dir/ saves/ shared/ x.txt:1 y.txt:3", entries_text(f));

    // The entries are the file's own, valid until it is closed.
    uint32_t count;
    const cog_fs_entry *entries = platform_api->file_get_entries(f, &count);
    CHECK(entries != a_entries && entries != b_entries);
    cog_file other = platform_api->file_list("");
    platform_api->file_close(other);
    CHECK_EQ_STR("deep", entries[0].name);
    platform_api->file_close(f);
    EXPECT_ERROR("platform_api->file_get_entries: file 0x");
    CHECK_EQ_PTR(nullptr, platform_api->file_get_entries(f, &count));
    CHECK_EQ_UINT(0, count);
}

TEST(a_mount_path_beneath_a_directory_shows_as_its_next_component_and_its_mount_lists_its_root) {
    begin();
    test_fs *d = make('D', "deep/er/mount", 0, nullptr);
    LISTS(d, "", b_entries);
    cog_file f = platform_api->file_list("deep");
    CHECK_EQ_STR("", asked);
    CHECK_EQ_INT(COG_FILE_READY, platform_api->file_poll(f));
    CHECK_EQ_STR("er/", entries_text(f));
    platform_api->file_close(f);

    f = platform_api->file_list("deep/er/");
    CHECK_EQ_STR("mount/", entries_text(f));
    platform_api->file_close(f);

    f = platform_api->file_list("deep/er/mount/");
    CHECK_EQ_STR("D", asked);
    CHECK_EQ_STR("", d->last_path);
    CHECK_EQ_STR("shared/ y.txt:3", entries_text(f));
    platform_api->file_close(f);

    // Only whole components: "dee" holds no mount path.
    f = platform_api->file_list("dee");
    CHECK_EQ_INT(COG_FILE_NOT_FOUND, platform_api->file_poll(f));
    platform_api->file_close(f);
}

TEST(a_list_is_not_found_unlogged_when_no_mount_has_the_directory) {
    begin();
    cog_file f = platform_api->file_list("");
    CHECK_EQ_INT(COG_FILE_NOT_FOUND, platform_api->file_poll(f));
    platform_api->file_close(f);

    test_fs *a = make('A', "", 0, nullptr);
    LISTS(a, "dir", a_entries);
    make('B', "", 10, nullptr);
    f = platform_api->file_list("other");
    CHECK_EQ_STR("BA", asked);
    CHECK_EQ_INT(COG_FILE_NOT_FOUND, platform_api->file_poll(f));
    uint32_t count = 99;
    CHECK_EQ_PTR(nullptr, platform_api->file_get_entries(f, &count));
    CHECK_EQ_UINT(0, count);
    platform_api->file_close(f);
}

TEST(a_failing_mount_is_left_out_unlogged_while_another_lists_the_directory) {
    begin();
    test_fs *a = make('A', "", 0, nullptr);
    LISTS(a, "dir", b_entries);
    test_fs *b = make('B', "", 10, nullptr);
    b->fails = true;
    cog_file f = platform_api->file_list("dir");
    CHECK_EQ_STR("BA", asked);
    CHECK_EQ_INT(COG_FILE_READY, platform_api->file_poll(f));
    CHECK_EQ_STR("shared/ y.txt:3", entries_text(f));
    platform_api->file_close(f);
}

TEST(a_list_fails_logged_with_its_path_when_no_mount_lists_it_and_one_fails) {
    begin();
    make('A', "", 0, nullptr);
    test_fs *b = make('B', "", 10, nullptr);
    b->fails = true;
    EXPECT_ERROR("\"dir\": a file system failed to list it");
    cog_file f = platform_api->file_list("dir/");
    CHECK_EQ_INT(COG_FILE_FAILED, platform_api->file_poll(f));
    uint32_t count = 99;
    CHECK_EQ_PTR(nullptr, platform_api->file_get_entries(f, &count));
    CHECK_EQ_UINT(0, count);
    platform_api->file_close(f);
}

TEST(an_empty_directory_lists_ready_with_no_entries) {
    begin();
    test_fs *a = make('A', "", 0, nullptr);
    a->listed = "";
    cog_file f = platform_api->file_list("");
    CHECK_EQ_INT(COG_FILE_READY, platform_api->file_poll(f));
    CHECK_EQ_STR("", entries_text(f));
    platform_api->file_get_entries(f, nullptr); // a count is not needed
    platform_api->file_close(f);
}

TEST(a_list_is_pending_until_every_mount_has_answered_later) {
    begin();
    test_fs *a = make('A', "", 0, nullptr);
    LISTS(a, "", a_entries);
    test_fs *b = make('B', "", 10, nullptr);
    LISTS(b, "", b_entries);
    a->later = true;
    b->later = true;
    cog_file f = platform_api->file_list("");
    CHECK_EQ_STR("B", asked);
    answer_held(b);
    CHECK_EQ_STR("BA", asked);
    CHECK_EQ_INT(COG_FILE_PENDING, platform_api->file_poll(f));
    uint32_t count = 99;
    CHECK_EQ_PTR(nullptr, platform_api->file_get_entries(f, &count));
    CHECK_EQ_UINT(0, count);
    answer_held(a);
    CHECK_EQ_STR("dir/ saves:4 shared/ x.txt:1 y.txt:3", entries_text(f));
    platform_api->file_close(f);
}

TEST(a_pending_list_closed_asks_no_further_mount) {
    begin();
    test_fs *a = make('A', "", 0, nullptr);
    LISTS(a, "", a_entries);
    test_fs *b = make('B', "", 10, nullptr);
    LISTS(b, "", b_entries);
    b->later = true;
    cog_file f = platform_api->file_list("");
    platform_api->file_close(f);
    answer_held(b);
    CHECK_EQ_STR("B", asked);
}

TEST(a_list_completed_with_null_entries_or_a_nameless_entry_does_nothing_and_fails_the_call) {
    begin();
    test_fs *a = make('A', "", 0, nullptr);
    LISTS(a, "", b_entries);
    a->later = true;
    cog_file f = platform_api->file_list("");
    EXPECT_ERROR("platform_api->fs_complete_list: entries is NULL with count 2");
    platform_api->fs_complete_list(a->held[0].request, COG_FS_OK, nullptr, 2);
    cog_fs_entry nameless[] = {{"named", false, 1}, {nullptr, false, 1}};
    EXPECT_ERROR("platform_api->fs_complete_list: entry 1 has no name");
    platform_api->fs_complete_list(a->held[0].request, COG_FS_OK, nameless, 2);
    CHECK_EQ_STR("platform_api->fs_complete_list: entry 1 has no name", core_api->get_last_error());
    CHECK_EQ_INT(COG_FILE_PENDING, platform_api->file_poll(f));
    answer_held(a);
    CHECK_EQ_STR("shared/ y.txt:3", entries_text(f));
    platform_api->file_close(f);
}

TEST(a_lists_entries_asked_of_a_read_fail_the_call) {
    begin();
    make('A', "", 0, "a.txt");
    cog_file read = platform_api->file_read("a.txt");
    EXPECT_ERROR("is a read, not a list");
    uint32_t count = 99;
    CHECK_EQ_PTR(nullptr, platform_api->file_get_entries(read, &count));
    CHECK_EQ_UINT(0, count);
    platform_api->file_close(read);
}

// ---- writes and removes

TEST(a_write_reaches_only_the_highest_priority_matching_read_write_mount_and_a_read_then_answers_from_it) {
    begin();
    test_fs *low = make_rw('L', "saves", 0, nullptr);
    test_fs *high = make_rw('H', "saves", 10, nullptr);
    test_fs *other = make_rw('O', "other", 20, nullptr);
    test_fs *top = make('T', "", 100, nullptr); // read-only: never written
    cog_file f = platform_api->file_write("saves/slot1.bin", text_bytes("saved"));
    CHECK_EQ_STR("H", asked);
    CHECK_EQ_STR("slot1.bin", high->last_path);
    CHECK_EQ_INT(COG_FILE_READY, platform_api->file_poll(f));
    platform_api->file_close(f);
    CHECK_EQ_INT(0, low->writes + other->writes + top->writes);

    // The read-write mount is read in its place in the order: after T, which has no such file.
    asked[0] = '\0';
    f = platform_api->file_read("saves/slot1.bin");
    CHECK_EQ_STR("TH", asked);
    CHECK(data_is(f, "saved"));
    platform_api->file_close(f);

    // And listed there.
    LISTS(high, "", b_entries);
    asked[0] = '\0';
    f = platform_api->file_list("saves");
    CHECK_EQ_STR("THL", asked);
    CHECK_EQ_STR("shared/ y.txt:3", entries_text(f));
    platform_api->file_close(f);
}

TEST(write_data_is_copied_at_the_call_and_kept_until_the_backend_completes) {
    begin();
    test_fs *w = make_rw('W', "", 0, nullptr);
    w->later = true;
    char data[] = "first";
    cog_file f = platform_api->file_write("a.txt", text_bytes(data));
    CHECK(w->write_data != data);
    memcpy(data, "later", 5);
    CHECK_EQ_INT(COG_FILE_PENDING, platform_api->file_poll(f));
    answer_held(w);
    CHECK_EQ_STR("first", w->content);
    CHECK_EQ_INT(COG_FILE_READY, platform_api->file_poll(f));
    platform_api->file_close(f);
}

TEST(an_empty_write_writes_no_bytes) {
    begin();
    test_fs *w = make_rw('W', "", 0, nullptr);
    cog_file f = platform_api->file_write("empty", (cog_bytes){});
    CHECK_EQ_INT(COG_FILE_READY, platform_api->file_poll(f));
    CHECK_EQ_STR("", w->content);
    platform_api->file_close(f);
}

TEST(closing_a_pending_write_abandons_its_result_but_not_the_write) {
    begin();
    test_fs *w = make_rw('W', "saves", 0, nullptr);
    w->later = true;
    cog_file f = platform_api->file_write("saves/a", text_bytes("kept"));
    platform_api->file_close(f);
    CHECK_EQ_INT(0, w->writes);
    answer_held(w);
    CHECK_EQ_INT(1, w->writes);
    CHECK_EQ_STR("kept", w->content);
}

TEST(remove_of_a_file_is_ready_and_of_a_missing_file_polls_not_found) {
    begin();
    test_fs *w = make_rw('W', "saves", 0, "a");
    cog_file f = platform_api->file_remove("saves/a");
    CHECK_EQ_INT(COG_FILE_READY, platform_api->file_poll(f));
    CHECK_EQ_INT(1, w->removes);
    platform_api->file_close(f);
    f = platform_api->file_remove("saves/a");
    CHECK_EQ_INT(COG_FILE_NOT_FOUND, platform_api->file_poll(f));
    platform_api->file_close(f);
}

TEST(a_backends_error_on_a_write_or_a_remove_polls_failed_logged_with_the_path) {
    begin();
    test_fs *w = make_rw('W', "saves", 0, "a");
    w->fails = true;
    EXPECT_ERROR("\"saves/a\": a file system failed to remove it");
    cog_file f = platform_api->file_remove("saves/a");
    CHECK_EQ_INT(COG_FILE_FAILED, platform_api->file_poll(f));
    platform_api->file_close(f);
    w->later = true;
    f = platform_api->file_write("saves/b", text_bytes("x"));
    platform_api->file_close(f);
    EXPECT_ERROR("\"saves/b\": a file system failed to write it");
    answer_held(w); // abandoned, still logged
}

TEST(a_write_or_remove_no_read_write_mount_covers_returns_0_sets_the_last_error_and_logs_it) {
    begin();
    make('R', "", 0, "assets/a"); // read-only: not written
    make_rw('W', "saves", 0, nullptr);
    EXPECT_ERROR("platform_api->file_write: \"assets/a\": no read-write mount covers it");
    CHECK_EQ_UINT(0, platform_api->file_write("assets/a", text_bytes("x")).id);
    CHECK_EQ_STR("platform_api->file_write: \"assets/a\": no read-write mount covers it", core_api->get_last_error());
    EXPECT_ERROR("platform_api->file_remove: \"saves2/a\": no read-write mount covers it");
    CHECK_EQ_UINT(0, platform_api->file_remove("saves2/a").id);
    CHECK_EQ_STR("platform_api->file_remove: \"saves2/a\": no read-write mount covers it", core_api->get_last_error());
    CHECK_EQ_STR("", asked);
    CHECK_EQ_UINT(0, cog_file_writes_in_flight());
}

TEST(a_write_or_remove_of_a_path_with_dot_dot_or_a_leading_slash_returns_0_sets_the_last_error_and_logs_it) {
    begin();
    make_rw('W', "", 0, nullptr);
    EXPECT_ERROR("platform_api->file_write: \"../save.dat\": paths may not contain \"..\"");
    CHECK_EQ_UINT(0, platform_api->file_write("../save.dat", text_bytes("x")).id);
    CHECK_EQ_STR("platform_api->file_write: \"../save.dat\": paths may not contain \"..\"", core_api->get_last_error());
    EXPECT_ERROR("platform_api->file_remove: \"/save.dat\": paths may not start with \"/\"");
    CHECK_EQ_UINT(0, platform_api->file_remove("/save.dat").id);
    CHECK_EQ_STR("platform_api->file_remove: \"/save.dat\": paths may not start with \"/\"", core_api->get_last_error());
    EXPECT_ERROR("platform_api->file_list: \"a/../b\": paths may not contain \"..\"");
    CHECK_EQ_UINT(0, platform_api->file_list("a/../b").id);
    EXPECT_ERROR("platform_api->file_write: \"a\": data is NULL with size 3");
    CHECK_EQ_UINT(0, platform_api->file_write("a", (cog_bytes){nullptr, 3}).id);
    CHECK_EQ_STR("", asked);
}

TEST(a_completion_of_a_write_given_to_a_read_and_of_a_read_given_to_a_write_does_nothing_and_fails_the_call) {
    begin();
    test_fs *w = make_rw('W', "", 0, "a.txt");
    w->later = true;
    cog_file read = platform_api->file_read("a.txt");
    cog_file write = platform_api->file_write("b.txt", text_bytes("x"));
    EXPECT_ERROR("platform_api->fs_complete: request 0x");
    EXPECT_ERROR("is a read's");
    platform_api->fs_complete(w->held[0].request, COG_FS_OK);
    EXPECT_ERROR("platform_api->fs_complete_read: request 0x");
    EXPECT_ERROR("is a write's");
    platform_api->fs_complete_read(w->held[1].request, COG_FS_OK, (cog_bytes){});
    CHECK_EQ_INT(COG_FILE_PENDING, platform_api->file_poll(read));
    CHECK_EQ_INT(COG_FILE_PENDING, platform_api->file_poll(write));
    answer_held(w);
    CHECK_EQ_INT(COG_FILE_READY, platform_api->file_poll(read));
    CHECK_EQ_INT(COG_FILE_READY, platform_api->file_poll(write));
    platform_api->file_close(read);
    platform_api->file_close(write);
}

TEST(the_writes_in_flight_reach_zero_only_once_every_write_abandoned_ones_included_has_completed) {
    begin();
    test_fs *w = make_rw('W', "", 0, nullptr);
    w->later = true;
    CHECK_EQ_UINT(0, cog_file_writes_in_flight());
    cog_file a = platform_api->file_write("a", text_bytes("1"));
    cog_file b = platform_api->file_write("b", text_bytes("2"));
    cog_file c = platform_api->file_remove("b"); // answered after b's write
    platform_api->file_close(b);
    CHECK_EQ_UINT(3, cog_file_writes_in_flight());
    answer_first(w);
    CHECK_EQ_UINT(2, cog_file_writes_in_flight());
    answer_first(w);
    CHECK_EQ_UINT(1, cog_file_writes_in_flight());
    answer_first(w);
    CHECK_EQ_UINT(0, cog_file_writes_in_flight());
    CHECK_EQ_INT(2, w->writes);
    CHECK_EQ_INT(1, w->removes);
    platform_api->file_close(a);
    platform_api->file_close(c);
}

TEST(a_read_write_file_system_destroyed_with_a_write_pending_is_destroyed_once_the_write_completes) {
    begin();
    test_fs *w = make_rw('W', "", 0, nullptr);
    w->later = true;
    cog_file f = platform_api->file_write("a", text_bytes("1"));
    destroy(w);
    CHECK_EQ_INT(0, w->destroys);
    EXPECT_ERROR("platform_api->file_write: \"a\": no read-write mount covers it");
    CHECK_EQ_UINT(0, platform_api->file_write("a", text_bytes("2")).id);
    answer_held(w);
    CHECK_EQ_INT(1, w->destroys);
    CHECK_EQ_INT(COG_FILE_READY, platform_api->file_poll(f));
    platform_api->file_close(f);
}

TEST(an_unmounted_read_write_file_system_is_neither_written_nor_read) {
    begin();
    test_fs *w = make_rw('W', "", 0, "a");
    platform_api->fs_rw_unmount(w->rw);
    EXPECT_ERROR("platform_api->file_write: \"a\": no read-write mount covers it");
    CHECK_EQ_UINT(0, platform_api->file_write("a", text_bytes("x")).id);
    cog_file f = platform_api->file_read("a");
    CHECK_EQ_INT(COG_FILE_NOT_FOUND, platform_api->file_poll(f));
    platform_api->file_close(f);
    platform_api->fs_mount_read_write(w->rw, "saves/", 0);
    f = platform_api->file_read("saves/a");
    CHECK_EQ_INT(COG_FILE_READY, platform_api->file_poll(f));
    platform_api->file_close(f);
}

TEST(cog_fs_rw_create_with_a_null_writer_or_one_missing_a_callback_returns_0_and_sets_the_last_error) {
    begin();
    EXPECT_ERROR("platform_api->fs_rw_create: writer is NULL");
    CHECK_EQ_UINT(0, platform_api->fs_rw_create(nullptr, nullptr).id);
    CHECK_EQ_STR("platform_api->fs_rw_create: writer is NULL", core_api->get_last_error());

    const char *missing[] = {"read", "stat", "list", "write", "remove"};
    for (int i = 0; i < 5; i++) {
        cog_fs_writer writer = test_writer;
        if (i == 0) writer.reader.read = nullptr;
        if (i == 1) writer.reader.stat = nullptr;
        if (i == 2) writer.reader.list = nullptr;
        if (i == 3) writer.write = nullptr;
        if (i == 4) writer.remove = nullptr;
        char expected[64];
        snprintf(expected, sizeof expected, "platform_api->fs_rw_create: writer has no %s", missing[i]);
        EXPECT_ERROR(expected);
        CHECK_EQ_UINT(0, platform_api->fs_rw_create(&writer, nullptr).id);
        CHECK_EQ_STR(expected, core_api->get_last_error());
    }
}

TEST(a_writer_without_release_or_destroy_writes_and_is_destroyed) {
    begin();
    static test_fs t = {.letter = 'R'};
    cog_fs_writer writer = {{.read = test_read, .stat = test_stat, .list = test_list}, test_write, test_remove};
    cog_fs_rw fs = platform_api->fs_rw_create(&writer, &t);
    platform_api->fs_mount_read_write(fs, "", 0);
    cog_file f = platform_api->file_write("a", text_bytes("x"));
    CHECK_EQ_INT(COG_FILE_READY, platform_api->file_poll(f));
    platform_api->file_close(f);
    platform_api->fs_rw_destroy(fs);
    CHECK_EQ_INT(1, t.writes);
    CHECK_EQ_INT(0, t.destroys);
}

TEST(read_write_handle_0_is_ignored) {
    begin();
    platform_api->fs_mount_read_write((cog_fs_rw){}, "", 0);
    platform_api->fs_rw_unmount((cog_fs_rw){});
    platform_api->fs_rw_destroy((cog_fs_rw){});
    platform_api->fs_complete((cog_fs_request){}, COG_FS_OK);
    platform_api->fs_complete_list((cog_fs_request){}, COG_FS_OK, nullptr, 0);
    uint32_t count = 99;
    CHECK_EQ_PTR(nullptr, platform_api->file_get_entries((cog_file){}, &count));
    CHECK_EQ_UINT(0, count);
}

TEST(a_destroyed_read_write_file_system_is_stale) {
    begin();
    test_fs *w = make_rw('W', "", 0, nullptr);
    destroy(w);
    EXPECT_ERROR("platform_api->fs_mount_read_write: read-write file system 0x");
    platform_api->fs_mount_read_write(w->rw, "", 0);
    CHECK(strstr(core_api->get_last_error(), "is stale"));
    EXPECT_ERROR("platform_api->fs_rw_unmount: read-write file system 0x");
    platform_api->fs_rw_unmount(w->rw);
    EXPECT_ERROR("platform_api->fs_rw_destroy: read-write file system 0x");
    platform_api->fs_rw_destroy(w->rw);
    CHECK_EQ_INT(1, w->destroys);
}

TEST(a_write_completed_twice_is_stale) {
    begin();
    test_fs *w = make_rw('W', "", 0, nullptr);
    w->later = true;
    cog_file f = platform_api->file_write("a", text_bytes("x"));
    cog_fs_request request = w->held[0].request;
    answer_held(w);
    EXPECT_ERROR("platform_api->fs_complete: file system request 0x");
    platform_api->fs_complete(request, COG_FS_ERROR);
    CHECK_EQ_INT(COG_FILE_READY, platform_api->file_poll(f));
    CHECK_EQ_UINT(0, cog_file_writes_in_flight());
    platform_api->file_close(f);
}

// ---- destroying

TEST(destroy_unmounts_at_once_and_destroys_the_backend_once_after_its_last_request_is_completed_and_released) {
    begin();
    test_fs *a = make('A', "", 0, "a.txt");
    a->later = true;
    cog_file f = platform_api->file_read("a.txt");
    destroy(a);
    CHECK_EQ_INT(0, a->destroys);

    cog_file after = platform_api->file_read("a.txt");
    CHECK_EQ_STR("A", asked);
    CHECK_EQ_INT(COG_FILE_NOT_FOUND, platform_api->file_poll(after));
    platform_api->file_close(after);

    answer_held(a);
    CHECK_EQ_INT(COG_FILE_READY, platform_api->file_poll(f));
    CHECK(data_is(f, "from A"));
    CHECK_EQ_INT(0, a->destroys);
    platform_api->file_close(f);
    CHECK_EQ_INT(1, a->releases);
    CHECK_EQ_INT(1, a->destroys);
}

TEST(a_file_system_destroyed_with_nothing_pending_is_destroyed_at_once) {
    begin();
    test_fs *a = make('A', "", 0, "a.txt");
    cog_file f = platform_api->file_stat("a.txt");
    platform_api->file_close(f);
    destroy(a);
    CHECK_EQ_INT(1, a->destroys);
}

TEST(a_file_system_destroyed_while_a_file_was_abandoned_is_destroyed_once_the_backend_completes) {
    begin();
    test_fs *a = make('A', "", 0, "a.txt");
    a->later = true;
    cog_file f = platform_api->file_read("a.txt");
    platform_api->file_close(f);
    destroy(a);
    CHECK_EQ_INT(0, a->destroys);
    answer_held(a);
    CHECK_EQ_INT(1, a->releases);
    CHECK_EQ_INT(1, a->destroys);
}

// ---- paths

TEST(a_path_with_dot_dot_or_a_leading_slash_returns_0_sets_the_last_error_and_logs_it) {
    begin();
    make('A', "", 0, "save.dat");
    EXPECT_ERROR("platform_api->file_read: \"../save.dat\": paths may not contain \"..\"");
    CHECK_EQ_UINT(0, platform_api->file_read("../save.dat").id);
    CHECK_EQ_STR("platform_api->file_read: \"../save.dat\": paths may not contain \"..\"", core_api->get_last_error());

    EXPECT_ERROR("platform_api->file_stat: \"saves/../save.dat\": paths may not contain \"..\"");
    CHECK_EQ_UINT(0, platform_api->file_stat("saves/../save.dat").id);
    CHECK_EQ_STR("platform_api->file_stat: \"saves/../save.dat\": paths may not contain \"..\"", core_api->get_last_error());

    EXPECT_ERROR("platform_api->file_read: \"/save.dat\": paths may not start with \"/\"");
    CHECK_EQ_UINT(0, platform_api->file_read("/save.dat").id);
    CHECK_EQ_STR("platform_api->file_read: \"/save.dat\": paths may not start with \"/\"", core_api->get_last_error());

    EXPECT_ERROR("platform_api->file_stat: \"/save.dat\": paths may not start with \"/\"");
    CHECK_EQ_UINT(0, platform_api->file_stat("/save.dat").id);

    EXPECT_ERROR("platform_api->file_read: path is NULL");
    CHECK_EQ_UINT(0, platform_api->file_read(nullptr).id);
    CHECK_EQ_STR("", asked);
}

TEST(a_mount_at_a_path_with_dot_dot_or_a_leading_slash_does_nothing_and_reports_it) {
    begin();
    test_fs *a = make('A', "", 0, "a.txt");
    EXPECT_ERROR("platform_api->fs_mount_read_only: \"../up\": paths may not contain \"..\"");
    platform_api->fs_mount_read_only(a->fs, "../up", 0);
    CHECK_EQ_STR("platform_api->fs_mount_read_only: \"../up\": paths may not contain \"..\"", core_api->get_last_error());
    EXPECT_ERROR("platform_api->fs_mount_read_only: \"/abs\": paths may not start with \"/\"");
    platform_api->fs_mount_read_only(a->fs, "/abs", 0);
    EXPECT_ERROR("platform_api->fs_mount_read_only: path is NULL");
    platform_api->fs_mount_read_only(a->fs, nullptr, 0);
    // Still at the root, where it was.
    cog_file f = platform_api->file_read("a.txt");
    CHECK_EQ_INT(COG_FILE_READY, platform_api->file_poll(f));
    platform_api->file_close(f);
}

// ---- creating

TEST(cog_fs_create_with_a_null_reader_or_one_missing_read_stat_or_list_returns_0_and_sets_the_last_error) {
    begin();
    EXPECT_ERROR("platform_api->fs_create: reader is NULL");
    CHECK_EQ_UINT(0, platform_api->fs_create(nullptr, nullptr).id);
    CHECK_EQ_STR("platform_api->fs_create: reader is NULL", core_api->get_last_error());

    cog_fs_reader reader = test_reader;
    reader.read = nullptr;
    EXPECT_ERROR("platform_api->fs_create: reader has no read");
    CHECK_EQ_UINT(0, platform_api->fs_create(&reader, nullptr).id);
    CHECK_EQ_STR("platform_api->fs_create: reader has no read", core_api->get_last_error());

    reader = test_reader;
    reader.stat = nullptr;
    EXPECT_ERROR("platform_api->fs_create: reader has no stat");
    CHECK_EQ_UINT(0, platform_api->fs_create(&reader, nullptr).id);

    reader = test_reader;
    reader.list = nullptr;
    EXPECT_ERROR("platform_api->fs_create: reader has no list");
    CHECK_EQ_UINT(0, platform_api->fs_create(&reader, nullptr).id);
}

TEST(a_reader_without_release_or_destroy_reads_closes_and_is_destroyed) {
    begin();
    static test_fs t = {.letter = 'R', .file = "a.txt", .content = "from R"};
    cog_fs_reader reader = {.read = test_read, .stat = test_stat, .list = test_list};
    cog_fs fs = platform_api->fs_create(&reader, &t);
    platform_api->fs_mount_read_only(fs, "", 0);
    cog_file f = platform_api->file_read("a.txt");
    CHECK(data_is(f, "from R"));
    platform_api->file_close(f);
    platform_api->fs_destroy(fs);
    CHECK_EQ_INT(0, t.releases);
    CHECK_EQ_INT(0, t.destroys);
}

// ---- handle 0 and stale handles

TEST(handle_0_is_ignored_and_polls_failed) {
    begin();
    cog_file none = {};
    CHECK_EQ_INT(COG_FILE_FAILED, platform_api->file_poll(none));
    CHECK_EQ_UINT(0, platform_api->file_get_data(none).size);
    CHECK_EQ_UINT(0, platform_api->file_get_info(none).size);
    platform_api->file_close(none);
    platform_api->fs_mount_read_only((cog_fs){}, "", 0);
    platform_api->fs_unmount((cog_fs){});
    platform_api->fs_destroy((cog_fs){});
    platform_api->fs_complete_read((cog_fs_request){}, COG_FS_OK, (cog_bytes){});
    platform_api->fs_complete_stat((cog_fs_request){}, COG_FS_OK, (cog_fs_entry){});
}

TEST(a_closed_file_is_stale) {
    begin();
    make('A', "", 0, "a.txt");
    cog_file f = platform_api->file_read("a.txt");
    platform_api->file_close(f);
    EXPECT_ERROR("platform_api->file_poll: file 0x");
    CHECK_EQ_INT(COG_FILE_FAILED, platform_api->file_poll(f));
    EXPECT_ERROR("platform_api->file_close: file 0x");
    platform_api->file_close(f);
    EXPECT_ERROR("platform_api->file_get_data: file 0x");
    CHECK_EQ_UINT(0, platform_api->file_get_data(f).size);
    CHECK(strstr(core_api->get_last_error(), "is stale"));
}

TEST(a_destroyed_file_system_is_stale) {
    begin();
    test_fs *a = make('A', "", 0, nullptr);
    destroy(a);
    EXPECT_ERROR("platform_api->fs_mount_read_only: file system 0x");
    platform_api->fs_mount_read_only(a->fs, "", 0);
    CHECK(strstr(core_api->get_last_error(), "is stale"));
    EXPECT_ERROR("platform_api->fs_unmount: file system 0x");
    platform_api->fs_unmount(a->fs);
    EXPECT_ERROR("platform_api->fs_destroy: file system 0x");
    platform_api->fs_destroy(a->fs);
    CHECK_EQ_INT(1, a->destroys);
}

TEST(a_request_completed_twice_is_stale) {
    begin();
    test_fs *a = make('A', "", 0, "a.txt");
    a->later = true;
    cog_file f = platform_api->file_read("a.txt");
    cog_fs_request request = a->held[0].request;
    answer_held(a);
    EXPECT_ERROR("platform_api->fs_complete_read: file system request 0x");
    platform_api->fs_complete_read(request, COG_FS_NOT_FOUND, (cog_bytes){});
    CHECK(strstr(core_api->get_last_error(), "is stale"));
    CHECK_EQ_INT(COG_FILE_READY, platform_api->file_poll(f));
    platform_api->file_close(f);
    CHECK_EQ_INT(1, a->releases);
}

// A log sink that reaches the file space as it hears each error, as one writing a log file would.
static int sink_heard;

static void sink_polling(void *, cog_log_level level, const char *) {
    if (level < COG_LOG_ERROR) return;
    sink_heard++;
    platform_api->file_poll((cog_file){});
}

TEST(a_stale_use_is_logged_once_the_file_space_lets_go_so_a_log_sink_may_reach_it) {
    begin();
    test_fs *a = make('A', "", 0, "a.txt");
    a->later = true;
    cog_file f = platform_api->file_read("a.txt");
    cog_fs_request request = a->held[0].request;
    answer_held(a);
    platform_api->file_close(f);
    destroy(a);
    sink_heard = 0;
    core_api->on_log(sink_polling, nullptr);
    CHECK_EQ_INT(COG_FILE_FAILED, platform_api->file_poll(f));
    platform_api->file_close(f);
    platform_api->fs_complete_read(request, COG_FS_OK, (cog_bytes){});
    platform_api->fs_unmount(a->fs);
    CHECK_EQ_INT(4, sink_heard);
}

// ---- threads

#if !defined(__wasm__) && !defined(COG_SINGLE_THREAD)
// The file system the helper threads answer for.
static test_fs *answered;

static thread_local bool on_helper;
static bool asked_on_helper;

static void answer_on_helper(int) {
    on_helper = true;
    answer_held(answered);
}

static void note_thread(void *payload, cog_fs_request request, const char *path) {
    asked_on_helper = on_helper;
    test_read(payload, request, path);
}

constexpr int rounds = 2000;
static _Atomic int wrong;

// Thread 0 reads and closes, half of the files before they complete; the others complete the requests as they come.
static void churn(int index) {
    if (index == 0) {
        for (int i = 0; i < rounds; i++) {
            cog_file f = platform_api->file_read("a.txt");
            if (i % 2) {
                platform_api->file_close(f);
                continue;
            }
            cog_file_state state;
            while ((state = platform_api->file_poll(f)) == COG_FILE_PENDING) {}
            if (state != COG_FILE_READY || !data_is(f, "from A")) wrong++;
            platform_api->file_close(f);
        }
        return;
    }
    for (;;) {
        answer_held(answered);
        core_api->mutex_lock(&answered->mutex);
        bool done = answered->releases == rounds;
        core_api->mutex_unlock(&answered->mutex);
        if (done) return;
    }
}

// Thread 0 writes and closes, half of the writes before they complete; the others complete them as they come.
static void churn_writes(int index) {
    if (index == 0) {
        for (int i = 0; i < rounds; i++) {
            cog_file f = platform_api->file_write("saves/a", text_bytes("x"));
            if (i % 2) {
                platform_api->file_close(f);
                continue;
            }
            cog_file_state state;
            while ((state = platform_api->file_poll(f)) == COG_FILE_PENDING) {}
            if (state != COG_FILE_READY) wrong++;
            platform_api->file_close(f);
        }
        return;
    }
    for (;;) {
        answer_held(answered);
        core_api->mutex_lock(&answered->mutex);
        bool done = answered->writes == rounds;
        core_api->mutex_unlock(&answered->mutex);
        if (done) return;
    }
}
#endif

TEST(a_backend_completing_on_another_thread_asks_the_next_mount_there) {
#if defined(__wasm__)
    SKIP("no threads on the web");
#elif defined(COG_SINGLE_THREAD)
    SKIP("single-thread mode runs on one thread, its mutex doing nothing");
#else
    begin();
    test_fs *a = make('A', "", 0, "a.txt");
    cog_fs_reader reader = test_reader;
    reader.read = note_thread;
    platform_api->fs_destroy(a->fs);
    a->fs = platform_api->fs_create(&reader, a);
    platform_api->fs_mount_read_only(a->fs, "", 0);
    test_fs *b = make('B', "", 10, nullptr);
    b->later = true;
    answered = b;
    asked_on_helper = false;
    cog_file f = platform_api->file_read("a.txt");
    CHECK(run_threads(1, answer_on_helper));
    CHECK(asked_on_helper);
    CHECK_EQ_STR("BA", asked);
    CHECK(data_is(f, "from A"));
    platform_api->file_close(f);
#endif
}

TEST(files_read_and_closed_on_one_thread_while_others_complete_them_are_each_released_once) {
#if defined(__wasm__)
    SKIP("no threads on the web");
#elif defined(COG_SINGLE_THREAD)
    SKIP("single-thread mode runs on one thread, its mutex doing nothing");
#else
    begin();
    answered = make('A', "", 0, "a.txt");
    answered->later = true;
    wrong = 0;
    CHECK(run_threads(3, churn));
    CHECK_EQ_INT(0, wrong);
    CHECK_EQ_INT(rounds, answered->releases);
    destroy(answered);
    CHECK_EQ_INT(1, answered->destroys);
#endif
}

TEST(writes_closed_on_one_thread_while_others_complete_them_all_complete_and_leave_none_in_flight) {
#if defined(__wasm__)
    SKIP("no threads on the web");
#elif defined(COG_SINGLE_THREAD)
    SKIP("single-thread mode runs on one thread, its mutex doing nothing");
#else
    begin();
    answered = make_rw('W', "saves", 0, nullptr);
    answered->later = true;
    wrong = 0;
    CHECK(run_threads(3, churn_writes));
    CHECK_EQ_INT(0, wrong);
    CHECK_EQ_INT(rounds, answered->writes);
    CHECK_EQ_UINT(0, cog_file_writes_in_flight());
    destroy(answered);
    CHECK_EQ_INT(1, answered->destroys);
#endif
}
