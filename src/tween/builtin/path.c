// Paths (architecture.md, Tween, Paths, holes and addresses): a path's string hashed, by 64-bit FNV-1a, into a number
// the same in every run and on every platform, its bytes read as unsigned whatever char is.

#include "core/api.h"
#include "tween/builtin/tween.h"

uint64_t tween_path(const char *path) {
    if (!path) {
        core_api->fail_at_call("tween_api->path", "path is NULL");
        return 0;
    }
    uint64_t hash = 0xcbf29ce484222325;
    for (const unsigned char *byte = (const unsigned char *)path; *byte; byte++) hash = (hash ^ *byte) * 0x100000001b3;
    return hash;
}
