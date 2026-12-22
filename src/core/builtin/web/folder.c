// The web's current folder, which it has none of (core.h).

#include "core/builtin/core.h"
#include "cog.h"

#include <stdlib.h>
#include <string.h>

char *cog_join_current_folder(const char *call, const char *folder) {
    size_t size = strlen(folder) + 1;
    char *copy = malloc(size);
    if (copy) memcpy(copy, folder, size);
    else core_fail_at_call(call, "\"%s\": out of memory", folder);
    return copy;
}
