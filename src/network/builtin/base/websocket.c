// WebSockets: opened by handle through the implementation's client, the messages of both ways kept in queues, read, sent
// and closed from any thread (architecture.md, WebSockets; api.md, network; base.h).

#include "network/builtin/base/base.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

constexpr float default_timeout = 30;
constexpr size_t default_max_unread = 16 * 1024 * 1024;

// The close codes base gives itself.
constexpr int normal_code = 1000;
constexpr int dropped_code = 1006;

// Guards the handles' objects, the live WebSockets and each one's state, close code, queues and read message. A
// WebSocket found by its handle under it stays while it is held, since a close retires the handle under it before
// letting the WebSocket go.
static cog_mutex lock;
static cog_handles handles = {.name = "websocket"};
static cog_network_websocket *live_websockets; // those whose client has not ended them

// ---- messages

static void add_message(cog_network_message_queue *queue, cog_network_message *message) {
    message->next = nullptr;
    if (queue->last) queue->last->next = message;
    else queue->first = message;
    queue->last = message;
}

static cog_network_message *take_message(cog_network_message_queue *queue) {
    cog_network_message *message = queue->first;
    if (!message) return nullptr;
    queue->first = message->next;
    if (!queue->first) queue->last = nullptr;
    return message;
}

// ---- a WebSocket's life

static void release_websocket(cog_network_websocket *websocket) {
    if (__atomic_sub_fetch(&websocket->refs, 1, __ATOMIC_ACQ_REL) > 0) return;
    for (cog_network_message *message; (message = take_message(&websocket->received_messages));) core_api->free(message);
    core_api->free(websocket->read_message);
    core_api->free(websocket->gathered_message);
    core_api->free(websocket);
}

// Marks websocket CLOSED with code, under the lock.
static void mark_closed(cog_network_websocket *websocket, int code) {
    websocket->state = COG_WEBSOCKET_CLOSED;
    websocket->close_code = code;
}

// Lets go of websocket, marked CLOSED, as its client's. What is unsent is dropped with no lock held, since a CLOSED
// one's is touched by nobody else.
static void release_as_client(cog_network_websocket *websocket) {
    for (cog_network_message *message; (message = take_message(&websocket->unsent_messages));) {
        websocket->unsent_size -= message->size;
        core_api->free(message);
    }
    if (websocket->unsent_size)
        core_api->log(COG_LOG_FATAL, "network: a client ended a WebSocket before it finished a message it had taken");
    release_websocket(websocket);
}

// ---- the client's side

void cog_network_websocket_set_open(cog_network_websocket *websocket) {
    core_api->mutex_lock(&lock);
    websocket->state = COG_WEBSOCKET_OPEN;
    core_api->mutex_unlock(&lock);
}

void cog_network_websocket_add_received(cog_network_websocket *websocket, const void *bytes, size_t size, bool is_text,
                                        bool is_last) {
    if (__atomic_load_n(&websocket->is_closed_by_game, __ATOMIC_ACQUIRE)) return;
    cog_network_message *message = websocket->gathered_message;
    if (message && message->is_text != is_text)
        core_api->log(COG_LOG_FATAL, "network: a client added a piece of another message before the last of one");
    size_t gathered_size = message ? message->size : 0, needed_size = gathered_size + size;
    if (!message || needed_size > websocket->gathered_capacity) {
        // A last piece needs no room for more.
        size_t doubled_capacity = is_last ? 0 : websocket->gathered_capacity * 2;
        websocket->gathered_capacity = needed_size > doubled_capacity ? needed_size : doubled_capacity;
        message = core_api->realloc(message, sizeof *message + websocket->gathered_capacity);
    }
    if (size) memcpy(message->bytes + gathered_size, bytes, size);
    message->size = needed_size;
    message->is_text = is_text;
    websocket->gathered_message = message;
    if (!is_last) return;
    websocket->gathered_message = nullptr;
    websocket->gathered_capacity = 0;
    core_api->mutex_lock(&lock);
    add_message(&websocket->received_messages, message);
    core_api->mutex_unlock(&lock);
}

cog_network_message *cog_network_websocket_take_unsent(cog_network_websocket *websocket) {
    core_api->mutex_lock(&lock);
    cog_network_message *message = take_message(&websocket->unsent_messages);
    core_api->mutex_unlock(&lock);
    return message;
}

void cog_network_websocket_finish_unsent(cog_network_websocket *websocket, cog_network_message *message) {
    core_api->mutex_lock(&lock);
    websocket->unsent_size -= message->size;
    core_api->mutex_unlock(&lock);
    core_api->free(message);
}

void cog_network_websocket_end(cog_network_websocket *websocket, int code, const char *fmt, ...) {
    if (!__atomic_load_n(&websocket->is_closed_by_game, __ATOMIC_ACQUIRE)) {
        char reason[256];
        va_list args;
        va_start(args, fmt);
        vsnprintf(reason, sizeof reason, fmt, args);
        va_end(args);
        core_api->log(COG_LOG_WARN, "network: WebSocket %.*s closed with %d%s%s",
                      cog_network_get_shown_length(websocket->desc.url), websocket->desc.url, code,
                      reason[0] ? ": " : "", reason);
    }
    // After its reason is logged, so a game that reads CLOSED finds it there.
    core_api->mutex_lock(&lock);
    cog_network_websocket **link = &live_websockets;
    while (*link != websocket) link = &(*link)->next_live;
    *link = websocket->next_live;
    mark_closed(websocket, code);
    core_api->mutex_unlock(&lock);
    release_as_client(websocket);
}

void cog_network_drop_live_websockets(void) {
    core_api->mutex_lock(&lock);
    cog_network_websocket *first = live_websockets;
    live_websockets = nullptr;
    for (cog_network_websocket *websocket = first; websocket; websocket = websocket->next_live)
        mark_closed(websocket, dropped_code);
    core_api->mutex_unlock(&lock);
    while (first) {
        cog_network_websocket *websocket = first;
        first = websocket->next_live;
        release_as_client(websocket);
    }
}

// ---- the api

cog_websocket network_websocket_open(const cog_websocket_desc *desc) {
    if (!cog_network_check_websocket("network_api->websocket_open", desc)) return (cog_websocket){};
    size_t url_size = strlen(desc->url) + 1;
    cog_network_websocket *websocket = core_api->alloc(sizeof *websocket + url_size);
    *websocket = (cog_network_websocket){.desc = *desc, .called_at = core_api->get_time(), .refs = 2};
    websocket->desc.url = memcpy(websocket->url, desc->url, url_size);
    if (desc->timeout == 0) websocket->desc.timeout = default_timeout;
    if (desc->max_unread == 0) websocket->desc.max_unread = default_max_unread;

    core_api->mutex_lock(&lock);
    websocket->next_live = live_websockets;
    live_websockets = websocket;
    core_api->mutex_unlock(&lock);
    cog_websocket handle = {core_api->handle_make(&handles, websocket)};
    cog_network_hooks.open_websocket(websocket);
    return handle;
}

// The WebSocket handle holds, with the lock taken; NULL, with it let go, for 0 and for a stale handle, which fails call.
static cog_network_websocket *lock_websocket(const char *call, cog_websocket handle) {
    if (handle.id == 0) return nullptr;
    core_api->mutex_lock(&lock);
    cog_network_websocket *websocket = cog_handle_get(&handles, handle.id, nullptr, nullptr);
    if (websocket) return websocket;
    core_api->mutex_unlock(&lock);
    core_api->handle_fail_stale(&handles, handle.id, call);
    return nullptr;
}

cog_websocket_state network_websocket_get_state(cog_websocket handle) {
    cog_network_websocket *websocket = lock_websocket("network_api->websocket_get_state", handle);
    if (!websocket) return COG_WEBSOCKET_CLOSED;
    cog_websocket_state state = websocket->state;
    core_api->mutex_unlock(&lock);
    return state;
}

bool network_websocket_receive(cog_websocket handle, cog_websocket_message *out_message) {
    *out_message = (cog_websocket_message){};
    cog_network_websocket *websocket = lock_websocket("network_api->websocket_receive", handle);
    if (!websocket) return false;
    cog_network_message *read_before = websocket->read_message;
    cog_network_message *message = take_message(&websocket->received_messages);
    websocket->read_message = message;
    if (message) *out_message = (cog_websocket_message){{message->bytes, message->size}, message->is_text};
    core_api->mutex_unlock(&lock);
    core_api->free(read_before);
    return message;
}

bool network_websocket_send(cog_websocket handle, cog_bytes data, bool is_text) {
    const char *call = "network_api->websocket_send";
    if (!cog_network_check_message(call, data, is_text)) return false;
    // Copied before the lock is taken, which every WebSocket's calls share.
    cog_network_message *message = core_api->alloc(sizeof *message + data.size);
    *message = (cog_network_message){.size = data.size, .is_text = is_text};
    if (data.size) memcpy(message->bytes, data.ptr, data.size);

    cog_network_websocket *websocket = lock_websocket(call, handle);
    if (!websocket || websocket->state == COG_WEBSOCKET_CLOSED) {
        if (websocket) core_api->mutex_unlock(&lock);
        core_api->free(message);
        return false;
    }
    add_message(&websocket->unsent_messages, message);
    websocket->unsent_size += data.size;
    // One still CONNECTING has its messages taken once it is OPEN.
    bool is_open = websocket->state == COG_WEBSOCKET_OPEN;
    if (is_open) __atomic_add_fetch(&websocket->refs, 1, __ATOMIC_RELAXED);
    core_api->mutex_unlock(&lock);
    if (is_open) {
        cog_network_hooks.send_websocket(websocket);
        release_websocket(websocket);
    }
    return true;
}

size_t network_websocket_get_unsent(cog_websocket handle) {
    cog_network_websocket *websocket = lock_websocket("network_api->websocket_get_unsent", handle);
    if (!websocket) return 0;
    size_t size = websocket->state == COG_WEBSOCKET_CLOSED ? 0 : websocket->unsent_size;
    core_api->mutex_unlock(&lock);
    return size;
}

int network_websocket_get_close_code(cog_websocket handle) {
    cog_network_websocket *websocket = lock_websocket("network_api->websocket_get_close_code", handle);
    if (!websocket) return dropped_code;
    int code = websocket->close_code;
    core_api->mutex_unlock(&lock);
    return code;
}

void network_websocket_close(cog_websocket handle) {
    cog_network_websocket *websocket = lock_websocket("network_api->websocket_close", handle);
    if (!websocket) return;
    core_api->handle_retire(&handles, handle.id, nullptr);
    bool is_live = websocket->state != COG_WEBSOCKET_CLOSED;
    __atomic_store_n(&websocket->is_closed_by_game, true, __ATOMIC_RELEASE);
    core_api->mutex_unlock(&lock);
    if (is_live) cog_network_hooks.close_websocket(websocket, normal_code);
    release_websocket(websocket);
}
