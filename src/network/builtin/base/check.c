// What network's calls refuse, on every system alike, though each system's client would refuse a part of it only: what a
// browser forbids a page, and what one client takes and another does not (architecture.md, Requests; api.md, network;
// base.h).

#include "network/builtin/base/base.h"

#include <string.h>

// ---- text, ASCII's alone, whatever the C library's locale

static bool is_digit(char c) {
    return c >= '0' && c <= '9';
}

static char get_lower(char c) {
    return c >= 'A' && c <= 'Z' ? (char)(c - 'A' + 'a') : c;
}

static bool is_letter(char c) {
    return get_lower(c) >= 'a' && get_lower(c) <= 'z';
}

static bool is_hex_digit(char c) {
    return is_digit(c) || (get_lower(c) >= 'a' && get_lower(c) <= 'f');
}

// Whether c is a letter, a digit or one of others.
static bool is_one_of(char c, const char *others) {
    return is_letter(c) || is_digit(c) || (c && strchr(others, c));
}

// Whether the first length bytes of text are word, whatever their case.
static bool is_word(const char *text, size_t length, const char *word) {
    if (strlen(word) != length) return false;
    for (size_t i = 0; i < length; i++)
        if (get_lower(text[i]) != get_lower(word[i])) return false;
    return true;
}

// Whether the first length bytes of text are one of the count words, whatever their case.
static bool is_listed(const char *text, size_t length, const char *const *words, size_t count) {
    for (size_t i = 0; i < count; i++)
        if (is_word(text, length, words[i])) return true;
    return false;
}

#define IS_LISTED(text, length, words) is_listed((text), (length), (words), sizeof(words) / sizeof *(words))

// Whether text is a token, as HTTP has a header's name.
static bool is_token(const char *text) {
    for (const char *c = text; *c; c++)
        if (!is_one_of(*c, "!#$%&'*+-.^_`|~")) return false;
    return *text;
}

// ---- the url

int cog_network_get_shown_length(const char *url) {
    return (int)strcspn(url, "?#");
}

// The same for a url whose host is not found: nothing of one holding '@', which may follow a user's password.
static int get_shown_length_without_host(const char *url) {
    return strchr(url, '@') ? 0 : cog_network_get_shown_length(url);
}

// The end of the host and port at at, "game.example:8080" or "[::1]:8080", or NULL where they are not one.
static const char *find_host_end(const char *at) {
    const char *host = at;
    if (*at == '[') {
        for (host = ++at; is_hex_digit(*at) || *at == ':' || *at == '.';) at++;
        if (at == host || *at++ != ']') return nullptr;
    } else {
        while (is_one_of(*at, "-._")) at++;
        if (at == host) return nullptr;
    }
    if (*at == ':') {
        uint32_t port = 0;
        for (at++; is_digit(*at) && port <= UINT16_MAX; at++) port = port * 10 + (uint32_t)(*at - '0');
        if (port == 0 || port > UINT16_MAX) return nullptr;
    }
    return *at == 0 || strchr("/?#", *at) ? at : nullptr;
}

// Whether url is an address of a server's under secure_scheme or plain_scheme, written as RFC 3986 has it: a client may
// encode what is not, send it as it is or refuse it.
static bool check_url(const char *call, const char *url, const char *secure_scheme, const char *plain_scheme) {
    if (!url) {
        core_api->fail_at_call(call, "desc->url is NULL");
        return false;
    }
    size_t scheme_length = strcspn(url, ":");
    if ((!is_word(url, scheme_length, secure_scheme) && !is_word(url, scheme_length, plain_scheme)) ||
        strncmp(url + scheme_length, "://", 3) != 0) {
        core_api->fail_at_call(call, "desc->url starts with neither %s:// nor %s://: \"%.*s\"", secure_scheme,
                               plain_scheme, get_shown_length_without_host(url), url);
        return false;
    }
    const char *host = url + scheme_length + 3;
    if (memchr(host, '@', strcspn(host, "/?#"))) {
        core_api->fail_at_call(call, "desc->url holds a user's name or password, which a browser refuses");
        return false;
    }
    const char *at = find_host_end(host);
    if (!at) {
        core_api->fail_at_call(call, "desc->url names no host, or no port from 1 to 65535, after its scheme: \"%.*s\"",
                               get_shown_length_without_host(url), url);
        return false;
    }
    const char *fragment = strchr(at, '#');
    for (; *at; at++) {
        if (*at == '%' ? is_hex_digit(at[1]) && is_hex_digit(at[2]) : is_one_of(*at, "-._~:/?@!$&'()*+,;=")) continue;
        if (at == fragment) continue;
        core_api->fail_at_call(call, "desc->url has 0x%02x at %zu, which a url holds percent-encoded alone: \"%.*s\"",
                               (unsigned char)*at, (size_t)(at - url), cog_network_get_shown_length(url), url);
        return false;
    }
    return true;
}

// ---- the method

const char *cog_network_get_method_name(const char *method) {
    static const char *const names[] = {"GET", "HEAD", "POST", "PUT", "PATCH", "DELETE", "OPTIONS"};
    if (!method) return "GET";
    for (size_t i = 0; i < sizeof names / sizeof *names; i++)
        if (is_word(method, strlen(method), names[i])) return names[i];
    return nullptr;
}

static bool check_method(const char *call, const char *method, cog_bytes body) {
    const char *name = cog_network_get_method_name(method);
    if (!name) {
        core_api->fail_at_call(call, "desc->method is none of GET, HEAD, POST, PUT, PATCH, DELETE and OPTIONS, all that "
                                     "every system sends: \"%s\"", method);
        return false;
    }
    if (body.size && !body.ptr) {
        core_api->fail_at_call(call, "desc->body is NULL with %zu bytes", body.size);
        return false;
    }
    if (body.size && (strcmp(name, "GET") == 0 || strcmp(name, "HEAD") == 0)) {
        core_api->fail_at_call(call, "desc->body has %zu bytes with a %s, which takes none", body.size, name);
        return false;
    }
    return true;
}

// ---- the headers

// Whether a browser forbids a page the header: https://fetch.spec.whatwg.org/#forbidden-request-header.
static bool is_forbidden_header(const char *name, const char *value) {
    static const char *const forbidden_headers[] = {
        "Accept-Charset", "Accept-Encoding", "Access-Control-Request-Headers", "Access-Control-Request-Method",
        "Connection", "Content-Length", "Cookie", "Cookie2", "Date", "DNT", "Expect", "Host", "Keep-Alive", "Origin",
        "Referer", "Set-Cookie", "TE", "Trailer", "Transfer-Encoding", "Upgrade", "Via"};
    static const char *const overriding_headers[] = {"X-HTTP-Method", "X-HTTP-Method-Override", "X-Method-Override"};
    static const char *const forbidden_methods[] = {"CONNECT", "TRACE", "TRACK"};
    size_t length = strlen(name);
    if (IS_LISTED(name, length, forbidden_headers)) return true;
    if ((length >= 6 && is_word(name, 6, "Proxy-")) || (length >= 4 && is_word(name, 4, "Sec-"))) return true;
    if (!IS_LISTED(name, length, overriding_headers)) return false;
    // Its value's methods, between commas.
    for (;;) {
        value += strspn(value, " \t");
        size_t end = strcspn(value, ",");
        size_t method_length = end;
        while (method_length && strchr(" \t", value[method_length - 1])) method_length--;
        if (IS_LISTED(value, method_length, forbidden_methods)) return true;
        if (!value[end]) return false;
        value += end + 1;
    }
}

static bool check_header(const char *call, uint32_t index, cog_request_header header) {
    if (!header.name || !is_token(header.name)) {
        core_api->fail_at_call(call, "desc->headers[%u] has no header's name: \"%s\"", index,
                               header.name ? header.name : "");
        return false;
    }
    if (!header.value) {
        core_api->fail_at_call(call, "desc->headers[%u], %s, has a NULL value", index, header.name);
        return false;
    }
    if (is_forbidden_header(header.name, header.value)) {
        core_api->fail_at_call(call, "desc->headers[%u] is %s, which a browser forbids", index, header.name);
        return false;
    }
    for (const char *c = header.value; *c; c++) {
        if ((*c >= ' ' && *c <= '~') || *c == '\t') continue;
        bool is_break = *c == '\r' || *c == '\n';
        core_api->fail_at_call(call, "desc->headers[%u], %s, has %s, 0x%02x, in its value", index, header.name,
                               is_break ? "a line break" : "what is not printable ASCII", (unsigned char)*c);
        return false;
    }
    return true;
}

// ---- the desc

// The most seconds a time may be, 23 days: a browser's timers and Java's timeouts count milliseconds in 31 bits.
constexpr float max_seconds = 2000000;

static bool check_seconds(const char *call, const char *field, float seconds) {
    if (seconds >= 0 && seconds <= max_seconds) return true;
    core_api->fail_at_call(call, "desc->%s is %g seconds, not from 0 to %.0f", field, (double)seconds,
                           (double)max_seconds);
    return false;
}

bool cog_network_check_request(const char *call, const cog_request_desc *desc) {
    if (!desc) {
        core_api->fail_at_call(call, "desc is NULL");
        return false;
    }
    if (!check_url(call, desc->url, "https", "http") || !check_method(call, desc->method, desc->body)) return false;
    if (desc->header_count && !desc->headers) {
        core_api->fail_at_call(call, "desc->headers is NULL with %u headers", desc->header_count);
        return false;
    }
    for (uint32_t i = 0; i < desc->header_count; i++)
        if (!check_header(call, i, desc->headers[i])) return false;
    return check_seconds(call, "timeout", desc->timeout) && check_seconds(call, "linger", desc->linger);
}

bool cog_network_check_websocket(const char *call, const cog_websocket_desc *desc) {
    if (!desc) {
        core_api->fail_at_call(call, "desc is NULL");
        return false;
    }
    if (!check_url(call, desc->url, "wss", "ws")) return false;
    if (strchr(desc->url, '#')) {
        core_api->fail_at_call(call, "desc->url has a #, which a WebSocket's may not: \"%.*s\"",
                               cog_network_get_shown_length(desc->url), desc->url);
        return false;
    }
    return check_seconds(call, "timeout", desc->timeout);
}

// ---- a message

// The bytes of the UTF-8 character first begins, 0 where it begins none.
static size_t get_utf8_character_size(unsigned char first) {
    if (first < 0x80) return 1;
    if (first < 0xc2) return 0; // a later byte, or the first of more than its character needs
    if (first < 0xe0) return 2;
    if (first < 0xf0) return 3;
    return first < 0xf5 ? 4 : 0;
}

// How many of the size bytes at text come before the first that no UTF-8 has there, as RFC 3629 has it: size for all.
static size_t get_valid_utf8_length(const unsigned char *text, size_t size) {
    size_t at = 0;
    while (at < size) {
        unsigned char first = text[at];
        size_t length = get_utf8_character_size(first);
        if (length == 0 || length > size - at) return at;
        for (size_t i = 1; i < length; i++)
            if ((text[at + i] & 0xc0) != 0x80) return at;
        // Longer than its character needs, half of a surrogate pair, or past U+10FFFF.
        if ((first == 0xe0 && text[at + 1] < 0xa0) || (first == 0xed && text[at + 1] > 0x9f) ||
            (first == 0xf0 && text[at + 1] < 0x90) || (first == 0xf4 && text[at + 1] > 0x8f))
            return at;
        at += length;
    }
    return size;
}

bool cog_network_check_message(const char *call, cog_bytes data, bool is_text) {
    if (data.size && !data.ptr) {
        core_api->fail_at_call(call, "data is NULL with %zu bytes", data.size);
        return false;
    }
    if (!is_text) return true;
    size_t length = get_valid_utf8_length(data.ptr, data.size);
    if (length == data.size) return true;
    core_api->fail_at_call(call, "the text is not UTF-8 at %zu", length);
    return false;
}
