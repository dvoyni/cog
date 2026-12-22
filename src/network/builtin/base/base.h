// network's base, its builtin's code that reaches no server: the header its sources share, which builtin's network.h
// includes and another implementation includes alone (architecture.md, Network, Headless and Repository).

#ifndef COG_NETWORK_BASE_H
#define COG_NETWORK_BASE_H

#include "cog.h"
#include "core/api.h"

#include <stddef.h>
#include <stdint.h>

// ---- The lock (lock.c) between the game's threads and a client's own, 0 while unlocked. It holds in single-thread mode
// too, where cog_mutex does nothing, since a system's client runs beside the game's one thread there as well.

void cog_network_lock(uint32_t *lock);
void cog_network_unlock(uint32_t *lock);

// ---- Requests (request.c). network_api->request_send copies what it is given and hands the copy to the
// implementation's client, which sends it off the calling thread and ends it once, from any thread, with an answer or
// a failure. A request lives until the game has closed its handle and its client has ended it, so each may come first.

typedef struct cog_network_request {
    // What the game asked, copied, with every default filled in and the method's name in capitals. Unchanged while the request lives.
    cog_request_desc desc;
    double sent_at; // core_api->get_time at the call, which desc.timeout counts from
    // The client's own, NULL when it is given the request: base never reads it. What it points to is the client's to
    // free before it ends the request. A cancel may come from the game's thread meanwhile, so the client reads and
    // clears this under a lock that outlives the request, never one inside what it points to.
    void *client;
    // Atomic: the game closed the request, so nobody waits for its answer. A client that works through a request step by
    // step looks at it between them, and ends the request where it is set.
    bool is_closed;

    // Base's own.
    struct cog_network_request *next_in_flight;
    uint32_t refs; // atomic: its handle's, and its client's until it ends it
    cog_request_state state;
    int status;
    unsigned char *answer; // the body so far, answer_size bytes in answer_capacity
    size_t answer_size, answer_capacity;
    bool is_answer_too_large;
    cog_request_header headers[]; // desc's, then its strings and its body
} cog_network_request;

// What a client calls as a request's answer comes, on one thread at a time.
//
// Adds the size bytes at bytes, unpacked, to the answer's body. False once the body would be larger than max_answer, or
// the game closed the request: the client then takes no more of the answer and ends the request, in either way, which
// base turns into the failure it is.
bool cog_network_request_add_answer(cog_network_request *request, const void *bytes, size_t size);

// Each ends the request, READY with the answer's status, or FAILED for the reason fmt gives, such as "no such host",
// logged at COG_LOG_WARN after the method and the url without its query, unless the game closed the request. The client
// touches the request no more: it may be freed before this returns.
void cog_network_request_finish(cog_network_request *request, int status);
[[gnu::format(printf, 2, 3)]] void cog_network_request_fail(cog_network_request *request, const char *fmt, ...);

// Ends every request in flight as FAILED, logging nothing: headless's frame, for an implementation whose client ends
// none itself.
void cog_network_fail_requests_in_flight(void);

// ---- What a call refuses (check.c), on every system alike: what a browser or another system's client would.

// Whether desc can be sent: false, failing call, for one that cannot.
bool cog_network_check_request(const char *call, const cog_request_desc *desc);

// The name in capitals of a method every system sends, however it is written: GET, HEAD, POST, PUT, PATCH, DELETE or
// OPTIONS, all Android's client has but TRACE, which a browser forbids. "GET" for NULL, and NULL for any other.
const char *cog_network_get_method_name(const char *method);

// The url's length up to its query, which may hold what no log should, such as a token.
int cog_network_get_shown_length(const char *url);

// ---- Hooks (request.c): what base reaches of its implementation, whose API constructor fills them before anything
// calls base (architecture.md, Headless). Base names no function of an implementation's, and calls each hook with no
// lock held.

typedef struct cog_network_base_hooks {
    // Hands request to the client, on the thread that sent it, which must not wait: what opening the client takes, such
    // as loading a library, is done off it. The client may end the request before this returns.
    void (*send_request)(cog_network_request *request);
    // The game closed request while it was in flight, is_closed set already: the client is to stop it and end it soon.
    // Called once at the most, from any thread, and never before send_request has returned. The client may end the
    // request inside it, be ending it at that moment, or have ended it just now; request itself stays until this returns.
    void (*cancel_request)(cog_network_request *request);
} cog_network_base_hooks;

extern cog_network_base_hooks cog_network_hooks;

// ---- The api: the functions an implementation's constructor puts in network's api, each named network_ and its field
// (api.md, network).

cog_request network_request_send(const cog_request_desc *desc);
cog_request_state network_request_get_state(cog_request request);
int network_request_get_status(cog_request request);
cog_bytes network_request_get_body(cog_request request);
void network_request_close(cog_request request);

#endif // COG_NETWORK_BASE_H
