// The game cogtool's macOS tests bundle as an .app and run from its Contents/MacOS, linked statically and dynamically.
// It opens no window: it reads level.txt, which the bundle's --files gives, and NOTICES.txt through
// platform_api->fs_create_disk(""), which in a bundle is its Contents/Resources (architecture.md, Files), prints each
// and quits; it exits with 1 where one cannot be read.

#include <cog.h>

#include <stdio.h>

static const cog_core_api *core_api; // got right after the composition
static const cog_platform_api *platform_api;

static const char *const paths[] = {"level.txt", "NOTICES.txt"};
constexpr int path_count = sizeof paths / sizeof *paths;

static int next;
static cog_file file;
static bool failed;

// Reads each path in turn, returning false while one is pending.
static bool read_each(void *, uint32_t) {
    for (;;) {
        if (file.id) {
            cog_file_state state = platform_api->file_poll(file);
            if (state == COG_FILE_PENDING) return false;
            if (state == COG_FILE_READY) {
                cog_bytes data = platform_api->file_get_data(file);
                printf("%s: %.*s\n", paths[next - 1], (int)data.size, (const char *)data.ptr);
            } else {
                printf("%s: cannot read it\n", paths[next - 1]);
                failed = true;
            }
            platform_api->file_close(file);
            file = (cog_file){0};
        }
        if (next == path_count) {
            platform_api->quit();
            return true;
        }
        file = platform_api->file_read(paths[next++]);
    }
}

int main(void) {
    cog_plugin_register_builtins();
    core_api = cog_core_api_get();
    platform_api = cog_platform_api_get();
    // The disk where the bundle's files ship, made here in the place of cog's own mount of it.
    platform_api->fs_unmount(platform_api->fs_get_default());
    platform_api->fs_mount_read_only(platform_api->fs_create_disk(""), "", 0);
    core_api->job_release(core_api->job_run(read_each, nullptr, 1, COG_JOB_BACKGROUND));
    cog_run();
    return failed ? 1 : 0;
}
