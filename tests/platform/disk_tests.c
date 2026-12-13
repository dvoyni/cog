// The disk file systems on Linux and macOS: the default mount at the root, the read-only disk over the fixtures beside
// the test executable, the read-write disk in the user data folder under a temporary home, names' case, errors and
// single-thread mode, through cog.h, and a bundle's folder through platform's private header. Windows, Android and the
// web skip them until their tickets bring their folders.

// threads.h's nanosleep, setenv and mkdtemp, which glibc declares under -std=c23 only when asked, before the first
// header.
#define _DEFAULT_SOURCE

#include "test.h"

#include "cog.h"
#include "core/core.h"
#include "core/threads.h"
#include "platform/platform.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(__APPLE__) || (defined(__linux__) && !defined(__ANDROID__))
#define HAS_DISKS 1
#include <dirent.h>
#include <limits.h>
#include <sys/stat.h>
#include <unistd.h>
#if defined(__APPLE__)
#include <mach-o/dyld.h>
#endif
#endif

// Skips the test where cog has no disk file systems yet.
#if defined(_WIN32)
#define NEEDS_DISKS() SKIP("#1590 brings Windows' folders")
#elif defined(__wasm__)
#define NEEDS_DISKS() SKIP("#1627 brings the web's disks")
#elif defined(__ANDROID__)
#define NEEDS_DISKS() SKIP("#1661 brings Android's folders")
#else
#define NEEDS_DISKS() (void)0
#endif

#if HAS_DISKS

// ---- the fixtures beside the executable, this process's own, removed as it exits

static char exe_folder[PATH_MAX];
static char fixtures[PATH_MAX]; // "cog-disk-tests-<process>": a file "<fixtures>.txt" beside it, and this folder

// Removes path, and all under it when it is a folder.
static void remove_tree(const char *path) {
    DIR *folder = opendir(path);
    for (struct dirent *e; folder && (e = readdir(folder));) {
        if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0) continue;
        char inner[PATH_MAX];
        snprintf(inner, sizeof inner, "%s/%s", path, e->d_name);
        struct stat info;
        if (lstat(inner, &info) == 0 && S_ISDIR(info.st_mode)) remove_tree(inner);
        else remove(inner);
    }
    if (folder) closedir(folder);
    remove(path);
}

static void put_file(const char *folder, const char *path, const char *text) {
    char full[PATH_MAX];
    snprintf(full, sizeof full, "%s/%s", folder, path);
    for (char *slash = strchr(full + 1, '/'); slash; slash = strchr(slash + 1, '/')) {
        *slash = '\0';
        mkdir(full, 0755);
        *slash = '/';
    }
    FILE *f = fopen(full, "wb");
    if (!f) return;
    fputs(text, f);
    fclose(f);
}

static void remove_fixtures(void) {
    char path[PATH_MAX];
    snprintf(path, sizeof path, "%s/%s.txt", exe_folder, fixtures);
    remove(path);
    snprintf(path, sizeof path, "%s/%s", exe_folder, fixtures);
    remove_tree(path);
}

// Writes the fixtures once: "<fixtures>.txt" holding "beside", and in the folder "inner.txt" holding "inner",
// "data/hero.png" holding "hero" and the empty folder "empty".
static void make_fixtures(void) {
    if (fixtures[0]) return;
#if defined(__APPLE__)
    char path[PATH_MAX];
    uint32_t size = sizeof path;
    if (_NSGetExecutablePath(path, &size) != 0 || !realpath(path, exe_folder)) return;
#else
    ssize_t length = readlink("/proc/self/exe", exe_folder, sizeof exe_folder - 1);
    if (length <= 0) return;
    exe_folder[length] = '\0';
#endif
    *strrchr(exe_folder, '/') = '\0';
    snprintf(fixtures, sizeof fixtures, "cog-disk-tests-%ld", (long)getpid());
    char name[PATH_MAX], folder[PATH_MAX];
    snprintf(name, sizeof name, "%s.txt", fixtures);
    put_file(exe_folder, name, "beside");
    snprintf(folder, sizeof folder, "%s/%s", exe_folder, fixtures);
    put_file(folder, "inner.txt", "inner");
    put_file(folder, "data/hero.png", "hero");
    snprintf(name, sizeof name, "%s/empty", folder);
    mkdir(name, 0755);
    atexit(remove_fixtures);
}

// ---- a temporary home, this process's own, removed as it exits

static char home[PATH_MAX];

static void remove_home(void) {
    remove_tree(home);
}

// Points HOME at the temporary home, with XDG_DATA_HOME unset, so no test writes into the user's own folders.
static void use_home(void) {
    if (!home[0]) {
        const char *tmp = getenv("TMPDIR");
        snprintf(home, sizeof home, "%s/cog-disk-home-XXXXXX", tmp && *tmp ? tmp : "/tmp");
        if (!mkdtemp(home)) return;
        atexit(remove_home);
    }
    setenv("HOME", home, 1);
    unsetenv("XDG_DATA_HOME");
}

// The user data folder under the temporary home.
static void user_folder(char *out, size_t size) {
#if defined(__APPLE__)
    snprintf(out, size, "%s/Library/Application Support", home);
#else
    snprintf(out, size, "%s/.local/share", home);
#endif
}

static bool exists(const char *path) {
    struct stat info;
    return stat(path, &info) == 0;
}

// The bytes of the file at path, as a string, into out.
static void file_text(const char *path, char *out, size_t size) {
    out[0] = '\0';
    FILE *f = fopen(path, "rb");
    if (!f) return;
    size_t n = fread(out, 1, size - 1, f);
    out[n] = '\0';
    fclose(f);
}

// An app name no other test or run takes.
static const char *unique_app(void) {
    static char name[64];
    static int count;
    snprintf(name, sizeof name, "cog-disk-tests-%ld-%d", (long)getpid(), ++count);
    return name;
}

// ---- the file space

// The file systems a test made, destroyed once it ends, so their mounts never reach another test.
static cog_fs made[4];
static cog_fs_rw made_rw[4];
static int made_count, made_rw_count;

static void end(void) {
    for (int i = 0; i < made_count; i++) cog_fs_destroy(made[i]);
    for (int i = 0; i < made_rw_count; i++) cog_fs_rw_destroy(made_rw[i]);
    made_count = made_rw_count = 0;
}

// Leaves the file space empty, the default mount unmounted, and destroys the test's file systems once it ends.
static void begin(void) {
    cog_fs_unmount(cog_fs_get_default());
    test_at_end(end);
}

static cog_fs keep(cog_fs fs) {
    made[made_count++] = fs;
    return fs;
}

static cog_fs_rw keep_rw(cog_fs_rw fs) {
    made_rw[made_rw_count++] = fs;
    return fs;
}

// Runs frames' background steps, which the workers do where there are some, until f is no longer pending, for up to
// five seconds, and gives its state.
static cog_file_state settle(cog_file f) {
    for (int i = 0; i < 5000; i++) {
        cog_file_state state = cog_file_poll(f);
        if (state != COG_FILE_PENDING) return state;
        cog_job_run_background(nullptr);
        sleep_ms(1);
    }
    return cog_file_poll(f);
}

// Whether a ready read of f holds text, closing it.
static bool reads(cog_file f, const char *text) {
    bool same = false;
    if (settle(f) == COG_FILE_READY) {
        cog_bytes data = cog_file_get_data(f);
        same = data.size == strlen(text) && memcmp(data.ptr, text, data.size) == 0;
    }
    cog_file_close(f);
    return same;
}

// f's state once settled, f closed.
static cog_file_state settled(cog_file f) {
    cog_file_state state = settle(f);
    cog_file_close(f);
    return state;
}

// The entry named name in a ready list, or NULL.
static const cog_fs_entry *entry_named(cog_file list, const char *name) {
    uint32_t count = 0;
    const cog_fs_entry *entries = cog_file_get_entries(list, &count);
    for (uint32_t i = 0; i < count; i++)
        if (strcmp(entries[i].name, name) == 0) return &entries[i];
    return nullptr;
}

// A game file system that has every file, holding "game".
static void game_read(void *, cog_fs_request request, const char *) {
    cog_fs_complete_read(request, COG_FS_OK, (cog_bytes){"game", 4});
}

static void game_stat(void *, cog_fs_request request, const char *) {
    cog_fs_complete_stat(request, COG_FS_NOT_FOUND, (cog_fs_entry){});
}

static void game_list(void *, cog_fs_request request, const char *) {
    cog_fs_complete_list(request, COG_FS_NOT_FOUND, nullptr, 0);
}

static const cog_fs_reader game_reader = {game_read, game_stat, game_list, nullptr, nullptr};

// ---- the default mount

// Reads the fixture beside the executable with no mount made, in a process of its own: the default mount, there from
// the first call, then gone once unmounted.
TEST_CHILD(default_mount_reads_beside_the_executable) {
    const char *name = getenv("COG_DISK_TESTS_FIXTURE");
    CHECK(name != nullptr);
    CHECK(reads(cog_file_read(name), "beside"));
    cog_fs fs = cog_fs_get_default();
    CHECK(fs.id != 0);

    // At priority 0: asked before a game file system with the same file at -1, after it at 1.
    cog_fs game = cog_fs_create(&game_reader, nullptr);
    cog_fs_mount_read_only(game, "", -1);
    CHECK(reads(cog_file_read(name), "beside"));
    cog_fs_mount_read_only(game, "", 1);
    CHECK(reads(cog_file_read(name), "game"));
    cog_fs_destroy(game);

    cog_fs_unmount(fs);
    CHECK_EQ_INT(COG_FILE_NOT_FOUND, cog_file_poll(cog_file_read(name)));
}

#endif // HAS_DISKS

TEST(with_no_mount_made_a_fixture_beside_the_executable_reads_through_the_default_mount_until_it_is_unmounted) {
    NEEDS_DISKS();
#if HAS_DISKS
    make_fixtures();
    char name[PATH_MAX];
    snprintf(name, sizeof name, "%s.txt", fixtures);
    setenv("COG_DISK_TESTS_FIXTURE", name, 1);
    struct test_child child;
    SPAWN(default_mount_reads_beside_the_executable, &child);
    if (child.exit_code != 0) printf("%s", child.output);
    CHECK_EQ_INT(0, child.exit_code);
#endif
}

// ---- the read-only disk

TEST(a_disk_at_the_root_reads_stats_and_lists_the_fixtures_beside_the_executable_and_a_subfolder_root_reads_under_it) {
    NEEDS_DISKS();
#if HAS_DISKS
    begin();
    make_fixtures();
    cog_fs root = keep(cog_fs_create_disk(""));
    CHECK(root.id != 0);
    cog_fs_mount_read_only(root, "", 0);
    char name[PATH_MAX], inner[PATH_MAX];
    snprintf(name, sizeof name, "%s.txt", fixtures);
    snprintf(inner, sizeof inner, "%s/inner.txt", fixtures);
    CHECK(reads(cog_file_read(name), "beside"));
    CHECK(reads(cog_file_read(inner), "inner"));

    cog_file stat = cog_file_stat(name);
    CHECK_EQ_INT(COG_FILE_READY, settle(stat));
    CHECK(!cog_file_get_info(stat).is_directory);
    CHECK_EQ_UINT(6, cog_file_get_info(stat).size);
    cog_file_close(stat);
    stat = cog_file_stat(fixtures);
    CHECK_EQ_INT(COG_FILE_READY, settle(stat));
    CHECK(cog_file_get_info(stat).is_directory);
    CHECK_EQ_UINT(0, cog_file_get_info(stat).size);
    cog_file_close(stat);

    cog_file list = cog_file_list("");
    CHECK_EQ_INT(COG_FILE_READY, settle(list));
    const cog_fs_entry *file = entry_named(list, name), *folder = entry_named(list, fixtures);
    CHECK(file != nullptr && folder != nullptr);
    CHECK(!file->is_directory);
    CHECK_EQ_UINT(6, file->size);
    CHECK(folder->is_directory);
    cog_file_close(list);
    list = cog_file_list(fixtures);
    CHECK_EQ_INT(COG_FILE_READY, settle(list));
    uint32_t count = 0;
    const cog_fs_entry *entries = cog_file_get_entries(list, &count);
    CHECK_EQ_UINT(3, count);
    CHECK_EQ_STR("data", entries[0].name);
    CHECK(entries[0].is_directory);
    CHECK_EQ_STR("empty", entries[1].name);
    CHECK_EQ_STR("inner.txt", entries[2].name);
    CHECK_EQ_UINT(5, entries[2].size);
    cog_file_close(list);

    cog_fs sub = keep(cog_fs_create_disk(fixtures));
    cog_fs_mount_read_only(sub, "sub", 0);
    CHECK(reads(cog_file_read("sub/inner.txt"), "inner"));
    CHECK(reads(cog_file_read("sub/data/hero.png"), "hero"));
    char subfolder_root[PATH_MAX];
    snprintf(subfolder_root, sizeof subfolder_root, "%s/data/", fixtures);
    cog_fs data = keep(cog_fs_create_disk(subfolder_root));
    cog_fs_mount_read_only(data, "data", 0);
    CHECK(reads(cog_file_read("data/hero.png"), "hero"));
#endif
}

TEST(a_bundled_executable_ships_its_files_in_contents_resources_and_an_unbundled_one_beside_it) {
#if defined(__APPLE__)
    char *bundled = cog_disk_files_folder_of("/Applications/Game.app/Contents/MacOS/Game");
    CHECK_EQ_STR("/Applications/Game.app/Contents/Resources", bundled);
    cog_free(bundled);
    char *loose = cog_disk_files_folder_of("/Users/me/game/bin/game");
    CHECK_EQ_STR("/Users/me/game/bin", loose);
    cog_free(loose);
    // An iOS bundle keeps its executable at its top.
    char *ios = cog_disk_files_folder_of("/var/containers/Bundle/Application/X/Game.app/Game");
    CHECK_EQ_STR("/var/containers/Bundle/Application/X/Game.app", ios);
    cog_free(ios);
#else
    SKIP("Apple's bundles only");
#endif
}

#if HAS_DISKS
// What a test's own sink heard in place of the harness's, which comes back when the test ends: how many errors, and
// the first two.
static struct {
    _Atomic int count;
    char said[2][PATH_MAX + 64];
} heard;

static void hear(void *, cog_log_level level, const char *message) {
    if (level < COG_LOG_ERROR) return;
    int n = heard.count++;
    if (n < 2) snprintf(heard.said[n], sizeof heard.said[n], "%s", message);
}
#endif

TEST(a_missing_file_polls_not_found_unlogged_and_reading_a_folder_polls_failed_logged_with_the_path_and_the_reason) {
    NEEDS_DISKS();
#if HAS_DISKS
    begin();
    make_fixtures();
    cog_fs_mount_read_only(keep(cog_fs_create_disk(fixtures)), "", 0);
    CHECK_EQ_INT(COG_FILE_NOT_FOUND, settled(cog_file_read("missing.txt")));
    CHECK_EQ_INT(COG_FILE_NOT_FOUND, settled(cog_file_read("missing/inner.txt")));
    CHECK_EQ_INT(COG_FILE_NOT_FOUND, settled(cog_file_read("inner.txt/below")));
    CHECK_EQ_INT(COG_FILE_NOT_FOUND, settled(cog_file_stat("missing.txt")));
    CHECK_EQ_INT(COG_FILE_NOT_FOUND, settled(cog_file_list("missing")));

    char reason[PATH_MAX + 64];
    snprintf(reason, sizeof reason, "%s/%s/empty\": could not read it: Is a directory", exe_folder, fixtures);
    heard.count = 0;
    cog_on_log(hear, nullptr);
    CHECK_EQ_INT(COG_FILE_FAILED, settled(cog_file_read("empty")));
    // The file space logs the failure after the read settles, on the thread completing it.
    for (int i = 0; i < 5000 && heard.count < 2; i++) sleep_ms(1);
    cog_on_log(nullptr, nullptr);
    CHECK_EQ_INT(2, heard.count);
    CHECK(strstr(heard.said[0], reason) != nullptr);
    CHECK_EQ_STR("\"empty\": a file system failed to read it", heard.said[1]);
#endif
}

TEST(in_single_thread_mode_a_read_polls_pending_until_a_frames_background_work_runs_it) {
    NEEDS_DISKS();
    if (cog_job_get_worker_count() != 0) SKIP("workers run the reads: single-thread mode or one core only");
#if HAS_DISKS
    begin();
    make_fixtures();
    cog_fs_mount_read_only(keep(cog_fs_create_disk(fixtures)), "", 0);
    cog_file f = cog_file_read("inner.txt");
    CHECK_EQ_INT(COG_FILE_PENDING, cog_file_poll(f));
    CHECK_EQ_INT(COG_FILE_PENDING, cog_file_poll(f));
    cog_job_run_background(nullptr);
    CHECK_EQ_INT(COG_FILE_READY, cog_file_poll(f));
    cog_file_close(f);
#endif
}

TEST(on_apple_as_on_linux_a_name_that_differs_in_case_from_the_one_on_disk_answers_not_found) {
    NEEDS_DISKS();
#if HAS_DISKS
    begin();
    make_fixtures();
    cog_fs_mount_read_only(keep(cog_fs_create_disk(fixtures)), "", 0);
    CHECK(reads(cog_file_read("data/hero.png"), "hero"));
    CHECK_EQ_INT(COG_FILE_NOT_FOUND, settled(cog_file_read("Data/Hero.png")));
    CHECK_EQ_INT(COG_FILE_NOT_FOUND, settled(cog_file_read("data/Hero.png")));
    CHECK_EQ_INT(COG_FILE_NOT_FOUND, settled(cog_file_read("DATA/hero.png")));
    CHECK_EQ_INT(COG_FILE_NOT_FOUND, settled(cog_file_stat("Data")));
    CHECK_EQ_INT(COG_FILE_NOT_FOUND, settled(cog_file_list("Data")));

    // The root's names are the game's too.
    char root[PATH_MAX];
    snprintf(root, sizeof root, "%s/DATA", fixtures);
    cog_fs_mount_read_only(keep(cog_fs_create_disk(root)), "upper", 0);
    CHECK_EQ_INT(COG_FILE_NOT_FOUND, settled(cog_file_read("upper/hero.png")));
#endif
}

// ---- the read-write disk

TEST(a_read_write_disk_makes_its_folders_on_the_first_write_then_reads_lists_stats_and_removes_the_file) {
    NEEDS_DISKS();
#if HAS_DISKS
    begin();
    use_home();
    const char *app = unique_app();
    char folder[PATH_MAX], app_folder[PATH_MAX], file[PATH_MAX], text[64];
    user_folder(folder, sizeof folder);
    snprintf(app_folder, sizeof app_folder, "%s/%s", folder, app);
    snprintf(file, sizeof file, "%s/saves/slot1.bin", app_folder);

    cog_fs_rw saves = keep_rw(cog_fs_rw_create_disk(app, "saves"));
    CHECK(saves.id != 0);
    cog_fs_mount_read_write(saves, "saves", 0);
    CHECK(!exists(app_folder));
    CHECK_EQ_INT(COG_FILE_NOT_FOUND, settled(cog_file_list("saves")));
    CHECK(!exists(app_folder));

    CHECK_EQ_INT(COG_FILE_READY, settled(cog_file_write("saves/slot1.bin", (cog_bytes){"saved", 5})));
    file_text(file, text, sizeof text);
    CHECK_EQ_STR("saved", text);
    CHECK(reads(cog_file_read("saves/slot1.bin"), "saved"));

    // A second write replaces the file whole, and leaves nothing else beside it.
    CHECK_EQ_INT(COG_FILE_READY, settled(cog_file_write("saves/slot1.bin", (cog_bytes){"again", 5})));
    CHECK(reads(cog_file_read("saves/slot1.bin"), "again"));
    cog_file list = cog_file_list("saves");
    CHECK_EQ_INT(COG_FILE_READY, settle(list));
    uint32_t count = 0;
    const cog_fs_entry *entries = cog_file_get_entries(list, &count);
    CHECK_EQ_UINT(1, count);
    CHECK_EQ_STR("slot1.bin", entries[0].name);
    CHECK_EQ_UINT(5, entries[0].size);
    cog_file_close(list);
    cog_file stat = cog_file_stat("saves/slot1.bin");
    CHECK_EQ_INT(COG_FILE_READY, settle(stat));
    CHECK_EQ_UINT(5, cog_file_get_info(stat).size);
    cog_file_close(stat);

    // Folders under it are made too.
    CHECK_EQ_INT(COG_FILE_READY, settled(cog_file_write("saves/deep/er/slot2.bin", (cog_bytes){"x", 1})));
    CHECK(reads(cog_file_read("saves/deep/er/slot2.bin"), "x"));

    CHECK_EQ_INT(COG_FILE_READY, settled(cog_file_remove("saves/slot1.bin")));
    CHECK(!exists(file));
    CHECK_EQ_INT(COG_FILE_NOT_FOUND, settled(cog_file_read("saves/slot1.bin")));
    CHECK_EQ_INT(COG_FILE_NOT_FOUND, settled(cog_file_remove("saves/slot1.bin")));
#endif
}

TEST(a_null_app_name_writes_under_cog_engine) {
    NEEDS_DISKS();
#if HAS_DISKS
    begin();
    use_home();
    char folder[PATH_MAX], file[PATH_MAX], text[64];
    user_folder(folder, sizeof folder);
    snprintf(file, sizeof file, "%s/cog-engine/null-app/a.txt", folder);
    cog_fs_mount_read_write(keep_rw(cog_fs_rw_create_disk(nullptr, "null-app")), "", 0);
    CHECK_EQ_INT(COG_FILE_READY, settled(cog_file_write("a.txt", (cog_bytes){"engine", 6})));
    file_text(file, text, sizeof text);
    CHECK_EQ_STR("engine", text);
#endif
}

TEST(on_linux_the_user_data_folder_follows_xdg_data_home_when_it_is_set) {
#if defined(__linux__) && !defined(__ANDROID__)
    begin();
    use_home();
    char data_home[PATH_MAX], file[PATH_MAX], text[64];
    snprintf(data_home, sizeof data_home, "%s/xdg", home);
    setenv("XDG_DATA_HOME", data_home, 1);
    const char *app = unique_app();
    snprintf(file, sizeof file, "%s/%s/a.txt", data_home, app);
    cog_fs_rw fs = keep_rw(cog_fs_rw_create_disk(app, ""));
    unsetenv("XDG_DATA_HOME");
    cog_fs_mount_read_write(fs, "", 0);
    CHECK_EQ_INT(COG_FILE_READY, settled(cog_file_write("a.txt", (cog_bytes){"xdg", 3})));
    file_text(file, text, sizeof text);
    CHECK_EQ_STR("xdg", text);
#else
    SKIP("Linux's folders only");
#endif
}

TEST(a_root_with_dot_dot_or_a_leading_slash_makes_cog_fs_create_disk_return_0_and_set_the_last_error) {
    NEEDS_DISKS();
#if HAS_DISKS
    EXPECT_ERROR("cog_fs_create_disk: \"../up\": the root may not contain \"..\"");
    CHECK_EQ_UINT(0, cog_fs_create_disk("../up").id);
    CHECK_EQ_STR("cog_fs_create_disk: \"../up\": the root may not contain \"..\"", cog_get_last_error());
    EXPECT_ERROR("cog_fs_create_disk: \"/abs\": the root may not start with \"/\"");
    CHECK_EQ_UINT(0, cog_fs_create_disk("/abs").id);
    EXPECT_ERROR("cog_fs_create_disk: the root is NULL");
    CHECK_EQ_UINT(0, cog_fs_create_disk(nullptr).id);
#endif
}

TEST(an_app_name_or_root_with_dot_dot_or_a_leading_slash_or_an_app_name_with_a_slash_fails_the_read_write_create) {
    NEEDS_DISKS();
#if HAS_DISKS
    begin();
    use_home();
    EXPECT_ERROR("cog_fs_rw_create_disk: \"a/../b\": the root may not contain \"..\"");
    CHECK_EQ_UINT(0, cog_fs_rw_create_disk("game", "a/../b").id);
    EXPECT_ERROR("cog_fs_rw_create_disk: \"/saves\": the root may not start with \"/\"");
    CHECK_EQ_UINT(0, cog_fs_rw_create_disk("game", "/saves").id);
    EXPECT_ERROR("cog_fs_rw_create_disk: \"..\": the app name may not contain \"..\"");
    CHECK_EQ_UINT(0, cog_fs_rw_create_disk("..", "").id);
    EXPECT_ERROR("cog_fs_rw_create_disk: \"/game\": the app name may not start with \"/\"");
    CHECK_EQ_UINT(0, cog_fs_rw_create_disk("/game", "").id);
    EXPECT_ERROR("cog_fs_rw_create_disk: \"studio/game\": the app name may not contain \"/\"");
    CHECK_EQ_UINT(0, cog_fs_rw_create_disk("studio/game", "").id);
    CHECK_EQ_STR("cog_fs_rw_create_disk: \"studio/game\": the app name may not contain \"/\"", cog_get_last_error());
    EXPECT_ERROR("cog_fs_rw_create_disk: \"\": the app name is empty");
    CHECK_EQ_UINT(0, cog_fs_rw_create_disk("", "").id);
#endif
}
