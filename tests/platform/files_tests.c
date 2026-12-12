// The file space: mounts asked by priority, reads and stats through them, game file systems completing at once and
// later, destroying, path checks and stale handles, through cog.h.

// threads.h's nanosleep, which glibc declares under -std=c23 only when asked, before the first header.
#define _DEFAULT_SOURCE

#include "test.h"

#include "cog.h"
#include "core/threads.h"

#include <stdio.h>
#include <string.h>

// ---- a game file system, as a game would write one

typedef enum asked_for { asked_read, asked_stat } asked_for;

// How many requests a file system completing later holds at once; past that, it answers at once.
constexpr int held_capacity = 16;

typedef struct held_request {
    cog_fs_request request;
    asked_for what;
    char path[64];
} held_request;

typedef struct test_fs {
    char letter;             // what it adds to asked, the order the mounts were asked in
    const char *file;        // the file it has, by path under its mount, or NULL
    const char *directory;   // a directory it has, or NULL
    bool later;              // holds its requests for answer_held instead of answering inside the call
    bool fails;              // answers every request COG_FS_ERROR
    char content[16];        // every file's bytes: "from " and its letter
    cog_fs fs;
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

static void answer(test_fs *t, cog_fs_request request, asked_for what, const char *path) {
    bool directory = t->directory && strcmp(t->directory, path) == 0;
    cog_fs_result result = t->fails                                          ? COG_FS_ERROR
                           : (t->file && strcmp(t->file, path) == 0) || (what == asked_stat && directory) ? COG_FS_OK
                                                                               : COG_FS_NOT_FOUND;
    if (what == asked_read) {
        cog_bytes data = result == COG_FS_OK ? (cog_bytes){t->content, strlen(t->content)} : (cog_bytes){};
        cog_fs_complete_read(request, result, data);
    } else {
        cog_fs_entry info = {.name = "a name stat leaves out", .is_directory = directory};
        if (result == COG_FS_OK && !directory) info.size = strlen(t->content);
        cog_fs_complete_stat(request, result, info);
    }
}

static void ask(test_fs *t, cog_fs_request request, asked_for what, const char *path) {
    cog_mutex_lock(&t->mutex);
    size_t n = strlen(asked);
    if (n + 1 < sizeof asked) {
        asked[n] = t->letter;
        asked[n + 1] = '\0';
    }
    snprintf(t->last_path, sizeof t->last_path, "%s", path);
    bool hold = t->later && t->held_count < held_capacity;
    if (hold) {
        held_request *h = &t->held[t->held_count++];
        *h = (held_request){request, what, ""};
        snprintf(h->path, sizeof h->path, "%s", path);
    }
    cog_mutex_unlock(&t->mutex);
    if (!hold) answer(t, request, what, path);
}

static void test_read(void *payload, cog_fs_request request, const char *path) {
    ask(payload, request, asked_read, path);
}

static void test_stat(void *payload, cog_fs_request request, const char *path) {
    ask(payload, request, asked_stat, path);
}

static void test_list(void *, cog_fs_request, const char *) {}

static void test_release(void *payload, cog_fs_request request) {
    test_fs *t = payload;
    cog_mutex_lock(&t->mutex);
    t->releases++;
    t->released = request;
    cog_mutex_unlock(&t->mutex);
}

static void test_destroy(void *payload) {
    ((test_fs *)payload)->destroys++;
}

static const cog_fs_reader test_reader = {test_read, test_stat, test_list, test_release, test_destroy};

// Answers the requests t holds, oldest first, as it would have at once.
static void answer_held(test_fs *t) {
    cog_mutex_lock(&t->mutex);
    held_request held[held_capacity];
    int count = t->held_count;
    memcpy(held, t->held, sizeof held);
    t->held_count = 0;
    cog_mutex_unlock(&t->mutex);
    for (int i = 0; i < count; i++) answer(t, held[i].request, held[i].what, held[i].path);
}

// The test file systems, each test's own: begin destroys those an earlier test left, so its mounts never leak into
// the next test.
static test_fs pool[4];
static bool alive[4];

static void begin(void) {
    for (int i = 0; i < 4; i++)
        if (alive[i]) cog_fs_destroy(pool[i].fs);
    memset(pool, 0, sizeof pool);
    memset(alive, 0, sizeof alive);
    asked[0] = '\0';
}

// A new game file system with the letter and the files, mounted at mount_path with priority.
static test_fs *make(char letter, const char *mount_path, int32_t priority, const char *file) {
    int i = 0;
    while (alive[i]) i++;
    test_fs *t = &pool[i];
    *t = (test_fs){.letter = letter, .file = file};
    snprintf(t->content, sizeof t->content, "from %c", letter);
    t->fs = cog_fs_create(&test_reader, t);
    alive[i] = true;
    cog_fs_mount_read_only(t->fs, mount_path, priority);
    return t;
}

static void destroy(test_fs *t) {
    cog_fs_destroy(t->fs);
    alive[t - pool] = false;
}

static bool data_is(cog_file f, const char *expected) {
    cog_bytes data = cog_file_get_data(f);
    return data.size == strlen(expected) && memcmp(data.ptr, expected, data.size) == 0;
}

// ---- priority

TEST(root_mounts_at_0_10_and_10_are_asked_the_later_10_first_then_the_earlier_10_then_0) {
    begin();
    make('A', "", 0, nullptr);
    make('B', "", 10, nullptr);
    make('C', "", 10, nullptr);
    cog_file f = cog_file_read("missing.txt");
    CHECK(f.id != 0);
    CHECK_EQ_STR("CBA", asked);
    CHECK_EQ_INT(COG_FILE_NOT_FOUND, cog_file_poll(f));
    cog_file_close(f);
}

TEST(the_first_mount_that_has_the_file_answers_and_those_after_it_are_not_asked) {
    begin();
    make('A', "", 0, "a.txt");
    make('B', "", 10, "a.txt");
    make('C', "", 10, nullptr);
    cog_file f = cog_file_read("a.txt");
    CHECK_EQ_STR("CB", asked);
    CHECK_EQ_INT(COG_FILE_READY, cog_file_poll(f));
    CHECK(data_is(f, "from B"));
    cog_file_close(f);
}

TEST(mounting_a_file_system_again_moves_it_and_makes_it_the_later_mount) {
    begin();
    test_fs *a = make('A', "", 10, "a.txt");
    make('B', "", 10, "a.txt");
    cog_fs_mount_read_only(a->fs, "", 10);
    cog_file f = cog_file_read("a.txt");
    CHECK_EQ_STR("A", asked);
    CHECK(data_is(f, "from A"));
    cog_file_close(f);
    // Moved, not mounted twice: read under its new path only.
    cog_fs_mount_read_only(a->fs, "mods", 10);
    asked[0] = '\0';
    f = cog_file_read("a.txt");
    CHECK_EQ_STR("B", asked);
    cog_file_close(f);
}

TEST(an_unmounted_file_system_is_not_asked) {
    begin();
    test_fs *a = make('A', "", 0, "a.txt");
    cog_fs_unmount(a->fs);
    cog_file f = cog_file_read("a.txt");
    CHECK_EQ_STR("", asked);
    CHECK_EQ_INT(COG_FILE_NOT_FOUND, cog_file_poll(f));
    cog_file_close(f);
    cog_fs_unmount(a->fs); // not mounted: nothing
}

// ---- mount paths

TEST(a_mount_gets_the_path_under_its_mount_path_matched_by_whole_components) {
    begin();
    test_fs *saves = make('S', "saves", 0, "a");
    cog_file f = cog_file_read("saves/a");
    CHECK_EQ_STR("S", asked);
    CHECK_EQ_STR("a", saves->last_path);
    CHECK(data_is(f, "from S"));
    cog_file_close(f);

    asked[0] = '\0';
    f = cog_file_read("saves2/a");
    CHECK_EQ_STR("", asked);
    CHECK_EQ_INT(COG_FILE_NOT_FOUND, cog_file_poll(f));
    cog_file_close(f);

    // The mount path itself is its file system's root.
    f = cog_file_stat("saves");
    CHECK_EQ_STR("S", asked);
    CHECK_EQ_STR("", saves->last_path);
    cog_file_close(f);
}

TEST(a_mount_path_with_a_trailing_slash_covers_the_same_paths) {
    begin();
    test_fs *saves = make('S', "saves/", 0, "slot1.bin");
    cog_file f = cog_file_read("saves/slot1.bin");
    CHECK_EQ_STR("slot1.bin", saves->last_path);
    CHECK_EQ_INT(COG_FILE_READY, cog_file_poll(f));
    cog_file_close(f);
}

TEST(a_path_no_mount_covers_is_not_found_unlogged) {
    begin();
    make('S', "saves", 0, "a");
    cog_file f = cog_file_read("assets/a");
    CHECK(f.id != 0);
    CHECK_EQ_STR("", asked);
    CHECK_EQ_INT(COG_FILE_NOT_FOUND, cog_file_poll(f));
    cog_file_close(f);
}

// ---- results

TEST(a_mounts_error_ends_the_search_and_fails_the_file_logged_with_its_path) {
    begin();
    make('A', "", 0, "a.txt");
    test_fs *b = make('B', "", 10, "a.txt");
    b->fails = true;
    EXPECT_ERROR("\"a.txt\": a file system failed to read it");
    cog_file f = cog_file_read("a.txt");
    CHECK_EQ_STR("B", asked);
    CHECK_EQ_INT(COG_FILE_FAILED, cog_file_poll(f));
    CHECK_EQ_UINT(0, cog_file_get_data(f).size);
    cog_file_close(f);
    CHECK_EQ_INT(0, b->releases);
}

TEST(read_data_points_at_the_backends_bytes_until_close_calls_release_once) {
    begin();
    test_fs *a = make('A', "", 0, "a.txt");
    cog_file f = cog_file_read("a.txt");
    CHECK_EQ_INT(COG_FILE_READY, cog_file_poll(f));
    CHECK_EQ_PTR(a->content, cog_file_get_data(f).ptr);
    CHECK_EQ_UINT(6, cog_file_get_data(f).size);
    CHECK_EQ_INT(0, a->releases);
    cog_file_close(f);
    CHECK_EQ_INT(1, a->releases);
}

TEST(release_gets_the_request_that_handed_the_data_over) {
    begin();
    test_fs *a = make('A', "", 0, "a.txt");
    a->later = true;
    cog_file f = cog_file_read("a.txt");
    cog_fs_request request = a->held[0].request;
    answer_held(a);
    cog_file_close(f);
    CHECK_EQ_UINT(request.id, a->released.id);
}

TEST(a_stats_info_has_no_name_and_gives_the_kind_and_the_size) {
    begin();
    test_fs *a = make('A', "", 0, "a.txt");
    a->directory = "dir";
    cog_file f = cog_file_stat("a.txt");
    CHECK_EQ_INT(COG_FILE_READY, cog_file_poll(f));
    cog_fs_entry info = cog_file_get_info(f);
    CHECK_EQ_PTR(nullptr, info.name);
    CHECK(!info.is_directory);
    CHECK_EQ_UINT(6, info.size);
    cog_file_close(f);

    f = cog_file_stat("dir");
    info = cog_file_get_info(f);
    CHECK_EQ_PTR(nullptr, info.name);
    CHECK(info.is_directory);
    CHECK_EQ_UINT(0, info.size);
    cog_file_close(f);
    // A stat holds no data.
    CHECK_EQ_INT(0, a->releases);
}

TEST(a_stat_is_not_found_where_no_mount_has_the_path) {
    begin();
    make('A', "", 0, "a.txt");
    cog_file f = cog_file_stat("b.txt");
    CHECK_EQ_INT(COG_FILE_NOT_FOUND, cog_file_poll(f));
    cog_file_close(f);
}

TEST(a_reads_data_asked_of_a_stat_and_a_stats_info_of_a_read_fail_the_call) {
    begin();
    make('A', "", 0, "a.txt");
    cog_file read = cog_file_read("a.txt");
    cog_file stat = cog_file_stat("a.txt");
    EXPECT_ERROR("cog_file_get_info: file 0x");
    EXPECT_ERROR("is a read, not a stat");
    cog_fs_entry info = cog_file_get_info(read);
    CHECK(!info.is_directory && info.size == 0);
    EXPECT_ERROR("cog_file_get_data: file 0x");
    CHECK_EQ_UINT(0, cog_file_get_data(stat).size);
    cog_file_close(read);
    cog_file_close(stat);
}

// ---- completing later

TEST(a_file_is_pending_until_its_backend_completes_later) {
    begin();
    test_fs *a = make('A', "", 0, "a.txt");
    a->later = true;
    cog_file f = cog_file_read("a.txt");
    CHECK_EQ_INT(COG_FILE_PENDING, cog_file_poll(f));
    CHECK_EQ_UINT(0, cog_file_get_data(f).size);
    answer_held(a);
    CHECK_EQ_INT(COG_FILE_READY, cog_file_poll(f));
    CHECK(data_is(f, "from A"));
    cog_file_close(f);
    CHECK_EQ_INT(1, a->releases);
}

TEST(a_not_found_completed_later_asks_the_next_mount_from_there) {
    begin();
    make('A', "", 0, "a.txt");
    test_fs *b = make('B', "", 10, nullptr);
    b->later = true;
    cog_file f = cog_file_read("a.txt");
    CHECK_EQ_STR("B", asked);
    CHECK_EQ_INT(COG_FILE_PENDING, cog_file_poll(f));
    answer_held(b);
    CHECK_EQ_STR("BA", asked);
    CHECK(data_is(f, "from A"));
    cog_file_close(f);
}

TEST(a_mount_made_while_a_file_is_pending_is_asked_when_it_comes_after_the_one_asked) {
    begin();
    test_fs *b = make('B', "", 10, nullptr);
    b->later = true;
    cog_file f = cog_file_read("a.txt");
    make('C', "", 20, "a.txt"); // before B: not asked
    make('A', "", 0, "a.txt");  // after B: asked next
    answer_held(b);
    CHECK_EQ_STR("BA", asked);
    CHECK(data_is(f, "from A"));
    cog_file_close(f);
}

TEST(a_pending_file_closed_is_abandoned_and_its_data_released_when_the_backend_completes) {
    begin();
    test_fs *a = make('A', "", 0, "a.txt");
    a->later = true;
    cog_file f = cog_file_read("a.txt");
    cog_file_close(f);
    CHECK_EQ_INT(0, a->releases);
    answer_held(a);
    CHECK_EQ_INT(1, a->releases);
}

TEST(a_pending_file_closed_and_then_not_found_asks_no_further_mount) {
    begin();
    make('A', "", 0, "a.txt");
    test_fs *b = make('B', "", 10, nullptr);
    b->later = true;
    cog_file f = cog_file_read("a.txt");
    cog_file_close(f);
    answer_held(b);
    CHECK_EQ_STR("B", asked);
}

TEST(a_pending_file_closed_and_then_failed_is_still_logged) {
    begin();
    test_fs *a = make('A', "", 0, "a.txt");
    a->later = true;
    a->fails = true;
    cog_file f = cog_file_stat("a.txt");
    cog_file_close(f);
    EXPECT_ERROR("\"a.txt\": a file system failed to stat it");
    answer_held(a);
}

TEST(a_completion_of_the_other_kind_does_nothing_and_fails_the_call) {
    begin();
    test_fs *a = make('A', "", 0, "a.txt");
    a->later = true;
    cog_file f = cog_file_read("a.txt");
    EXPECT_ERROR("cog_fs_complete_stat: request 0x");
    EXPECT_ERROR("is a read's");
    cog_fs_complete_stat(a->held[0].request, COG_FS_OK, (cog_fs_entry){});
    CHECK_EQ_INT(COG_FILE_PENDING, cog_file_poll(f));
    answer_held(a);
    CHECK_EQ_INT(COG_FILE_READY, cog_file_poll(f));
    cog_file_close(f);
}

TEST(a_result_that_is_no_cog_fs_result_does_nothing_and_fails_the_call) {
    begin();
    test_fs *a = make('A', "", 0, "a.txt");
    a->later = true;
    cog_file f = cog_file_read("a.txt");
    EXPECT_ERROR("cog_fs_complete_read: result 7 is not a cog_fs_result");
    cog_fs_complete_read(a->held[0].request, (cog_fs_result)7, (cog_bytes){});
    CHECK_EQ_INT(COG_FILE_PENDING, cog_file_poll(f));
    answer_held(a);
    cog_file_close(f);
}

// ---- destroying

TEST(destroy_unmounts_at_once_and_destroys_the_backend_once_after_its_last_request_is_completed_and_released) {
    begin();
    test_fs *a = make('A', "", 0, "a.txt");
    a->later = true;
    cog_file f = cog_file_read("a.txt");
    destroy(a);
    CHECK_EQ_INT(0, a->destroys);

    cog_file after = cog_file_read("a.txt");
    CHECK_EQ_STR("A", asked);
    CHECK_EQ_INT(COG_FILE_NOT_FOUND, cog_file_poll(after));
    cog_file_close(after);

    answer_held(a);
    CHECK_EQ_INT(COG_FILE_READY, cog_file_poll(f));
    CHECK(data_is(f, "from A"));
    CHECK_EQ_INT(0, a->destroys);
    cog_file_close(f);
    CHECK_EQ_INT(1, a->releases);
    CHECK_EQ_INT(1, a->destroys);
}

TEST(a_file_system_destroyed_with_nothing_pending_is_destroyed_at_once) {
    begin();
    test_fs *a = make('A', "", 0, "a.txt");
    cog_file f = cog_file_stat("a.txt");
    cog_file_close(f);
    destroy(a);
    CHECK_EQ_INT(1, a->destroys);
}

TEST(a_file_system_destroyed_while_a_file_was_abandoned_is_destroyed_once_the_backend_completes) {
    begin();
    test_fs *a = make('A', "", 0, "a.txt");
    a->later = true;
    cog_file f = cog_file_read("a.txt");
    cog_file_close(f);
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
    EXPECT_ERROR("cog_file_read: \"../save.dat\": paths may not contain \"..\"");
    CHECK_EQ_UINT(0, cog_file_read("../save.dat").id);
    CHECK_EQ_STR("cog_file_read: \"../save.dat\": paths may not contain \"..\"", cog_get_last_error());

    EXPECT_ERROR("cog_file_stat: \"saves/../save.dat\": paths may not contain \"..\"");
    CHECK_EQ_UINT(0, cog_file_stat("saves/../save.dat").id);
    CHECK_EQ_STR("cog_file_stat: \"saves/../save.dat\": paths may not contain \"..\"", cog_get_last_error());

    EXPECT_ERROR("cog_file_read: \"/save.dat\": paths may not start with \"/\"");
    CHECK_EQ_UINT(0, cog_file_read("/save.dat").id);
    CHECK_EQ_STR("cog_file_read: \"/save.dat\": paths may not start with \"/\"", cog_get_last_error());

    EXPECT_ERROR("cog_file_stat: \"/save.dat\": paths may not start with \"/\"");
    CHECK_EQ_UINT(0, cog_file_stat("/save.dat").id);

    EXPECT_ERROR("cog_file_read: path is NULL");
    CHECK_EQ_UINT(0, cog_file_read(nullptr).id);
    CHECK_EQ_STR("", asked);
}

TEST(a_mount_at_a_path_with_dot_dot_or_a_leading_slash_does_nothing_and_reports_it) {
    begin();
    test_fs *a = make('A', "", 0, "a.txt");
    EXPECT_ERROR("cog_fs_mount_read_only: \"../up\": paths may not contain \"..\"");
    cog_fs_mount_read_only(a->fs, "../up", 0);
    CHECK_EQ_STR("cog_fs_mount_read_only: \"../up\": paths may not contain \"..\"", cog_get_last_error());
    EXPECT_ERROR("cog_fs_mount_read_only: \"/abs\": paths may not start with \"/\"");
    cog_fs_mount_read_only(a->fs, "/abs", 0);
    EXPECT_ERROR("cog_fs_mount_read_only: path is NULL");
    cog_fs_mount_read_only(a->fs, nullptr, 0);
    // Still at the root, where it was.
    cog_file f = cog_file_read("a.txt");
    CHECK_EQ_INT(COG_FILE_READY, cog_file_poll(f));
    cog_file_close(f);
}

// ---- creating

TEST(cog_fs_create_with_a_null_reader_or_one_missing_read_stat_or_list_returns_0_and_sets_the_last_error) {
    begin();
    EXPECT_ERROR("cog_fs_create: reader is NULL");
    CHECK_EQ_UINT(0, cog_fs_create(nullptr, nullptr).id);
    CHECK_EQ_STR("cog_fs_create: reader is NULL", cog_get_last_error());

    cog_fs_reader reader = test_reader;
    reader.read = nullptr;
    EXPECT_ERROR("cog_fs_create: reader has no read");
    CHECK_EQ_UINT(0, cog_fs_create(&reader, nullptr).id);
    CHECK_EQ_STR("cog_fs_create: reader has no read", cog_get_last_error());

    reader = test_reader;
    reader.stat = nullptr;
    EXPECT_ERROR("cog_fs_create: reader has no stat");
    CHECK_EQ_UINT(0, cog_fs_create(&reader, nullptr).id);

    reader = test_reader;
    reader.list = nullptr;
    EXPECT_ERROR("cog_fs_create: reader has no list");
    CHECK_EQ_UINT(0, cog_fs_create(&reader, nullptr).id);
}

TEST(a_reader_without_release_or_destroy_reads_closes_and_is_destroyed) {
    begin();
    static test_fs t = {.letter = 'R', .file = "a.txt", .content = "from R"};
    cog_fs_reader reader = {.read = test_read, .stat = test_stat, .list = test_list};
    cog_fs fs = cog_fs_create(&reader, &t);
    cog_fs_mount_read_only(fs, "", 0);
    cog_file f = cog_file_read("a.txt");
    CHECK(data_is(f, "from R"));
    cog_file_close(f);
    cog_fs_destroy(fs);
    CHECK_EQ_INT(0, t.releases);
    CHECK_EQ_INT(0, t.destroys);
}

// ---- handle 0 and stale handles

TEST(handle_0_is_ignored_and_polls_failed) {
    begin();
    cog_file none = {};
    CHECK_EQ_INT(COG_FILE_FAILED, cog_file_poll(none));
    CHECK_EQ_UINT(0, cog_file_get_data(none).size);
    CHECK_EQ_UINT(0, cog_file_get_info(none).size);
    cog_file_close(none);
    cog_fs_mount_read_only((cog_fs){}, "", 0);
    cog_fs_unmount((cog_fs){});
    cog_fs_destroy((cog_fs){});
    cog_fs_complete_read((cog_fs_request){}, COG_FS_OK, (cog_bytes){});
    cog_fs_complete_stat((cog_fs_request){}, COG_FS_OK, (cog_fs_entry){});
}

TEST(a_closed_file_is_stale) {
    begin();
    make('A', "", 0, "a.txt");
    cog_file f = cog_file_read("a.txt");
    cog_file_close(f);
    EXPECT_ERROR("cog_file_poll: file 0x");
    CHECK_EQ_INT(COG_FILE_FAILED, cog_file_poll(f));
    EXPECT_ERROR("cog_file_close: file 0x");
    cog_file_close(f);
    EXPECT_ERROR("cog_file_get_data: file 0x");
    CHECK_EQ_UINT(0, cog_file_get_data(f).size);
    CHECK(strstr(cog_get_last_error(), "is stale"));
}

TEST(a_destroyed_file_system_is_stale) {
    begin();
    test_fs *a = make('A', "", 0, nullptr);
    destroy(a);
    EXPECT_ERROR("cog_fs_mount_read_only: file system 0x");
    cog_fs_mount_read_only(a->fs, "", 0);
    CHECK(strstr(cog_get_last_error(), "is stale"));
    EXPECT_ERROR("cog_fs_unmount: file system 0x");
    cog_fs_unmount(a->fs);
    EXPECT_ERROR("cog_fs_destroy: file system 0x");
    cog_fs_destroy(a->fs);
    CHECK_EQ_INT(1, a->destroys);
}

TEST(a_request_completed_twice_is_stale) {
    begin();
    test_fs *a = make('A', "", 0, "a.txt");
    a->later = true;
    cog_file f = cog_file_read("a.txt");
    cog_fs_request request = a->held[0].request;
    answer_held(a);
    EXPECT_ERROR("cog_fs_complete_read: file system request 0x");
    cog_fs_complete_read(request, COG_FS_NOT_FOUND, (cog_bytes){});
    CHECK(strstr(cog_get_last_error(), "is stale"));
    CHECK_EQ_INT(COG_FILE_READY, cog_file_poll(f));
    cog_file_close(f);
    CHECK_EQ_INT(1, a->releases);
}

// A log sink that reaches the file space as it hears each error, as one writing a log file would.
static int sink_heard;

static void sink_polling(void *, cog_log_level level, const char *) {
    if (level < COG_LOG_ERROR) return;
    sink_heard++;
    cog_file_poll((cog_file){});
}

TEST(a_stale_use_is_logged_once_the_file_space_lets_go_so_a_log_sink_may_reach_it) {
    begin();
    test_fs *a = make('A', "", 0, "a.txt");
    a->later = true;
    cog_file f = cog_file_read("a.txt");
    cog_fs_request request = a->held[0].request;
    answer_held(a);
    cog_file_close(f);
    destroy(a);
    sink_heard = 0;
    cog_on_log(sink_polling, nullptr);
    CHECK_EQ_INT(COG_FILE_FAILED, cog_file_poll(f));
    cog_file_close(f);
    cog_fs_complete_read(request, COG_FS_OK, (cog_bytes){});
    cog_fs_unmount(a->fs);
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
            cog_file f = cog_file_read("a.txt");
            if (i % 2) {
                cog_file_close(f);
                continue;
            }
            cog_file_state state;
            while ((state = cog_file_poll(f)) == COG_FILE_PENDING) {}
            if (state != COG_FILE_READY || !data_is(f, "from A")) wrong++;
            cog_file_close(f);
        }
        return;
    }
    for (;;) {
        answer_held(answered);
        cog_mutex_lock(&answered->mutex);
        bool done = answered->releases == rounds;
        cog_mutex_unlock(&answered->mutex);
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
    cog_fs_destroy(a->fs);
    a->fs = cog_fs_create(&reader, a);
    cog_fs_mount_read_only(a->fs, "", 0);
    test_fs *b = make('B', "", 10, nullptr);
    b->later = true;
    answered = b;
    asked_on_helper = false;
    cog_file f = cog_file_read("a.txt");
    CHECK(run_threads(1, answer_on_helper));
    CHECK(asked_on_helper);
    CHECK_EQ_STR("BA", asked);
    CHECK(data_is(f, "from A"));
    cog_file_close(f);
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
