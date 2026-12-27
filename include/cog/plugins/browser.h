// cog/plugins/browser.h: browser's api: links, opened in the system's browser, or where the store whose plugin takes
// its place opens them. Transcribed from docs/api.md, browser; a change here changes api.md in the same commit.

#ifndef COG_PUBLIC_BROWSER_H
#define COG_PUBLIC_BROWSER_H

#include "../plugin.h"

#ifdef __cplusplus
extern "C" {
#endif

#define COG_BROWSER_EXTERNAL (1u << 0)   // the system's browser, where a store's would open

typedef struct cog_browser_api {
    // url with its scheme ("https:"); flags 0 or COG_BROWSER_*. On web a new tab, of the last url
    // asked: at once within half a second of a click or key press, as in the update that hears of it, else at the next.
    COG_THREADSAFE void (*open_url)(const char *url, uint32_t flags);
} cog_browser_api;

#define COG_BROWSER_API         "cog.browser"
#define COG_BROWSER_API_VERSION COG_VERSION_NUM(1, 0, 0)

static inline const cog_browser_api *cog_browser_api_get(void);   // the registered browser at this header's version, or NULL

static inline const cog_browser_api *cog_browser_api_get(void) {
    return (const cog_browser_api *)cog_api_get(COG_BROWSER_API, COG_BROWSER_API_VERSION);
}

#ifdef __cplusplus
}
#endif

#endif // COG_PUBLIC_BROWSER_H
