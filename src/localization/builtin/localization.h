// localization's private header: the functions its api's struct holds, and its loader (architecture.md, Localization).

#ifndef COG_LOCALIZATION_H
#define COG_LOCALIZATION_H

#include "cog.h"

// string_table.c
void localization_load_translations(const char *file);
void localization_table_insert(cog_resource res, const char *language, const cog_translation *entries, uint32_t count);
void localization_table_destroy(cog_resource res);
void localization_set_language(const char *language);
const char *localization_get_language(void);
const char *localization_get(const char *key);

// strings_file.c: cog's loader of "*.strings.json".
void localization_load_strings_file(void *payload, cog_resource res, const char *id, cog_bytes file, bool reload);

#endif
