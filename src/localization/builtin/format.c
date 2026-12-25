// Values put in a text at its placeholders, by their number (architecture.md, Localization, Values).
//
// The text is written twice: first only measured, then into the string, taken whole from the thread arena. Both walk it
// alike, so what the first counts is what the second writes.

#include "core/api.h"
#include "localization/builtin/localization.h"

#include <string.h>

// The plurals inside each other's wordings that are read, so that no text, however deep, runs out of stack.
constexpr uint32_t most_plurals_deep = 8;

// One call on its way through a text.
typedef struct format_call {
    const char *const *values;
    uint32_t count;
    char *out;       // where the next byte goes; NULL while measuring
    size_t size;     // measured so far, the closing NUL counted
    bool has_filled; // whether a value was put in
    uint32_t depth;  // of the plurals it is in
    const char *language;                          // the chosen one, for it all; NULL until a number or a plural
    const localization_number_style *number_style; // the language's; NULL until the first number
    const char *plural_rule;                       // the language's; NULL until the first plural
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

// Where a placeholder's text goes on after `, ` and the kind's name, or NULL where that is not what is at `at`, after
// the value's number.
static const char *skip_kind(const char *at, const char *close, const char *name) {
    if (*at != ',') return nullptr;
    at = skip_spaces(at + 1, close);
    size_t size = strlen(name);
    return strncmp(at, name, size) == 0 ? skip_spaces(at + size, close) : nullptr;
}

static const char *get_language(format_call *call) {
    if (!call->language) call->language = localization_get_lasting_language();
    return call->language;
}

// Puts value as the chosen language writes a number, or gives false, with nothing put, where it is none.
static bool put_number(format_call *call, const char *value) {
    if (!call->number_style)
        call->number_style = localization_find_number_style(get_language(call));
    size_t size = localization_write_number(call->number_style, value, call->out);
    count_bytes(call, size);
    return size > 0;
}

typedef struct whole_number {
    bool is_negative;
    const char *digits; // with no zeros before the first other digit, so none for 0
    size_t count;
} whole_number;

// Reads the text from at to end, an optional `-` and digits, or gives false where it is no whole number.
static bool read_whole_number(const char *at, const char *end, whole_number *number) {
    bool has_minus = at < end && *at == '-';
    const char *first = at + has_minus, *digits = first;
    while (digits < end && *digits == '0') digits++;
    for (at = digits; at < end && is_digit(*at);) at++;
    *number = (whole_number){has_minus && at > digits, digits, (size_t)(at - digits)};
    return at == end && at > first;
}

static bool is_same_number(const whole_number *a, const whole_number *b) {
    return a->is_negative == b->is_negative && a->count == b->count && memcmp(a->digits, b->digits, a->count) == 0;
}

// Reads the plural form named from name to end, or gives false where there is none of that name.
static bool read_plural_form(const char *name, const char *end, localization_plural_form *form) {
    static const char names[][6] = {"zero", "one", "two", "few", "many", "other"};
    size_t size = (size_t)(end - name);
    for (int i = LOCALIZATION_PLURAL_ZERO; i <= LOCALIZATION_PLURAL_OTHER; i++) {
        if (strlen(names[i]) != size || memcmp(name, names[i], size) != 0) continue;
        *form = (localization_plural_form)i;
        return true;
    }
    return false;
}

typedef struct wording {
    const char *start, *end; // inside its braces
} wording;

// How well a wording suits a value, the best last.
typedef enum wording_rank { WORDING_NONE, WORDING_ANY, WORDING_OTHER, WORDING_FORM, WORDING_EXACT } wording_rank;

// Finds value's wording among those from at to close, each a plural form or `=` and a whole number, then a text in
// braces, or gives false where they are not that or there are none. A NULL value is no number. The later is taken of
// two wordings that suit alike.
static bool find_wording(format_call *call, const char *at, const char *close, const char *value, wording *found) {
    whole_number number, exact;
    bool is_whole = value && read_whole_number(value, value + strlen(value), &number);
    localization_plural_form chosen = LOCALIZATION_PLURAL_OTHER, form;
    if (is_whole) {
        if (!call->plural_rule) call->plural_rule = localization_find_plural_rule(get_language(call));
        chosen = localization_choose_plural_form(call->plural_rule, number.digits, number.count);
    }
    wording_rank best = WORDING_NONE;
    for (at = skip_spaces(at, close); at < close; at = skip_spaces(at + 1, close)) {
        const char *name = at;
        while (at < close && *at != '{' && !is_space(*at)) at++;
        const char *name_end = at;
        at = skip_spaces(at, close);
        if (at == close || *at != '{') return false;
        wording_rank rank = WORDING_ANY;
        if (*name == '=') {
            if (!read_whole_number(name + 1, name_end, &exact)) return false;
            if (is_whole && is_same_number(&number, &exact)) rank = WORDING_EXACT;
        } else {
            if (!read_plural_form(name, name_end, &form)) return false;
            if (form == LOCALIZATION_PLURAL_OTHER) rank = WORDING_OTHER;
            if (form == chosen) rank = WORDING_FORM;
        }
        const char *start = at + 1;
        at = find_closing_brace(at, close); // there is one, since close closes a brace before it
        if (rank < best) continue;
        best = rank;
        *found = (wording){start, at};
    }
    return best != WORDING_NONE;
}

static void put_text(format_call *call, const char *at, const char *end);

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
    bool is_number = skip_kind(kind, close, "number") == close;
    const char *plural = skip_kind(kind, close, "plural");
    wording chosen;
    bool is_plural = plural && *plural == ',' && find_wording(call, plural + 1, close, value, &chosen);
    const char *problem = nullptr;
    if (!value) problem = "has no value";
    if (is_plural && call->depth == most_plurals_deep) problem = "is in too many plurals";
    if (kind != close && !is_number && !is_plural) problem = "is not a placeholder cog reads";
    if (problem) {
        size_t size = (size_t)(after - open);
        note_problem(call, problem, open, size);
        put_bytes(call, open, size);
        return after;
    }
    if (is_marker) put_bytes(call, "{", 1);
    if (is_plural) {
        call->depth++;
        put_text(call, chosen.start, chosen.end);
        call->depth--;
    } else if (!is_number || !put_number(call, value)) {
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
