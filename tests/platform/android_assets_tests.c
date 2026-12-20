// Android's assets: the folder index the assets' disk stats and lists from, made from an APK's zip directory, through
// platform's private header. The disk itself needs an app, which a test run through adb shell is not.

#include "platform/platform.h"
#include "test.h"

#if defined(__ANDROID__)

#include "core/core.h"

#include <stdio.h>
#include <string.h>

// ---- a zip, made in memory

typedef struct zip_entry {
    const char *name;
    uint32_t size, offset;
} zip_entry;

typedef struct zip {
    uint8_t bytes[16384];
    size_t size;
    zip_entry entries[32];
    uint32_t count;
} zip;

static void put16(zip *apk, uint32_t value) {
    apk->bytes[apk->size++] = (uint8_t)value;
    apk->bytes[apk->size++] = (uint8_t)(value >> 8);
}

static void put32(zip *apk, uint32_t value) {
    put16(apk, value & 0xffff);
    put16(apk, value >> 16);
}

static void put_bytes(zip *apk, const void *bytes, size_t size) {
    memcpy(apk->bytes + apk->size, bytes, size);
    apk->size += size;
}

// Adds a stored entry named name holding size bytes of 'x': its local header, then its data.
static void add(zip *apk, const char *name, uint32_t size) {
    apk->entries[apk->count++] = (zip_entry){name, size, (uint32_t)apk->size};
    put32(apk, 0x04034b50);
    for (int i = 0; i < 5; i++) put16(apk, 0); // version, flags, method, time, date
    put32(apk, 0);                             // crc
    put32(apk, size);
    put32(apk, size);
    put16(apk, (uint32_t)strlen(name));
    put16(apk, 0);
    put_bytes(apk, name, strlen(name));
    memset(apk->bytes + apk->size, 'x', size);
    apk->size += size;
}

// Writes the central directory and its end record, saying it holds count entries, followed by comment.
static void finish_saying(zip *apk, uint32_t count, const char *comment) {
    uint32_t start = (uint32_t)apk->size;
    for (uint32_t i = 0; i < apk->count; i++) {
        const zip_entry *entry = &apk->entries[i];
        put32(apk, 0x02014b50);
        for (int j = 0; j < 6; j++) put16(apk, 0); // versions, flags, method, time, date
        put32(apk, 0);                             // crc
        put32(apk, entry->size);
        put32(apk, entry->size);
        put16(apk, (uint32_t)strlen(entry->name));
        for (int j = 0; j < 4; j++) put16(apk, 0); // extra, comment, disk, internal attributes
        put32(apk, 0);                             // external attributes
        put32(apk, entry->offset);
        put_bytes(apk, entry->name, strlen(entry->name));
    }
    uint32_t directory_size = (uint32_t)apk->size - start;
    put32(apk, 0x06054b50);
    put16(apk, 0);
    put16(apk, 0);
    put16(apk, count);
    put16(apk, count);
    put32(apk, directory_size);
    put32(apk, start);
    put16(apk, (uint32_t)strlen(comment));
    put_bytes(apk, comment, strlen(comment));
}

static void finish(zip *apk) {
    finish_saying(apk, apk->count, "");
}

// An APK's entries: the assets beside the rest, an explicit folder entry, paths the index leaves out and a second
// entry for one path.
static void add_apk_entries(zip *apk) {
    add(apk, "AndroidManifest.xml", 7);
    add(apk, "lib/arm64-v8a/libgame.so", 9);
    add(apk, "assets/a.txt", 5);
    add(apk, "assets/data/", 0);
    add(apk, "assets/data/hero.png", 4);
    add(apk, "assets/data/levels/one.txt", 3);
    add(apk, "assets/data/levels/two.txt", 0);
    add(apk, "assets/data-x", 2);
    add(apk, "assets/a.txt", 9);
    add(apk, "assets/../escaped.txt", 1);
    add(apk, "assets/data//double.txt", 1);
    add(apk, "assets/", 0);
    add(apk, "res/layout.xml", 6);
}

// The index of apk, failing the test when none is made.
static cog_android_asset_index *index_of(zip *apk) {
    char reason[cog_disk_reason_size] = "";
    cog_android_asset_index *index = cog_android_asset_index_make(apk->bytes, apk->size, reason);
    if (!index) printf("no index: %s\n", reason);
    return index;
}

// path's entry in index, which must be there, into *info.
static void stat_of(const cog_android_asset_index *index, const char *path, cog_fs_entry *info) {
    *info = (cog_fs_entry){.name = "unset"};
    CHECK_EQ_INT(COG_FS_OK, cog_android_asset_index_stat(index, path, info));
    CHECK_EQ_PTR(nullptr, info->name);
}

// ---- the index

TEST(the_index_gives_the_folders_names_and_exact_sizes_under_assets_nested_folders_included) {
    static zip apk;
    apk = (zip){};
    add_apk_entries(&apk);
    finish(&apk);
    cog_android_asset_index *index = index_of(&apk);
    CHECK(index != nullptr);

    cog_fs_entry info;
    stat_of(index, "", &info);
    CHECK(info.is_directory);
    stat_of(index, "a.txt", &info);
    CHECK(!info.is_directory);
    CHECK_EQ_UINT(5, info.size); // the first entry for a path wins
    stat_of(index, "data", &info);
    CHECK(info.is_directory);
    CHECK_EQ_UINT(0, info.size);
    stat_of(index, "data/levels", &info);
    CHECK(info.is_directory);
    stat_of(index, "data/levels/one.txt", &info);
    CHECK(!info.is_directory);
    CHECK_EQ_UINT(3, info.size);
    stat_of(index, "data/levels/two.txt", &info);
    CHECK(!info.is_directory);
    CHECK_EQ_UINT(0, info.size);

    cog_fs_entry *entries = nullptr;
    uint32_t count = 0;
    CHECK_EQ_INT(COG_FS_OK, cog_android_asset_index_list(index, "", &entries, &count));
    CHECK_EQ_UINT(3, count);
    CHECK_EQ_STR("a.txt", entries[0].name);
    CHECK_EQ_UINT(5, entries[0].size);
    CHECK_EQ_STR("data", entries[1].name);
    CHECK(entries[1].is_directory);
    CHECK_EQ_STR("data-x", entries[2].name);
    CHECK(!entries[2].is_directory);
    CHECK_EQ_UINT(2, entries[2].size);
    core_api->free(entries);

    // data-x sorts between data and data's files, and is no entry of data.
    CHECK_EQ_INT(COG_FS_OK, cog_android_asset_index_list(index, "data", &entries, &count));
    CHECK_EQ_UINT(2, count);
    CHECK_EQ_STR("hero.png", entries[0].name);
    CHECK(!entries[0].is_directory);
    CHECK_EQ_UINT(4, entries[0].size);
    CHECK_EQ_STR("levels", entries[1].name);
    CHECK(entries[1].is_directory);
    core_api->free(entries);

    CHECK_EQ_INT(COG_FS_OK, cog_android_asset_index_list(index, "data/levels", &entries, &count));
    CHECK_EQ_UINT(2, count);
    CHECK_EQ_STR("one.txt", entries[0].name);
    CHECK_EQ_UINT(3, entries[0].size);
    CHECK_EQ_STR("two.txt", entries[1].name);
    CHECK_EQ_UINT(0, entries[1].size);
    core_api->free(entries);

    cog_android_asset_index_free(index);
}

TEST(what_lies_outside_assets_or_at_a_path_cog_refuses_is_not_found_and_a_file_lists_as_not_found) {
    static zip apk;
    apk = (zip){};
    add_apk_entries(&apk);
    finish(&apk);
    cog_android_asset_index *index = index_of(&apk);
    CHECK(index != nullptr);
    cog_fs_entry info;
    const char *missing[] = {"AndroidManifest.xml", "lib", "res/layout.xml", "missing.txt", "dat", "data/hero",
                             "a.txt/below", "../escaped.txt", "data//double.txt", "data/double.txt"};
    for (size_t i = 0; i < sizeof missing / sizeof *missing; i++)
        CHECK_EQ_INT(COG_FS_NOT_FOUND, cog_android_asset_index_stat(index, missing[i], &info));
    cog_fs_entry *entries = nullptr;
    uint32_t count = 0;
    CHECK_EQ_INT(COG_FS_NOT_FOUND, cog_android_asset_index_list(index, "a.txt", &entries, &count));
    CHECK_EQ_INT(COG_FS_NOT_FOUND, cog_android_asset_index_list(index, "missing", &entries, &count));
    cog_android_asset_index_free(index);
}

TEST(an_apk_with_no_assets_lists_an_empty_root_and_one_whose_directory_ends_in_a_comment_still_indexes) {
    static zip apk;
    apk = (zip){};
    add(&apk, "AndroidManifest.xml", 7);
    finish(&apk);
    cog_android_asset_index *index = index_of(&apk);
    CHECK(index != nullptr);
    cog_fs_entry *entries = nullptr;
    uint32_t count = 1;
    CHECK_EQ_INT(COG_FS_OK, cog_android_asset_index_list(index, "", &entries, &count));
    CHECK_EQ_UINT(0, count);
    core_api->free(entries);
    cog_android_asset_index_free(index);

    apk = (zip){};
    add(&apk, "assets/a.txt", 5);
    finish_saying(&apk, 1, "a comment after the directory");
    index = index_of(&apk);
    CHECK(index != nullptr);
    cog_fs_entry info;
    stat_of(index, "a.txt", &info);
    CHECK_EQ_UINT(5, info.size);
    cog_android_asset_index_free(index);
}

TEST(bytes_with_no_zip_directory_one_running_past_the_end_or_one_cut_short_make_no_index_and_say_why) {
    static zip apk;
    char reason[cog_disk_reason_size];
    memset(apk.bytes, 'x', 100);
    CHECK_EQ_PTR(nullptr, cog_android_asset_index_make(apk.bytes, 100, reason));
    CHECK_EQ_STR("it holds no zip directory", reason);

    apk = (zip){};
    add(&apk, "assets/a.txt", 5);
    finish(&apk);
    // The directory's offset, the end record's bytes 16 to 19, past the end.
    apk.bytes[apk.size - 6 + 3] = 0x7f;
    CHECK_EQ_PTR(nullptr, cog_android_asset_index_make(apk.bytes, apk.size, reason));
    CHECK_EQ_STR("its zip directory runs past its end", reason);

    apk = (zip){};
    add(&apk, "assets/a.txt", 5);
    finish_saying(&apk, 2, "");
    CHECK_EQ_PTR(nullptr, cog_android_asset_index_make(apk.bytes, apk.size, reason));
    CHECK_EQ_STR("its zip directory is broken", reason);
}

#endif
