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
// The chosen language as it was first written, whatever its case is now, "" for none. It lasts for good, where
// localization_get_language's lasts until the next set_language, on another thread too.
const char *localization_get_lasting_language(void);
const char *localization_get(const char *key);
// Whether text is not among those format logged as wrong, which it is from now on.
bool localization_remember_wrong_text(const char *text);

// tag.c
typedef enum localization_tag_match {
    LOCALIZATION_TAG_NONE,
    LOCALIZATION_TAG_LANGUAGE,
    LOCALIZATION_TAG_REGION, // the closer one
} localization_tag_match;
// How words, an entry's tags as tools/cldr/tables.py writes them, name the language tag. Case makes no difference, and
// '_' counts as '-'.
localization_tag_match localization_match_tag(const char *words, const char *tag);

// number.c
typedef struct localization_number_style localization_number_style;
// How the language tag writes a number: its region's own style, else its language's, else the root's.
const localization_number_style *localization_find_number_style(const char *tag);
// Writes value in style into out, with no NUL, or only measures it where out is NULL, and gives its size; 0 where value
// is no number.
size_t localization_write_number(const localization_number_style *style, const char *value, char *out);

// format.c
const char *localization_format(const char *text, const char *const *values, uint32_t count);

// closest_language.c
const char *localization_find_closest(const char *wanted, const char *const *languages, uint32_t count);

// strings_file.c: cog's loader of "*.strings.json".
void localization_load_strings_file(void *payload, cog_resource res, const char *id, cog_bytes file, bool reload);

#endif
