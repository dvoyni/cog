// Requests: sent by handle to the implementation's client, their answers gathered under their limit, read and closed
// from any thread (architecture.md, Requests; api.md, network; base.h).

#include "core/builtin/core.h"
#include "network/builtin/base/base.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

constexpr float default_timeout = 30;
constexpr size_t default_max_answer = 16 * 1024 * 1024;

// The most seconds a quit waits for WebSockets to end.
constexpr double most_websocket_wait = 1;

// Why an answer past its limit fails, given the limit.
static const char too_large[] = "its answer is larger than max_answer, %zu bytes";

cog_network_base_hooks cog_network_hooks;

// Guards the handles' objects, the requests in flight and each request's state and status. A request found by its
// handle under it stays while it is held, since a close retires the handle under it before letting the request go.
static uint32_t lock;
static cog_handles handles = {.name = "request"};
static cog_network_request *requests_in_flight;
// The requests and WebSockets their clients have ended, woken as it moves: what a suspend and a quit wait on.
static uint32_t ended_count;

// ---- a request's life

static void release_request(cog_network_request *request) {
    if (__atomic_sub_fetch(&request->refs, 1, __ATOMIC_ACQ_REL) > 0) return;
    core_api->free(request->answer);
    core_api->free(request);
}

// Copies text, with its end, to *at, moves *at past it and gives the copy.
static const char *copy_text(char **at, const char *text) {
    size_t size = strlen(text) + 1;
    char *copy = memcpy(*at, text, size);
    *at += size;
    return copy;
}

// A request holding a copy of desc, a checked one, in one block, with its defaults filled in.
static cog_network_request *make_request(const cog_request_desc *desc) {
    const char *method = cog_network_get_method_name(desc->method);
    size_t size = strlen(desc->url) + 1 + strlen(method) + 1 + desc->body.size;
    for (uint32_t i = 0; i < desc->header_count; i++)
        size += strlen(desc->headers[i].name) + 1 + strlen(desc->headers[i].value) + 1;
    size_t headers_size = desc->header_count * sizeof(cog_request_header);
    cog_network_request *request = core_api->alloc(sizeof *request + headers_size + size);
    *request = (cog_network_request){.desc = *desc, .sent_at = core_api->get_time(), .refs = 2};

    char *at = (char *)request->headers + headers_size;
    request->desc.url = copy_text(&at, desc->url);
    request->desc.method = copy_text(&at, method);
    for (uint32_t i = 0; i < desc->header_count; i++) {
        const char *name = copy_text(&at, desc->headers[i].name);
        request->headers[i] = (cog_request_header){name, copy_text(&at, desc->headers[i].value)};
    }
    request->desc.headers = request->headers;
    if (desc->body.size) memcpy(at, desc->body.ptr, desc->body.size);
    request->desc.body.ptr = desc->body.size ? at : nullptr;
    if (desc->timeout == 0) request->desc.timeout = default_timeout;
    if (desc->max_answer == 0) request->desc.max_answer = default_max_answer;
    return request;
}

// Ends request, in state, and lets go of it as its client's.
static void end_request(cog_network_request *request, cog_request_state state, int status) {
    cog_network_lock(&lock);
    cog_network_request **link = &requests_in_flight;
    while (*link != request) link = &(*link)->next_in_flight;
    *link = request->next_in_flight;
    request->state = state;
    request->status = status;
    cog_network_unlock(&lock);
    cog_network_wake_waits();
    release_request(request);
}

// ---- the client's side

bool cog_network_request_add_answer(cog_network_request *request, const void *bytes, size_t size) {
    if (__atomic_load_n(&request->is_closed, __ATOMIC_ACQUIRE)) return false;
    size_t max_size = request->desc.max_answer;
    if (request->is_answer_too_large || size > max_size - request->answer_size) {
        request->is_answer_too_large = true;
        return false;
    }
    if (size == 0) return true;
    size_t needed = request->answer_size + size;
    if (needed > request->answer_capacity) {
        size_t doubled = request->answer_capacity > max_size / 2 ? max_size : request->answer_capacity * 2;
        request->answer_capacity = needed > doubled ? needed : doubled;
        request->answer = core_api->realloc(request->answer, request->answer_capacity);
    }
    memcpy(request->answer + request->answer_size, bytes, size);
    request->answer_size = needed;
    return true;
}

void cog_network_request_finish(cog_network_request *request, int status) {
    if (request->is_answer_too_large) cog_network_request_fail(request, too_large, request->desc.max_answer);
    else end_request(request, COG_REQUEST_READY, status);
}

void cog_network_request_fail(cog_network_request *request, const char *fmt, ...) {
    if (!__atomic_load_n(&request->is_closed, __ATOMIC_ACQUIRE)) {
        char reason[256];
        va_list args;
        va_start(args, fmt);
        vsnprintf(reason, sizeof reason, fmt, args);
        va_end(args);
        // The client's reason is then only that its write was refused.
        if (request->is_answer_too_large) snprintf(reason, sizeof reason, too_large, request->desc.max_answer);
        core_api->log(COG_LOG_WARN, "network: %s %.*s: %s", request->desc.method,
                      cog_network_get_shown_length(request->desc.url), request->desc.url, reason);
    }
    // After its reason is logged, so a game that reads FAILED finds it there.
    end_request(request, COG_REQUEST_FAILED, 0);
}

void cog_network_fail_requests_in_flight(void) {
    cog_network_lock(&lock);
    cog_network_request *first = requests_in_flight;
    requests_in_flight = nullptr;
    for (cog_network_request *request = first; request; request = request->next_in_flight)
        request->state = COG_REQUEST_FAILED;
    cog_network_unlock(&lock);
    while (first) {
        cog_network_request *request = first;
        first = request->next_in_flight;
        release_request(request);
    }
}

// ---- a suspend and a quit

void cog_network_wake_waits(void) {
    __atomic_add_fetch(&ended_count, 1, __ATOMIC_RELEASE);
    cog_wake_all(&ended_count);
}

// Finds, under the lock, a request in flight that a quit drops, elapsed seconds after it began to wait: one whose linger
// has run out, or that has none. Without one, NULL, with *wait the seconds until the next linger runs out, each cut to
// most_seconds, or 0 where none is left to wait for.
static cog_network_request *find_request_to_drop(double elapsed, double most_seconds, double *wait) {
    *wait = 0;
    cog_network_request *dropped = nullptr;
    for (cog_network_request *request = requests_in_flight; request; request = request->next_in_flight) {
        if (__atomic_load_n(&request->is_closed, __ATOMIC_RELAXED)) continue;
        double left = request->desc.linger > 0 ? fmin(request->desc.linger, most_seconds) - elapsed : 0;
        if (left > 0) *wait = *wait > 0 ? fmin(*wait, left) : left;
        // One a job is sending at this moment goes with the process, as one sent after the quit does.
        else if (request->is_handed_over) dropped = request;
    }
    return dropped;
}

// Waits for the requests with a linger, each for that long or for most_seconds. A quit cancels the others, and those
// whose linger runs out, and closes the WebSockets, waiting for them meanwhile.
static void wait_for_ends(double most_seconds, bool is_quit) {
    double start = core_api->get_time();
    if (is_quit) cog_network_close_websockets_at_quit();
    for (;;) {
        double wait;
        // Before what is left is looked for, so that an end after that look ends the wait.
        uint32_t ended = __atomic_load_n(&ended_count, __ATOMIC_ACQUIRE);
        double elapsed = core_api->get_time() - start;
        cog_network_lock(&lock);
        cog_network_request *dropped = find_request_to_drop(elapsed, most_seconds, &wait);
        if (!is_quit) dropped = nullptr;
        if (dropped) {
            // Held, so that it stays until it has been cancelled, though its client ends it meanwhile.
            __atomic_add_fetch(&dropped->refs, 1, __ATOMIC_RELAXED);
            __atomic_store_n(&dropped->is_closed, true, __ATOMIC_RELEASE);
        }
        cog_network_unlock(&lock);
        if (dropped) {
            cog_network_hooks.cancel_request(dropped);
            release_request(dropped);
            continue;
        }
#if defined(__wasm__)
        return; // a page cannot wait: its frame would hold up the request it waits for
#endif
        double websocket_wait = is_quit && cog_network_is_closing_websockets() ? most_websocket_wait - elapsed : 0;
        if (websocket_wait > 0) wait = wait > 0 ? fmin(wait, websocket_wait) : websocket_wait;
        if (wait == 0) return;
        cog_wait_for(&ended_count, ended, (uint32_t)ceil(wait * 1000));
    }
}

void cog_network_wait_at_suspend(double most_seconds) {
    wait_for_ends(most_seconds, false);
}

void cog_network_wait_at_quit(void) {
    wait_for_ends(INFINITY, true);
}

// ---- the api

cog_request network_request_send(const cog_request_desc *desc) {
    if (!cog_network_check_request("network_api->request_send", desc)) return (cog_request){};
    cog_network_request *request = make_request(desc);
    cog_network_lock(&lock);
    request->next_in_flight = requests_in_flight;
    requests_in_flight = request;
    cog_network_unlock(&lock);
    cog_request handle = {core_api->handle_make(&handles, request)};
    cog_network_hooks.send_request(request);
    // The handle's, which nobody has yet, holds request meanwhile.
    cog_network_lock(&lock);
    request->is_handed_over = true;
    cog_network_unlock(&lock);
    return handle;
}

// The request handle holds, with the lock taken; NULL, with it let go, for 0 and for a stale handle, which fails call.
static cog_network_request *lock_request(const char *call, cog_request handle) {
    if (handle.id == 0) return nullptr;
    cog_network_lock(&lock);
    cog_network_request *request = cog_handle_get(&handles, handle.id, nullptr, nullptr);
    if (request) return request;
    cog_network_unlock(&lock);
    core_api->handle_fail_stale(&handles, handle.id, call);
    return nullptr;
}

cog_request_state network_request_get_state(cog_request handle) {
    cog_network_request *request = lock_request("network_api->request_get_state", handle);
    if (!request) return COG_REQUEST_FAILED;
    cog_request_state state = request->state;
    cog_network_unlock(&lock);
    return state;
}

int network_request_get_status(cog_request handle) {
    cog_network_request *request = lock_request("network_api->request_get_status", handle);
    if (!request) return 0;
    int status = request->status;
    cog_network_unlock(&lock);
    return status;
}

cog_bytes network_request_get_body(cog_request handle) {
    cog_network_request *request = lock_request("network_api->request_get_body", handle);
    if (!request) return (cog_bytes){};
    cog_bytes body = {};
    if (request->state == COG_REQUEST_READY) body = (cog_bytes){request->answer, request->answer_size};
    cog_network_unlock(&lock);
    return body;
}

void network_request_close(cog_request handle) {
    cog_network_request *request = lock_request("network_api->request_close", handle);
    if (!request) return;
    core_api->handle_retire(&handles, handle.id, nullptr);
    // One a quit dropped has been cancelled already.
    bool is_closed = __atomic_exchange_n(&request->is_closed, true, __ATOMIC_ACQ_REL);
    bool is_in_flight = request->state == COG_REQUEST_PENDING;
    cog_network_unlock(&lock);
    if (is_in_flight && !is_closed) cog_network_hooks.cancel_request(request);
    release_request(request);
}
