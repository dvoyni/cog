// cog/plugins/network.h: network's api: the HTTPS requests a game makes, through each system's own client. Transcribed
// from docs/api.md, network; a change here changes api.md in the same commit.

#ifndef COG_PUBLIC_NETWORK_H
#define COG_PUBLIC_NETWORK_H

#include "core.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct cog_request { uint64_t id; } cog_request;

typedef enum cog_request_state { COG_REQUEST_PENDING, COG_REQUEST_READY, COG_REQUEST_FAILED } cog_request_state;

typedef struct cog_request_header { const char *name, *value; } cog_request_header;

typedef struct cog_request_desc {   // strings and bytes are copied at the call
    const char               *url;            // https://, or http:// where the system allows it
    const char               *method;         // NULL = "GET"
    const cog_request_header *headers;
    uint32_t                  header_count;
    cog_bytes                 body;           // none with a GET or a HEAD
    float                     timeout;        // seconds for the whole request, from the call; 0 = 30
    size_t                    max_answer;     // bytes of the answer's body; 0 = 16 MB
    float                     linger;         // seconds quitting and suspending wait for it; 0 = none
} cog_request_desc;

typedef struct cog_network_api {
    // Sent off the calling thread, the desc copied. 0, with the last error set, for one refused, on every system alike:
    // a url that is none or holds a user's name; a body with a GET or a HEAD; a method but those, POST, PUT, PATCH,
    // DELETE and OPTIONS; a line break in a header; each header a browser forbids a page, such as Host, Cookie and
    // Content-Length; and the rest api.md lists.
    COG_THREADSAFE cog_request (*request_send)(const cog_request_desc *desc);
    COG_THREADSAFE cog_request_state (*request_get_state)(cog_request request);   // request 0 reads FAILED
    COG_THREADSAFE int (*request_get_status)(cog_request request);                // once READY, such as 200 or 404; 0 until then
    COG_THREADSAFE cog_bytes (*request_get_body)(cog_request request);            // once READY; valid until request_close
    COG_THREADSAFE void (*request_close)(cog_request request);                    // cancels one in flight
} cog_network_api;

#define COG_NETWORK_API         "cog.network"
#define COG_NETWORK_API_VERSION COG_VERSION_NUM(1, 0, 0)

static inline const cog_network_api *cog_network_api_get(void);   // the registered network at this header's version, or NULL

// Registers network's plugin, which cog_plugin_register_builtins does after gfx's: each system's own client, under
// COG_NETWORK_API, in the place of whatever is there. Requires core and platform.
COG_API void cog_network_builtin_register(void);

// Registers headless network's plugin, called in the builtin's place, never after it: a network that is always offline,
// for a tool or a test. What a call refuses it refuses as builtin's does, and nothing is ever sent: a request is PENDING
// until the next frame and then FAILED, with nothing logged. Requires core.
COG_API void cog_network_headless_register(void);

static inline const cog_network_api *cog_network_api_get(void) {
    return (const cog_network_api *)cog_api_get(COG_NETWORK_API, COG_NETWORK_API_VERSION);
}

#ifdef __cplusplus
}
#endif

#endif // COG_PUBLIC_NETWORK_H
