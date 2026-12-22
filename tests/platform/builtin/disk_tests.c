// The disk file systems on Windows, Linux, macOS, iOS and Android: the default mount at the root, the read-only disk
// over the fixtures beside the test executable, the read-write disk in the user data folder under a temporary home,
// and on iOS in the home iOS gives, names in UTF-8 and long paths, names' case, errors, Windows' own refusals,
// single-thread mode, and the registered folders' res below every mount, through cog.h, and a bundle's folder through
// platform's private header. A plain executable spawned in the Simulator takes its own folder as the bundle, and the
// device's data folder as its home. A plain Android executable, as run through adb shell, has no app, so its user data
// folder is its own folder; an app's assets are android_assets_tests.c's. The web's disks are no folders, and
// web_disk_tests.c tests them: of these, only the checks of roots and app names run there.

// threads.h's nanosleep, setenv and mkdtemp, which glibc declares under -std=c23 only when asked, before the first
// header.
#define _DEFAULT_SOURCE

#include "test.h"

#include "cog.h"
#include "core/builtin/core.h"
#include "core/threads.h"
#include "platform/builtin/platform.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(__APPLE__) || defined(__linux__) || defined(_WIN32)
#define HAS_DISKS 1
#if defined(_WIN32)
#include <windows.h>
#else
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#endif
#if defined(__APPLE__)
#include <mach-o/dyld.h>
#endif
#endif

// Skips the test where the disks are no folders: the web's, which web_disk_tests.c tests.
#if defined(__wasm__)
#define NEEDS_FOLDERS() SKIP("the web's disks are no folders: web_disk_tests.c tests them")
#else
#define NEEDS_FOLDERS() (void)0
#endif

#if HAS_DISKS

// The room a path is given here: more than MAX_PATH's 260 characters, which long paths pass.
constexpr size_t path_size = 4096;

// ---- files, in UTF-8 paths with "/" between names, on every system

#if defined(_WIN32)
// path for Windows' wide calls, absolute: after "\\?\", which lifts MAX_PATH's limit, with "\" between names; in out.
static const wchar_t *widen(const char *path, wchar_t out[path_size]) {
    wcscpy(out, L"\\\\?\\");
    if (MultiByteToWideChar(CP_UTF8, 0, path, -1, out + 4, (int)path_size - 4) == 0) out[4] = L'\0';
    for (wchar_t *c = out + 4; *c; c++)
        if (*c == L'/') *c = L'\\';
    return out;
}

// wide's UTF-8 into out, with "/" between names.
static void narrow(const wchar_t *wide, char out[path_size]) {
    if (WideCharToMultiByte(CP_UTF8, 0, wide, -1, out, (int)path_size, nullptr, nullptr) == 0) out[0] = '\0';
    for (char *c = out; *c; c++)
        if (*c == '\\') *c = '/';
}
#endif

static unsigned long process_id(void) {
#if defined(_WIN32)
    return GetCurrentProcessId();
#else
    return (unsigned long)getpid();
#endif
}

// Sets the environment variable name to value, or unsets it for NULL.
static void set_variable(const char *name, const char *value) {
#if defined(_WIN32)
    SetEnvironmentVariableA(name, value);
#else
    if (value) setenv(name, value, 1);
    else unsetenv(name);
#endif
}

static FILE *open_file(const char *path, const char *mode) {
#if defined(_WIN32)
    wchar_t w[path_size], m[8];
    MultiByteToWideChar(CP_UTF8, 0, mode, -1, m, 8);
    return _wfopen(widen(path, w), m);
#else
    return fopen(path, mode);
#endif
}

static void make_folder(const char *path) {
#if defined(_WIN32)
    wchar_t w[path_size];
    CreateDirectoryW(widen(path, w), nullptr);
#else
    mkdir(path, 0755);
#endif
}

static bool exists(const char *path) {
#if defined(_WIN32)
    wchar_t w[path_size];
    return GetFileAttributesW(widen(path, w)) != INVALID_FILE_ATTRIBUTES;
#else
    struct stat info;
    return stat(path, &info) == 0;
#endif
}

// Removes path, and all under it when it is a folder.
static void remove_tree(const char *path) {
    char inner[path_size];
#if defined(_WIN32)
    wchar_t w[path_size];
    DWORD attributes = GetFileAttributesW(widen(path, w));
    if (attributes == INVALID_FILE_ATTRIBUTES) return;
    if (!(attributes & FILE_ATTRIBUTE_DIRECTORY)) {
        DeleteFileW(w);
        return;
    }
    snprintf(inner, sizeof inner, "%s/*", path);
    wchar_t pattern[path_size];
    WIN32_FIND_DATAW found;
    HANDLE find = FindFirstFileW(widen(inner, pattern), &found);
    for (bool more = find != INVALID_HANDLE_VALUE; more; more = FindNextFileW(find, &found)) {
        if (wcscmp(found.cFileName, L".") == 0 || wcscmp(found.cFileName, L"..") == 0) continue;
        char name[path_size];
        narrow(found.cFileName, name);
        snprintf(inner, sizeof inner, "%s/%s", path, name);
        remove_tree(inner);
    }
    if (find != INVALID_HANDLE_VALUE) FindClose(find);
    RemoveDirectoryW(w);
#else
    DIR *folder = opendir(path);
    for (struct dirent *e; folder && (e = readdir(folder));) {
        if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0) continue;
        snprintf(inner, sizeof inner, "%s/%s", path, e->d_name);
        struct stat info;
        if (lstat(inner, &info) == 0 && S_ISDIR(info.st_mode)) remove_tree(inner);
        else remove(inner);
    }
    if (folder) closedir(folder);
    remove(path);
#endif
}

// ---- the fixtures beside the executable, this process's own, removed as it exits

static char exe_folder[path_size];
static char fixtures[path_size]; // "cog-disk-tests-<process>": a file "<fixtures>.txt" beside it, and this folder

static void put_file(const char *folder, const char *path, const char *text) {
    char full[path_size];
    snprintf(full, sizeof full, "%s/%s", folder, path);
    for (char *slash = strchr(full + 1, '/'); slash; slash = strchr(slash + 1, '/')) {
        *slash = '\0';
        make_folder(full);
        *slash = '/';
    }
    FILE *f = open_file(full, "wb");
    if (!f) return;
    fputs(text, f);
    fclose(f);
}

static void remove_fixtures(void) {
    char path[path_size];
    snprintf(path, sizeof path, "%s/%s.txt", exe_folder, fixtures);
    remove_tree(path);
    snprintf(path, sizeof path, "%s/%s", exe_folder, fixtures);
    remove_tree(path);
}

// Finds the executable's folder once, into exe_folder.
static void find_exe_folder(void) {
    if (exe_folder[0]) return;
#if defined(_WIN32)
    wchar_t path[path_size];
    DWORD length = GetModuleFileNameW(nullptr, path, path_size);
    if (length == 0 || length == path_size) return;
    narrow(path, exe_folder);
#elif defined(__APPLE__)
    char path[path_size];
    uint32_t size = sizeof path;
    if (_NSGetExecutablePath(path, &size) != 0 || !realpath(path, exe_folder)) return;
#else
    ssize_t length = readlink("/proc/self/exe", exe_folder, sizeof exe_folder - 1);
    if (length <= 0) return;
    exe_folder[length] = '\0';
#endif
    *strrchr(exe_folder, '/') = '\0';
}

// Writes the fixtures once: "<fixtures>.txt" holding "beside", and in the folder "inner.txt" holding "inner",
// "data/hero.png" holding "hero" and the empty folder "empty".
static void make_fixtures(void) {
    if (fixtures[0]) return;
    find_exe_folder();
    if (!exe_folder[0]) return;
    snprintf(fixtures, sizeof fixtures, "cog-disk-tests-%lu", process_id());
    char name[path_size], folder[path_size];
    snprintf(name, sizeof name, "%s.txt", fixtures);
    put_file(exe_folder, name, "beside");
    snprintf(folder, sizeof folder, "%s/%s", exe_folder, fixtures);
    put_file(folder, "inner.txt", "inner");
    put_file(folder, "data/hero.png", "hero");
    snprintf(name, sizeof name, "%s/empty", folder);
    make_folder(name);
    atexit(remove_fixtures);
}

// ---- a temporary home, this process's own, removed as it exits

static char home[path_size];

#if TARGET_OS_IOS
// The home iOS gave the process, kept as it starts, before use_home points HOME into the temporary one: the app's
// sandbox, or the Simulator device's data folder for a plain executable spawned there.
static char given_home[path_size];

[[gnu::constructor]] static void keep_given_home(void) {
    const char *given = getenv("HOME");
    snprintf(given_home, sizeof given_home, "%s", given ? given : "");
}
#endif

static void remove_home(void) {
    remove_tree(home);
}

// Points the user data folder into the temporary home, so no test writes into the user's own folders: APPDATA at it
// on Windows, HOME at it with XDG_DATA_HOME unset elsewhere.
static void use_home(void) {
#if defined(_WIN32)
    if (!home[0]) {
        wchar_t temp[path_size];
        if (GetTempPathW(path_size, temp) == 0) return;
        char folder[path_size];
        narrow(temp, folder);
        size_t length = strlen(folder);
        while (length > 0 && folder[length - 1] == '/') folder[--length] = '\0';
        snprintf(home, sizeof home, "%s/cog-disk-home-%lu", folder, process_id());
        make_folder(home);
        atexit(remove_home);
    }
    set_variable("APPDATA", home);
#else
    if (!home[0]) {
        const char *tmp = getenv("TMPDIR");
        snprintf(home, sizeof home, "%s/cog-disk-home-XXXXXX", tmp && *tmp ? tmp : "/tmp");
        if (!mkdtemp(home)) return;
        atexit(remove_home);
    }
    set_variable("HOME", home);
    set_variable("XDG_DATA_HOME", nullptr);
#endif
}

// The user data folder under the temporary home, or a plain Android executable's own folder.
static void user_folder(char *out, size_t size) {
#if defined(_WIN32)
    snprintf(out, size, "%s", home);
#elif defined(__ANDROID__)
    find_exe_folder();
    snprintf(out, size, "%s", exe_folder);
#elif defined(__APPLE__)
    snprintf(out, size, "%s/Library/Application Support", home);
#else
    snprintf(out, size, "%s/.local/share", home);
#endif
}

// The bytes of the file at path, as a string, into out.
static void file_text(const char *path, char *out, size_t size) {
    out[0] = '\0';
    FILE *f = open_file(path, "rb");
    if (!f) return;
    size_t n = fread(out, 1, size - 1, f);
    out[n] = '\0';
    fclose(f);
}

// An app name no other test or run takes.
static const char *unique_app(void) {
    static char name[64];
    static int count;
    snprintf(name, sizeof name, "cog-disk-tests-%lu-%d", process_id(), ++count);
    return name;
}


// The file systems a test made, destroyed once it ends, so their mounts never reach another test.
static cog_fs made[4];
static cog_fs_rw made_rw[4];
static int made_count, made_rw_count;

static void end(void) {
    for (int i = 0; i < made_count; i++) fs_api->destroy(made[i]);
    for (int i = 0; i < made_rw_count; i++) fs_api->rw_destroy(made_rw[i]);
    made_count = made_rw_count = 0;
}

// Leaves the file space empty, the default mount unmounted, and destroys the test's file systems once it ends.
static void begin(void) {
    fs_api->unmount(fs_api->get_default());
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

// Runs frames' background steps, which the workers do where there are some, until f is no longer pending, however long
// that takes, and gives its state.
static cog_file_state settle(cog_file f) {
    while (true) {
        cog_file_state state = fs_api->poll(f);
        if (state != COG_FILE_PENDING) return state;
        cog_job_run_background(nullptr);
        sleep_ms(1);
    }
}

// Whether a ready read of f holds text, closing it.
static bool reads(cog_file f, const char *text) {
    bool same = false;
    if (settle(f) == COG_FILE_READY) {
        cog_bytes data = fs_api->get_data(f);
        same = data.size == strlen(text) && memcmp(data.ptr, text, data.size) == 0;
    }
    fs_api->close(f);
    return same;
}

// f's state once settled, f closed.
static cog_file_state settled(cog_file f) {
    cog_file_state state = settle(f);
    fs_api->close(f);
    return state;
}

// The entry named name in a ready list, or NULL.
static const cog_fs_entry *entry_named(cog_file list, const char *name) {
    uint32_t count = 0;
    const cog_fs_entry *entries = fs_api->get_entries(list, &count);
    for (uint32_t i = 0; i < count; i++)
        if (strcmp(entries[i].name, name) == 0) return &entries[i];
    return nullptr;
}

// A game file system that has every file, holding "game".
static void game_read(void *, cog_fs_request request, const char *) {
    fs_api->complete_read(request, COG_FS_OK, (cog_bytes){"game", 4});
}

static void game_stat(void *, cog_fs_request request, const char *) {
    fs_api->complete_stat(request, COG_FS_NOT_FOUND, (cog_fs_entry){});
}

static void game_list(void *, cog_fs_request request, const char *) {
    fs_api->complete_list(request, COG_FS_NOT_FOUND, nullptr, 0);
}

static const cog_fs_reader game_reader = {game_read, game_stat, game_list, nullptr, nullptr};

// ---- the default mount

// Reads the fixture beside the executable with no mount made, in a process of its own: the default mount, there from
// the first call, then gone once unmounted.
TEST_CHILD(default_mount_reads_beside_the_executable) {
    cog_plugin_register_builtins();
    test_get_apis();
    const char *name = getenv("COG_DISK_TESTS_FIXTURE");
    CHECK(name != nullptr);
    CHECK(reads(fs_api->read(name), "beside"));
    cog_fs fs = fs_api->get_default();
    CHECK(fs.id != 0);

    // At priority 0: asked before a game file system with the same file at -1, after it at 1.
    cog_fs game = fs_api->create(&game_reader, nullptr);
    fs_api->mount_read_only(game, "", -1);
    CHECK(reads(fs_api->read(name), "beside"));
    fs_api->mount_read_only(game, "", 1);
    CHECK(reads(fs_api->read(name), "game"));
    fs_api->destroy(game);

    fs_api->unmount(fs);
    CHECK_EQ_INT(COG_FILE_NOT_FOUND, fs_api->poll(fs_api->read(name)));
}

#endif // HAS_DISKS

TEST(with_no_mount_made_a_fixture_beside_the_executable_reads_through_the_default_mount_until_it_is_unmounted) {
    NEEDS_FOLDERS();
#if HAS_DISKS
    make_fixtures();
    char name[path_size];
    snprintf(name, sizeof name, "%s.txt", fixtures);
    set_variable("COG_DISK_TESTS_FIXTURE", name);
    struct test_child child;
    SPAWN(default_mount_reads_beside_the_executable, &child);
    if (child.exit_code != 0) printf("%s", child.output);
    CHECK_EQ_INT(0, child.exit_code);
#endif
}

// ---- the read-only disk

TEST(a_disk_at_the_root_reads_stats_and_lists_the_fixtures_beside_the_executable_and_a_subfolder_root_reads_under_it) {
    NEEDS_FOLDERS();
#if HAS_DISKS
    begin();
    make_fixtures();
    cog_fs root = keep(fs_api->create_disk(""));
    CHECK(root.id != 0);
    fs_api->mount_read_only(root, "", 0);
    char name[path_size], inner[path_size];
    snprintf(name, sizeof name, "%s.txt", fixtures);
    snprintf(inner, sizeof inner, "%s/inner.txt", fixtures);
    CHECK(reads(fs_api->read(name), "beside"));
    CHECK(reads(fs_api->read(inner), "inner"));

    cog_file stat = fs_api->stat(name);
    CHECK_EQ_INT(COG_FILE_READY, settle(stat));
    CHECK(!fs_api->get_info(stat).is_directory);
    CHECK_EQ_UINT(6, fs_api->get_info(stat).size);
    fs_api->close(stat);
    stat = fs_api->stat(fixtures);
    CHECK_EQ_INT(COG_FILE_READY, settle(stat));
    CHECK(fs_api->get_info(stat).is_directory);
    CHECK_EQ_UINT(0, fs_api->get_info(stat).size);
    fs_api->close(stat);

    cog_file list = fs_api->list("");
    CHECK_EQ_INT(COG_FILE_READY, settle(list));
    const cog_fs_entry *file = entry_named(list, name), *folder = entry_named(list, fixtures);
    CHECK(file != nullptr && folder != nullptr);
    CHECK(!file->is_directory);
    CHECK_EQ_UINT(6, file->size);
    CHECK(folder->is_directory);
    fs_api->close(list);
    list = fs_api->list(fixtures);
    CHECK_EQ_INT(COG_FILE_READY, settle(list));
    uint32_t count = 0;
    const cog_fs_entry *entries = fs_api->get_entries(list, &count);
    CHECK_EQ_UINT(3, count);
    CHECK_EQ_STR("data", entries[0].name);
    CHECK(entries[0].is_directory);
    CHECK_EQ_STR("empty", entries[1].name);
    CHECK_EQ_STR("inner.txt", entries[2].name);
    CHECK_EQ_UINT(5, entries[2].size);
    fs_api->close(list);

    cog_fs sub = keep(fs_api->create_disk(fixtures));
    fs_api->mount_read_only(sub, "sub", 0);
    CHECK(reads(fs_api->read("sub/inner.txt"), "inner"));
    CHECK(reads(fs_api->read("sub/data/hero.png"), "hero"));
    char subfolder_root[path_size];
    snprintf(subfolder_root, sizeof subfolder_root, "%s/data/", fixtures);
    cog_fs data = keep(fs_api->create_disk(subfolder_root));
    fs_api->mount_read_only(data, "data", 0);
    CHECK(reads(fs_api->read("data/hero.png"), "hero"));
#endif
}

TEST(a_bundled_executable_ships_its_files_in_contents_resources_and_an_unbundled_one_beside_it) {
#if defined(__APPLE__)
    char *bundled = cog_disk_files_folder_of("/Applications/Game.app/Contents/MacOS/Game");
    CHECK_EQ_STR("/Applications/Game.app/Contents/Resources", bundled);
    core_api->free(bundled);
    char *loose = cog_disk_files_folder_of("/Users/me/game/bin/game");
    CHECK_EQ_STR("/Users/me/game/bin", loose);
    core_api->free(loose);
    // An iOS bundle keeps its executable at its top.
    char *ios = cog_disk_files_folder_of("/var/containers/Bundle/Application/X/Game.app/Game");
    CHECK_EQ_STR("/var/containers/Bundle/Application/X/Game.app", ios);
    core_api->free(ios);
#else
    SKIP("Apple's bundles only");
#endif
}

#if HAS_DISKS
// What a test's own sink heard in place of the harness's, which comes back when the test ends: how many errors, and
// the first two.
static struct {
    _Atomic int count;
    char said[2][path_size + 64];
} heard;

static void hear(void *, cog_log_level level, const char *message) {
    if (level < COG_LOG_ERROR) return;
    int n = heard.count++;
    if (n < 2) snprintf(heard.said[n], sizeof heard.said[n], "%s", message);
}

// Waits until the test's sink has heard count errors, which a worker or the file space logs after a request settles.
static void wait_to_hear(int count) {
    while (heard.count < count) sleep_ms(1);
}
#endif

TEST(a_missing_file_polls_not_found_unlogged_and_reading_a_folder_polls_failed_logged_with_the_path_and_the_reason) {
    NEEDS_FOLDERS();
#if HAS_DISKS
    begin();
    make_fixtures();
    fs_api->mount_read_only(keep(fs_api->create_disk(fixtures)), "", 0);
    CHECK_EQ_INT(COG_FILE_NOT_FOUND, settled(fs_api->read("missing.txt")));
    CHECK_EQ_INT(COG_FILE_NOT_FOUND, settled(fs_api->read("missing/inner.txt")));
    CHECK_EQ_INT(COG_FILE_NOT_FOUND, settled(fs_api->read("inner.txt/below")));
    CHECK_EQ_INT(COG_FILE_NOT_FOUND, settled(fs_api->stat("missing.txt")));
    CHECK_EQ_INT(COG_FILE_NOT_FOUND, settled(fs_api->list("missing")));

    char reason[path_size + 64];
#if defined(_WIN32)
    const char *why = "it is a folder";
#else
    const char *why = "Is a directory";
#endif
    snprintf(reason, sizeof reason, "%s/%s/empty\": could not read it: %s", exe_folder, fixtures, why);
    heard.count = 0;
    core_api->on_log(hear, nullptr);
    CHECK_EQ_INT(COG_FILE_FAILED, settled(fs_api->read("empty")));
    // The file space logs the failure after the read settles, on the thread completing it.
    wait_to_hear(2);
    core_api->on_log(nullptr, nullptr);
    CHECK_EQ_INT(2, heard.count);
    CHECK(strstr(heard.said[0], reason) != nullptr);
    CHECK_EQ_STR("\"empty\": a file system failed to read it", heard.said[1]);
#endif
}

TEST(in_single_thread_mode_a_read_polls_pending_until_a_frames_background_work_runs_it) {
    NEEDS_FOLDERS();
    if (core_api->job_get_worker_count() != 0) SKIP("workers run the reads: single-thread mode or one core only");
#if HAS_DISKS
    begin();
    make_fixtures();
    fs_api->mount_read_only(keep(fs_api->create_disk(fixtures)), "", 0);
    cog_file f = fs_api->read("inner.txt");
    CHECK_EQ_INT(COG_FILE_PENDING, fs_api->poll(f));
    CHECK_EQ_INT(COG_FILE_PENDING, fs_api->poll(f));
    cog_job_run_background(nullptr);
    CHECK_EQ_INT(COG_FILE_READY, fs_api->poll(f));
    fs_api->close(f);
#endif
}

TEST(on_apple_and_windows_as_on_linux_a_name_that_differs_in_case_from_the_one_on_disk_answers_not_found) {
    NEEDS_FOLDERS();
#if HAS_DISKS
    begin();
    make_fixtures();
    fs_api->mount_read_only(keep(fs_api->create_disk(fixtures)), "", 0);
    CHECK(reads(fs_api->read("data/hero.png"), "hero"));
    CHECK_EQ_INT(COG_FILE_NOT_FOUND, settled(fs_api->read("Data/Hero.png")));
    CHECK_EQ_INT(COG_FILE_NOT_FOUND, settled(fs_api->read("data/Hero.png")));
    CHECK_EQ_INT(COG_FILE_NOT_FOUND, settled(fs_api->read("DATA/hero.png")));
    CHECK_EQ_INT(COG_FILE_NOT_FOUND, settled(fs_api->stat("Data")));
    CHECK_EQ_INT(COG_FILE_NOT_FOUND, settled(fs_api->list("Data")));

    // The root's names are the game's too.
    char root[path_size];
    snprintf(root, sizeof root, "%s/DATA", fixtures);
    fs_api->mount_read_only(keep(fs_api->create_disk(root)), "upper", 0);
    CHECK_EQ_INT(COG_FILE_NOT_FOUND, settled(fs_api->read("upper/hero.png")));
#endif
}

// ---- the read-write disk

TEST(a_read_write_disk_makes_its_folders_on_the_first_write_then_reads_lists_stats_and_removes_the_file) {
    NEEDS_FOLDERS();
#if HAS_DISKS
    begin();
    use_home();
    const char *app = unique_app();
    char folder[path_size], app_folder[path_size], file[path_size], text[64];
    user_folder(folder, sizeof folder);
    snprintf(app_folder, sizeof app_folder, "%s/%s", folder, app);
    snprintf(file, sizeof file, "%s/saves/slot1.bin", app_folder);

    cog_fs_rw saves = keep_rw(fs_api->rw_create_disk(app, "saves"));
    CHECK(saves.id != 0);
    fs_api->mount_read_write(saves, "saves", 0);
    CHECK(!exists(app_folder));
    CHECK_EQ_INT(COG_FILE_NOT_FOUND, settled(fs_api->list("saves")));
    CHECK(!exists(app_folder));

    CHECK_EQ_INT(COG_FILE_READY, settled(fs_api->write("saves/slot1.bin", (cog_bytes){"saved", 5})));
    file_text(file, text, sizeof text);
    CHECK_EQ_STR("saved", text);
    CHECK(reads(fs_api->read("saves/slot1.bin"), "saved"));

    // A second write replaces the file whole, and leaves nothing else beside it.
    CHECK_EQ_INT(COG_FILE_READY, settled(fs_api->write("saves/slot1.bin", (cog_bytes){"again", 5})));
    CHECK(reads(fs_api->read("saves/slot1.bin"), "again"));
    cog_file list = fs_api->list("saves");
    CHECK_EQ_INT(COG_FILE_READY, settle(list));
    uint32_t count = 0;
    const cog_fs_entry *entries = fs_api->get_entries(list, &count);
    CHECK_EQ_UINT(1, count);
    CHECK_EQ_STR("slot1.bin", entries[0].name);
    CHECK_EQ_UINT(5, entries[0].size);
    fs_api->close(list);
    cog_file stat = fs_api->stat("saves/slot1.bin");
    CHECK_EQ_INT(COG_FILE_READY, settle(stat));
    CHECK_EQ_UINT(5, fs_api->get_info(stat).size);
    fs_api->close(stat);

    // Folders under it are made too.
    CHECK_EQ_INT(COG_FILE_READY, settled(fs_api->write("saves/deep/er/slot2.bin", (cog_bytes){"x", 1})));
    CHECK(reads(fs_api->read("saves/deep/er/slot2.bin"), "x"));

    CHECK_EQ_INT(COG_FILE_READY, settled(fs_api->remove("saves/slot1.bin")));
    CHECK(!exists(file));
    CHECK_EQ_INT(COG_FILE_NOT_FOUND, settled(fs_api->read("saves/slot1.bin")));
    CHECK_EQ_INT(COG_FILE_NOT_FOUND, settled(fs_api->remove("saves/slot1.bin")));
#endif
}

TEST(a_null_app_name_writes_under_cog_engine) {
    NEEDS_FOLDERS();
#if HAS_DISKS
    begin();
    use_home();
    char folder[path_size], file[path_size], text[64];
    user_folder(folder, sizeof folder);
    snprintf(file, sizeof file, "%s/cog-engine/null-app/a.txt", folder);
    fs_api->mount_read_write(keep_rw(fs_api->rw_create_disk(nullptr, "null-app")), "", 0);
    CHECK_EQ_INT(COG_FILE_READY, settled(fs_api->write("a.txt", (cog_bytes){"engine", 6})));
    file_text(file, text, sizeof text);
    CHECK_EQ_STR("engine", text);
#endif
}

// The criterion's own app and root, in the home iOS gives: nothing points it into the temporary one. The file is
// removed, and the folders the write made with it where nothing else is in them.
TEST(on_ios_a_write_to_game_saves_lands_in_library_application_support_game_saves_of_the_sandbox_or_simulator_device) {
#if TARGET_OS_IOS
    begin();
    CHECK(given_home[0]);
#if TARGET_OS_SIMULATOR
    // Inside the simulated device, never in the Mac user's own folders.
    const char *device = getenv("SIMULATOR_SHARED_RESOURCES_DIRECTORY");
    CHECK(device && *device);
    CHECK(strncmp(given_home, device, strlen(device)) == 0);
#endif
    set_variable("HOME", given_home);
    char name[64], game[path_size], saves[path_size], file[path_size], text[64];
    snprintf(name, sizeof name, "cog-disk-tests-%lu.txt", process_id());
    snprintf(game, sizeof game, "%s/Library/Application Support/game", given_home);
    snprintf(saves, sizeof saves, "%s/saves", game);
    snprintf(file, sizeof file, "%s/%s", saves, name);
    fs_api->mount_read_write(keep_rw(fs_api->rw_create_disk("game", "saves")), "", 0);
    CHECK_EQ_INT(COG_FILE_READY, settled(fs_api->write(name, (cog_bytes){"saved", 5})));
    file_text(file, text, sizeof text);
    remove(file);
    rmdir(saves);
    rmdir(game);
    CHECK_EQ_STR("saved", text);
#else
    SKIP("iOS's sandbox only");
#endif
}

TEST(on_linux_the_user_data_folder_follows_xdg_data_home_when_it_is_set) {
#if defined(__linux__) && !defined(__ANDROID__)
    begin();
    use_home();
    char data_home[path_size], file[path_size], text[64];
    snprintf(data_home, sizeof data_home, "%s/xdg", home);
    set_variable("XDG_DATA_HOME", data_home);
    const char *app = unique_app();
    snprintf(file, sizeof file, "%s/%s/a.txt", data_home, app);
    cog_fs_rw fs = keep_rw(fs_api->rw_create_disk(app, ""));
    set_variable("XDG_DATA_HOME", nullptr);
    fs_api->mount_read_write(fs, "", 0);
    CHECK_EQ_INT(COG_FILE_READY, settled(fs_api->write("a.txt", (cog_bytes){"xdg", 3})));
    file_text(file, text, sizeof text);
    CHECK_EQ_STR("xdg", text);
#else
    SKIP("Linux's folders only");
#endif
}

TEST(a_root_with_dot_dot_or_a_leading_slash_makes_fs_api_create_disk_return_0_and_set_the_last_error) {
    EXPECT_ERROR("fs_api->create_disk: \"../up\": the root may not contain \"..\"");
    CHECK_EQ_UINT(0, fs_api->create_disk("../up").id);
    CHECK_EQ_STR("fs_api->create_disk: \"../up\": the root may not contain \"..\"", core_api->get_last_error());
    EXPECT_ERROR("fs_api->create_disk: \"/abs\": the root may not start with \"/\"");
    CHECK_EQ_UINT(0, fs_api->create_disk("/abs").id);
    EXPECT_ERROR("fs_api->create_disk: the root is NULL");
    CHECK_EQ_UINT(0, fs_api->create_disk(nullptr).id);
}

// Each create refused logs its reason once, in a child, whose whole output is its log.
TEST_CHILD(creates_disks_with_dot_dot) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_UINT(0, fs_api->create_disk("../up").id);
    CHECK_EQ_STR("fs_api->create_disk: \"../up\": the root may not contain \"..\"", core_api->get_last_error());
    CHECK_EQ_UINT(0, fs_api->rw_create_disk("game", "saves/../up").id);
    CHECK_EQ_STR("fs_api->rw_create_disk: \"saves/../up\": the root may not contain \"..\"", core_api->get_last_error());
}

TEST(a_root_with_dot_dot_fails_each_create_logging_its_reason_once) {
    struct test_child child;
    SPAWN(creates_disks_with_dot_dot, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK_EQ_STR("ERROR: fs_api->create_disk: \"../up\": the root may not contain \"..\"\n"
                 "ERROR: fs_api->rw_create_disk: \"saves/../up\": the root may not contain \"..\"\n",
                 child.output);
}

TEST(an_app_name_or_root_with_dot_dot_or_a_leading_slash_or_an_app_name_with_a_slash_fails_the_read_write_create) {
#if HAS_DISKS
    begin();
    use_home();
#endif
    EXPECT_ERROR("fs_api->rw_create_disk: \"a/../b\": the root may not contain \"..\"");
    CHECK_EQ_UINT(0, fs_api->rw_create_disk("game", "a/../b").id);
    EXPECT_ERROR("fs_api->rw_create_disk: \"/saves\": the root may not start with \"/\"");
    CHECK_EQ_UINT(0, fs_api->rw_create_disk("game", "/saves").id);
    EXPECT_ERROR("fs_api->rw_create_disk: \"..\": the app name may not contain \"..\"");
    CHECK_EQ_UINT(0, fs_api->rw_create_disk("..", "").id);
    EXPECT_ERROR("fs_api->rw_create_disk: \"/game\": the app name may not start with \"/\"");
    CHECK_EQ_UINT(0, fs_api->rw_create_disk("/game", "").id);
    EXPECT_ERROR("fs_api->rw_create_disk: \"studio/game\": the app name may not contain \"/\"");
    CHECK_EQ_UINT(0, fs_api->rw_create_disk("studio/game", "").id);
    CHECK_EQ_STR("fs_api->rw_create_disk: \"studio/game\": the app name may not contain \"/\"", core_api->get_last_error());
    EXPECT_ERROR("fs_api->rw_create_disk: \"\": the app name is empty");
    CHECK_EQ_UINT(0, fs_api->rw_create_disk("", "").id);
}

#if HAS_DISKS
// "セーブ/スロット1.dat" and "café.txt", in UTF-8.
static const char save_folder[] = "\xe3\x82\xbb\xe3\x83\xbc\xe3\x83\x96";
static const char save_file[] = "\xe3\x82\xb9\xe3\x83\xad\xe3\x83\x83\xe3\x83\x88"
                                "1.dat";
static const char cafe[] = "caf\xc3\xa9.txt";
#endif

TEST(names_in_utf8_round_trip_through_write_list_and_read_and_are_the_same_names_on_disk) {
    NEEDS_FOLDERS();
#if HAS_DISKS
    begin();
    use_home();
    const char *app = unique_app();
    char folder[path_size], save[path_size], on_disk[path_size];
    user_folder(folder, sizeof folder);
    snprintf(save, sizeof save, "%s/%s", save_folder, save_file);
    fs_api->mount_read_write(keep_rw(fs_api->rw_create_disk(app, "")), "", 0);
    CHECK_EQ_INT(COG_FILE_READY, settled(fs_api->write(save, (cog_bytes){"slot", 4})));
    CHECK_EQ_INT(COG_FILE_READY, settled(fs_api->write(cafe, (cog_bytes){"cafe!", 5})));
    snprintf(on_disk, sizeof on_disk, "%s/%s/%s", folder, app, save);
    CHECK(exists(on_disk));
    snprintf(on_disk, sizeof on_disk, "%s/%s/%s", folder, app, cafe);
    CHECK(exists(on_disk));

    cog_file list = fs_api->list("");
    CHECK_EQ_INT(COG_FILE_READY, settle(list));
    uint32_t count = 0;
    const cog_fs_entry *entries = fs_api->get_entries(list, &count);
    CHECK_EQ_UINT(2, count);
    CHECK_EQ_STR(cafe, entries[0].name);
    CHECK_EQ_UINT(5, entries[0].size);
    CHECK_EQ_STR(save_folder, entries[1].name);
    CHECK(entries[1].is_directory);
    fs_api->close(list);
    list = fs_api->list(save_folder);
    CHECK_EQ_INT(COG_FILE_READY, settle(list));
    entries = fs_api->get_entries(list, &count);
    CHECK_EQ_UINT(1, count);
    CHECK_EQ_STR(save_file, entries[0].name);
    fs_api->close(list);

    CHECK(reads(fs_api->read(save), "slot"));
    CHECK(reads(fs_api->read(cafe), "cafe!"));
#endif
}

TEST(a_path_longer_than_260_characters_writes_stats_reads_back_and_removes) {
    NEEDS_FOLDERS();
#if HAS_DISKS
    begin();
    use_home();
    char name[101], path[path_size];
    memset(name, 'n', 100);
    name[100] = '\0';
    snprintf(path, sizeof path, "%s/%s/%s/long.txt", name, name, name);
    CHECK(strlen(path) > 260);
    fs_api->mount_read_write(keep_rw(fs_api->rw_create_disk(unique_app(), "")), "", 0);
    CHECK_EQ_INT(COG_FILE_READY, settled(fs_api->write(path, (cog_bytes){"long", 4})));
    CHECK(reads(fs_api->read(path), "long"));
    cog_file stat = fs_api->stat(path);
    CHECK_EQ_INT(COG_FILE_READY, settle(stat));
    CHECK_EQ_UINT(4, fs_api->get_info(stat).size);
    fs_api->close(stat);
    CHECK_EQ_INT(COG_FILE_READY, settled(fs_api->remove(path)));
    CHECK_EQ_INT(COG_FILE_NOT_FOUND, settled(fs_api->read(path)));
#endif
}

TEST(on_windows_a_backslash_or_colon_fails_a_root_or_app_name_at_the_create_and_a_path_at_its_operation_logged) {
#if defined(_WIN32)
    begin();
    use_home();
    EXPECT_ERROR("fs_api->create_disk: \"a\\b\": the root may not contain \"\\\", which Windows reads as a separator");
    CHECK_EQ_UINT(0, fs_api->create_disk("a\\b").id);
    CHECK_EQ_STR("fs_api->create_disk: \"a\\b\": the root may not contain \"\\\", which Windows reads as a separator",
                 core_api->get_last_error());
    EXPECT_ERROR("fs_api->create_disk: \"c:x\": the root may not contain \":\", which Windows reads as a drive or a "
                 "stream");
    CHECK_EQ_UINT(0, fs_api->create_disk("c:x").id);
    EXPECT_ERROR("fs_api->rw_create_disk: \"studio\\game\": the app name may not contain \"\\\", which Windows reads as "
                 "a separator");
    CHECK_EQ_UINT(0, fs_api->rw_create_disk("studio\\game", "").id);
    EXPECT_ERROR("fs_api->rw_create_disk: \"game:x\": the app name may not contain \":\", which Windows reads as a "
                 "drive or a stream");
    CHECK_EQ_UINT(0, fs_api->rw_create_disk("game:x", "").id);
    EXPECT_ERROR("fs_api->rw_create_disk: \"saves\\x\": the root may not contain \"\\\", which Windows reads as a "
                 "separator");
    CHECK_EQ_UINT(0, fs_api->rw_create_disk("game", "saves\\x").id);
    CHECK_EQ_STR("fs_api->rw_create_disk: \"saves\\x\": the root may not contain \"\\\", which Windows reads as a "
                 "separator",
                 core_api->get_last_error());

    // One with ".." or a leading "/" the file space refuses at the call, as on every system.
    EXPECT_ERROR("fs_api->write: \"x\\..\\escaped.txt\": paths may not contain \"..\"");
    CHECK_EQ_UINT(0, fs_api->write("x\\..\\escaped.txt", (cog_bytes){"x", 1}).id);
    EXPECT_ERROR("fs_api->read: \"/escaped.txt\": paths may not start with \"/\"");
    CHECK_EQ_UINT(0, fs_api->read("/escaped.txt").id);
    CHECK_EQ_STR("fs_api->read: \"/escaped.txt\": paths may not start with \"/\"", core_api->get_last_error());

    // A path holding either fails at the disk, logged, and nothing is made: not even the app's folder.
    const char *app = unique_app();
    char folder[path_size], app_folder[path_size], reason[path_size + 128];
    user_folder(folder, sizeof folder);
    snprintf(app_folder, sizeof app_folder, "%s/%s", folder, app);
    fs_api->mount_read_write(keep_rw(fs_api->rw_create_disk(app, "inside")), "", 0);
    snprintf(reason, sizeof reason,
             "\"%s/inside/x\\escaped.txt\": could not write it: the path may not contain \"\\\", which Windows "
             "reads as a separator",
             app_folder);
    heard.count = 0;
    core_api->on_log(hear, nullptr);
    CHECK_EQ_INT(COG_FILE_FAILED, settled(fs_api->write("x\\escaped.txt", (cog_bytes){"x", 1})));
    CHECK_EQ_INT(COG_FILE_FAILED, settled(fs_api->write("c:escaped.txt", (cog_bytes){"x", 1})));
    CHECK_EQ_INT(COG_FILE_FAILED, settled(fs_api->read("x\\escaped.txt")));
    CHECK_EQ_INT(COG_FILE_FAILED, settled(fs_api->list("c:")));
    // Each logged by the disk, then by the file space.
    wait_to_hear(8);
    core_api->on_log(nullptr, nullptr);
    CHECK_EQ_INT(8, heard.count);
    CHECK_EQ_STR(reason, heard.said[0]);
    CHECK(!exists(app_folder));
#else
    SKIP("Windows' own refusals");
#endif
}

// ---- the registered folders' res (architecture.md, Files a plugin carries)
//
// Each child is a game started from its project's root, a temporary folder of its own, which it registers folders of.

#if HAS_DISKS

#if defined(_WIN32)
#define SYSTEM "windows"
#elif defined(__ANDROID__)
#define SYSTEM "android"
#elif defined(__linux__)
#define SYSTEM "linux"
#elif TARGET_OS_IOS
#define SYSTEM "ios"
#else
#define SYSTEM "macos"
#endif

#if defined(__aarch64__)
#define CPU "aarch64"
#define OTHER_CPU "x86_64"
#else
#define CPU "x86_64"
#define OTHER_CPU "aarch64"
#endif

static char project[path_size];

static void go_to(const char *folder) {
#if defined(_WIN32)
    wchar_t w[path_size];
    MultiByteToWideChar(CP_UTF8, 0, folder, -1, w, path_size);
    CHECK(SetCurrentDirectoryW(w));
#else
    CHECK_EQ_INT(0, chdir(folder));
#endif
}

static void remove_project(void) {
    go_to(exe_folder); // Windows keeps a process's current folder from being removed
    remove_tree(project);
}

// Composes the child on headless platform and starts it in its project's root, empty.
static void start_in_a_project(void) {
    test_register_headless();
    test_get_apis();
    find_exe_folder();
    snprintf(project, sizeof project, "%s/cog-disk-tests-project-%lu", exe_folder, process_id());
    make_folder(project);
    atexit(remove_project);
    go_to(project);
}

static cog_file_state settle_stat(const char *path, cog_fs_entry *info) {
    cog_file f = fs_api->stat(path);
    cog_file_state state = settle(f);
    if (state == COG_FILE_READY) *info = fs_api->get_info(f);
    fs_api->close(f);
    return state;
}

static void check_reading_the_parts(void) {
    CHECK(reads(fs_api->read("licenses/font.txt"), "for all"));
    CHECK(reads(fs_api->read("licenses/system.txt"), "for the system"));
    CHECK(reads(fs_api->read("licenses/cpu.txt"), "for the cpu"));
    CHECK(reads(fs_api->read("second.txt"), "second"));
    CHECK_EQ_INT(COG_FILE_NOT_FOUND, settled(fs_api->read("licenses/other.txt")));
    CHECK_EQ_INT(COG_FILE_NOT_FOUND, settled(fs_api->read("licenses/library.txt")));
    CHECK_EQ_INT(COG_FILE_NOT_FOUND, settled(fs_api->list("missing")));

    cog_fs_entry info = {};
    CHECK_EQ_INT(COG_FILE_READY, settle_stat("licenses/system.txt", &info));
    CHECK(!info.is_directory);
    CHECK_EQ_UINT(14, info.size);
    CHECK_EQ_INT(COG_FILE_READY, settle_stat("licenses", &info));
    CHECK(info.is_directory);

    cog_file list = fs_api->list("licenses");
    CHECK_EQ_INT(COG_FILE_READY, settle(list));
    uint32_t count = 0;
    const cog_fs_entry *entries = fs_api->get_entries(list, &count);
    CHECK_EQ_UINT(4, count);
    CHECK_EQ_STR("cpu.txt", entries[0].name);
    CHECK_EQ_UINT(11, entries[0].size);
    CHECK_EQ_STR("font.txt", entries[1].name);
    CHECK_EQ_STR("second", entries[2].name);
    CHECK(entries[2].is_directory);
    CHECK_EQ_STR("system.txt", entries[3].name);
    fs_api->close(list);
}

static int read_the_parts_in_test_run(void *) {
    check_reading_the_parts();
    return 0;
}

TEST_CHILD(reads_the_parts_as_one) {
    start_in_a_project();
    put_file(project, "files/all/res/licenses/font.txt", "for all");
    put_file(project, "files/" SYSTEM "/res/licenses/system.txt", "for the system");
    put_file(project, "files/" SYSTEM "-" CPU "/res/licenses/cpu.txt", "for the cpu");
    put_file(project, "files/" SYSTEM "-" OTHER_CPU "/res/licenses/other.txt", "another cpu's");
    put_file(project, "files/web/res/licenses/other.txt", "another system's");
    put_file(project, "files/all/lib/licenses/library.txt", "no res");
    put_file(project, "plugins/second/files/all/res/second.txt", "second");
    put_file(project, "plugins/second/files/all/res/licenses/second/a.txt", "a");
    cog_plugin_register_files("files");
    cog_plugin_register_files("plugins/first/../second/files");
    make_folder("plugins/first");
    check_reading_the_parts();
    // In cog_test_run too, wherever the current folder is by then.
    go_to(exe_folder);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){0}, read_the_parts_in_test_run, nullptr));
}

// Checks that the disk, then the file space, logged operation failing on path, at first and at second in the project.
static void check_heard_in_two_places(const char *path, const char *operation, const char *first, const char *second) {
    char expected[path_size + 64];
    snprintf(expected, sizeof expected,
             "\"%s\": could not %s it: it is in two places, \"%s/%s\" and \"%s/%s\"", path, operation, project, first,
             project, second);
    wait_to_hear(2);
    CHECK_EQ_INT(2, heard.count);
    CHECK_EQ_STR(expected, heard.said[0]);
    heard.count = 0;
}

// The same file in two folders, in two of one's parts, and a file where another has a folder.
TEST_CHILD(reads_a_file_in_two_folders) {
    start_in_a_project();
    put_file(project, "one/all/res/twice.txt", "1");
    put_file(project, "two/all/res/twice.txt", "2");
    put_file(project, "one/all/res/both.txt", "1");
    put_file(project, "one/" SYSTEM "/res/both.txt", "2");
    put_file(project, "one/all/res/mixed/a.txt", "a");
    put_file(project, "two/all/res/mixed", "a file");
    cog_plugin_register_files("one");
    cog_plugin_register_files("two");
    core_api->on_log(hear, nullptr);
    CHECK_EQ_INT(COG_FILE_FAILED, settled(fs_api->read("twice.txt")));
    check_heard_in_two_places("twice.txt", "read", "one/all/res/twice.txt", "two/all/res/twice.txt");
    CHECK_EQ_INT(COG_FILE_FAILED, settled(fs_api->stat("both.txt")));
    check_heard_in_two_places("both.txt", "stat", "one/all/res/both.txt", "one/" SYSTEM "/res/both.txt");
    CHECK_EQ_INT(COG_FILE_FAILED, settled(fs_api->stat("mixed")));
    check_heard_in_two_places("mixed", "stat", "one/all/res/mixed", "two/all/res/mixed");
    CHECK(reads(fs_api->read("mixed/a.txt"), "a"));

    // A list gives each name once.
    cog_file list = fs_api->list("");
    CHECK_EQ_INT(COG_FILE_READY, settle(list));
    const char *previous = "";
    uint32_t count = 0, twice = 0;
    const cog_fs_entry *entries = fs_api->get_entries(list, &count);
    for (uint32_t i = 0; i < count; i++) {
        CHECK(strcmp(previous, entries[i].name) != 0);
        previous = entries[i].name;
        twice += strcmp(entries[i].name, "twice.txt") == 0;
    }
    CHECK_EQ_UINT(1, twice);
    fs_api->close(list);
    CHECK_EQ_INT(0, heard.count);
}

// A part the system fails on: its error fails a read and a stat, while a list keeps what the other parts have.
TEST_CHILD(reads_a_part_that_fails) {
    start_in_a_project();
    put_file(project, "files/all/res/loop/a.txt", "a");
    put_file(project, "files/" SYSTEM "/res/b.txt", "b");
    cog_plugin_register_files("files");
    core_api->on_log(hear, nullptr);
#if defined(_WIN32)
    // The disk refuses a separator of Windows', once no mount above it has.
    fs_api->unmount(fs_api->get_default());
    CHECK_EQ_INT(COG_FILE_FAILED, settled(fs_api->read("loop\\a.txt")));
    wait_to_hear(2);
    CHECK_EQ_STR("\"loop\\a.txt\": could not read it: the path may not contain \"\\\", which Windows reads as a "
                 "separator",
                 heard.said[0]);
#else
    // A link to itself, which no user's rights let the system follow.
    CHECK_EQ_INT(0, symlink("loop", "files/" SYSTEM "/res/loop"));
    char start[path_size + 64];
    snprintf(start, sizeof start, "\"%s/files/" SYSTEM "/res/loop\": could not list it: ", project);
    cog_file list = fs_api->list("loop");
    CHECK_EQ_INT(COG_FILE_READY, settle(list));
    CHECK(entry_named(list, "a.txt") != nullptr);
    fs_api->close(list);
    CHECK_EQ_INT(1, heard.count);
    CHECK(strncmp(start, heard.said[0], strlen(start)) == 0);
    heard.count = 0;
    CHECK_EQ_INT(COG_FILE_FAILED, settled(fs_api->read("loop/a.txt")));
    wait_to_hear(2);
    CHECK(strstr(heard.said[0], "/res/loop/a.txt\": could not read it: ") != nullptr);
#endif
}

TEST_CHILD(registers_folders_late) {
    start_in_a_project();
    put_file(project, "files/all/res/late.txt", "late");
    CHECK_EQ_INT(COG_FILE_NOT_FOUND, settled(fs_api->read("late.txt")));
    cog_plugin_register_files("files");
    CHECK(reads(fs_api->read("late.txt"), "late"));
}

TEST_CHILD(ships_files_over_the_registered) {
    start_in_a_project();
    make_fixtures();
    char shipped[path_size], carried[path_size];
    snprintf(shipped, sizeof shipped, "%s.txt", fixtures);
    snprintf(carried, sizeof carried, "files/all/res/%s", shipped);
    put_file(project, carried, "carried");
    cog_plugin_register_files("files");
    CHECK(reads(fs_api->read(shipped), "beside"));

    // Below a mount of the lowest priority too.
    cog_fs game = fs_api->create(&game_reader, nullptr);
    put_file(project, "files/all/res/below.txt", "carried");
    fs_api->mount_read_only(game, "", INT32_MIN);
    CHECK(reads(fs_api->read("below.txt"), "game"));
    fs_api->destroy(game);
    CHECK(reads(fs_api->read("below.txt"), "carried"));

    // The game's own layout keeps them, with the default mount gone.
    fs_api->unmount(fs_api->get_default());
    CHECK(reads(fs_api->read(shipped), "carried"));
}

TEST_CHILD(registers_missing_folders) {
    start_in_a_project();
    make_fixtures();
    cog_plugin_register_files("missing");
    make_folder("empty");
    cog_plugin_register_files("empty");
    char shipped[path_size];
    snprintf(shipped, sizeof shipped, "%s.txt", fixtures);
    CHECK(reads(fs_api->read(shipped), "beside"));
    CHECK_EQ_INT(COG_FILE_NOT_FOUND, settled(fs_api->read("nowhere.txt")));
    CHECK_EQ_INT(COG_FILE_NOT_FOUND, settled(fs_api->stat("nowhere.txt")));
    CHECK_EQ_INT(COG_FILE_NOT_FOUND, settled(fs_api->list("nowhere")));
    CHECK_EQ_INT(COG_FILE_READY, settled(fs_api->list("")));
}

#endif // HAS_DISKS

// A child that logged nothing but cog's version, where it ran the engine, and passed.
#define CHECK_PROJECT_PASSED(name)                                                                                     \
    do {                                                                                                               \
        struct test_child child;                                                                                       \
        SPAWN(name, &child);                                                                                           \
        if (child.exit_code != 0) printf("%s", child.output);                                                          \
        CHECK_EQ_INT(0, child.exit_code);                                                                              \
        CHECK(!strstr(child.output, "ERROR: "));                                                                       \
    } while (0)

TEST(the_res_of_a_registered_folder_s_all_system_and_cpu_is_read_stated_and_listed_as_one_and_no_other_s) {
    NEEDS_FOLDERS();
#if HAS_DISKS
    CHECK_PROJECT_PASSED(reads_the_parts_as_one);
#endif
}

TEST(a_file_in_two_registered_folders_or_two_of_one_s_parts_fails_its_read_and_stat_naming_both_and_lists_once) {
    NEEDS_FOLDERS();
#if HAS_DISKS
    CHECK_PROJECT_PASSED(reads_a_file_in_two_folders);
#endif
}

TEST(a_part_the_system_fails_on_fails_a_read_logged_and_is_left_out_of_a_list_the_others_give) {
    NEEDS_FOLDERS();
#if HAS_DISKS
    CHECK_PROJECT_PASSED(reads_a_part_that_fails);
#endif
}

TEST(a_folder_registered_after_the_builtins_and_a_read_is_seen) {
    NEEDS_FOLDERS();
#if HAS_DISKS
    CHECK_PROJECT_PASSED(registers_folders_late);
#endif
}

TEST(the_game_s_shipped_files_and_every_mount_win_over_the_registered_folders) {
    NEEDS_FOLDERS();
#if HAS_DISKS
    CHECK_PROJECT_PASSED(ships_files_over_the_registered);
#endif
}

TEST(a_registered_folder_that_is_missing_or_empty_breaks_nothing) {
    NEEDS_FOLDERS();
#if HAS_DISKS
    CHECK_PROJECT_PASSED(registers_missing_folders);
#endif
}
