// A file system of a test's own whose files are texts in the test, for a child that loads them (architecture.md,
// Testing).

#pragma once

#include "cog.h"

#include <string.h>

typedef const char *(*text_file_fn)(const char *path); // the text of the file at path, NULL for none
typedef cog_bytes (*file_bytes_fn)(const char *path);   // the bytes of the file at path, ptr NULL for none

static inline void read_text_file(void *payload, cog_fs_request request, const char *path) {
    const char *text = (*(text_file_fn *)payload)(path);
    if (text) fs_api->complete_read(request, COG_FS_OK, (cog_bytes){text, strlen(text)});
    else fs_api->complete_read(request, COG_FS_NOT_FOUND, (cog_bytes){});
}

static inline void read_file_bytes(void *payload, cog_fs_request request, const char *path) {
    const cog_bytes bytes = (*(file_bytes_fn *)payload)(path);
    fs_api->complete_read(request, bytes.ptr ? COG_FS_OK : COG_FS_NOT_FOUND, bytes);
}

static inline void stat_text_file(void *, cog_fs_request request, const char *) {
    fs_api->complete_stat(request, COG_FS_NOT_FOUND, (cog_fs_entry){});
}

static inline void list_text_files(void *, cog_fs_request request, const char *) {
    fs_api->complete_list(request, COG_FS_NOT_FOUND, nullptr, 0);
}

static inline void release_text_file(void *, cog_fs_request) {}

// Mounts the files that reader reads with payload in the place of the files there are.
static inline void mount_files_of(const cog_fs_reader *reader, void *payload) {
    fs_api->unmount(fs_api->get_default());
    fs_api->mount_read_only(fs_api->create(reader, payload), "", 0);
}

// Mounts them in the place of the files there are, in cog_test_run's body.
static inline void mount_text_files(text_file_fn get_text) {
    static text_file_fn mounted;
    static const cog_fs_reader reader = {read_text_file, stat_text_file, list_text_files, release_text_file, nullptr};
    mounted = get_text;
    mount_files_of(&reader, &mounted);
}

// The same for files that are bytes in the test, and not all of them texts.
static inline void mount_file_bytes(file_bytes_fn get_bytes) {
    static file_bytes_fn mounted;
    static const cog_fs_reader reader = {read_file_bytes, stat_text_file, list_text_files, release_text_file, nullptr};
    mounted = get_bytes;
    mount_files_of(&reader, &mounted);
}
