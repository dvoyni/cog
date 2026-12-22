// The current folder on Linux, Android, macOS and iOS (core.h), for the registry's folders of carried files.

#include "core/builtin/core.h"
#include "cog.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

char *cog_join_current_folder(const char *call, const char *folder) {
    char *current = getcwd(nullptr, 0); // from malloc, on each of these systems
    char *joined = nullptr;
    if (current) {
        size_t length = strlen(current);
        if (current[length - 1] == '/') length--; // the root's
        size_t size = length + 1 + strlen(folder) + 1;
        joined = malloc(size);
        if (joined) snprintf(joined, size, "%.*s/%s", (int)length, current, folder);
    }
    if (!joined)
        core_fail_at_call(call, "\"%s\": could not join it with the current folder: %s", folder, strerror(errno));
    free(current);
    return joined;
}
