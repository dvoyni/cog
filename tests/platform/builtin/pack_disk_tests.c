// Pack file systems over cog's own disk, whose packs are read file by file and never held whole: a folder beside the
// test executable, through cog.h. The registered folders' and the user data folder's are disk_tests.c's, and packs held
// whole pack_tests.c's. The web's disks give no pack to read so.

// threads.h's nanosleep, which glibc declares under -std=c23 only when asked, before the first header.
#define _DEFAULT_SOURCE

#include "test.h"

#include "cog.h"
#include "core/builtin/core.h"
#include "platform/builtin/folders.h"
#include "platform/builtin/packs.h"
#include "platform/builtin/platform.h"
#include "platform/builtin/settling.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if HAS_DISKS

// ---- the folder the packs lie in, this process's own, beside the executable

static char folder_name[64];
static char folder[path_size];

static void remove_folder(void) {
    remove_tree(folder);
}

// The running test's file systems: the disk over the folder, at the root, and packs over it.
static cog_fs disk, packs[2];

static void end(void) {
    for (int i = 0; i < 2; i++) fs_api->destroy(packs[i]);
    fs_api->destroy(disk);
    memset(packs, 0, sizeof packs);
    disk = (cog_fs){};
    remove_folder();
}

// Mounts the disk over the folder, empty, as the only mount, and destroys the test's file systems once it ends.
static void begin(void) {
    if (!folder[0]) {
        find_exe_folder();
        snprintf(folder_name, sizeof folder_name, "cog-pack-disk-tests-%lu", process_id());
        snprintf(folder, sizeof folder, "%s/%s", exe_folder, folder_name);
        atexit(remove_folder);
    }
    make_folder(folder);
    fs_api->unmount(fs_api->get_default());
    disk = fs_api->create_disk(folder_name);
    fs_api->mount_read_only(disk, "", 0);
    test_at_end(end);
}

// Whether a stat of path settles ready with size, or as a directory for UINT64_MAX.
static bool stats(const char *path, uint64_t size) {
    cog_file f = fs_api->stat(path);
    bool ready = settle(f) == COG_FILE_READY;
    cog_fs_entry info = fs_api->get_info(f);
    fs_api->close(f);
    return ready && (size == UINT64_MAX ? info.is_directory : !info.is_directory && info.size == size);
}

// Mounts a pack file system over the pack at path, above the disk, as the test's index-th.
static void mount_pack(int index, const char *path) {
    packs[index] = fs_api->create_pack(path);
    CHECK(packs[index].id != 0);
    fs_api->mount_read_only(packs[index], "", 1 + index);
}

static const item level_items[] = {
    {"levels/1.txt", "one"},
    {"empty.txt", ""},
    {"a.txt", "alpha"},
    {"levels/2.txt", "two!"},
};

static void put_level_pack(const char *path) {
    uint8_t bytes[512];
    put_bytes(folder, path, bytes, WRITE_PACK(bytes, level_items));
}

// ---- reading

TEST(a_pack_on_a_disk_reads_stats_and_lists_its_files_and_leaves_the_rest_to_the_mounts_beneath) {
    begin();
    put_level_pack("packs/assets.pack");
    put_file(folder, "loose.txt", "loose");
    mount_pack(0, "packs/assets.pack");
    CHECK(reads(fs_api->read("levels/2.txt"), "two!"));
    CHECK(reads(fs_api->read("a.txt"), "alpha"));
    CHECK(reads(fs_api->read("empty.txt"), ""));
    CHECK(reads(fs_api->read("loose.txt"), "loose"));
    CHECK(stats("levels/1.txt", 3));
    CHECK(stats("empty.txt", 0));
    CHECK(stats("levels", UINT64_MAX));
    CHECK_EQ_INT(COG_FILE_NOT_FOUND, settled(fs_api->read("levels")));
    CHECK_EQ_INT(COG_FILE_NOT_FOUND, settled(fs_api->read("levels/3.txt")));

    cog_file list = fs_api->list("levels");
    CHECK_EQ_INT(COG_FILE_READY, settle(list));
    uint32_t count = 0;
    const cog_fs_entry *entries = fs_api->get_entries(list, &count);
    CHECK_EQ_UINT(2, count);
    CHECK_EQ_STR("1.txt", entries[0].name);
    CHECK_EQ_UINT(3, entries[0].size);
    CHECK_EQ_STR("2.txt", entries[1].name);
    fs_api->close(list);
}

TEST(a_pack_on_a_disk_with_many_files_reads_them_all_at_once) {
    begin();
    // A table of about 100 KB, and each file's text its path.
    constexpr uint32_t file_count = 2000;
    static char paths[file_count][40];
    static item items[file_count];
    static uint8_t bytes[file_count * (40 + 12 + 40) + 12];
    for (uint32_t i = 0; i < file_count; i++) {
        snprintf(paths[i], sizeof paths[i], "a/folder/with/a/long/name/%04u.txt", i);
        items[i] = (item){paths[i], paths[i]};
    }
    put_bytes(folder, "many.pack", bytes, write_pack(bytes, items, file_count));
    mount_pack(0, "many.pack");
    // The first ones wait for the table; every read is a job of its own, and none is closed before the last is read.
    static cog_file files[file_count / 5];
    constexpr uint32_t read_count = sizeof files / sizeof *files;
    for (uint32_t i = 0; i < read_count; i++) files[i] = fs_api->read(paths[i * 5]);
    uint32_t right = 0;
    for (uint32_t i = 0; i < read_count; i++) {
        if (settle(files[i]) != COG_FILE_READY) continue;
        cog_bytes data = fs_api->get_data(files[i]);
        right += data.size == strlen(paths[i * 5]) && memcmp(data.ptr, paths[i * 5], data.size) == 0;
    }
    for (uint32_t i = 0; i < read_count; i++) fs_api->close(files[i]);
    CHECK_EQ_UINT(read_count, right);
}

// ---- the disk, and the file, once the pack is found

TEST(a_pack_on_a_disk_goes_on_once_its_disk_is_destroyed_and_another_pack_covers_it) {
    begin();
    put_level_pack("assets.pack");
    uint8_t bytes[256];
    const item other[] = {{"a.txt", "from the other"}};
    put_bytes(folder, "over/assets.pack", bytes, WRITE_PACK(bytes, other));
    mount_pack(0, "assets.pack");
    CHECK(reads(fs_api->read("a.txt"), "alpha"));

    char over_root[path_size];
    snprintf(over_root, sizeof over_root, "%s/over", folder_name);
    packs[1] = fs_api->create_disk(over_root);
    fs_api->mount_read_only(packs[1], "", 0);
    CHECK(reads(fs_api->read("a.txt"), "alpha"));
    fs_api->destroy(packs[1]);
    packs[1] = (cog_fs){};
    fs_api->destroy(disk);
    disk = (cog_fs){};
    CHECK(reads(fs_api->read("levels/1.txt"), "one"));
}

// Checks that every read under the pack fails, its reason logged once for them all, while its table still answers.
static void check_told_of_a_change_once(void) {
    counted heard = {"the pack was changed, replaced or removed", 0, ""};
    core_api->on_log(count_messages, &heard);
    CHECK_EQ_INT(COG_FILE_FAILED, settled(fs_api->read("a.txt")));
    cog_forget_logged_errors();
    CHECK_EQ_INT(COG_FILE_FAILED, settled(fs_api->read("levels/1.txt")));
    CHECK_EQ_INT(COG_FILE_FAILED, settled(fs_api->read("empty.txt")));
    CHECK_EQ_INT(1, heard.count);
    CHECK_EQ_STR("\"assets.pack\": the pack was changed, replaced or removed since its table was read, so nothing more "
                 "is read from it: destroy its file system and create it again",
                 heard.last);
    CHECK(stats("a.txt", 5));
    CHECK_EQ_INT(COG_FILE_READY, settled(fs_api->list("levels")));
    CHECK_EQ_INT(COG_FILE_NOT_FOUND, settled(fs_api->read("missing.txt")));
}

static void mount_level_pack_and_read_it(void) {
    put_level_pack("assets.pack");
    mount_pack(0, "assets.pack");
    CHECK(reads(fs_api->read("a.txt"), "alpha"));
}

// The time assets.pack was modified, in the system's own units; 0 where it cannot be told.
static uint64_t get_level_pack_modified(void) {
    char path[path_size], reason[cog_disk_reason_size];
    snprintf(path, sizeof path, "%s/assets.pack", folder);
    cog_disk_file file;
    cog_disk_stamp stamp;
    if (cog_disk_open_file(path, &file, &stamp, reason) != COG_FS_OK) return 0;
    cog_disk_close_file(file);
    return stamp.modified;
}

TEST(a_pack_removed_from_its_disk_fails_its_reads_logged_once) {
    begin();
    mount_level_pack_and_read_it();
    char path[path_size];
    snprintf(path, sizeof path, "%s/assets.pack", folder);
    remove_tree(path); // no handle keeps it, on Windows too
    check_told_of_a_change_once();
}

TEST(a_pack_cut_short_on_its_disk_fails_its_reads_logged_once) {
    begin();
    mount_level_pack_and_read_it();
    uint8_t bytes[512];
    put_bytes(folder, "assets.pack", bytes, WRITE_PACK(bytes, level_items) - 1);
    check_told_of_a_change_once();
}

TEST(a_pack_written_over_by_one_of_its_size_fails_its_reads_logged_once) {
    begin();
    mount_level_pack_and_read_it();
    // The system's clock for files moves in steps, so it is written until its time is another.
    uint64_t first = get_level_pack_modified();
    CHECK(first != 0);
    do put_level_pack("assets.pack");
    while (get_level_pack_modified() == first);
    check_told_of_a_change_once();
}

TEST(a_pack_on_a_disk_destroyed_with_a_read_in_flight_completes_it) {
    begin();
    mount_level_pack_and_read_it();
    cog_file read = fs_api->read("levels/2.txt"), dropped = fs_api->read("levels/1.txt");
    fs_api->close(dropped);
    fs_api->destroy(packs[0]);
    packs[0] = (cog_fs){};
    CHECK(reads(read, "two!"));
}

TEST(a_pack_on_a_disk_destroyed_before_its_table_is_read_completes_what_waited) {
    begin();
    put_level_pack("assets.pack");
    mount_pack(0, "assets.pack");
    cog_file read = fs_api->read("levels/2.txt");
    fs_api->destroy(packs[0]);
    packs[0] = (cog_fs){};
    fs_api->destroy(disk);
    disk = (cog_fs){};
    CHECK(reads(read, "two!"));
}

// ---- what is no pack

// Whether the pack at path fails every operation under it, logged once with a reason that holds reason.
static bool fails_to_load(const char *path, const char *reason) {
    counted heard = {"the pack failed to load", 0, ""};
    core_api->on_log(count_messages, &heard);
    mount_pack(0, path);
    bool failed = settled(fs_api->read("a.txt")) == COG_FILE_FAILED &&
                  settled(fs_api->stat("a.txt")) == COG_FILE_FAILED;
    fs_api->destroy(packs[0]);
    packs[0] = (cog_fs){};
    core_api->on_log(nullptr, nullptr);
    if (failed && heard.count == 1 && strstr(heard.last, reason)) return true;
    printf("    %s, heard %d: \"%s\", not \"%s\"\n", failed ? "failed" : "did not fail", heard.count, heard.last, reason);
    return false;
}

TEST(a_pack_on_a_disk_that_is_malformed_missing_or_a_folder_fails_every_operation_logged_once) {
    begin();
    uint8_t bytes[512];
    size_t size = WRITE_PACK(bytes, level_items);
    put_bytes(folder, "cut.pack", bytes, size - 1);
    CHECK(fails_to_load("cut.pack", "run past the pack's"));
    put_bytes(folder, "short.pack", bytes, 7);
    CHECK(fails_to_load("short.pack", "it is 7 bytes, too short for a pack"));
    put_bytes(folder, "table.pack", bytes, 30);
    CHECK(fails_to_load("table.pack", "is cut off at 30 bytes"));
    // A table of 4 GB that the file does not back.
    put_u32(bytes + 4, UINT32_MAX);
    put_bytes(folder, "huge.pack", bytes, size);
    CHECK(fails_to_load("huge.pack", "its table of 4294967295 bytes is cut off"));
    put_file(folder, "text.pack", "hello, I am no pack");
    CHECK(fails_to_load("text.pack", "it is no pack, or an older cogtool's"));
    CHECK(fails_to_load("missing.pack", "no mount has it"));
    put_file(folder, "folder.pack/a.txt", "a");
#if defined(_WIN32)
    CHECK(fails_to_load("folder.pack", "it is a folder"));
#else
    CHECK(fails_to_load("folder.pack", "Is a directory"));
#endif
}

#endif // HAS_DISKS
