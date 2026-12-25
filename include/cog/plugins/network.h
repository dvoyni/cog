// cog/plugins/network.h: network's api: the HTTPS requests a game makes and the WebSockets it holds open, through each
// system's own client. Transcribed from docs/api.md, network; a change here changes api.md in the same commit.

#ifndef COG_PUBLIC_NETWORK_H
#define COG_PUBLIC_NETWORK_H

#include "../core.h"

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

typedef struct cog_websocket { uint64_t id; } cog_websocket;

typedef enum cog_websocket_state { COG_WEBSOCKET_CONNECTING, COG_WEBSOCKET_OPEN, COG_WEBSOCKET_CLOSED } cog_websocket_state;

typedef struct cog_websocket_desc {   // the url is copied at the call
    const char *url;          // wss://, or ws:// where the system allows it
    float       timeout;      // seconds to connect in, from the call; 0 = 30
    size_t      max_unread;   // bytes of messages waiting for the game, so the largest one too; 0 = 16 MB
} cog_websocket_desc;

typedef struct cog_websocket_message {
    cog_bytes data;           // valid until the next receive on the WebSocket, or its close
    bool      is_text;        // UTF-8 text, not terminated; else binary
} cog_websocket_message;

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

    // Connects off the calling thread, the desc copied. 0, with the last error set, for one refused, on every system
    // alike: a url that is none, holds a user's name or has a #, and the rest api.md lists.
    COG_THREADSAFE cog_websocket (*websocket_open)(const cog_websocket_desc *desc);
    COG_THREADSAFE cog_websocket_state (*websocket_get_state)(cog_websocket websocket);   // WebSocket 0 reads CLOSED
    // Takes the oldest message received, whole, into out_message; false, with an empty one there, for none. What came
    // before a close is still taken after it.
    COG_THREADSAFE bool (*websocket_receive)(cog_websocket websocket, cog_websocket_message *out_message);
    // Queues a copy of data, to go out once OPEN. false once CLOSED or past 16 MB unsent, which is no error; false, with
    // the last error set, for text that is not UTF-8.
    COG_THREADSAFE bool (*websocket_send)(cog_websocket websocket, cog_bytes data, bool is_text);
    COG_THREADSAFE size_t (*websocket_get_unsent)(cog_websocket websocket);     // bytes queued by websocket_send and not yet sent; 0 once CLOSED
    COG_THREADSAFE int (*websocket_get_close_code)(cog_websocket websocket);    // the server's, or 1006; 0 until CLOSED
    COG_THREADSAFE void (*websocket_close)(cog_websocket websocket);            // sends what is queued, then closes with 1000
} cog_network_api;

#define COG_NETWORK_API         "cog.network"
#define COG_NETWORK_API_VERSION COG_VERSION_NUM(1, 0, 0)

static inline const cog_network_api *cog_network_api_get(void);   // the registered network at this header's version, or NULL

// Registers network's plugin, which cog_plugin_register_builtins does after gfx's: each system's own client, under
// COG_NETWORK_API, in the place of whatever is there. Requires core and platform.
COG_API void cog_network_builtin_register(void);

// Registers headless network's plugin, called in the builtin's place, never after it: a network that is always offline,
// for a tool or a test. What a call refuses it refuses as builtin's does, and nothing is ever sent: a request is PENDING
// until the next frame and then FAILED, and a WebSocket CONNECTING until then and CLOSED after, with the code 1006,
// with nothing logged. Requires core.
COG_API void cog_network_headless_register(void);

static inline const cog_network_api *cog_network_api_get(void) {
    return (const cog_network_api *)cog_api_get(COG_NETWORK_API, COG_NETWORK_API_VERSION);
}

#ifdef __cplusplus
}
#endif

#endif // COG_PUBLIC_NETWORK_H
