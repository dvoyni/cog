// The disk file systems on the web: the read-only disk over HTTP, reading what the runner serves beside the page
// (tests/platform/served, its data/ packed into data.pack), and the read-write disk in IndexedDB.
//
// The browser answers a fetch or an IndexedDB request only once the game gives control back, so each test runs in a
// child stepping cog_test_run's frames, offscreen, until its files settle. A child keeps the errors it hears, which it
// checks, so that none goes unseen.

#include "test.h"

#include "cog.h"

#include <stdio.h>
#include <string.h>

#if defined(__wasm__)

// ---- running a child

static void (*scenario)(void);

static int run_scenario(void *) {
    scenario();
    return 0;
}

// Runs body in an offscreen cog_test_run, the default mount unmounted unless keep_default_mount.
static void run_offscreen(void (*body)(void), bool keep_default_mount) {
    if (!keep_default_mount) fs_api->unmount(fs_api->get_default());
    scenario = body;
    cog_test_run(&(cog_test_desc){.offscreen = true}, run_scenario, nullptr);
}

static void check_child(const struct test_child *child) {
    if (child->exit_code != 0) printf("%s", child->output);
    CHECK_EQ_INT(0, child->exit_code);
}

// ---- files

// Steps frames until file is no longer pending, however many that takes, and gives its state.
static cog_file_state settle(cog_file file) {
    cog_file_state state;
    while ((state = fs_api->poll(file)) == COG_FILE_PENDING && platform_api->test_step()) {}
    return state;
}

// file's state once settled, file closed.
static cog_file_state settle_and_close(cog_file file) {
    cog_file_state state = settle(file);
    fs_api->close(file);
    return state;
}

// Whether a read of file is ready holding text, closing it.
static bool reads_text(cog_file file, const char *text) {
    bool same = false;
    if (settle(file) == COG_FILE_READY) {
        cog_bytes data = fs_api->get_data(file);
        same = data.size == strlen(text) && memcmp(data.ptr, text, data.size) == 0;
    }
    fs_api->close(file);
    return same;
}

// The entry named name in a ready list, or NULL.
static const cog_fs_entry *find_entry(cog_file list, const char *name) {
    uint32_t count = 0;
    const cog_fs_entry *entries = fs_api->get_entries(list, &count);
    for (uint32_t i = 0; i < count; i++)
        if (strcmp(entries[i].name, name) == 0) return &entries[i];
    return nullptr;
}

static cog_bytes make_bytes(const char *text) {
    return (cog_bytes){text, strlen(text)};
}

// ---- the errors a child hears: for each failure the disk's, with the reason, then the file space's

static struct {
    int count;
    char said[8][256];
} heard;

static void hear(void *, cog_log_level level, const char *message) {
    if (level < COG_LOG_ERROR) return;
    if (heard.count < 8) snprintf(heard.said[heard.count], sizeof heard.said[0], "%s", message);
    heard.count++;
}

static void listen(void) {
    heard.count = 0;
    core_api->on_log(hear, nullptr);
}

// Whether the error heard at index, from 0, holds text.
static bool has_heard(int index, const char *text) {
    return index < heard.count && index < 8 && strstr(heard.said[index], text) != nullptr;
}

// ---- the read-only disk, over HTTP

// Fails reads of "broken.txt" with HTTP's 500 and of "offline.txt" as a network failure, the rest fetched as served.
static void break_fetch(void) {
    test_web_run_script("const fetchServed = window.fetch;"
                        "window.fetch = (url, options) => {"
                        "  if (String(url) === 'broken.txt')"
                        "    return Promise.resolve("
                        "      new Response(null, { status: 500, statusText: 'Internal Server Error' }));"
                        "  if (String(url) === 'offline.txt') return Promise.reject(new TypeError('Failed to fetch'));"
                        "  return fetchServed(url, options);"
                        "};");
}

static void read_over_http(void) {
    // The default mount, rooted at the page's URL.
    CHECK(reads_text(fs_api->read("hello.txt"), "hello"));
    fs_api->unmount(fs_api->get_default());
    CHECK_EQ_INT(COG_FILE_NOT_FOUND, settle_and_close(fs_api->read("hello.txt")));

    listen();
    cog_fs root = fs_api->create_disk("");
    CHECK(root.id != 0);
    fs_api->mount_read_only(root, "", 0);
    CHECK(reads_text(fs_api->read("hello.txt"), "hello"));
    CHECK(reads_text(fs_api->read("a b#1.txt"), "hash"));
    CHECK(reads_text(fs_api->read("data/hero.png"), "hero"));
    CHECK_EQ_INT(COG_FILE_NOT_FOUND, settle_and_close(fs_api->read("missing.txt")));
    CHECK_EQ_INT(COG_FILE_NOT_FOUND, settle_and_close(fs_api->read("missing/inner.txt")));

    // A root under the page's URL, its trailing slash or none.
    cog_fs data = fs_api->create_disk("data/");
    fs_api->mount_read_only(data, "art", 0);
    CHECK(reads_text(fs_api->read("art/hero.png"), "hero"));
    fs_api->destroy(data);

    break_fetch();
    CHECK_EQ_INT(COG_FILE_FAILED, settle_and_close(fs_api->read("broken.txt")));
    CHECK_EQ_INT(COG_FILE_FAILED, settle_and_close(fs_api->read("offline.txt")));
    core_api->on_log(nullptr, nullptr);
    CHECK_EQ_INT(4, heard.count);
    CHECK(has_heard(0, "\"broken.txt\": could not read it: HTTP 500 Internal Server Error"));
    CHECK(has_heard(1, "\"broken.txt\": a file system failed to read it"));
    CHECK(has_heard(2, "\"offline.txt\": could not read it: the request failed: Failed to fetch"));
    CHECK(has_heard(3, "\"offline.txt\": a file system failed to read it"));
    fs_api->destroy(root);
}

TEST_CHILD(web_disk_http_reads) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_offscreen(read_over_http, true);
}

TEST(on_the_web_a_served_file_reads_ready_with_its_bytes_a_missing_one_not_found_and_a_server_error_fails_logged) {
    struct test_child child;
    SPAWN(web_disk_http_reads, &child);
    check_child(&child);
}

static void stat_and_list_over_http(void) {
    listen();
    cog_fs root = fs_api->create_disk("");
    fs_api->mount_read_only(root, "", 0);
    cog_file stat = fs_api->stat("data/hero.png");
    CHECK_EQ_INT(COG_FILE_READY, settle(stat));
    CHECK(!fs_api->get_info(stat).is_directory);
    CHECK_EQ_UINT(4, fs_api->get_info(stat).size);
    fs_api->close(stat);
    CHECK_EQ_INT(COG_FILE_NOT_FOUND, settle_and_close(fs_api->stat("missing.txt")));
    break_fetch();
    CHECK_EQ_INT(COG_FILE_FAILED, settle_and_close(fs_api->stat("broken.txt")));

    CHECK_EQ_INT(COG_FILE_FAILED, settle_and_close(fs_api->list("data")));
    core_api->on_log(nullptr, nullptr);
    CHECK_EQ_INT(3, heard.count);
    CHECK(has_heard(0, "\"broken.txt\": could not stat it: HTTP 500 Internal Server Error"));
    CHECK(has_heard(1, "\"broken.txt\": a file system failed to stat it"));
    // The disk's own list fails unlogged: only the file space's failure, with no other mount listing it.
    CHECK(has_heard(2, "\"data\": a file system failed to list it"));
    fs_api->destroy(root);
}

TEST_CHILD(web_disk_http_stats) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_offscreen(stat_and_list_over_http, false);
}

TEST(on_the_web_a_stat_gives_the_content_length_as_the_size_and_a_list_over_http_fails_logging_why) {
    struct test_child child;
    SPAWN(web_disk_http_stats, &child);
    check_child(&child);
}

static void read_pack_beside_the_page(void) {
    cog_fs root = fs_api->create_disk("");
    fs_api->mount_read_only(root, "web", 0);
    cog_fs pack = fs_api->create_pack("web/data.pack");
    fs_api->mount_read_only(pack, "assets", 0);
    cog_file list = fs_api->list("assets");
    CHECK_EQ_INT(COG_FILE_READY, settle(list));
    uint32_t count = 0;
    const cog_fs_entry *entries = fs_api->get_entries(list, &count);
    CHECK_EQ_UINT(2, count);
    CHECK_EQ_STR("levels", entries[0].name);
    CHECK(entries[0].is_directory);
    CHECK_EQ_STR("packed.txt", entries[1].name);
    CHECK_EQ_UINT(6, entries[1].size);
    fs_api->close(list);
    CHECK(reads_text(fs_api->read("assets/packed.txt"), "packed"));
    CHECK(reads_text(fs_api->read("assets/levels/one.txt"), "level one"));
    fs_api->destroy(pack);
    fs_api->destroy(root);
}

TEST_CHILD(web_disk_pack_beside_the_page) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_offscreen(read_pack_beside_the_page, false);
}

TEST(on_the_web_a_pack_served_beside_the_page_and_mounted_through_fs_api_create_pack_lists_and_reads_its_files) {
    struct test_child child;
    SPAWN(web_disk_pack_beside_the_page, &child);
    check_child(&child);
}

TEST(on_the_web_a_path_with_dot_dot_makes_fs_api_read_return_0_and_set_the_last_error_naming_it) {
    EXPECT_ERROR("\"data/../hello.txt\"");
    CHECK_EQ_UINT(0, fs_api->read("data/../hello.txt").id);
    CHECK(strstr(core_api->get_last_error(), "\"data/../hello.txt\"") != nullptr);
}

// ---- the read-write disk, in IndexedDB

static void write_and_read_back(void) {
    cog_fs_rw saves = fs_api->rw_create_disk("cog-web-disk-tests-back", "saves");
    CHECK(saves.id != 0);
    fs_api->mount_read_write(saves, "saves", 0);
    const uint8_t bytes[] = {0, 1, 2, 0xff, 'c', 'o', 'g'};
    CHECK_EQ_INT(COG_FILE_READY, settle_and_close(fs_api->write("saves/slot/1.bin", (cog_bytes){bytes, sizeof bytes})));
    cog_file file = fs_api->read("saves/slot/1.bin");
    CHECK_EQ_INT(COG_FILE_READY, settle(file));
    CHECK_EQ_UINT(sizeof bytes, fs_api->get_data(file).size);
    CHECK(memcmp(bytes, fs_api->get_data(file).ptr, sizeof bytes) == 0);
    fs_api->close(file);

    // A new file system for the same app and root reads it too.
    cog_fs_rw again = fs_api->rw_create_disk("cog-web-disk-tests-back", "saves");
    fs_api->mount_read_write(again, "again", 0);
    file = fs_api->read("again/slot/1.bin");
    CHECK_EQ_INT(COG_FILE_READY, settle(file));
    CHECK_EQ_UINT(sizeof bytes, fs_api->get_data(file).size);
    CHECK(memcmp(bytes, fs_api->get_data(file).ptr, sizeof bytes) == 0);
    fs_api->close(file);

    // Written again, it holds the new bytes.
    CHECK_EQ_INT(COG_FILE_READY, settle_and_close(fs_api->write("saves/slot/1.bin", make_bytes("new"))));
    CHECK(reads_text(fs_api->read("again/slot/1.bin"), "new"));

    CHECK_EQ_INT(COG_FILE_READY, settle_and_close(fs_api->remove("saves/slot/1.bin")));
    CHECK_EQ_INT(COG_FILE_NOT_FOUND, settle_and_close(fs_api->read("saves/slot/1.bin")));
    CHECK_EQ_INT(COG_FILE_NOT_FOUND, settle_and_close(fs_api->read("again/slot/1.bin")));
    CHECK_EQ_INT(COG_FILE_NOT_FOUND, settle_and_close(fs_api->remove("saves/slot/1.bin")));
    CHECK_EQ_INT(COG_FILE_NOT_FOUND, settle_and_close(fs_api->list("saves/slot")));
    fs_api->rw_destroy(again);
    fs_api->rw_destroy(saves);
}

TEST_CHILD(web_disk_written_reads_back) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_offscreen(write_and_read_back, false);
}

TEST(on_the_web_a_written_file_reads_back_from_its_file_system_and_a_new_one_for_the_app_until_removed) {
    struct test_child child;
    SPAWN(web_disk_written_reads_back, &child);
    check_child(&child);
}

static void keep_roots_apart(void) {
    cog_fs_rw one = fs_api->rw_create_disk("cog-web-disk-tests-roots", "one");
    cog_fs_rw two = fs_api->rw_create_disk("cog-web-disk-tests-roots", "two");
    fs_api->mount_read_write(one, "one", 0);
    fs_api->mount_read_write(two, "two", 0);
    CHECK_EQ_INT(COG_FILE_READY, settle_and_close(fs_api->write("one/same.txt", make_bytes("first"))));
    CHECK_EQ_INT(COG_FILE_READY, settle_and_close(fs_api->write("two/same.txt", make_bytes("second"))));
    CHECK(reads_text(fs_api->read("one/same.txt"), "first"));
    CHECK(reads_text(fs_api->read("two/same.txt"), "second"));

    // The app's root holds both roots as directories.
    cog_fs_rw app = fs_api->rw_create_disk("cog-web-disk-tests-roots", "");
    fs_api->mount_read_write(app, "app", 0);
    CHECK(reads_text(fs_api->read("app/one/same.txt"), "first"));
    cog_file list = fs_api->list("app");
    CHECK_EQ_INT(COG_FILE_READY, settle(list));
    uint32_t count = 0;
    const cog_fs_entry *entries = fs_api->get_entries(list, &count);
    CHECK_EQ_UINT(2, count);
    CHECK_EQ_STR("one", entries[0].name);
    CHECK(entries[0].is_directory);
    CHECK_EQ_STR("two", entries[1].name);
    fs_api->close(list);

    // Another app's database holds neither.
    cog_fs_rw other = fs_api->rw_create_disk("cog-web-disk-tests-other", "one");
    fs_api->mount_read_write(other, "other", 0);
    CHECK_EQ_INT(COG_FILE_NOT_FOUND, settle_and_close(fs_api->read("other/same.txt")));
    fs_api->rw_destroy(other);
    fs_api->rw_destroy(app);
    fs_api->rw_destroy(two);
    fs_api->rw_destroy(one);
}

TEST_CHILD(web_disk_roots_apart) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_offscreen(keep_roots_apart, false);
}

TEST(on_the_web_two_roots_in_one_apps_database_keep_files_of_the_same_name_apart) {
    struct test_child child;
    SPAWN(web_disk_roots_apart, &child);
    check_child(&child);
}

// A pack of one file, "c.txt" holding "pack!".
static const uint8_t one_file_pack[] = {
    'c', 'o', 'g', 'p', 17,  0,   0,   0,   1,   0,  0, 0, // the mark, a table of 17 bytes, one file
    5,   0,   0,   0,   'c', '.', 't', 'x', 't', 29, 0, 0, 0, // "c.txt" at 29
    5,   0,   0,   0,   'p', 'a', 'c', 'k', '!',              // of 5 bytes, then its data
};

static void list_merged(void) {
    listen();
    cog_fs_rw saves = fs_api->rw_create_disk(nullptr, "cog-web-disk-tests-lists");
    fs_api->mount_read_write(saves, "saves", 0);
    cog_fs pack = fs_api->create_memory((cog_bytes){one_file_pack, sizeof one_file_pack});
    CHECK(pack.id != 0);
    fs_api->mount_read_only(pack, "saves", 1);
    CHECK_EQ_INT(COG_FILE_READY, settle_and_close(fs_api->write("saves/a.txt", make_bytes("abc"))));
    CHECK_EQ_INT(COG_FILE_READY, settle_and_close(fs_api->write("saves/slot/b.dat", make_bytes("bytes"))));
    CHECK_EQ_INT(COG_FILE_READY, settle_and_close(fs_api->write("saves/slot/deep/c.dat", make_bytes("c"))));

    cog_file list = fs_api->list("saves");
    CHECK_EQ_INT(COG_FILE_READY, settle(list));
    uint32_t count = 0;
    const cog_fs_entry *entries = fs_api->get_entries(list, &count);
    CHECK_EQ_UINT(3, count);
    CHECK_EQ_STR("a.txt", entries[0].name);
    CHECK(!entries[0].is_directory);
    CHECK_EQ_UINT(3, entries[0].size);
    CHECK_EQ_STR("c.txt", entries[1].name);
    CHECK_EQ_UINT(5, entries[1].size);
    CHECK_EQ_STR("slot", entries[2].name);
    CHECK(entries[2].is_directory);
    CHECK_EQ_UINT(0, entries[2].size);
    fs_api->close(list);
    list = fs_api->list("saves/slot");
    CHECK_EQ_INT(COG_FILE_READY, settle(list));
    CHECK_EQ_UINT(5, find_entry(list, "b.dat")->size);
    CHECK(find_entry(list, "deep")->is_directory);
    fs_api->close(list);

    cog_file stat = fs_api->stat("saves/slot/b.dat");
    CHECK_EQ_INT(COG_FILE_READY, settle(stat));
    CHECK_EQ_UINT(5, fs_api->get_info(stat).size);
    fs_api->close(stat);
    stat = fs_api->stat("saves/slot");
    CHECK_EQ_INT(COG_FILE_READY, settle(stat));
    CHECK(fs_api->get_info(stat).is_directory);
    fs_api->close(stat);

    // A file never lies beneath another, nor where a directory is.
    CHECK_EQ_INT(COG_FILE_FAILED, settle_and_close(fs_api->write("saves/a.txt/below", make_bytes("x"))));
    CHECK_EQ_INT(COG_FILE_FAILED, settle_and_close(fs_api->write("saves/slot", make_bytes("x"))));
    core_api->on_log(nullptr, nullptr);
    CHECK_EQ_INT(4, heard.count);
    CHECK(has_heard(0, "\"cog-engine/cog-web-disk-tests-lists/a.txt/below\": could not write it: "
                      "\"cog-web-disk-tests-lists/a.txt\" is a file"));
    CHECK(has_heard(2, "\"cog-engine/cog-web-disk-tests-lists/slot\": could not write it: it is a directory"));
    fs_api->destroy(pack);
    fs_api->rw_destroy(saves);
}

TEST_CHILD(web_disk_lists_merged) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_offscreen(list_merged, false);
}

TEST(on_the_web_a_list_of_the_read_write_disk_gives_files_and_directories_with_exact_sizes_merged_with_other_mounts) {
    struct test_child child;
    SPAWN(web_disk_lists_merged, &child);
    check_child(&child);
}

#endif
