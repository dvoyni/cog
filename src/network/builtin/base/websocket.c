// WebSockets: opened by handle through the implementation's client, the messages of both ways kept in queues, read, sent
// and closed from any thread (architecture.md, WebSockets; api.md, network; base.h).

#include "network/builtin/base/base.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

constexpr float default_timeout = 30;
constexpr size_t default_max_unread = 16 * 1024 * 1024;

// The bytes unsent, each message's struct among them, past which a send is refused.
constexpr size_t max_unsent = 16 * 1024 * 1024;

// The close codes base gives itself.
constexpr int normal_code = 1000;
#if defined(__wasm__)
constexpr int quit_code = 1000; // a page may not send 1001
#else
constexpr int quit_code = 1001;
#endif
constexpr int dropped_code = 1006;

// Guards the handles' objects, the live WebSockets and each one's state, close code, queues and read message. A
// WebSocket found by its handle under it stays while it is held, since a close retires the handle under it before
// letting the WebSocket go.
static uint32_t lock;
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
        websocket->unsent_count--;
        core_api->free(message);
    }
    if (websocket->unsent_size)
        core_api->log(COG_LOG_FATAL, "network: a client ended a WebSocket before it finished a message it had taken");
    release_websocket(websocket);
}

// ---- the client's side

void cog_network_websocket_set_open(cog_network_websocket *websocket) {
    cog_network_lock(&lock);
    websocket->state = COG_WEBSOCKET_OPEN;
    cog_network_unlock(&lock);
}

bool cog_network_websocket_add_received(cog_network_websocket *websocket, const void *bytes, size_t size, bool is_text,
                                        bool is_last) {
    if (__atomic_load_n(&websocket->is_closed_by_game, __ATOMIC_ACQUIRE)) return true;
    if (websocket->is_past_max_unread) return false;
    cog_network_message *message = websocket->gathered_message;
    if (message && message->is_text != is_text)
        core_api->log(COG_LOG_FATAL, "network: a client added a piece of another message before the last of one");
    size_t gathered_size = message ? message->size : 0, needed_size = gathered_size + size;
    size_t max_size = websocket->desc.max_unread;
    cog_network_lock(&lock);
    size_t waiting_size = websocket->received_size;
    cog_network_unlock(&lock);
    // The game may take what waits meanwhile, and nobody else adds to it.
    if (waiting_size + needed_size > max_size) {
        websocket->is_past_max_unread = true;
        return false;
    }
    if (!message || needed_size > websocket->gathered_capacity) {
        // A last piece needs no room for more.
        size_t capacity = websocket->gathered_capacity;
        size_t doubled_capacity = is_last ? 0 : capacity > max_size / 2 ? max_size : capacity * 2;
        websocket->gathered_capacity = needed_size > doubled_capacity ? needed_size : doubled_capacity;
        message = core_api->realloc(message, sizeof *message + websocket->gathered_capacity);
    }
    if (size) memcpy(message->bytes + gathered_size, bytes, size);
    message->size = needed_size;
    message->is_text = is_text;
    websocket->gathered_message = message;
    if (!is_last) return true;
    websocket->gathered_message = nullptr;
    websocket->gathered_capacity = 0;
    cog_network_lock(&lock);
    add_message(&websocket->received_messages, message);
    websocket->received_size += sizeof *message + needed_size;
    cog_network_unlock(&lock);
    return true;
}

cog_network_message *cog_network_websocket_take_unsent(cog_network_websocket *websocket) {
    cog_network_lock(&lock);
    cog_network_message *message = take_message(&websocket->unsent_messages);
    cog_network_unlock(&lock);
    return message;
}

void cog_network_websocket_finish_unsent(cog_network_websocket *websocket, cog_network_message *message) {
    cog_network_lock(&lock);
    websocket->unsent_size -= message->size;
    websocket->unsent_count--;
    cog_network_unlock(&lock);
    core_api->free(message);
}

// Takes out of text what no log should print: control characters, with which a server could write lines of its own, and
// what is not UTF-8.
static void remove_unprintable(char *text) {
    const char *at = text, *end = text + strlen(text);
    char *kept = text;
    while (at < end) {
        const char *valid_end = at + cog_network_get_valid_utf8_length((const unsigned char *)at, (size_t)(end - at));
        while (at < valid_end) {
            unsigned char first = (unsigned char)at[0], second = (unsigned char)at[1];
            if (first < ' ' || first == 0x7f) at++;
            else if (first == 0xc2 && second < 0xa0) at += 2; // U+0080 to U+009F
            else *kept++ = *at++;
        }
        if (at < end) at++;
    }
    *kept = 0;
}

void cog_network_websocket_end(cog_network_websocket *websocket, int code, const char *fmt, ...) {
    if (websocket->is_past_max_unread) code = dropped_code;
    if (!__atomic_load_n(&websocket->is_closed_by_game, __ATOMIC_ACQUIRE)) {
        char reason[256];
        va_list args;
        va_start(args, fmt);
        vsnprintf(reason, sizeof reason, fmt, args);
        va_end(args);
        // The client's reason is then only that its piece was refused.
        if (websocket->is_past_max_unread)
            snprintf(reason, sizeof reason, "more than max_unread, %zu bytes, would wait for the game",
                     websocket->desc.max_unread);
        remove_unprintable(reason);
        core_api->log(COG_LOG_WARN, "network: WebSocket %.*s closed with %d%s%s",
                      cog_network_get_shown_length(websocket->desc.url), websocket->desc.url, code,
                      reason[0] ? ": " : "", reason);
    }
    // After its reason is logged, so a game that reads CLOSED finds it there.
    cog_network_lock(&lock);
    cog_network_websocket **link = &live_websockets;
    while (*link != websocket) link = &(*link)->next_live;
    *link = websocket->next_live;
    mark_closed(websocket, code);
    cog_network_unlock(&lock);
    cog_network_wake_waits();
    release_as_client(websocket);
}

void cog_network_drop_live_websockets(void) {
    cog_network_lock(&lock);
    cog_network_websocket *first = live_websockets;
    live_websockets = nullptr;
    for (cog_network_websocket *websocket = first; websocket; websocket = websocket->next_live)
        mark_closed(websocket, dropped_code);
    cog_network_unlock(&lock);
    while (first) {
        cog_network_websocket *websocket = first;
        first = websocket->next_live;
        release_as_client(websocket);
    }
}

// ---- a quit

void cog_network_close_websockets_at_quit(void) {
    for (;;) {
        cog_network_lock(&lock);
        cog_network_websocket *closed = live_websockets;
        // One a job is opening at this moment goes with the process, as one opened after the quit does.
        while (closed && (closed->is_closed_by_game || !closed->is_handed_over)) closed = closed->next_live;
        if (closed) {
            // Held, so that it stays until its client has been told, though the client ends it meanwhile.
            __atomic_add_fetch(&closed->refs, 1, __ATOMIC_RELAXED);
            __atomic_store_n(&closed->is_closed_by_game, true, __ATOMIC_RELEASE);
        }
        cog_network_unlock(&lock);
        if (!closed) return;
        cog_network_hooks.close_websocket(closed, quit_code);
        release_websocket(closed);
    }
}

bool cog_network_is_closing_websockets(void) {
    cog_network_lock(&lock);
    const cog_network_websocket *closing = live_websockets;
    while (closing && !closing->is_closed_by_game) closing = closing->next_live;
    cog_network_unlock(&lock);
    return closing;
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

    cog_network_lock(&lock);
    websocket->next_live = live_websockets;
    live_websockets = websocket;
    cog_network_unlock(&lock);
    cog_websocket handle = {core_api->handle_make(&handles, websocket)};
    cog_network_hooks.open_websocket(websocket);
    // The handle's, which nobody has yet, holds websocket meanwhile.
    cog_network_lock(&lock);
    websocket->is_handed_over = true;
    cog_network_unlock(&lock);
    return handle;
}

// The WebSocket handle holds, with the lock taken; NULL, with it let go, for 0 and for a stale handle, which fails call.
static cog_network_websocket *lock_websocket(const char *call, cog_websocket handle) {
    if (handle.id == 0) return nullptr;
    cog_network_lock(&lock);
    cog_network_websocket *websocket = cog_handle_get(&handles, handle.id, nullptr, nullptr);
    if (websocket) return websocket;
    cog_network_unlock(&lock);
    core_api->handle_fail_stale(&handles, handle.id, call);
    return nullptr;
}

cog_websocket_state network_websocket_get_state(cog_websocket handle) {
    cog_network_websocket *websocket = lock_websocket("network_api->websocket_get_state", handle);
    if (!websocket) return COG_WEBSOCKET_CLOSED;
    cog_websocket_state state = websocket->state;
    cog_network_unlock(&lock);
    return state;
}

bool network_websocket_receive(cog_websocket handle, cog_websocket_message *out_message) {
    *out_message = (cog_websocket_message){};
    cog_network_websocket *websocket = lock_websocket("network_api->websocket_receive", handle);
    if (!websocket) return false;
    cog_network_message *read_before = websocket->read_message;
    cog_network_message *message = take_message(&websocket->received_messages);
    websocket->read_message = message;
    if (message) {
        websocket->received_size -= sizeof *message + message->size;
        *out_message = (cog_websocket_message){{message->bytes, message->size}, message->is_text};
    }
    cog_network_unlock(&lock);
    core_api->free(read_before);
    return message;
}

// The bytes the game sent that are still to go out, under the lock.
static size_t count_unsent(const cog_network_websocket *websocket) {
    if (websocket->state == COG_WEBSOCKET_CLOSED) return 0;
    bool has_handed_over = websocket->state == COG_WEBSOCKET_OPEN && cog_network_hooks.count_handed_over_bytes;
    return websocket->unsent_size + (has_handed_over ? cog_network_hooks.count_handed_over_bytes(websocket) : 0);
}

// Whether what is unsent leaves no room for another message, under the lock.
static bool is_past_max_unsent(const cog_network_websocket *websocket) {
    return count_unsent(websocket) + websocket->unsent_count * sizeof(cog_network_message) > max_unsent;
}

bool network_websocket_send(cog_websocket handle, cog_bytes data, bool is_text) {
    const char *call = "network_api->websocket_send";
    if (!cog_network_check_message(call, data, is_text)) return false;
    // Copied before the lock is taken, which every WebSocket's calls share.
    cog_network_message *message = core_api->alloc(sizeof *message + data.size);
    *message = (cog_network_message){.size = data.size, .is_text = is_text};
    if (data.size) memcpy(message->bytes, data.ptr, data.size);

    cog_network_websocket *websocket = lock_websocket(call, handle);
    if (!websocket || websocket->state == COG_WEBSOCKET_CLOSED || is_past_max_unsent(websocket)) {
        if (websocket) cog_network_unlock(&lock);
        core_api->free(message);
        return false;
    }
    add_message(&websocket->unsent_messages, message);
    websocket->unsent_size += data.size;
    websocket->unsent_count++;
    // One still CONNECTING has its messages taken once it is OPEN.
    bool is_open = websocket->state == COG_WEBSOCKET_OPEN;
    if (is_open) __atomic_add_fetch(&websocket->refs, 1, __ATOMIC_RELAXED);
    cog_network_unlock(&lock);
    if (is_open) {
        cog_network_hooks.send_websocket(websocket);
        release_websocket(websocket);
    }
    return true;
}

size_t network_websocket_get_unsent(cog_websocket handle) {
    cog_network_websocket *websocket = lock_websocket("network_api->websocket_get_unsent", handle);
    if (!websocket) return 0;
    size_t size = count_unsent(websocket);
    cog_network_unlock(&lock);
    return size;
}

int network_websocket_get_close_code(cog_websocket handle) {
    cog_network_websocket *websocket = lock_websocket("network_api->websocket_get_close_code", handle);
    if (!websocket) return dropped_code;
    int code = websocket->close_code;
    cog_network_unlock(&lock);
    return code;
}

void network_websocket_close(cog_websocket handle) {
    cog_network_websocket *websocket = lock_websocket("network_api->websocket_close", handle);
    if (!websocket) return;
    core_api->handle_retire(&handles, handle.id, nullptr);
    bool is_live = websocket->state != COG_WEBSOCKET_CLOSED;
    // One a quit closed has been told already.
    bool is_closed = __atomic_exchange_n(&websocket->is_closed_by_game, true, __ATOMIC_ACQ_REL);
    cog_network_unlock(&lock);
    if (is_live && !is_closed) cog_network_hooks.close_websocket(websocket, normal_code);
    release_websocket(websocket);
}
