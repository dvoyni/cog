// The pack format's rules for its paths, in libc alone, so that platform's reader (pack.c) and cogtool's writer and
// lister (tools/cogtool/) refuse the same paths (architecture.md, Files: Pack files).

#pragma once

#include <stddef.h>
#include <string.h>

// What is wrong with a pack's path of length bytes, or NULL when it is a valid relative path.
static inline const char *cog_pack_path_problem(const char *path, size_t length) {
    if (length == 0) return "is empty";
    if (memchr(path, '\0', length)) return "holds a NUL byte";
    if (path[0] == '/') return "starts with \"/\"";
    if (path[length - 1] == '/') return "ends with \"/\"";
    for (size_t i = 0; i + 1 < length; i++) {
        if (path[i] == '.' && path[i + 1] == '.') return "contains \"..\"";
        if (path[i] == '/' && path[i + 1] == '/') return "has an empty component";
    }
    return nullptr;
}

// How much of a path of length bytes a reason shows.
static inline int cog_pack_path_shown(size_t length) {
    return length < 64 ? (int)length : 64;
}
