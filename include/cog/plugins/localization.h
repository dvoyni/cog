// cog/plugins/localization.h: localization's api: a game's strings in the player's language, each found by its string
// key. Transcribed from docs/api.md, localization; a change here changes api.md in the same commit.

#ifndef COG_PUBLIC_LOCALIZATION_H
#define COG_PUBLIC_LOCALIZATION_H

#include "../core.h"

#ifdef __cplusplus
extern "C" {
#endif

// One string key's text in one language.
typedef struct cog_translation { const char *key, *text; } cog_translation;

typedef struct cog_localization_api {
    // Loads a file's translations in the background, as core_api->resources_load does: counted, let go by core_api->resources_unload.
    COG_THREADSAFE void (*load_translations)(const char *file);

    // Puts keys and texts of one language into the table in res, copied: a loader's own res, or core_api->new_resource_id's.
    // The first makes the table, one of no entries too; each later one extends it, for the same language or another.
    // Into a file's table, only its loader inserts.
    COG_THREADSAFE void (*table_insert)(cog_resource res, const char *language, const cog_translation *entries, uint32_t count);
    COG_THREADSAFE void (*table_destroy)(cog_resource res);   // one the game made itself; a file's goes with core_api->resources_unload

    COG_THREADSAFE void (*set_language)(const char *language);   // a tag such as "pt-BR", its case ignored; "": none
    COG_THREADSAFE const char *(*get_language)(void);            // as it was set, "" until then; valid until the next set_language
    // The one of languages closest to wanted, or NULL: the same language in any script or region, never another.
    COG_THREADSAFE const char *(*find_closest)(const char *wanted, const char *const *languages, uint32_t count);

    // The key's text in the chosen language, valid until its file is unloaded or its table destroyed; the key itself where there is none.
    COG_THREADSAFE const char *(*get)(const char *key);
    // text with values put in at {0}, {1} and so on, each by its number, as given, as the chosen language writes a
    // number at {0, number}, or as the wording for its plural form at {0, plural, one {...} other {...}}. Valid until
    // the update or the job item returns, so never called in the render callback, where nothing releases it.
    COG_THREADSAFE const char *(*format)(const char *text, const char *const *values, uint32_t count);
} cog_localization_api;

#define COG_LOCALIZATION_API         "cog.localization"
#define COG_LOCALIZATION_API_VERSION COG_VERSION_NUM(1, 0, 0)

static inline const cog_localization_api *cog_localization_api_get(void);   // the registered localization at this header's version, or NULL

// Registers localization's plugin, which cog_plugin_register_builtins does last, after storefront's: cog's localization,
// under COG_LOCALIZATION_API, in the place of whatever is there, and its loader for "*.strings.json". Requires core.
COG_API void cog_localization_builtin_register(void);

static inline const cog_localization_api *cog_localization_api_get(void) {
    return (const cog_localization_api *)cog_api_get(COG_LOCALIZATION_API, COG_LOCALIZATION_API_VERSION);
}

#ifdef __cplusplus
}
#endif

#endif // COG_PUBLIC_LOCALIZATION_H
