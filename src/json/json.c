// cog's reader of JSON, RFC 8259's and no more, in UTF-8: a file is walked once, in place, and nothing of it is kept
// (architecture.md, JSON).

#include "json/json.h"

#include <inttypes.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

// ---- problems

uint32_t cog_json_get_line(const cog_json *in) {
    uint32_t line = 1;
    for (const char *at = in->file; at < in->latest; at++) line += *at == '\n';
    return line;
}

void cog_json_fail(cog_json *in, const char *fmt, ...) {
    if (in->problem[0]) return;
    int prefix_size = snprintf(in->problem, sizeof in->problem, "line %" PRIu32 ": ", cog_json_get_line(in));
    va_list args;
    va_start(args, fmt);
    vsnprintf(in->problem + prefix_size, sizeof in->problem - (size_t)prefix_size, fmt, args);
    va_end(args);
    // Inside nothing and with nothing due, every loop ends.
    in->depth = 0;
    in->is_value_due = false;
}

// Fails at a place in the file; false, for the caller to return.
static bool fail_at(cog_json *in, const char *at, const char *problem) {
    if (!in->problem[0]) in->latest = at;
    cog_json_fail(in, "%s", problem);
    return false;
}

// ---- what a file is made of

static inline void skip_spaces(cog_json *in) {
    const char *at = in->at, *end = in->file_end;
    while (at < end) {
        uint64_t eight;
        if (end - at >= 8 && (memcpy(&eight, at, 8), eight == 0x2020202020202020u)) { // an indented line's
            at += 8;
            continue;
        }
        if (*at != ' ' && *at != '\n' && *at != '\r' && *at != '\t') break;
        at++;
    }
    in->at = at;
}

// Takes c where it is next.
static inline bool take(cog_json *in, char c) {
    if (in->at == in->file_end || *in->at != c) return false;
    in->at++;
    return true;
}

static bool take_word(cog_json *in, const char *word) {
    size_t size = strlen(word);
    if ((size_t)(in->file_end - in->at) < size || memcmp(in->at, word, size) != 0) return false;
    in->at += size;
    return true;
}

static inline bool is_digit(const char *at, const char *end) {
    return at < end && *at >= '0' && *at <= '9';
}

size_t cog_json_get_character_size(const char *at, const char *end) {
    unsigned char first = (unsigned char)*at;
    size_t size = first >= 0xf0 ? 4 : first >= 0xe0 ? 3 : 2;
    if (first < 0xc0 || first >= 0xf8 || (size_t)(end - at) < size) return 0;
    uint32_t code = first & (0x7fu >> size);
    for (size_t i = 1; i < size; i++) {
        if ((at[i] & 0xc0) != 0x80) return 0;
        code = code << 6 | (at[i] & 0x3f);
    }
    static const uint32_t least_codes[] = {0x80, 0x800, 0x10000}; // by size, from 2
    bool is_surrogate = code >= 0xd800 && code < 0xe000;
    return code < least_codes[size - 2] || is_surrogate || code > 0x10ffff ? 0 : size;
}

// Reads the four hexadecimal digits at at; false where they are not all there.
static bool read_unit(const char *at, const char *end, uint32_t *unit) {
    if (end - at < 4) return false;
    *unit = 0;
    for (int i = 0; i < 4; i++) {
        char letter = (char)(at[i] | 0x20);
        bool is_letter = letter >= 'a' && letter <= 'f';
        if (!is_letter && !is_digit(at + i, end)) return false;
        *unit = *unit << 4 | (uint32_t)(is_letter ? letter - 'a' + 10 : at[i] - '0');
    }
    return true;
}

// Moves at past the bytes a string may hold as they are, eight at once, to the first that may be none: a quote, a
// backslash, a control character or one past ASCII, or to the last few.
static inline const char *skip_plain_bytes(const char *at, const char *end) {
    constexpr uint64_t ones = 0x0101010101010101u;
    for (uint64_t eight; end - at >= 8; at += 8) {
        memcpy(&eight, at, 8);
        uint64_t quotes = eight ^ ones * '"', backslashes = eight ^ ones * '\\';
        // The top bit of each byte that stops it. A byte above one may be marked wrongly, by its borrow: the lowest is
        // right.
        uint64_t stops = ((quotes - ones) | (backslashes - ones) | (eight - ones * ' ') | eight) & ones * 0x80;
        if (stops) return at + __builtin_ctzll(stops) / 8;
    }
    return at;
}

// Takes a string, checked and as it stands, its escapes checked too.
static bool take_string(cog_json *in, const char *expected, cog_json_string *string) {
    const char *end = in->file_end;
    if (!take(in, '"')) return fail_at(in, in->at, expected);
    const char *start = in->at, *at = start;
    for (;;) {
        at = skip_plain_bytes(at, end);
        if (at == end) return fail_at(in, start, "a string does not end");
        unsigned char c = (unsigned char)*at;
        if (c == '"') break;
        if (c < ' ') return fail_at(in, at, "a string holds a control character");
        if (c >= 0x80) {
            size_t size = cog_json_get_character_size(at, end);
            if (!size) return fail_at(in, at, "a string is not UTF-8");
            at += size;
        } else if (c == '\\') {
            uint32_t unit;
            bool is_unit = end - at > 1 && at[1] == 'u';
            if (is_unit ? !read_unit(at + 2, end, &unit) : end - at < 2 || !at[1] || !strchr("\"\\/bfnrt", at[1]))
                return fail_at(in, at, "wrong escape in a string");
            at += is_unit ? 6 : 2;
        } else {
            at++;
        }
    }
    *string = (cog_json_string){start, (size_t)(at - start)};
    in->at = at + 1;
    return true;
}

double cog_json_scale(double digits, int64_t exponent) {
    static const double powers[] = {1e0,  1e1,  1e2,  1e3,  1e4,  1e5,  1e6,  1e7,  1e8,  1e9,  1e10, 1e11,
                                    1e12, 1e13, 1e14, 1e15, 1e16, 1e17, 1e18, 1e19, 1e20, 1e21, 1e22}; // each exact
    for (; exponent > 22 && digits > 0 && digits < INFINITY; exponent -= 22) digits *= 1e22;
    for (; exponent < -22 && digits > 0; exponent += 22) digits /= 1e22;
    if (!(digits > 0 && digits < INFINITY)) return digits;
    return exponent < 0 ? digits / powers[-exponent] : digits * powers[exponent];
}

// Takes a number, as a double a few of its last bits off at worst; false where there is none.
static bool take_number(cog_json *in, double *number) {
    constexpr int most_digits = 19; // that 64 bits always hold
    const char *end = in->file_end;
    bool is_negative = take(in, '-');
    const char *at = in->at;
    if (!is_digit(at, end)) return false;
    uint64_t digits = 0;
    int digit_count = 0;
    int64_t exponent = 0;
    if (*at == '0') {
        at++;
    } else {
        for (; is_digit(at, end); at++) {
            if (digit_count == most_digits) {
                exponent++;
                continue;
            }
            digits = digits * 10 + (uint64_t)(*at - '0');
            digit_count++;
        }
    }
    if (at < end && *at == '.') {
        if (!is_digit(++at, end)) return false;
        for (; is_digit(at, end); at++) {
            if (digit_count == most_digits) continue;
            digits = digits * 10 + (uint64_t)(*at - '0');
            digit_count += digits != 0;
            exponent--;
        }
    }
    if (at < end && (*at == 'e' || *at == 'E')) {
        at++;
        bool is_below = at < end && *at == '-';
        if (at < end && (*at == '-' || *at == '+')) at++;
        if (!is_digit(at, end)) return false;
        int64_t written = 0;
        for (; is_digit(at, end); at++)
            if (written < INT32_MAX) written = written * 10 + (*at - '0');
        exponent += is_below ? -written : written;
    }
    double value = cog_json_scale((double)digits, exponent);
    *number = is_negative ? -value : value;
    in->at = at;
    return true;
}

// ---- the walk

cog_json cog_json_open(cog_bytes file) {
    const char *start = file.size ? file.ptr : "";
    return (cog_json){.file = start, .file_end = start + file.size, .at = start, .latest = start, .is_value_due = true};
}

bool cog_json_close(cog_json *in) {
    if (in->problem[0]) return false;
    skip_spaces(in);
    if (in->is_value_due || in->depth) return fail_at(in, in->at, "the file is not read to its end");
    return in->at == in->file_end || fail_at(in, in->at, "expected the end of the file");
}

// Begins every read: moves to the value due, and says where it is.
static bool begin_value(cog_json *in) {
    if (in->problem[0]) return false;
    if (!in->is_value_due) return fail_at(in, in->at, "a value is read where none is due");
    in->is_value_due = false;
    skip_spaces(in);
    in->latest = in->at;
    return true;
}

static void begin_container(cog_json *in, bool is_object) {
    if (!begin_value(in)) return;
    if (!take(in, is_object ? '{' : '[')) {
        fail_at(in, in->at, is_object ? "expected an object" : "expected an array");
        return;
    }
    if (in->depth == COG_JSON_MAX_DEPTH) {
        cog_json_fail(in, "more than %d objects and arrays inside one another", COG_JSON_MAX_DEPTH);
        return;
    }
    in->objects = in->objects << 1 | is_object;
    in->depth++;
    in->is_first = true;
}

void cog_json_begin_object(cog_json *in) {
    begin_container(in, true);
}

void cog_json_begin_array(cog_json *in) {
    begin_container(in, false);
}

// Moves to the next field or item, past the comma before it, or takes the end.
static inline bool take_entry(cog_json *in, bool is_object) {
    if (in->problem[0]) return false;
    if (in->is_value_due) return fail_at(in, in->latest, "a value is neither read nor skipped");
    if (!in->depth || (in->objects & 1) != is_object)
        return fail_at(in, in->latest,
                       is_object ? "a field is taken outside an object" : "an item is taken outside an array");
    skip_spaces(in);
    in->latest = in->at;
    if (take(in, is_object ? '}' : ']')) {
        in->objects >>= 1;
        in->depth--;
        in->is_first = false;
        return false;
    }
    if (!in->is_first) {
        if (!take(in, ',')) return fail_at(in, in->at, is_object ? "expected , or }" : "expected , or ]");
        skip_spaces(in);
        in->latest = in->at;
    }
    in->is_first = false;
    in->is_value_due = true;
    return true;
}

bool cog_json_take_field(cog_json *in, cog_json_string *name) {
    *name = (cog_json_string){"", 0};
    if (!take_entry(in, true) || !take_string(in, "expected a field's name", name)) return false;
    skip_spaces(in);
    return take(in, ':') || fail_at(in, in->at, "expected :");
}

bool cog_json_take_item(cog_json *in) {
    return take_entry(in, false);
}

cog_json_type cog_json_get_type(cog_json *in) {
    if (!in->is_value_due) return COG_JSON_NONE;
    skip_spaces(in);
    if (in->at == in->file_end) return COG_JSON_NONE;
    switch (*in->at) {
    case '{': return COG_JSON_OBJECT;
    case '[': return COG_JSON_ARRAY;
    case '"': return COG_JSON_STRING;
    case 't':
    case 'f': return COG_JSON_BOOL;
    case 'n': return COG_JSON_NULL;
    default: return *in->at == '-' || is_digit(in->at, in->file_end) ? COG_JSON_NUMBER : COG_JSON_NONE;
    }
}

void cog_json_skip(cog_json *in) {
    uint32_t depth = in->depth;
    double number;
    cog_json_string name;
    // With no call of itself, so that a deep file takes no stack.
    do {
        switch (cog_json_get_type(in)) {
        case COG_JSON_OBJECT: cog_json_begin_object(in); break;
        case COG_JSON_ARRAY: cog_json_begin_array(in); break;
        case COG_JSON_STRING: cog_json_read_string(in); break;
        case COG_JSON_BOOL: cog_json_read_bool(in); break;
        case COG_JSON_NULL: cog_json_read_null(in); break;
        case COG_JSON_NUMBER:
        case COG_JSON_NONE:
            if (begin_value(in) && !take_number(in, &number)) fail_at(in, in->latest, "expected a value");
        }
        while (in->depth > depth && !(in->objects & 1 ? cog_json_take_field(in, &name) : cog_json_take_item(in))) {}
    } while (in->depth > depth);
}

// ---- values

void cog_json_read_null(cog_json *in) {
    if (begin_value(in) && !take_word(in, "null")) fail_at(in, in->at, "expected null");
}

bool cog_json_read_bool(cog_json *in) {
    if (!begin_value(in)) return false;
    if (take_word(in, "true")) return true;
    return !take_word(in, "false") && fail_at(in, in->at, "expected true or false");
}

float cog_json_read_float(cog_json *in) {
    double number = 0;
    if (!begin_value(in)) return 0;
    if (!take_number(in, &number)) return fail_at(in, in->latest, "expected a number");
    float value = (float)number;
    return isfinite(value) ? value : fail_at(in, in->latest, "a number is past a float's range");
}

// Reads a whole number of at most most, or below 0 of at least -least, as its distance from 0.
static uint64_t read_whole_number(cog_json *in, uint64_t least, uint64_t most, const char *expected, bool *is_negative) {
    *is_negative = false;
    if (!begin_value(in)) return 0;
    const char *end = in->file_end;
    *is_negative = take(in, '-');
    const char *at = in->at;
    uint64_t limit = *is_negative ? least : most, value = 0;
    bool is_whole = is_digit(at, end);
    if (is_whole && *at == '0') {
        at++;
    } else {
        for (; is_whole && is_digit(at, end); at++) {
            uint64_t digit = (uint64_t)(*at - '0');
            is_whole = digit <= limit && value <= (limit - digit) / 10;
            value = value * 10 + digit;
        }
    }
    if (!is_whole || (at < end && (*at == '.' || *at == 'e' || *at == 'E'))) return fail_at(in, in->latest, expected);
    in->at = at;
    return value;
}

int64_t cog_json_read_int64(cog_json *in) {
    bool is_negative;
    uint64_t value = read_whole_number(in, (uint64_t)INT64_MAX + 1, INT64_MAX,
                                       "expected a whole number from -9223372036854775808 to 9223372036854775807",
                                       &is_negative);
    return (int64_t)(is_negative ? 0 - value : value);
}

uint64_t cog_json_read_uint64(cog_json *in) {
    bool is_negative;
    return read_whole_number(in, 0, UINT64_MAX, "expected a whole number from 0 to 18446744073709551615", &is_negative);
}

cog_json_string cog_json_read_string(cog_json *in) {
    cog_json_string string = {"", 0};
    if (begin_value(in)) take_string(in, "expected a string", &string);
    return string;
}

// ---- strings

// Takes the next character of a string already checked, its escape read, and gives its bytes in UTF-8 and how many they
// are: one of a longer character's, as they stand, or 0 for a \u0000 or half a surrogate pair.
static size_t take_character(const char **at, const char *end, char bytes[4]) {
    static const char names[] = "bfnrt", controls[] = "\b\f\n\r\t";
    bytes[0] = *(*at)++;
    if (bytes[0] != '\\') return 1;
    bytes[0] = *(*at)++;
    const char *name = strchr(names, bytes[0]);
    if (name) bytes[0] = controls[name - names];
    if (name || bytes[0] != 'u') return 1;
    uint32_t code, low;
    read_unit(*at, end, &code);
    *at += 4;
    bool is_high = code >= 0xd800 && code < 0xdc00;
    if (is_high && end - *at >= 6 && (*at)[0] == '\\' && (*at)[1] == 'u' && read_unit(*at + 2, end, &low) &&
        low >= 0xdc00 && low < 0xe000) {
        *at += 6;
        code = 0x10000 + ((code - 0xd800) << 10) + (low - 0xdc00);
    }
    if (!code || (code >= 0xd800 && code < 0xe000)) return 0;
    if (code < 0x80) {
        bytes[0] = (char)code;
        return 1;
    }
    size_t size = code < 0x800 ? 2 : code < 0x10000 ? 3 : 4;
    for (size_t i = size - 1; i > 0; i--, code >>= 6) bytes[i] = (char)(0x80 | (code & 0x3f));
    bytes[0] = (char)(0xf00u >> size | code);
    return size;
}

bool cog_json_is_equal(cog_json_string string, const char *text) {
    const char *at = string.ptr, *end = at + string.size;
    char bytes[4];
    while (at < end) {
        if (*at != '\\') { // as most are, and a name is compared with many
            if (*at++ != *text++) return false;
            continue;
        }
        size_t size = take_character(&at, end, bytes);
        if (!size || strncmp(text, bytes, size) != 0) return false;
        text += size;
    }
    return !*text;
}

size_t cog_json_copy_string(cog_json *in, cog_json_string string, char *copy, size_t size) {
    size_t used = 0;
    const char *problem = size ? nullptr : "a string is too long";
    if (in->problem[0]) string.size = 0;
    for (const char *at = string.ptr, *end = at + string.size; at < end && !problem;) {
        char bytes[4];
        size_t count = take_character(&at, end, bytes);
        if (!count) problem = "a string holds \\u0000 or half a surrogate pair";
        else if (size - used <= count) problem = "a string is too long";
        else memcpy(copy + used, bytes, count);
        used += count;
    }
    if (problem) {
        fail_at(in, string.ptr, problem);
        used = 0;
    }
    if (size) copy[used] = 0;
    return used;
}
