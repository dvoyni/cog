// cog/plugins/storefront.h: storefront's api: what a game tells the store it is sold on and asks of it. Transcribed
// from docs/api.md, storefront; a change here changes api.md in the same commit.

#ifndef COG_PUBLIC_STOREFRONT_H
#define COG_PUBLIC_STOREFRONT_H

#include "core.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct cog_storefront_api {
    // A NULL or empty name does nothing and sets the last error, in every implementation.
    COG_THREADSAFE void (*unlock_achievement)(const char *name);   // one already unlocked changes nothing
    COG_THREADSAFE void (*set_stat)(const char *name, int32_t value);   // absolute, never added to
    COG_THREADSAFE const char *(*get_player_name)(void);   // "" for none; valid and unchanged until the process ends
    COG_THREADSAFE bool (*has_store_page)(void);   // false on no store: a game hides its button
    COG_THREADSAFE void (*open_store_page)(const char *id);   // the store's id of a game; NULL: this game's own page
} cog_storefront_api;

#define COG_STOREFRONT_API         "cog.storefront"
#define COG_STOREFRONT_API_VERSION COG_VERSION_NUM(1, 0, 0)

static inline const cog_storefront_api *cog_storefront_api_get(void);   // the registered storefront at this header's version, or NULL

// Registers standalone, storefront's builtin, which cog_plugin_register_builtins does after tween's: a game on no store,
// under COG_STOREFRONT_API, in the place of whatever is there. Requires core.
COG_API void cog_storefront_standalone_register(void);

static inline const cog_storefront_api *cog_storefront_api_get(void) {
    return (const cog_storefront_api *)cog_api_get(COG_STOREFRONT_API, COG_STOREFRONT_API_VERSION);
}

#ifdef __cplusplus
}
#endif

#endif // COG_PUBLIC_STOREFRONT_H
