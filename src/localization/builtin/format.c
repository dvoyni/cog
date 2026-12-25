// Values put in a text at its placeholders, by their number (architecture.md, Localization, Values).
//
// The text is written twice: first only measured, then into the string, taken whole from the thread arena. Both walk it
// alike, so what the first counts is what the second writes.

#include "core/api.h"
#include "localization/builtin/localization.h"

#include <string.h>

// One call on its way through a text.
typedef struct format_call {
    const char *const *values;
    uint32_t count;
    char *out;       // where the next byte goes; NULL while measuring
    size_t size;     // measured so far, the closing NUL counted
    bool has_filled; // whether a value was put in
    const localization_number_style *number_style; // the chosen language's; NULL until the first number
    // The first placeholder that shows as written, and what is wrong with it; NULL while none does.
    const char *problem, *wrong;
    size_t wrong_size;
} format_call;

static bool is_space(char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r';
}

static bool is_digit(char c) {
    return c >= '0' && c <= '9';
}

static const char *skip_spaces(const char *at, const char *end) {
    while (at < end && is_space(*at)) at++;
    return at;
}

// Counts size bytes as put, those the caller wrote at out, if any.
static void count_bytes(format_call *call, size_t size) {
    if (call->out)
        call->out += size;
    else if (__builtin_add_overflow(call->size, size, &call->size))
        call->size = SIZE_MAX; // more than there is, which the arena ends the process for
}

static void put_bytes(format_call *call, const char *bytes, size_t size) {
    if (call->out) memcpy(call->out, bytes, size);
    count_bytes(call, size);
}

static void note_problem(format_call *call, const char *problem, const char *wrong, size_t wrong_size) {
    if (call->problem) return;
    call->problem = problem;
    call->wrong = wrong;
    call->wrong_size = wrong_size;
}

// The brace that closes the one at open, those between them paired, or NULL where none does before end.
static const char *find_closing_brace(const char *open, const char *end) {
    size_t depth = 0;
    for (const char *at = open; at < end; at++) {
        if (*at == '{') depth++;
        if (*at == '}' && --depth == 0) return at;
    }
    return nullptr;
}

// Whether the brace at open, after the text from at, is that of a gfx marker which takes a name, `\i{` or `\l{`: one
// whose backslash is not the second of a pair, which gfx reads as a backslash alone.
static bool is_marker_brace(const char *at, const char *open) {
    if (open - at < 2 || (open[-1] != 'i' && open[-1] != 'l')) return false;
    const char *backslashes = open - 1;
    while (backslashes > at && backslashes[-1] == '\\') backslashes--;
    return (open - 1 - backslashes) % 2 == 1;
}

// Whether a placeholder's text from at, after its value's number, to its closing brace is `, number`.
static bool is_number_kind(const char *at, const char *close) {
    if (*at != ',') return false;
    at = skip_spaces(at + 1, close);
    return strncmp(at, "number", 6) == 0 && skip_spaces(at + 6, close) == close;
}

// Puts value as the chosen language writes a number, or gives false, with nothing put, where it is none.
static bool put_number(format_call *call, const char *value) {
    if (!call->number_style)
        call->number_style = localization_find_number_style(localization_get_lasting_language());
    size_t size = localization_write_number(call->number_style, value, call->out);
    count_bytes(call, size);
    return size > 0;
}

// Puts what the brace at open stands for, its value or itself as written, and gives where the text goes on after it. A
// marker's braces stay around the value, which is its name.
static const char *put_placeholder(format_call *call, const char *open, const char *end, bool is_marker) {
    const char *digits = skip_spaces(open + 1, end), *at = digits;
    uint64_t number = 0;
    for (; at < end && is_digit(*at); at++)
        if (number <= UINT32_MAX) number = number * 10 + (uint64_t)(*at - '0'); // past it, no value's number
    // A name, such as an icon's, may start with a digit.
    bool has_number = at > digits && (at == end || *at == ',' || *at == '}' || is_space(*at));
    const char *close = has_number ? find_closing_brace(open, end) : nullptr;
    if (!close) {
        if (has_number) note_problem(call, "does not close", open, (size_t)(at - open));
        put_bytes(call, open, 1);
        return open + 1;
    }
    const char *after = close + 1;
    const char *value = number < call->count ? call->values[number] : nullptr;
    const char *kind = skip_spaces(at, close);
    bool is_number = is_number_kind(kind, close), is_readable = is_number || kind == close;
    if (!is_readable || !value) {
        size_t size = (size_t)(after - open);
        note_problem(call, is_readable ? "has no value" : "is not a placeholder cog reads", open, size);
        put_bytes(call, open, size);
        return after;
    }
    if (is_marker) put_bytes(call, "{", 1);
    if (!is_number || !put_number(call, value)) {
        if (is_number) note_problem(call, "has a value that is not a number", open, (size_t)(after - open));
        put_bytes(call, value, strlen(value));
    }
    if (is_marker) put_bytes(call, "}", 1);
    call->has_filled = true;
    return after;
}

// Puts the text from at to end, its placeholders filled.
static void put_text(format_call *call, const char *at, const char *end) {
    while (at < end) {
        const char *open = memchr(at, '{', (size_t)(end - at));
        put_bytes(call, at, (size_t)((open ? open : end) - at));
        if (!open) return;
        at = put_placeholder(call, open, end, is_marker_brace(at, open));
    }
}

const char *localization_format(const char *text, const char *const *values, uint32_t count) {
    if (!text) {
        core_api->fail_at_call("localization_api->format", "text is NULL");
        return "";
    }
    const char *end = text + strlen(text);
    format_call call = {.values = values, .count = values ? count : 0, .size = 1};
    put_text(&call, text, end);
    if (call.problem && localization_remember_wrong_text(text))
        core_api->fail_later("\"%s\": %.*s %s", text, (int)call.wrong_size, call.wrong, call.problem);
    if (!call.has_filled) return text;
    char *string = core_api->arena_alloc(core_api->get_thread_arena(), call.size, 1);
    call.out = string;
    put_text(&call, text, end);
    *call.out = '\0';
    return string;
}
