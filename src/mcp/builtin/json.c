// JSON, RFC 8259's: checked once, then read in place, and written one value after another (mcp.h).

#include "mcp/builtin/mcp.h"

#include <locale.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// How many lists and objects may be inside one another, since each takes some of the stack.
constexpr int most_depth = 64;

// The bytes the character at at takes, or 0 where it is not UTF-8 before end.
static size_t get_character_size(const char *at, const char *end) {
    unsigned char first = (unsigned char)*at;
    if (first < 0x80) return 1;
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

// ---- reading

typedef struct reader {
    const char *at, *end;
    bool is_too_deep;
} reader;

static void skip_spaces(reader *in) {
    while (in->at < in->end && (*in->at == ' ' || *in->at == '\t' || *in->at == '\n' || *in->at == '\r')) in->at++;
}

// Takes c where it is next.
static bool take(reader *in, char c) {
    if (in->at == in->end || *in->at != c) return false;
    in->at++;
    return true;
}

static bool take_word(reader *in, const char *word) {
    size_t size = strlen(word);
    if ((size_t)(in->end - in->at) < size || memcmp(in->at, word, size) != 0) return false;
    in->at += size;
    return true;
}

static bool take_digits(reader *in) {
    const char *first = in->at;
    while (in->at < in->end && *in->at >= '0' && *in->at <= '9') in->at++;
    return in->at > first;
}

static bool take_number(reader *in) {
    take(in, '-');
    if (!take(in, '0') && !take_digits(in)) return false;
    if (take(in, '.') && !take_digits(in)) return false;
    if (!take(in, 'e') && !take(in, 'E')) return true;
    if (!take(in, '+')) take(in, '-');
    return take_digits(in);
}

// Reads the four hexadecimal digits at at; false where they are not all there.
static bool read_unit(const char *at, const char *end, uint32_t *unit) {
    if (end - at < 4) return false;
    *unit = 0;
    for (int i = 0; i < 4; i++) {
        char c = at[i], letter = (char)(c | 0x20);
        bool is_letter = letter >= 'a' && letter <= 'f';
        if (!is_letter && !(c >= '0' && c <= '9')) return false;
        *unit = *unit << 4 | (uint32_t)(is_letter ? letter - 'a' + 10 : c - '0');
    }
    return true;
}

static bool take_escape(reader *in) {
    uint32_t unit;
    if (take(in, 'u')) {
        if (!read_unit(in->at, in->end, &unit)) return false;
        in->at += 4;
        return true;
    }
    if (in->at == in->end || !*in->at || !strchr("\"\\/bfnrt", *in->at)) return false;
    in->at++;
    return true;
}

static bool take_string(reader *in) {
    if (!take(in, '"')) return false;
    while (in->at < in->end) {
        if (take(in, '"')) return true;
        size_t size = get_character_size(in->at, in->end);
        if (!size || (size == 1 && *in->at < ' ')) return false;
        bool is_escape = *in->at == '\\';
        in->at += size;
        if (is_escape && !take_escape(in)) return false;
    }
    return false;
}

static bool take_value(reader *in, int depth) {
    if (in->at == in->end) return false;
    bool is_object = *in->at == '{';
    if (*in->at == '"') return take_string(in);
    if (!is_object && *in->at != '[')
        return take_word(in, "true") || take_word(in, "false") || take_word(in, "null") || take_number(in);
    if (depth == most_depth) {
        in->is_too_deep = true;
        return false;
    }
    char close = is_object ? '}' : ']';
    in->at++;
    skip_spaces(in);
    if (take(in, close)) return true;
    do {
        skip_spaces(in);
        if (is_object) {
            if (!take_string(in)) return false;
            skip_spaces(in);
            if (!take(in, ':')) return false;
            skip_spaces(in);
        }
        if (!take_value(in, depth + 1)) return false;
        skip_spaces(in);
    } while (take(in, ','));
    return take(in, close);
}

// Takes the next value of text already checked, or none where a list or an object ends.
static cog_mcp_text take_checked_value(reader *in) {
    const char *first = in->at;
    if (!take_value(in, 0)) return (cog_mcp_text){};
    return (cog_mcp_text){first, (size_t)(in->at - first)};
}

const char *cog_mcp_json_read(cog_mcp_text text, cog_mcp_text *value) {
    *value = (cog_mcp_text){};
    reader in = {text.ptr, text.ptr + text.size};
    skip_spaces(&in);
    cog_mcp_text read = take_checked_value(&in);
    if (in.is_too_deep) return "the JSON is nested deeper than 64 lists and objects";
    skip_spaces(&in);
    if (!read.ptr || in.at < in.end) return "the text is not JSON";
    *value = read;
    return nullptr;
}

cog_mcp_json_type cog_mcp_json_get_type(cog_mcp_text value) {
    if (!value.ptr) return COG_MCP_JSON_NONE;
    switch (*value.ptr) {
    case 'n': return COG_MCP_JSON_NULL;
    case 't':
    case 'f': return COG_MCP_JSON_BOOL;
    case '"': return COG_MCP_JSON_STRING;
    case '[': return COG_MCP_JSON_LIST;
    case '{': return COG_MCP_JSON_OBJECT;
    default: return COG_MCP_JSON_NUMBER;
    }
}

bool cog_mcp_json_take_next(cog_mcp_text *rest, cog_mcp_text *name, cog_mcp_text *value) {
    reader in = {rest->ptr + 1, rest->ptr + rest->size}; // past what opens it, or the comma
    *name = (cog_mcp_text){};
    skip_spaces(&in);
    *value = take_checked_value(&in);
    skip_spaces(&in);
    if (take(&in, ':')) {
        *name = *value;
        skip_spaces(&in);
        *value = take_checked_value(&in);
        skip_spaces(&in);
    }
    *rest = (cog_mcp_text){in.at, (size_t)(in.end - in.at)};
    return value->ptr;
}

cog_mcp_text cog_mcp_json_get_field(cog_mcp_text object, const char *name) {
    if (cog_mcp_json_get_type(object) != COG_MCP_JSON_OBJECT) return (cog_mcp_text){};
    cog_mcp_text key, value;
    while (cog_mcp_json_take_next(&object, &key, &value)) {
        char copy[64];
        if (cog_mcp_json_copy_string(key, copy, sizeof copy) && strcmp(copy, name) == 0) return value;
    }
    return (cog_mcp_text){};
}

// What strtod and printf write between a number's whole part and its fraction, which a game that calls setlocale may
// have made a comma, or a character of more bytes.
static const char *get_decimal_point(void) {
    return localeconv()->decimal_point;
}

bool cog_mcp_json_read_number(cog_mcp_text value, char *copy, double *number) {
    memcpy(copy, value.ptr, value.size);
    copy[value.size] = 0;
    char *point = strchr(copy, '.');
    size_t point_size = strlen(get_decimal_point());
    if (point && point_size < cog_mcp_number_room) {
        memmove(point + point_size, point + 1, strlen(point));
        memcpy(point, get_decimal_point(), point_size);
    }
    *number = strtod(copy, nullptr);
    return isfinite(*number);
}

// Reads the escape after the backslash at at, a character, and moves past it.
static uint32_t read_escape(const char **at, const char *end) {
    static const char letters[] = "bfnrt", controls[] = "\b\f\n\r\t";
    char kind = *(*at)++;
    const char *letter = strchr(letters, kind);
    if (letter) return (uint32_t)controls[letter - letters];
    if (kind != 'u') return (uint32_t)kind;
    uint32_t code, low;
    read_unit(*at, end, &code);
    *at += 4;
    if (code < 0xd800 || code >= 0xe000) return code;
    // Two units, one after the other, make a character past U+FFFF; either alone makes none.
    if (code >= 0xdc00 || (*at)[0] != '\\' || (*at)[1] != 'u' || !read_unit(*at + 2, end, &low) || low < 0xdc00 ||
        low >= 0xe000)
        return 0xfffd;
    *at += 6;
    return 0x10000 + ((code - 0xd800) << 10) + (low - 0xdc00);
}

// Writes a character as UTF-8 and returns its size.
static size_t write_character(uint32_t code, char *bytes) {
    if (code < 0x80) {
        bytes[0] = (char)code;
        return 1;
    }
    size_t size = code < 0x800 ? 2 : code < 0x10000 ? 3 : 4;
    for (size_t i = size - 1; i > 0; i--, code >>= 6) bytes[i] = (char)(0x80 | (code & 0x3f));
    bytes[0] = (char)(0xf00u >> size | code);
    return size;
}

bool cog_mcp_json_copy_string(cog_mcp_text value, char *copy, size_t size) {
    size_t used = 0;
    copy[0] = 0;
    if (cog_mcp_json_get_type(value) != COG_MCP_JSON_STRING) return false;
    for (const char *at = value.ptr + 1, *end = value.ptr + value.size - 1; at < end;) {
        char bytes[4] = {*at++};
        size_t count = 1;
        if (bytes[0] == '\\') count = write_character(read_escape(&at, end), bytes);
        if (!bytes[0] || size - used <= count) {
            copy[0] = 0;
            return false;
        }
        memcpy(copy + used, bytes, count);
        used += count;
        copy[used] = 0;
    }
    return true;
}

// ---- writing

static void add_bytes(cog_mcp_json_writer *writer, const char *bytes, size_t size) {
    if (writer->capacity - writer->size < size) {
        writer->capacity = writer->capacity * 2 + size;
        writer->ptr = core_api->realloc(writer->ptr, writer->capacity);
    }
    memcpy(writer->ptr + writer->size, bytes, size);
    writer->size += size;
}

static void add_string(cog_mcp_json_writer *writer, cog_mcp_text text) {
    add_bytes(writer, "\"", 1);
    const char *at = text.ptr, *end = text.ptr + text.size;
    while (at < end) {
        const char *plain = at; // characters written as they are
        size_t size;
        while (at < end && (size = get_character_size(at, end)) &&
               !(size == 1 && ((unsigned char)*at < ' ' || *at == '"' || *at == '\\')))
            at += size;
        add_bytes(writer, plain, (size_t)(at - plain));
        if (at == end) break;
        char escape[8];
        // U+FFFD for a byte that is not UTF-8
        int escape_size = snprintf(escape, sizeof escape, "\\u%04x", size ? (unsigned)*at : 0xfffdu);
        add_bytes(writer, escape, (size_t)escape_size);
        at++;
    }
    add_bytes(writer, "\"", 1);
}

// Begins a value: the comma after the one before it, and its name.
static void begin_value(cog_mcp_json_writer *writer, const char *name) {
    char last = writer->size ? writer->ptr[writer->size - 1] : '[';
    if (last != '[' && last != '{') add_bytes(writer, ",", 1);
    if (!name) return;
    add_string(writer, (cog_mcp_text){name, strlen(name)});
    add_bytes(writer, ":", 1);
}

void cog_mcp_json_write_value(cog_mcp_json_writer *writer, const char *name, cog_mcp_text value) {
    begin_value(writer, name);
    add_bytes(writer, value.ptr, value.size);
}

void cog_mcp_json_begin_object(cog_mcp_json_writer *writer, const char *name) {
    cog_mcp_json_write_value(writer, name, (cog_mcp_text){"{", 1});
}

void cog_mcp_json_end_object(cog_mcp_json_writer *writer) {
    add_bytes(writer, "}", 1);
}

void cog_mcp_json_begin_list(cog_mcp_json_writer *writer, const char *name) {
    cog_mcp_json_write_value(writer, name, (cog_mcp_text){"[", 1});
}

void cog_mcp_json_end_list(cog_mcp_json_writer *writer) {
    add_bytes(writer, "]", 1);
}

void cog_mcp_json_write_integer(cog_mcp_json_writer *writer, const char *name, int64_t value) {
    char digits[24];
    int size = snprintf(digits, sizeof digits, "%lld", (long long)value);
    cog_mcp_json_write_value(writer, name, (cog_mcp_text){digits, (size_t)size});
}

void cog_mcp_json_write_number(cog_mcp_json_writer *writer, const char *name, double value) {
    char digits[40] = "null";
    // As few digits as give the same number back.
    for (int precision = 15; isfinite(value) && precision <= 17; precision++) {
        snprintf(digits, sizeof digits, "%.*g", precision, value);
        if (strtod(digits, nullptr) == value) break;
    }
    char *point = strstr(digits, get_decimal_point());
    if (point) {
        const char *fraction = point + strlen(get_decimal_point());
        *point = '.';
        memmove(point + 1, fraction, strlen(fraction) + 1);
    }
    cog_mcp_json_write_value(writer, name, (cog_mcp_text){digits, strlen(digits)});
}

void cog_mcp_json_write_bool(cog_mcp_json_writer *writer, const char *name, bool value) {
    cog_mcp_json_write_value(writer, name, value ? (cog_mcp_text){"true", 4} : (cog_mcp_text){"false", 5});
}

void cog_mcp_json_write_text(cog_mcp_json_writer *writer, const char *name, cog_mcp_text value) {
    begin_value(writer, name);
    add_string(writer, value);
}

void cog_mcp_json_write_string(cog_mcp_json_writer *writer, const char *name, const char *value) {
    cog_mcp_json_write_text(writer, name, (cog_mcp_text){value, strlen(value)});
}
