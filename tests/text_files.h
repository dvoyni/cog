// A file system of a test's own whose files are texts in the test, for a child that loads them (architecture.md,
// Testing).

#pragma once

#include "cog.h"

#include <string.h>

typedef const char *(*text_file_fn)(const char *path); // the text of the file at path, NULL for none

static inline void read_text_file(void *payload, cog_fs_request request, const char *path) {
    const char *text = (*(text_file_fn *)payload)(path);
    if (text) fs_api->complete_read(request, COG_FS_OK, (cog_bytes){text, strlen(text)});
    else fs_api->complete_read(request, COG_FS_NOT_FOUND, (cog_bytes){});
}

static inline void stat_text_file(void *, cog_fs_request request, const char *) {
    fs_api->complete_stat(request, COG_FS_NOT_FOUND, (cog_fs_entry){});
}

static inline void list_text_files(void *, cog_fs_request request, const char *) {
    fs_api->complete_list(request, COG_FS_NOT_FOUND, nullptr, 0);
}

static inline void release_text_file(void *, cog_fs_request) {}

// Mounts them in the place of the files there are, in cog_test_run's body.
static inline void mount_text_files(text_file_fn get_text) {
    static text_file_fn mounted;
    static const cog_fs_reader reader = {read_text_file, stat_text_file, list_text_files, release_text_file, nullptr};
    mounted = get_text;
    fs_api->unmount(fs_api->get_default());
    fs_api->mount_read_only(fs_api->create(&reader, &mounted), "", 0);
}
