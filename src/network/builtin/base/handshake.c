// A WebSocket's handshake, RFC 6455's section 4: the request a client opens it with, the answer's check, and the hash
// that ties the two together (base.h, The framing).

#define _DEFAULT_SOURCE // strncasecmp, under -std=c23

#include "network/builtin/base/base.h"

#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/random.h>

void cog_network_fill_random(void *bytes, size_t size) {
    // Up to 256 bytes come whole.
    if (getrandom(bytes, size, 0) != (ssize_t)size)
        core_api->log(COG_LOG_FATAL, "network: the system gives no random bytes, which a WebSocket needs");
}

// ---- the key

// What each key is hashed with: https://www.rfc-editor.org/rfc/rfc6455#section-1.3.
#define KEY_SUFFIX "258EAFA5-E914-47DA-95CA-C5AB0DC85B11"

enum { key_size = 24, hashed_size = key_size + sizeof KEY_SUFFIX - 1, digest_size = 20 };

static uint32_t rotate_left(uint32_t value, int count) {
    return value << count | value >> (32 - count);
}

// Adds a block of 64 bytes to a SHA-1's state.
static void hash_block(uint32_t state[5], const unsigned char *block) {
    uint32_t words[80];
    for (int i = 0; i < 16; i++)
        words[i] = (uint32_t)block[i * 4] << 24 | (uint32_t)block[i * 4 + 1] << 16 | (uint32_t)block[i * 4 + 2] << 8 |
                   block[i * 4 + 3];
    for (int i = 16; i < 80; i++)
        words[i] = rotate_left(words[i - 3] ^ words[i - 8] ^ words[i - 14] ^ words[i - 16], 1);
    uint32_t a = state[0], b = state[1], c = state[2], d = state[3], e = state[4];
    for (int i = 0; i < 80; i++) {
        uint32_t mixed;
        if (i < 20) mixed = ((b & c) | (~b & d)) + 0x5a827999;
        else if (i < 40) mixed = (b ^ c ^ d) + 0x6ed9eba1;
        else if (i < 60) mixed = ((b & c) | (b & d) | (c & d)) + 0x8f1bbcdc;
        else mixed = (b ^ c ^ d) + 0xca62c1d6;
        uint32_t next = rotate_left(a, 5) + mixed + e + words[i];
        e = d;
        d = c;
        c = rotate_left(b, 30);
        b = a;
        a = next;
    }
    state[0] += a;
    state[1] += b;
    state[2] += c;
    state[3] += d;
    state[4] += e;
}

// The SHA-1 of a key and its suffix, which with their padding are two blocks.
static void hash_key(const unsigned char text[hashed_size], unsigned char digest[digest_size]) {
    unsigned char blocks[128] = {};
    memcpy(blocks, text, hashed_size);
    blocks[hashed_size] = 0x80;
    blocks[126] = hashed_size * 8 >> 8;
    blocks[127] = hashed_size * 8 & 0xff;
    uint32_t state[5] = {0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476, 0xc3d2e1f0};
    hash_block(state, blocks);
    hash_block(state, blocks + 64);
    for (int i = 0; i < digest_size; i++) digest[i] = (unsigned char)(state[i / 4] >> (24 - i % 4 * 8));
}

// Writes the size bytes at bytes in base64, terminated.
static void write_base64(char *at, const unsigned char *bytes, size_t size) {
    static const char digits[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    for (size_t i = 0; i < size; i += 3) {
        bool has_second = i + 1 < size, has_third = i + 2 < size;
        uint32_t group = (uint32_t)bytes[i] << 16 | (has_second ? (uint32_t)bytes[i + 1] << 8 : 0) |
                         (has_third ? bytes[i + 2] : 0);
        *at++ = digits[group >> 18];
        *at++ = digits[group >> 12 & 63];
        *at++ = has_second ? digits[group >> 6 & 63] : '=';
        *at++ = has_third ? digits[group & 63] : '=';
    }
    *at = 0;
}

void cog_network_make_accept(const char *key, char accept[29]) {
    unsigned char text[hashed_size], digest[digest_size];
    memcpy(text, key, key_size);
    memcpy(text + key_size, KEY_SUFFIX, sizeof KEY_SUFFIX - 1);
    hash_key(text, digest);
    write_base64(accept, digest, digest_size);
}

// ---- the request

char *cog_network_handshake_make_request(cog_network_handshake *handshake, const char *url) {
    unsigned char nonce[16];
    char key[key_size + 1];
    cog_network_fill_random(nonce, sizeof nonce);
    write_base64(key, nonce, sizeof nonce);
    cog_network_make_accept(key, handshake->accept);

    const char *host = strstr(url, "://") + 3;
    int host_length = (int)strcspn(host, "/?");
    const char *path = host + host_length;
    static const char format[] = "GET %s%s HTTP/1.1\r\n"
                                 "Host: %.*s\r\n"
                                 "Upgrade: websocket\r\n"
                                 "Connection: Upgrade\r\n"
                                 "Sec-WebSocket-Key: %s\r\n"
                                 "Sec-WebSocket-Version: 13\r\n"
                                 "\r\n";
    size_t size = sizeof format + strlen(url) + key_size + 1; // the slash
    char *request = core_api->alloc(size);
    snprintf(request, size, format, *path == '/' ? "" : "/", path, host_length, host, key);
    return request;
}

// ---- the answer

static bool is_word(const char *text, size_t length, const char *word) {
    return strlen(word) == length && strncasecmp(text, word, length) == 0;
}

// Moves *text past the blanks before it, and gives the length to the blanks at its end.
static size_t trim_blanks(const char **text, size_t length) {
    for (; length && strchr(" \t", **text); length--) ++*text;
    while (length && strchr(" \t", (*text)[length - 1])) length--;
    return length;
}

// Whether word is among the value's, between commas.
static bool has_word(const char *value, const char *word) {
    for (;;) {
        size_t length = strcspn(value, ",");
        const char *listed = value;
        size_t listed_length = trim_blanks(&listed, length);
        if (is_word(listed, listed_length, word)) return true;
        if (!value[length]) return false;
        value += length + 1;
    }
}

static int read_status(const char *line) {
    int version, status, length = 0;
    if (sscanf(line, "HTTP/1.%1d %3d%n", &version, &status, &length) != 2 || length != 12) return -1;
    return status;
}

static void take_line(cog_network_handshake *handshake) {
    char *line = handshake->line;
    size_t length = strlen(line);
    if (length && line[length - 1] == '\r') line[--length] = 0;
    if (!handshake->status) {
        handshake->status = read_status(line);
        handshake->is_whole = handshake->status != 101;
        return;
    }
    if (!length) {
        handshake->is_whole = true;
        return;
    }
    size_t name_length = strcspn(line, ":");
    if (!line[name_length]) return;
    const char *value = line + name_length + 1;
    size_t value_length = trim_blanks(&value, length - name_length - 1);
    if (is_word(line, name_length, "Upgrade")) {
        handshake->has_upgrade |= has_word(value, "websocket");
    } else if (is_word(line, name_length, "Connection")) {
        handshake->has_connection |= has_word(value, "Upgrade");
    } else if (is_word(line, name_length, "Sec-WebSocket-Accept")) {
        handshake->has_accept = value_length == strlen(handshake->accept) &&
                                memcmp(value, handshake->accept, value_length) == 0;
    } else if (is_word(line, name_length, "Sec-WebSocket-Extensions") ||
               is_word(line, name_length, "Sec-WebSocket-Protocol")) {
        handshake->has_unasked |= value_length > 0;
    }
}

size_t cog_network_handshake_take_answer(cog_network_handshake *handshake, const unsigned char *bytes, size_t size) {
    size_t taken = 0;
    while (taken < size && !handshake->is_whole) {
        char byte = (char)bytes[taken++];
        if (byte != '\n') {
            if (handshake->line_size < sizeof handshake->line - 1) handshake->line[handshake->line_size++] = byte;
            continue;
        }
        handshake->line[handshake->line_size] = 0;
        handshake->line_size = 0;
        take_line(handshake);
    }
    return taken;
}

bool cog_network_handshake_check_answer(const cog_network_handshake *handshake, char *why_not, size_t size) {
    if (handshake->status < 0) {
        snprintf(why_not, size, "the server's answer to the handshake is not HTTP/1.1's");
        return false;
    }
    if (handshake->status != 101) {
        snprintf(why_not, size, "the server answered the handshake with status %d, not 101", handshake->status);
        return false;
    }
    if (handshake->has_unasked) {
        snprintf(why_not, size,
                 "the server's answer to the handshake names an extension or a subprotocol not asked for");
        return false;
    }
    const char *lacked = nullptr;
    if (!handshake->has_upgrade) lacked = "Upgrade: websocket";
    else if (!handshake->has_connection) lacked = "Connection: Upgrade";
    else if (!handshake->has_accept) lacked = "Sec-WebSocket-Accept of its key's";
    if (lacked) snprintf(why_not, size, "the server's answer to the handshake has no %s", lacked);
    return !lacked;
}
