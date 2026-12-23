// An HTTP/1.1 request's head: where the request ends, and whether it is refused (architecture.md, MCP: The server). It
// takes what RFC 9112 asks of a server but a body in chunks, which it answers with 411, as the RFC lets it.

#include "mcp/builtin/mcp.h"

#include <string.h>

static char make_lower(char c) {
    return c >= 'A' && c <= 'Z' ? (char)(c + ('a' - 'A')) : c;
}

// Whether a text is word, whose letters are lowercase, whatever its own case.
static bool is_word(cog_mcp_text given, const char *word) {
    size_t i = 0;
    while (i < given.size && word[i] && make_lower(given.ptr[i]) == word[i]) i++;
    return i == given.size && !word[i];
}

static bool is_digit(char c) {
    return c >= '0' && c <= '9';
}

// Whether a text is a token, what a method and a header's name are made of.
static bool is_token(cog_mcp_text given) {
    for (size_t i = 0; i < given.size; i++) {
        char c = make_lower(given.ptr[i]);
        if (!(c >= 'a' && c <= 'z') && !is_digit(c) && (!c || !strchr("!#$%&'*+-.^_`|~", c))) return false;
    }
    return given.size > 0;
}

static cog_mcp_text trim_spaces(cog_mcp_text given) {
    while (given.size && (*given.ptr == ' ' || *given.ptr == '\t')) given.ptr++, given.size--;
    while (given.size && (given.ptr[given.size - 1] == ' ' || given.ptr[given.size - 1] == '\t')) given.size--;
    return given;
}

// Takes what comes before the next end off the front of *rest, and end with it; all of it where there is none.
static cog_mcp_text take_until(cog_mcp_text *rest, char end) {
    const char *found = rest->size ? memchr(rest->ptr, end, rest->size) : nullptr;
    cog_mcp_text taken = {rest->ptr, found ? (size_t)(found - rest->ptr) : rest->size};
    size_t size = taken.size + (found != nullptr);
    *rest = (cog_mcp_text){rest->ptr + size, rest->size - size};
    return taken;
}

// Takes the next line of the head, which ends with a CR LF; false where it holds a control character but a tab.
static bool take_line(cog_mcp_text *head, cog_mcp_text *line) {
    *line = take_until(head, '\n');
    if (!line->size || line->ptr[--line->size] != '\r') return false;
    for (size_t i = 0; i < line->size; i++)
        if (((unsigned char)line->ptr[i] < ' ' && line->ptr[i] != '\t') || line->ptr[i] == 0x7f) return false;
    return true;
}

// Whether a Host is this machine, whatever its port: a web page that points its own name here still sends that name.
static bool is_this_machine(cog_mcp_text host) {
    size_t digits = 0;
    while (digits < host.size && is_digit(host.ptr[host.size - 1 - digits])) digits++;
    if (digits < host.size && host.ptr[host.size - 1 - digits] == ':') host.size -= digits + 1;
    return is_word(host, "127.0.0.1") || is_word(host, "localhost") || is_word(host, "[::1]");
}

// Reads a Content-Length, one past the most a body may be for any larger; false where it is no number.
static bool read_length(cog_mcp_text value, size_t *length) {
    *length = 0;
    for (size_t i = 0; i < value.size; i++) {
        if (!is_digit(value.ptr[i])) return false;
        *length = *length * 10 + (size_t)(value.ptr[i] - '0');
        if (*length > cog_mcp_most_body) *length = cog_mcp_most_body + 1;
    }
    return value.size > 0;
}

// The size of the head, its empty line included, or 0 where it has not all come.
static size_t find_head_size(const char *bytes, size_t size) {
    for (size_t i = 3; i < size; i++)
        if (bytes[i] == '\n' && memcmp(bytes + i - 3, "\r\n\r", 3) == 0) return i + 1;
    return 0;
}

cog_mcp_request cog_mcp_request_read(const char *bytes, size_t size) {
    size_t head_size = find_head_size(bytes, size < cog_mcp_most_head ? size : cog_mcp_most_head);
    if (!head_size) return (cog_mcp_request){.refusal = size >= cog_mcp_most_head ? 431 : 0};
    const cog_mcp_request malformed = {.refusal = 400};
    cog_mcp_text head = {bytes, head_size - 2}, line;
    if (!take_line(&head, &line)) return malformed;
    cog_mcp_text method = take_until(&line, ' '), target = take_until(&line, ' ');
    bool is_older = is_word(line, "http/1.0");
    if (!is_token(method) || !target.size || (!is_older && !is_word(line, "http/1.1"))) return malformed;

    cog_mcp_request request = {.ends_connection = is_older};
    int hosts = 0, lengths = 0;
    size_t body_size = 0;
    bool is_here = false, has_origin = false, is_chunked = false;
    while (head.size) {
        if (!take_line(&head, &line)) return malformed;
        bool has_colon = memchr(line.ptr, ':', line.size) != nullptr;
        cog_mcp_text name = take_until(&line, ':'), value = trim_spaces(line);
        if (!has_colon || !is_token(name)) return malformed;
        if (is_word(name, "host")) hosts++, is_here = is_this_machine(value);
        else if (is_word(name, "origin")) has_origin = true;
        else if (is_word(name, "transfer-encoding")) is_chunked = true;
        else if (is_word(name, "mcp-protocol-version")) request.protocol_version = value;
        else if (is_word(name, "mcp-method")) request.method = value;
        else if (is_word(name, "mcp-name")) request.name = value;
        else if (is_word(name, "expect")) request.awaits_continue = is_word(value, "100-continue");
        else if (is_word(name, "content-length")) {
            if (lengths++ || !read_length(value, &body_size)) return malformed;
        } else if (is_word(name, "connection")) {
            while (value.size) request.ends_connection |= is_word(trim_spaces(take_until(&value, ',')), "close");
        }
    }
    if (hosts != 1) request.refusal = 400;
    else if (!is_here || has_origin) request.refusal = 403;
    else if (method.size != 4 || memcmp(method.ptr, "POST", 4) != 0) request.refusal = 405;
    else if (is_chunked) request.refusal = 411;
    else if (body_size > cog_mcp_most_body) request.refusal = 413;
    if (request.refusal || size - head_size < body_size) return request;
    request.is_whole = true;
    request.body = (cog_mcp_text){bytes + head_size, body_size};
    request.size = head_size + body_size;
    return request;
}
