// Requests: sent by handle to the implementation's client, their answers gathered under their limit, read and closed
// from any thread (architecture.md, Requests; api.md, network; base.h).

#include "network/builtin/base/base.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

constexpr float default_timeout = 30;
constexpr size_t default_max_answer = 16 * 1024 * 1024;

// Why an answer past its limit fails, given the limit.
static const char too_large[] = "its answer is larger than max_answer, %zu bytes";

cog_network_base_hooks cog_network_hooks;

// Guards the handles' objects, the requests in flight and each request's state and status. A request found by its
// handle under it stays while it is held, since a close retires the handle under it before letting the request go.
static cog_mutex lock;
static cog_handles handles = {.name = "request"};
static cog_network_request *requests_in_flight;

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
    core_api->mutex_lock(&lock);
    cog_network_request **link = &requests_in_flight;
    while (*link != request) link = &(*link)->next_in_flight;
    *link = request->next_in_flight;
    request->state = state;
    request->status = status;
    core_api->mutex_unlock(&lock);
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
    core_api->mutex_lock(&lock);
    cog_network_request *first = requests_in_flight;
    requests_in_flight = nullptr;
    for (cog_network_request *request = first; request; request = request->next_in_flight)
        request->state = COG_REQUEST_FAILED;
    core_api->mutex_unlock(&lock);
    while (first) {
        cog_network_request *request = first;
        first = request->next_in_flight;
        release_request(request);
    }
}

// ---- the api

cog_request network_request_send(const cog_request_desc *desc) {
    if (!cog_network_check_request("network_api->request_send", desc)) return (cog_request){};
    cog_network_request *request = make_request(desc);
    core_api->mutex_lock(&lock);
    request->next_in_flight = requests_in_flight;
    requests_in_flight = request;
    core_api->mutex_unlock(&lock);
    cog_request handle = {core_api->handle_make(&handles, request)};
    cog_network_hooks.send_request(request);
    return handle;
}

// The request handle holds, with the lock taken; NULL, with it let go, for 0 and for a stale handle, which fails call.
static cog_network_request *lock_request(const char *call, cog_request handle) {
    if (handle.id == 0) return nullptr;
    core_api->mutex_lock(&lock);
    cog_network_request *request = cog_handle_get(&handles, handle.id, nullptr, nullptr);
    if (request) return request;
    core_api->mutex_unlock(&lock);
    core_api->handle_fail_stale(&handles, handle.id, call);
    return nullptr;
}

cog_request_state network_request_get_state(cog_request handle) {
    cog_network_request *request = lock_request("network_api->request_get_state", handle);
    if (!request) return COG_REQUEST_FAILED;
    cog_request_state state = request->state;
    core_api->mutex_unlock(&lock);
    return state;
}

int network_request_get_status(cog_request handle) {
    cog_network_request *request = lock_request("network_api->request_get_status", handle);
    if (!request) return 0;
    int status = request->status;
    core_api->mutex_unlock(&lock);
    return status;
}

cog_bytes network_request_get_body(cog_request handle) {
    cog_network_request *request = lock_request("network_api->request_get_body", handle);
    if (!request) return (cog_bytes){};
    cog_bytes body = {};
    if (request->state == COG_REQUEST_READY) body = (cog_bytes){request->answer, request->answer_size};
    core_api->mutex_unlock(&lock);
    return body;
}

void network_request_close(cog_request handle) {
    cog_network_request *request = lock_request("network_api->request_close", handle);
    if (!request) return;
    core_api->handle_retire(&handles, handle.id, nullptr);
    bool is_in_flight = request->state == COG_REQUEST_PENDING;
    __atomic_store_n(&request->is_closed, true, __ATOMIC_RELEASE);
    core_api->mutex_unlock(&lock);
    if (is_in_flight) cog_network_hooks.cancel_request(request);
    release_request(request);
}
