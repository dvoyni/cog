// Where a library loaded at run time is looked for (architecture.md, Libraries loaded at run time): where cogtool puts
// libraries, then the registered folders' lib. iOS, which loads none, leaves this out.

#include "platform/builtin/base/base.h"
#include "cog.h"
#include "core/api.h"

#include <stdio.h>
#include <string.h>

static const char *const call = "platform_api->library_load";

// Adds place, where the library was looked for, and the reason it was not loaded from there to *tried, the log line's
// list, from core_api->alloc and NULL when empty.
static void add_tried(char **tried, const char *place, const char *reason) {
    size_t length = *tried ? strlen(*tried) : 0;
    size_t size = length + strlen(place) + strlen(reason) + sizeof "; \"\": ";
    *tried = core_api->realloc(*tried, size);
    snprintf(*tried + length, size - length, "%s\"%s\": %s", length > 0 ? "; " : "", place, reason);
}

// Whether a file is at full, its names past the first checked bytes matching the disk's exactly; if not, why in reason.
static bool has_file(char *full, size_t checked, char reason[cog_library_reason_size]) {
    cog_fs_entry info = {};
    if (cog_disk_stat_file(full, &info, reason) != COG_FS_OK) return false;
    const char *problem = info.is_directory                    ? "it is a folder"
                          : !cog_disk_same_case(full, checked) ? "a name in it differs in case from the disk's"
                                                               : nullptr;
    if (problem) snprintf(reason, cog_library_reason_size, "%s", problem);
    return !problem;
}

// The library from where cogtool puts libraries, or NULL, added to *tried.
static void *open_shipped(const char *name, char **tried) {
    char reason[cog_library_reason_size];
#if defined(__ANDROID__)
    // An APK's libraries stay inside it, where its loader finds them by name.
    if (cog_android_has_app_files()) {
        void *library = cog_library_open(name, reason);
        if (!library) add_tried(tried, name, reason);
        return library;
    }
#endif
#if defined(__APPLE__)
    char *folder = cog_apple_find_library_folder(call);
#else
    char *folder = cog_disk_files_folder(call);
#endif
    if (!folder) return nullptr;
    char *full = cog_disk_join(folder, name);
    void *library = has_file(full, strlen(folder), reason) ? cog_library_open(full, reason) : nullptr;
    if (!library) add_tried(tried, full, reason);
    core_api->free(full);
    core_api->free(folder);
    return library;
}

// The library from the one part of the registered folders that has it, or NULL, each part added to *tried. In two, it
// fails the call naming both, and *twice is set.
static void *open_registered(const char *name, char **tried, bool *twice) {
    char reason[cog_library_reason_size];
    char *found = nullptr, *full;
    size_t checked;
    for (uint32_t i = 0; !*twice && (full = cog_registered_join(i, "lib", name, &checked)); i++) {
        if (!has_file(full, checked, reason)) {
            add_tried(tried, full, reason);
        } else if (!found) {
            found = full;
            continue;
        } else {
            core_api->fail_at_call(call, "\"%s\": it is in two places, \"%s\" and \"%s\"", name, found, full);
            *twice = true;
        }
        core_api->free(full);
    }
    void *library = found && !*twice ? cog_library_open(found, reason) : nullptr;
    if (found && !*twice && !library) add_tried(tried, found, reason);
    core_api->free(found);
    return library;
}

void *cog_library_find(const char *name) {
    char *tried = nullptr;
    bool twice = false;
    void *library = open_shipped(name, &tried);
    if (!library) library = open_registered(name, &tried, &twice);
    if (!library && !twice)
        core_api->log(COG_LOG_INFO, "%s: \"%s\" could not be loaded: %s", call, name, tried ? tried : "");
    core_api->free(tried);
    return library;
}
