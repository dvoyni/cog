// gfx's private header: what gfx offers the other modules and its own tests.

#ifndef COG_GFX_H
#define COG_GFX_H

#include "cog.h"

// The WGSL preprocessor (api.md, Shaders): a root source, the sources it includes and a list of defines become one
// WGSL module and a line map. It knows nothing of the device or the file system, so it runs anywhere, the web too.
//
// Directives stand on their own line after `#` or `//#`, found once comments are blanked; an unknown word after
// the sigil is an error. #include splices a source once, #define declares a flag for the whole shader, #const
// NAME=VALUE becomes `const NAME = VALUE;` on its own line, and #if, #elif, #else and #endif keep lines by a
// condition over the flags, with !, &, | and parentheses. No #include, #define or #const stands inside a branch.
// WGSL's enable, requires and diagnostic directives move from each source's prologue to the top, merged. No line is
// removed: comments, directives and dropped lines are blanked, so each keeps its number in its source.

// A line in a source: its path, as the root was named or an include resolved, and its line, from 1.
typedef struct cog_wgsl_location {
    const char *source;
    uint32_t line;
} cog_wgsl_location;

// Finds the source at path, true with its text, which stays valid until cog_wgsl_preprocess returns; false if there
// is none. Paths come as written in #include, "cog:wgsl/scene" or "lib/util.wgsl", or resolved from "./" and "../"
// against the including source's directory, never above the root of the paths.
typedef bool (*cog_wgsl_lookup_fn)(void *payload, const char *path, cog_bytes *text);

// What preprocessing gave: the module and its line map, or the error. Everything it points to is its own.
typedef struct cog_wgsl {
    const char *text;                // the module, each line ending in '\n'; NULL after an error
    size_t size;                     // text's bytes
    const cog_wgsl_location *lines;  // where each of the module's line_count lines came from; a merged directive
    uint32_t line_count;             // at the top names the first line that gave it
    const char *shader;              // the root's name and the defines kept, sorted by name: "lit.wgsl [N=8 SKIN]"
    const char *error;               // NULL, or the message: where, what, and the other lines it names
    const cog_wgsl_location *at;     // the error's lines: the failing one, then a conflict's other line if it has
    uint32_t at_count;               // one; none for a define given with no legal spelling
    const cog_wgsl_location *chain;  // the #include lines that led to the failing line's source, from the root down
    uint32_t chain_count;
    cog_arena *arena;                // holds all of it
} cog_wgsl;

// Preprocesses root_text, named root, which is where the root's own "./" and "../" resolve. defines are "NAME", a
// flag, or "NAME=VALUE", overriding the #const of that name with VALUE as written; the last of one name wins, and a
// value for a name no source declares is ignored. Never NULL; free it with cog_wgsl_destroy.
COG_THREADSAFE cog_wgsl *cog_wgsl_preprocess(const char *root, cog_bytes root_text, const char *const *defines,
                                             uint32_t define_count, cog_wgsl_lookup_fn lookup, void *payload);
COG_THREADSAFE void cog_wgsl_destroy(cog_wgsl *wgsl);

#endif // COG_GFX_H
