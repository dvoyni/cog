// localization's private header: the functions its api's struct holds (architecture.md, Localization).

#ifndef COG_LOCALIZATION_H
#define COG_LOCALIZATION_H

#include "cog.h"

// string_table.c
void localization_table_insert(cog_resource res, const char *language, const cog_translation *entries, uint32_t count);
void localization_table_destroy(cog_resource res);
void localization_set_language(const char *language);
const char *localization_get_language(void);
const char *localization_get(const char *key);
// Whether text is not among those format logged as wrong, which it is from now on.
bool localization_remember_wrong_text(const char *text);

// format.c
const char *localization_format(const char *text, const char *const *values, uint32_t count);

// closest_language.c
const char *localization_find_closest(const char *wanted, const char *const *languages, uint32_t count);

#endif
