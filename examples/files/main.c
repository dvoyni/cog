// The files and packs example: it opens no window, walks cog's one file space, logs what it finds and quits.
//
// - Three read-only mounts at the root: the disk where the files ship, which cog mounts at priority 0 by itself;
//   data.pack, the example's data/ folder packed at build time, at priority 10, loaded on first use from the disk
//   beneath it; and the loose patch/ folder at priority 20, overriding one packed file.
// - The root listed from all three merged, the patched file and a packed one read, their exact sizes from stats, and
//   a missing optional file told apart from a failure.
// - data.pack read into memory, mounted at dlc/, then unmounted and destroyed.
// - The save folder mounted read-write at saves/, holding a run counter read, incremented and written back.
// - A path with .. refused, with the reason cog gives.
//
// Every operation is asynchronous, so the walk runs in a background job item that returns false while a file is
// pending, and picks up where it left off when called again.

#include <cog.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const cog_core_api *core_api; // got right after the composition
static const cog_platform_api *platform_api; // got right after the composition

// Names the save folder, so a shipped game never changes it.
#define APP_NAME "cog-example-files"

typedef struct example {
    int stage;            // the walk's next stage
    cog_file file;        // the operation the stage before started; 0 when none is pending
    uint64_t read_size;   // the size of the file read last, which its stat must give
    cog_file dlc_file;    // data.pack's bytes, which must outlive the file system made of them
    cog_fs dlc;
    unsigned runs;        // this run's count
    bool failed;
} example;

static example walk_state;

// Logs a failed operation, which makes the example exit with 1.
static void fail(example *ex, const char *what, const char *path, cog_file_state state) {
    core_api->log(COG_LOG_ERROR, "%s %s: %s", what, path, state == COG_FILE_NOT_FOUND ? "not found" : "failed");
    ex->failed = true;
}

static void log_listing(example *ex, const char *path, cog_file_state state) {
    if (state != COG_FILE_READY) {
        fail(ex, "listing", path, state);
        return;
    }
    uint32_t count = 0;
    const cog_fs_entry *entries = platform_api->file_get_entries(ex->file, &count);
    core_api->log(COG_LOG_INFO, "the root lists %u entries, from the disk, data.pack, patch/ and the saves/ mount merged:", count);
    for (uint32_t i = 0; i < count; i++) {
        if (entries[i].is_directory) core_api->log(COG_LOG_INFO, "  %s/", entries[i].name);
        else core_api->log(COG_LOG_INFO, "  %s, %llu bytes", entries[i].name, (unsigned long long)entries[i].size);
    }
}

static void log_text(example *ex, const char *path, cog_file_state state) {
    if (state != COG_FILE_READY) {
        fail(ex, "reading", path, state);
        return;
    }
    cog_bytes data = platform_api->file_get_data(ex->file);
    ex->read_size = data.size;
    // The text without its line break.
    int length = (int)data.size;
    if (length > 0 && ((const char *)data.ptr)[length - 1] == '\n') length--;
    core_api->log(COG_LOG_INFO, "%s reads \"%.*s\"", path, length, (const char *)data.ptr);
}

static void log_size(example *ex, const char *path, cog_file_state state) {
    if (state != COG_FILE_READY) {
        fail(ex, "stat of", path, state);
        return;
    }
    uint64_t size = platform_api->file_get_info(ex->file).size;
    core_api->log(COG_LOG_INFO, "%s is %llu bytes, as read", path, (unsigned long long)size);
    if (size != ex->read_size) {
        core_api->log(COG_LOG_ERROR, "the stat of %s gives %llu bytes, the read %llu", path, (unsigned long long)size,
                (unsigned long long)ex->read_size);
        ex->failed = true;
    }
}

// Each stage takes the result of the operation the one before started, then starts its own.
static bool walk(void *payload, uint32_t index) {
    (void)index;
    example *ex = payload;
    for (;;) {
        cog_file_state state = ex->file.id ? platform_api->file_poll(ex->file) : COG_FILE_READY;
        if (state == COG_FILE_PENDING) return false;
        switch (ex->stage++) {
        case 0:
            ex->file = platform_api->file_list("");
            continue;
        case 1:
            log_listing(ex, "", state);
            platform_api->file_close(ex->file);
            // patch/ has its own copy, which wins.
            ex->file = platform_api->file_read("levels/2.txt");
            continue;
        case 2:
            log_text(ex, "levels/2.txt", state);
            platform_api->file_close(ex->file);
            ex->file = platform_api->file_stat("levels/2.txt");
            continue;
        case 3:
            log_size(ex, "levels/2.txt", state);
            platform_api->file_close(ex->file);
            ex->file = platform_api->file_read("hello.txt");
            continue;
        case 4:
            log_text(ex, "hello.txt", state);
            platform_api->file_close(ex->file);
            ex->file = platform_api->file_stat("hello.txt");
            continue;
        case 5:
            log_size(ex, "hello.txt", state);
            platform_api->file_close(ex->file);
            // An optional file: absent is not a failure.
            ex->file = platform_api->file_read("settings.txt");
            continue;
        case 6:
            if (state == COG_FILE_NOT_FOUND) core_api->log(COG_LOG_INFO, "settings.txt is not there: the defaults stand");
            else if (state == COG_FILE_READY) core_api->log(COG_LOG_INFO, "settings.txt is there");
            else fail(ex, "reading", "settings.txt", state);
            platform_api->file_close(ex->file);
            ex->file = platform_api->file_read("data.pack");
            continue;
        case 7:
            // A pack the game holds in memory, such as one it downloaded, mounted over everything at dlc/. Its bytes
            // stay valid until the file system is destroyed, so the read stays open until then.
            if (state != COG_FILE_READY) {
                fail(ex, "reading", "data.pack", state);
                platform_api->file_close(ex->file);
            } else {
                ex->dlc_file = ex->file;
                ex->dlc = platform_api->fs_create_memory(platform_api->file_get_data(ex->dlc_file));
                platform_api->fs_mount_read_only(ex->dlc, "dlc/", 30);
            }
            // The pack's own copy: patch/ covers levels/2.txt at the root only.
            ex->file = platform_api->file_read("dlc/levels/2.txt");
            continue;
        case 8:
            log_text(ex, "dlc/levels/2.txt", state);
            platform_api->file_close(ex->file);
            if (ex->dlc.id) {
                platform_api->fs_unmount(ex->dlc);
                platform_api->fs_destroy(ex->dlc);
                platform_api->file_close(ex->dlc_file);
                core_api->log(COG_LOG_INFO, "dlc/ is unmounted and destroyed");
            }
            ex->file = platform_api->file_read("saves/runs.txt");
            continue;
        case 9:
            // The first run finds no counter.
            if (state == COG_FILE_READY) {
                cog_bytes data = platform_api->file_get_data(ex->file);
                char count[16] = {0};
                memcpy(count, data.ptr, data.size < sizeof count - 1 ? data.size : sizeof count - 1);
                ex->runs = (unsigned)strtoul(count, NULL, 10);
            } else if (state != COG_FILE_NOT_FOUND) {
                fail(ex, "reading", "saves/runs.txt", state);
            }
            platform_api->file_close(ex->file);
            ex->runs++;
            char text[16];
            int length = snprintf(text, sizeof text, "%u\n", ex->runs);
            // The write copies its data at the call.
            ex->file = platform_api->file_write("saves/runs.txt", (cog_bytes){text, (size_t)length});
            continue;
        case 10:
            if (state == COG_FILE_READY) core_api->log(COG_LOG_INFO, "this is run %u, counted in saves/runs.txt", ex->runs);
            else fail(ex, "writing", "saves/runs.txt", state);
            platform_api->file_close(ex->file);
            // No path reaches outside the file space: cog refuses it at the call, logging why.
            cog_file outside = platform_api->file_read("../outside.txt");
            if (outside.id == 0) {
                core_api->log(COG_LOG_INFO, "../outside.txt is refused: %s", core_api->get_last_error());
            } else {
                core_api->log(COG_LOG_ERROR, "../outside.txt was not refused");
                ex->failed = true;
                platform_api->file_close(outside);
            }
            platform_api->quit();
            return true;
        }
    }
}

int main(void) {
    cog_plugin_register_builtins();
    core_api = cog_core_api_get();
    platform_api = cog_platform_api_get();
    // data.pack, over the disk; it loads on its first operation, read from the disk beneath it.
    platform_api->fs_mount_read_only(platform_api->fs_create_pack("data.pack"), "", 10);
    // patch/, beside the executable, over the pack.
    platform_api->fs_mount_read_only(platform_api->fs_create_disk("patch"), "", 20);
    // The app's folder in the user's data folder, made on the first write.
    platform_api->fs_mount_read_write(platform_api->fs_rw_create_disk(APP_NAME, ""), "saves/", 0);

    // Released at once, since nothing asks about it: it runs to the end, and quits.
    core_api->job_release(core_api->job_run(walk, &walk_state, 1, COG_JOB_BACKGROUND));
    cog_run();
    return walk_state.failed ? 1 : 0;
}
