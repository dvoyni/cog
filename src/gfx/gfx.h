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

// Finds the source at path: COG_FILE_READY with its text, which stays valid until cog_wgsl_preprocess returns;
// COG_FILE_NOT_FOUND if there is none, and COG_FILE_FAILED if it could not be read, each an error at its #include
// line. Paths come as written in #include, "cog:wgsl/scene" or "lib/util.wgsl", or resolved from "./" and "../"
// against the including source's directory, never above the root of the paths.
typedef cog_file_state (*cog_wgsl_lookup_fn)(void *payload, const char *path, cog_bytes *text);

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

// Preprocesses root_text, named root, which is where the root's own "./" and "../" resolve: the part before '#' for a
// sub-id, and the root of the paths for "" or NULL. defines are "NAME", a
// flag, or "NAME=VALUE", overriding the #const of that name with VALUE as written; the last of one name wins, and a
// value for a name no source declares is ignored. Never NULL; free it with cog_wgsl_destroy.
COG_THREADSAFE cog_wgsl *cog_wgsl_preprocess(const char *root, cog_bytes root_text, const char *const *defines,
                                             uint32_t define_count, cog_wgsl_lookup_fn lookup, void *payload);
COG_THREADSAFE void cog_wgsl_destroy(cog_wgsl *wgsl);

// Gives found the path of each #include line in text, a source named name, resolved as cog_wgsl_preprocess resolves
// it, the root's against its name's part before '#'; a path it would refuse is left out, for it to report.
typedef void (*cog_wgsl_found_fn)(void *payload, const char *path);
COG_THREADSAFE void cog_wgsl_scan_includes(const char *name, bool root, cog_bytes text, cog_wgsl_found_fn found,
                                           void *payload);

// Shader includes read through the file space (architecture.md, Graphics, Shaders and pipelines). Preprocessing runs
// as a background job item that never waits on a read: it scans each source as it arrives for its #include lines,
// reads each path not yet asked for once, with cog_file_read, and preprocesses in memory once every source is in, so
// it finishes in single-thread mode too, as frames are stepped. cog: sources need no reads: embedded finds them.
typedef struct cog_wgsl_reading cog_wgsl_reading;

// Starts preprocessing root_text, the source of the shader created into id's handle, NULL for an unmanaged shader's:
// id names the root, and its "./" and "../" resolve as cog_wgsl_preprocess's root's do. A path the file space refuses,
// absolute or with "..", is not found. embedded is called from the job for each cog: path, NULL for none; a source it
// gives is copied. Everything given is copied. Never NULL; close it with cog_wgsl_reading_close.
COG_THREADSAFE cog_wgsl_reading *cog_wgsl_read(const char *id, cog_bytes root_text, const char *const *defines,
                                               uint32_t define_count, cog_wgsl_lookup_fn embedded, void *payload);

// The preprocessed shader, or its error, once every source is in; NULL until then. It stays the reading's.
COG_THREADSAFE const cog_wgsl *cog_wgsl_reading_poll(cog_wgsl_reading *reading);

// Frees the reading and its result, or abandons it while reads are pending, closing them. NULL does nothing.
COG_THREADSAFE void cog_wgsl_reading_close(cog_wgsl_reading *reading);

#endif // COG_GFX_H
