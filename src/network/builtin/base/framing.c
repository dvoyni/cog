// A WebSocket's frames, RFC 6455's client side, written and read as bytes that a system's client moves: messages masked
// and gathered, pings answered, and the close (base.h, The framing; architecture.md, Each system's client).

#include "network/builtin/base/base.h"

#include <limits.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

typedef enum frame_opcode {
    continuation_opcode = 0,
    text_opcode = 1,
    binary_opcode = 2,
    close_opcode = 8,
    ping_opcode = 9,
    pong_opcode = 10,
} frame_opcode;

// The most a control frame, one from close_opcode on, may hold.
enum { max_control_size = 125 };

enum { final_bit = 0x80, reserved_bits = 0x70, opcode_bits = 0x0f, masked_bit = 0x80 };

// The most bytes written at once: a TLS record's.
enum { max_output_size = 16 * 1024 };

// The close codes the framing gives itself.
constexpr int protocol_error_code = 1002;
constexpr int no_code = 1005;
constexpr int dropped_code = 1006;
constexpr int bad_text_code = 1007;
constexpr int too_large_code = 1009;

struct cog_network_framing {
    cog_network_websocket *websocket;

    uint32_t lock;        // cog_network_lock's: guards those up to the writer's
    bool is_open;         // the handshake is done
    bool is_closing;      // a close is to go out, with close_code
    bool is_close_first;  // before what is unsent, which is then dropped
    bool is_close_begun;  // the close is the writer's last output, and nothing follows it
    bool is_close_sent;
    bool is_server_done;  // the server's close has come
    bool is_over;         // there is nothing to wait for
    int close_code;
    int end_code;         // what the game reads, 0 until something settles it
    char end_reason[256];
    double progressed_at; // core_api->get_time when a close began to be due, and when bytes last went out
    unsigned char pong[max_control_size];
    size_t pong_size;
    bool is_pong_due;

    // The writer's.
    char *request;                 // the handshake's, until it is written
    cog_bytes output;              // what is left to write, in request or in frame_bytes
    cog_network_message *message;  // the one going out, masked_size bytes of it masked into frame_bytes so far
    size_t masked_size;
    unsigned char mask[4];
    unsigned char frame_bytes[max_output_size];

    // The reader's.
    cog_network_handshake handshake;
    bool is_deaf;                  // whatever comes is dropped
    unsigned char header[10];
    size_t header_size;
    uint64_t payload_left;         // of the frame whose header has come
    unsigned char control[max_control_size];
    size_t control_size;
    bool is_in_message, is_text;   // of the message whose last frame has not come
};

// ---- the end

// Has the close with code go out, before what is unsent where is_first: the server's own or a fault of its, whose code a
// close of the game's then leaves as it is. Under the lock.
static void begin_closing(cog_network_framing *framing, int code, bool is_first) {
    if (!framing->is_closing) framing->progressed_at = core_api->get_time();
    if (!framing->is_closing || is_first) framing->close_code = code;
    framing->is_closing = true;
    framing->is_close_first |= is_first;
}

// Settles what the game reads, once. Under the lock.
[[gnu::format(printf, 3, 0)]] static void settle_end(cog_network_framing *framing, int code, const char *fmt,
                                                     va_list args) {
    if (framing->end_code) return;
    framing->end_code = code;
    vsnprintf(framing->end_reason, sizeof framing->end_reason, fmt, args);
}

[[gnu::format(printf, 3, 4)]] static void settle(cog_network_framing *framing, int code, const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    settle_end(framing, code, fmt, args);
    va_end(args);
}

// The server broke the protocol, which fmt says how: nothing more of its is read, and it is told code. The stream is
// left for it to end then, since ending it here could lose the close on its way.
[[gnu::format(printf, 3, 4)]] static void fail_connection(cog_network_framing *framing, int code, const char *fmt,
                                                          ...) {
    framing->is_deaf = true;
    va_list args;
    va_start(args, fmt);
    cog_network_lock(&framing->lock);
    settle_end(framing, dropped_code, fmt, args);
    if (!framing->is_open || framing->is_close_begun) framing->is_over = true;
    else begin_closing(framing, code, true);
    cog_network_unlock(&framing->lock);
    va_end(args);
}

void cog_network_framing_close(cog_network_framing *framing, int code) {
    cog_network_lock(&framing->lock);
    begin_closing(framing, code, false);
    cog_network_unlock(&framing->lock);
}

int cog_network_framing_get_milliseconds_left(cog_network_framing *framing) {
    double now = core_api->get_time();
    int milliseconds = -1;
    const cog_websocket_desc *desc = &framing->websocket->desc;
    cog_network_lock(&framing->lock);
    if (framing->is_server_done && framing->is_close_sent) framing->is_over = true;
    if (!framing->is_over && (!framing->is_open || framing->is_closing)) {
        double until = framing->is_open ? framing->progressed_at + cog_network_close_limit
                                        : framing->websocket->called_at + (double)desc->timeout;
        double left = ceil((until - now) * 1000);
        if (left <= 0) {
            framing->is_over = true;
            if (framing->is_open) settle(framing, dropped_code, "the server did not answer the close");
            else settle(framing, dropped_code, "it did not open in %g seconds", (double)desc->timeout);
        }
        milliseconds = left < INT_MAX ? (int)left : INT_MAX;
    }
    if (framing->is_over) milliseconds = 0;
    cog_network_unlock(&framing->lock);
    return milliseconds;
}

// ---- what goes out

cog_network_framing *cog_network_framing_make(cog_network_websocket *websocket) {
    cog_network_framing *framing = core_api->alloc(sizeof *framing);
    *framing = (cog_network_framing){.websocket = websocket};
    framing->request = cog_network_handshake_make_request(&framing->handshake, websocket->desc.url);
    framing->output = (cog_bytes){framing->request, strlen(framing->request)};
    return framing;
}

// Adds size bytes to the output, masked, starting at at of their frame's payload.
static void put_masked(cog_network_framing *framing, const unsigned char *bytes, size_t size, size_t at) {
    unsigned char *to = framing->frame_bytes + framing->output.size;
    for (size_t i = 0; i < size; i++) to[i] = bytes[i] ^ framing->mask[(at + i) % 4];
    framing->output.size += size;
}

// Starts the output with the header of a frame of its own, whole, with a mask of its own.
static void put_header(cog_network_framing *framing, frame_opcode opcode, size_t payload_size) {
    unsigned char *at = framing->frame_bytes;
    *at++ = (unsigned char)(final_bit | opcode);
    int length_size = payload_size <= max_control_size ? 0 : payload_size <= UINT16_MAX ? 2 : 8;
    *at++ = (unsigned char)(masked_bit | (length_size == 0 ? payload_size : length_size == 2 ? 126 : 127));
    for (int i = length_size - 1; i >= 0; i--) *at++ = (unsigned char)((uint64_t)payload_size >> i * 8);
    cog_network_fill_random(framing->mask, sizeof framing->mask);
    memcpy(at, framing->mask, sizeof framing->mask);
    framing->output.size = (size_t)(at - framing->frame_bytes) + sizeof framing->mask;
}

// Adds as much of the message going out as there is room for.
static void put_message(cog_network_framing *framing) {
    size_t room = sizeof framing->frame_bytes - framing->output.size;
    size_t left = framing->message->size - framing->masked_size;
    size_t size = left < room ? left : room;
    put_masked(framing, framing->message->bytes + framing->masked_size, size, framing->masked_size);
    framing->masked_size += size;
}

static void put_control(cog_network_framing *framing, frame_opcode opcode, const unsigned char *payload, size_t size) {
    put_header(framing, opcode, size);
    put_masked(framing, payload, size, 0);
}

// Puts the next bytes in the empty output, if there are any: the rest of a message, a pong, a message or the close.
static void fill_output(cog_network_framing *framing) {
    framing->output = (cog_bytes){framing->frame_bytes, 0};
    if (framing->message) {
        put_message(framing);
        return;
    }
    unsigned char payload[max_control_size];
    cog_network_lock(&framing->lock);
    bool can_send = framing->is_open && !framing->is_close_begun;
    bool is_pong_due = can_send && framing->is_pong_due;
    size_t pong_size = framing->pong_size;
    if (is_pong_due) memcpy(payload, framing->pong, pong_size);
    framing->is_pong_due = false;
    // Read before the messages are, so that all sent before a close of the game's is there to be taken.
    bool is_closing = framing->is_closing, is_close_first = framing->is_close_first;
    cog_network_unlock(&framing->lock);
    if (!can_send) return;
    if (is_pong_due) {
        put_control(framing, pong_opcode, payload, pong_size);
        return;
    }
    framing->message = is_close_first ? nullptr : cog_network_websocket_take_unsent(framing->websocket);
    if (framing->message) {
        framing->masked_size = 0;
        put_header(framing, framing->message->is_text ? text_opcode : binary_opcode, framing->message->size);
        put_message(framing);
        return;
    }
    if (!is_closing) return;
    cog_network_lock(&framing->lock);
    framing->is_close_begun = true;
    int code = framing->close_code;
    cog_network_unlock(&framing->lock);
    payload[0] = (unsigned char)(code >> 8);
    payload[1] = (unsigned char)code;
    put_control(framing, close_opcode, payload, code == no_code ? 0 : 2);
}

cog_bytes cog_network_framing_get_output(cog_network_framing *framing) {
    if (!framing->output.size) fill_output(framing);
    return framing->output;
}

void cog_network_framing_advance_output(cog_network_framing *framing, size_t size) {
    framing->output.ptr = (const unsigned char *)framing->output.ptr + size;
    framing->output.size -= size;
    bool is_written = !framing->output.size;
    cog_network_lock(&framing->lock);
    framing->progressed_at = core_api->get_time();
    if (is_written && framing->is_close_begun) framing->is_close_sent = true;
    cog_network_unlock(&framing->lock);
    if (!is_written) return;
    core_api->free(framing->request);
    framing->request = nullptr;
    if (framing->message && framing->masked_size == framing->message->size) {
        cog_network_websocket_finish_unsent(framing->websocket, framing->message);
        framing->message = nullptr;
    }
}

// ---- what comes in

// Whether the server may close with code: https://www.rfc-editor.org/rfc/rfc6455#section-7.4.
static bool is_close_code(int code) {
    return (code >= 1000 && code <= 1003) || (code >= 1007 && code <= 1014) || (code >= 3000 && code <= 4999);
}

static void take_close(cog_network_framing *framing) {
    int code = no_code;
    if (framing->control_size) code = framing->control[0] << 8 | framing->control[1];
    if (framing->control_size == 1 || (framing->control_size && !is_close_code(code))) {
        fail_connection(framing, protocol_error_code, "the server's close has no code a server may give");
        return;
    }
    const unsigned char *reason = framing->control + 2;
    size_t reason_size = framing->control_size ? framing->control_size - 2 : 0;
    if (cog_network_get_valid_utf8_length(reason, reason_size) < reason_size) {
        fail_connection(framing, bad_text_code, "the server's reason to close is not UTF-8");
        return;
    }
    framing->is_deaf = true;
    cog_network_lock(&framing->lock);
    framing->is_server_done = true;
    settle(framing, code, "%.*s", (int)reason_size, (const char *)reason);
    begin_closing(framing, code, true);
    cog_network_unlock(&framing->lock);
}

static void take_ping(cog_network_framing *framing) {
    cog_network_lock(&framing->lock);
    framing->is_pong_due = true;
    framing->pong_size = framing->control_size;
    memcpy(framing->pong, framing->control, framing->control_size);
    cog_network_unlock(&framing->lock);
}

// More of the server's messages than may wait for the game, which base says.
static void fail_past_max_unread(cog_network_framing *framing) {
    fail_connection(framing, too_large_code, "its messages are past max_unread");
}

// The message whose last frame has come whole goes to the game, but for text that is not UTF-8.
static void end_message(cog_network_framing *framing) {
    framing->is_in_message = false;
    // What is gathered has a hole where the game closed the WebSocket meanwhile, and goes nowhere.
    bool is_closed = __atomic_load_n(&framing->websocket->is_closed_by_game, __ATOMIC_ACQUIRE);
    const cog_network_message *gathered = framing->websocket->gathered_message;
    if (!is_closed && framing->is_text && gathered) {
        size_t length = cog_network_get_valid_utf8_length(gathered->bytes, gathered->size);
        if (length < gathered->size) {
            fail_connection(framing, bad_text_code, "the server sent text that is not UTF-8 at %zu", length);
            return;
        }
    }
    // One of no bytes meets the limit here alone.
    if (!cog_network_websocket_add_received(framing->websocket, nullptr, 0, framing->is_text, true))
        fail_past_max_unread(framing);
}

// The frame whose header came is whole.
static void end_frame(cog_network_framing *framing) {
    frame_opcode opcode = framing->header[0] & opcode_bits;
    framing->header_size = 0;
    if (opcode == close_opcode) take_close(framing);
    else if (opcode == ping_opcode) take_ping(framing);
    else if (opcode < close_opcode && framing->header[0] & final_bit) end_message(framing);
    framing->control_size = 0;
}

// What is wrong with the frame whose header has come, NULL for nothing.
static const char *find_header_fault(const cog_network_framing *framing) {
    frame_opcode opcode = framing->header[0] & opcode_bits;
    if (framing->header[0] & reserved_bits) return "a frame with a reserved bit set";
    if (framing->header[1] & masked_bit) return "a masked frame";
    if (framing->payload_left > INT64_MAX) return "a frame of no size there is";
    if (opcode > pong_opcode || (opcode > binary_opcode && opcode < close_opcode)) return "a frame of no kind there is";
    if (opcode >= close_opcode) {
        bool is_small_and_whole = framing->header[0] & final_bit && framing->payload_left <= max_control_size;
        return is_small_and_whole ? nullptr : "a control frame that is too large or cut";
    }
    if (opcode == continuation_opcode && !framing->is_in_message) return "the rest of no message";
    if (opcode != continuation_opcode && framing->is_in_message) return "a message inside another";
    return nullptr;
}

static void take_header_byte(cog_network_framing *framing, unsigned char byte) {
    framing->header[framing->header_size++] = byte;
    if (framing->header_size < 2) return;
    size_t length = framing->header[1] & ~masked_bit;
    size_t length_size = length < 126 ? 0 : length == 126 ? 2 : 8;
    if (framing->header_size < 2 + length_size) return;
    framing->payload_left = length_size ? 0 : length;
    for (size_t i = 0; i < length_size; i++)
        framing->payload_left = framing->payload_left << 8 | framing->header[2 + i];
    const char *fault = find_header_fault(framing);
    if (fault) {
        fail_connection(framing, protocol_error_code, "the server sent %s", fault);
        return;
    }
    frame_opcode opcode = framing->header[0] & opcode_bits;
    if (opcode == text_opcode || opcode == binary_opcode) {
        framing->is_in_message = true;
        framing->is_text = opcode == text_opcode;
    }
    if (!framing->payload_left) end_frame(framing);
}

static void take_payload(cog_network_framing *framing, const unsigned char *bytes, size_t size) {
    if ((framing->header[0] & opcode_bits) >= close_opcode) {
        memcpy(framing->control + framing->control_size, bytes, size);
        framing->control_size += size;
    } else if (!cog_network_websocket_add_received(framing->websocket, bytes, size, framing->is_text, false)) {
        fail_past_max_unread(framing);
        return;
    }
    framing->payload_left -= size;
    if (!framing->payload_left) end_frame(framing);
}

// Once the handshake's answer is whole, opens the WebSocket, or fails it.
static void end_handshake(cog_network_framing *framing) {
    char why_not[128];
    if (!cog_network_handshake_check_answer(&framing->handshake, why_not, sizeof why_not)) {
        fail_connection(framing, protocol_error_code, "%s", why_not);
        return;
    }
    cog_network_websocket_set_open(framing->websocket);
    cog_network_lock(&framing->lock);
    framing->is_open = true;
    framing->progressed_at = core_api->get_time();
    cog_network_unlock(&framing->lock);
}

void cog_network_framing_receive(cog_network_framing *framing, const void *bytes, size_t size) {
    const unsigned char *at = bytes, *end = at + size;
    if (!framing->handshake.is_whole) {
        at += cog_network_handshake_take_answer(&framing->handshake, at, size);
        if (framing->handshake.is_whole) end_handshake(framing);
    }
    while (at < end && !framing->is_deaf) {
        // A frame of no bytes ends with its header, so one under way has some left.
        if (!framing->payload_left) {
            take_header_byte(framing, *at++);
            continue;
        }
        size_t left = (size_t)(end - at);
        size_t piece_size = framing->payload_left < left ? (size_t)framing->payload_left : left;
        take_payload(framing, at, piece_size);
        at += piece_size;
    }
}

void cog_network_framing_end(cog_network_framing *framing, const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    settle_end(framing, dropped_code, fmt, args);
    va_end(args);
    if (framing->message) cog_network_websocket_finish_unsent(framing->websocket, framing->message);
    cog_network_websocket_end(framing->websocket, framing->end_code, "%s", framing->end_reason);
    core_api->free(framing->request);
    core_api->free(framing);
}
