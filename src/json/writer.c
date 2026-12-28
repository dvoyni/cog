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

// ---- a float's digits

// A number's most characters, "-2.2250738585072014e-308", and a decimal point of several bytes, terminated.
constexpr size_t number_size = 40;

static const uint32_t powers[] = {1, 10, 100, 1000, 10000, 100000, 1000000, 10000000, 100000000, 1000000000};

// digits by 10 to the power of exponent, rounded to precision digits.
typedef struct decimal {
    uint32_t digits;
    int32_t exponent, precision;
} decimal;

// A float in fixed point, in words of 32 bits, the lowest first: the smallest float's bit is 149 places into the
// fraction, and the largest's highest 128 above it.
constexpr size_t fraction_words = 5, word_count = fraction_words + 5;

static void multiply(uint32_t words[word_count], uint32_t factor) {
    uint64_t carried = 0;
    for (size_t i = 0; i < word_count; i++) {
        carried += (uint64_t)words[i] * factor;
        words[i] = (uint32_t)carried;
        carried >>= 32;
    }
}

// Whether a remainder is left.
static bool divide(uint32_t words[word_count], uint32_t divisor) {
    uint64_t remainder = 0;
    for (size_t i = word_count; i-- > 0;) {
        remainder = remainder << 32 | words[i];
        words[i] = (uint32_t)(remainder / divisor);
        remainder %= divisor;
    }
    return remainder != 0;
}

// The first ten digits of a float above 0, exactly, by 10 to the power of exponent; has_more where others follow that
// are not all 0.
static uint64_t find_ten_digits(float value, int32_t *exponent, bool *has_more) {
    uint32_t words[word_count] = {0}, bits;
    memcpy(&bits, &value, sizeof bits);
    int32_t raised = (int32_t)(bits >> 23); // its exponent of 2, or 0 for the smallest, which have fewer bits
    uint32_t mantissa = raised ? (bits & 0x7fffff) | 0x800000 : bits;
    int32_t lowest_bit = (raised ? raised : 1) - 150;
    uint32_t place = (uint32_t)(lowest_bit + 32 * (int32_t)fraction_words);
    uint64_t placed = (uint64_t)mantissa << place % 32;
    words[place / 32] = (uint32_t)placed;
    words[place / 32 + 1] = (uint32_t)(placed >> 32);

    // By the power of 10 that leaves nine digits, or ten, before the point: 1233 / 4096 is about log10(2).
    int32_t highest_bit = lowest_bit + 31 - __builtin_clz(mantissa);
    int32_t power = 8 - (highest_bit * 1233 >> 12);
    *exponent = -power;
    *has_more = false;
    for (; power <= -9; power += 9) *has_more |= divide(words, powers[9]);
    if (power < 0) *has_more |= divide(words, powers[-power]);
    for (; power >= 9; power -= 9) multiply(words, powers[9]);
    if (power > 0) multiply(words, powers[power]);
    uint64_t digits;
    while (digits = (uint64_t)words[fraction_words + 1] << 32 | words[fraction_words], digits < 1000000000) {
        multiply(words, 10);
        --*exponent;
    }
    for (size_t i = 0; i < fraction_words; i++) *has_more |= words[i] != 0;
    return digits;
}

// The fewest digits, from 6 to 9, that a float from 0 is read back from.
static decimal find_shortest(float value) {
    // Very many are whole and of at most 6 digits, which need no search.
    if (value < 1e6f && value == (float)(uint32_t)value) return (decimal){(uint32_t)value, 0, 6};
    int32_t exponent;
    bool has_more;
    const uint64_t first = find_ten_digits(value, &exponent, &has_more);
    for (int32_t precision = 6;; precision++) {
        uint32_t unit = powers[10 - precision];
        uint32_t digits = (uint32_t)(first / unit), rest = (uint32_t)(first % unit);
        // To the nearest, and from the middle to the even one.
        digits += rest > unit / 2 || (rest == unit / 2 && (has_more || digits & 1));
        decimal found = {digits, exponent + 10 - precision, precision};
        for (; found.digits % 10 == 0; found.digits /= 10) found.exponent++;
        if (precision == 9 || (float)cog_json_scale(found.digits, found.exponent) == value) return found;
    }
}

// Formats a number as printf's %g does with that precision, its point always a point.
static void format_decimal(char text[number_size], bool is_negative, decimal number) {
    char digits[10]; // the last first
    int32_t count = 0;
    do digits[count++] = (char)('0' + number.digits % 10);
    while (number.digits /= 10);
    int32_t leading = count - 1 + number.exponent; // the first digit's power of 10
    bool has_exponent = leading < -4 || leading >= number.precision;
    int32_t lowest = has_exponent ? 1 - count : number.exponent; // the last digit's place, the point after 0's
    int32_t highest = lowest + count - 1;
    char *at = text;
    if (is_negative) *at++ = '-';
    for (int32_t i = highest > 0 ? highest : 0; i >= lowest || i >= 0; i--) {
        if (i == -1) *at++ = '.';
        *at++ = i >= lowest && i <= highest ? digits[i - lowest] : '0';
    }
    if (has_exponent) {
        uint32_t size = (uint32_t)(leading < 0 ? -leading : leading); // of two digits, in a float
        *at++ = 'e';
        *at++ = leading < 0 ? '-' : '+';
        *at++ = (char)('0' + size / 10);
        *at++ = (char)('0' + size % 10);
    }
    *at = 0;
}

// ---- values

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
    char text[number_size] = "null";
    if (isfinite(value)) format_decimal(text, signbit(value), find_shortest(fabsf(value)));
    if (begin_value(out, "cog_json_write_float", name)) add_text(out, text);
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
