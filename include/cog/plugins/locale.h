// cog/plugins/locale.h: locale's api: the player's language, the system's, or the one picked in the store whose plugin
// takes its place. Transcribed from docs/api.md, locale; a change here changes api.md in the same commit.

#ifndef COG_PUBLIC_LOCALE_H
#define COG_PUBLIC_LOCALE_H

#include "../plugin.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct cog_locale_api {
    COG_THREADSAFE const char *(*get_language)(void);   // a tag such as "pt-BR", "" for none; valid until the process ends
} cog_locale_api;

#define COG_LOCALE_API         "cog.locale"
#define COG_LOCALE_API_VERSION COG_VERSION_NUM(1, 0, 0)

static inline const cog_locale_api *cog_locale_api_get(void);   // the registered locale at this header's version, or NULL

static inline const cog_locale_api *cog_locale_api_get(void) {
    return (const cog_locale_api *)cog_api_get(COG_LOCALE_API, COG_LOCALE_API_VERSION);
}

#ifdef __cplusplus
}
#endif

#endif // COG_PUBLIC_LOCALE_H
