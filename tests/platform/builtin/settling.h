// The files a disk reads in the background, waited for by the tests of the disks and of the packs on them. Included after
// _DEFAULT_SOURCE is defined, which declares on glibc what threads.h calls.

#pragma once

#include "cog.h"
#include "core/builtin/core.h"
#include "core/threads.h"
#include "platform/builtin/folders.h"

#include <string.h>

#if HAS_DISKS

// Runs frames' background steps, which the workers do where there are some, until f is no longer pending, however long
// that takes, and gives its state.
static inline cog_file_state settle(cog_file f) {
    while (true) {
        cog_file_state state = fs_api->poll(f);
        if (state != COG_FILE_PENDING) return state;
        cog_job_run_background(nullptr);
        sleep_ms(1);
    }
}

// Whether a ready read of f holds text, closing it.
static inline bool reads(cog_file f, const char *text) {
    bool same = false;
    if (settle(f) == COG_FILE_READY) {
        cog_bytes data = fs_api->get_data(f);
        same = data.size == strlen(text) && (data.size == 0 || memcmp(data.ptr, text, data.size) == 0);
    }
    fs_api->close(f);
    return same;
}

// f's state once settled, f closed.
static inline cog_file_state settled(cog_file f) {
    cog_file_state state = settle(f);
    fs_api->close(f);
    return state;
}

#endif // HAS_DISKS
