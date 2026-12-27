// A file's traits, the optional JSON beside it that says how it is loaded, read for the modules whose descs they fill
// (architecture.md, Resources): what gfx's and audio's readers and the loader of models share. It is outside every
// implementation, over core's api and the JSON reader, and a file of its own, so a game with none of those readers
// links neither.

#ifndef COG_TRAITS_H
#define COG_TRAITS_H

#include "cog.h"

// A trait a reader knows by name: read reads its value, due, into the reader's desc. A NULL read is a trait that
// another reader of the same file has, skipped silently.
typedef struct cog_trait {
    const char *name;
    void (*read)(cog_json *in, void *desc);
} cog_trait;

// Reads traits, the bytes of "<path>.traits", into desc by the count traits in known. traits.ptr NULL is none, and
// leaves desc as it is. A name in none of known is skipped, logged as a warning with its line, but for "game", a game's
// own. False, failing res's id with the file's path and the line, where they are no JSON object or a value is wrong,
// and failing call where path or desc is NULL.
bool cog_traits_read(const char *call, cog_resource res, const char *path, cog_bytes traits, const cog_trait *known,
                     size_t count, void *desc);

#endif // COG_TRAITS_H
