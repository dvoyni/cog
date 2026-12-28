// cog's writer of JSON: one value after another, into a buffer that grows (architecture.md, JSON).

#include "core/api.h"
#include "json/json.h"

#include <inttypes.h>
#include <locale.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

// ---- what a text is made of

static void add_bytes(cog_json_writer *out, const char *bytes, size_t size) {
    if (out->capacity - out->size <= size) {
        out->capacity = out->capacity * 2 + size + 1;
        out->ptr = core_api->realloc(out->ptr, out->capacity);
    }
    if (size) memcpy(out->ptr + out->size, bytes, size);
    out->size += size;
    out->ptr[out->size] = 0;
}

static void add_text(cog_json_writer *out, const char *text) {
    add_bytes(out, text, strlen(text));
}

static void add_string(cog_json_writer *out, const char *text) {
    const char *at = text, *end = text + strlen(text);
    add_text(out, "\"");
    while (at < end) {
        const char *plain = at; // characters written as they are
        size_t size;
        while (at < end) {
            size = (unsigned char)*at < 0x80 ? 1 : cog_json_get_character_size(at, end);
            if (!size || (unsigned char)*at < ' ' || *at == '"' || *at == '\\') break;
            at += size;
        }
        add_bytes(out, plain, (size_t)(at - plain));
        if (at == end) break;
        static const char escaped[] = "\"\\\n\t", letters[] = "\"\\nt"; // those with an escape of a letter
        const char *found = strchr(escaped, *at);
        char escape[8];
        if (found) snprintf(escape, sizeof escape, "\\%c", letters[found - escaped]);
        else snprintf(escape, sizeof escape, "\\u%04x", size ? (unsigned)*at : 0xfffdu);
        add_text(out, escape);
        at++;
    }
    add_text(out, "\"");
}

// The comma after the value before, where there is one.
static void add_comma(cog_json_writer *out) {
    char last = out->size ? out->ptr[out->size - 1] : '[';
    if (last != '[' && last != '{') add_text(out, ",");
}

static bool is_in_object(const cog_json_writer *out) {
    return out->depth && out->objects & 1;
}

// Begins every value: its comma and its name; false where it does not fit, said for call.
static bool begin_value(cog_json_writer *out, const char *call, const char *name) {
    if (!out->depth && out->size) {
        core_api->fail_at_call(call, "the outermost value is written already, and a text holds one");
        return false;
    }
    if (name && !is_in_object(out)) {
        core_api->fail_at_call(call, "\"%s\" is written outside an object, where values have no names", name);
        return false;
    }
    if (!name && is_in_object(out)) {
        core_api->fail_at_call(call, "name is NULL in an object");
        return false;
    }
    add_comma(out);
    if (name) {
        add_string(out, name);
        add_text(out, ":");
    }
    return true;
}

// ---- objects and arrays

static void begin_container(cog_json_writer *out, const char *call, const char *name, bool is_object) {
    if (out->depth == COG_JSON_MAX_DEPTH) {
        core_api->fail_at_call(call, "%d objects and arrays are inside one another already", COG_JSON_MAX_DEPTH);
        return;
    }
    if (!begin_value(out, call, name)) return;
    add_text(out, is_object ? "{" : "[");
    out->objects = out->objects << 1 | is_object;
    out->depth++;
}

static void end_container(cog_json_writer *out, const char *call, bool is_object) {
    if (!out->depth || is_in_object(out) != is_object) {
        core_api->fail_at_call(call, "the innermost that is open is no %s", is_object ? "object" : "array");
        return;
    }
    add_text(out, is_object ? "}" : "]");
    out->objects >>= 1;
    out->depth--;
}

void cog_json_writer_begin_object(cog_json_writer *out, const char *name) {
    begin_container(out, "cog_json_writer_begin_object", name, true);
}

void cog_json_writer_end_object(cog_json_writer *out) {
    end_container(out, "cog_json_writer_end_object", true);
}

void cog_json_writer_begin_array(cog_json_writer *out, const char *name) {
    begin_container(out, "cog_json_writer_begin_array", name, false);
}

void cog_json_writer_end_array(cog_json_writer *out) {
    end_container(out, "cog_json_writer_end_array", false);
}

// ---- values

// A number's most characters, "-2.2250738585072014e-308", and a decimal point of several bytes, terminated.
constexpr size_t number_size = 40;

// Formats a number with that many digits at most, its decimal point a point, which a game that calls setlocale may have
// made a comma, or a character of more bytes.
static void format_number(char digits[number_size], double value, int precision) {
    snprintf(digits, number_size, "%.*g", precision, value);
    const char *local_point = localeconv()->decimal_point;
    char *point = strstr(digits, local_point);
    if (!point) return;
    const char *fraction = point + strlen(local_point);
    *point = '.';
    memmove(point + 1, fraction, strlen(fraction) + 1);
}

void cog_json_write_null(cog_json_writer *out, const char *name) {
    if (begin_value(out, "cog_json_write_null", name)) add_text(out, "null");
}

void cog_json_write_bool(cog_json_writer *out, const char *name, bool value) {
    if (begin_value(out, "cog_json_write_bool", name)) add_text(out, value ? "true" : "false");
}

void cog_json_write_float(cog_json_writer *out, const char *name, float value) {
    char digits[number_size] = "null";
    // Very many are whole and of at most 6 digits, which need no search for their precision; -0 is not an integer's.
    bool is_whole = fabsf(value) < 1e6f && value == (float)(int32_t)value && (value != 0 || !signbit(value));
    if (is_whole) snprintf(digits, sizeof digits, "%" PRId32, (int32_t)value);
    for (int precision = 6; !is_whole && isfinite(value) && precision <= 9; precision++) {
        format_number(digits, (double)value, precision);
        cog_json in = cog_json_open((cog_bytes){digits, strlen(digits)});
        if (cog_json_read_float(&in) == value) break;
    }
    if (begin_value(out, "cog_json_write_float", name)) add_text(out, digits);
}

void cog_json_write_double(cog_json_writer *out, const char *name, double value) {
    char digits[number_size] = "null";
    for (int precision = 15; isfinite(value) && precision <= 17; precision++) {
        format_number(digits, value, precision);
        cog_json in = cog_json_open((cog_bytes){digits, strlen(digits)});
        if (cog_json_read_double(&in) == value) break;
    }
    if (begin_value(out, "cog_json_write_double", name)) add_text(out, digits);
}

void cog_json_write_int64(cog_json_writer *out, const char *name, int64_t value) {
    char digits[number_size];
    snprintf(digits, sizeof digits, "%" PRId64, value);
    if (begin_value(out, "cog_json_write_int64", name)) add_text(out, digits);
}

void cog_json_write_uint64(cog_json_writer *out, const char *name, uint64_t value) {
    char digits[number_size];
    snprintf(digits, sizeof digits, "%" PRIu64, value);
    if (begin_value(out, "cog_json_write_uint64", name)) add_text(out, digits);
}

void cog_json_write_string(cog_json_writer *out, const char *name, const char *value) {
    if (!begin_value(out, "cog_json_write_string", name)) return;
    if (value) add_string(out, value);
    else add_text(out, "null");
}

void cog_json_write_json(cog_json_writer *out, const char *name, cog_bytes json) {
    if (begin_value(out, "cog_json_write_json", name)) add_bytes(out, json.ptr, json.size);
}

void cog_json_write_fields(cog_json_writer *out, cog_bytes fields) {
    COG_ASSERT(is_in_object(out));
    add_comma(out);
    add_bytes(out, fields.ptr, fields.size);
}
