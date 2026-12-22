// Where the registered folders, those of the files the game and its plugins carry, keep a file on this system
// (architecture.md, Files a plugin carries): what the registered folders' disk reads res from, and library_load lib.

#include "platform/builtin/base/base.h"
#include "cog.h"
#include "core/api.h"

#include <stdio.h>
#include <string.h>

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
#else
#define CPU "x86_64"
#endif

// The parts of a registered folder this system takes, as one.
static const char *const parts[] = {"all", SYSTEM, SYSTEM "-" CPU};
constexpr uint32_t part_count = sizeof parts / sizeof *parts;

char *cog_registered_join(uint32_t index, const char *kind, const char *path, size_t *checked) {
    const char *folder = cog_plugin_get_files(index / part_count);
    if (!folder) return nullptr;
    *checked = strlen(folder);
    char part[32];
    snprintf(part, sizeof part, "%s/%s", parts[index % part_count], kind);
    char *in_part = cog_disk_join(folder, part);
    char *full = cog_disk_join(in_part, path);
    core_api->free(in_part);
    return full;
}
