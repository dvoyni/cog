// cog's loader of "*.strings.json": an object with an object of keys and texts for each language, read strictly, a
// character at a time, and inserted as it is read (architecture.md, Localization). A file wrong part-way fails its id,
// and core then destroys the table with what it holds.

#include "core/api.h"
#include "localization/builtin/localization.h"

#include <inttypes.h>
#include <string.h>

typedef struct reader {
    cog_resource res;
    const char *bytes;
    size_t size, at;
    char *text;          // where the next string goes; a string is never longer than it is in the file
    const char *problem; // what is wrong at at, once something is
} reader;

static bool fail(reader *in, const char *problem) {
    in->problem = problem;
    return false;
}

static void skip_spaces(reader *in) {
    while (in->at < in->size && in->bytes[in->at] && strchr(" \t\r\n", in->bytes[in->at])) in->at++;
}

// Takes c where it is next, after any spaces.
static bool take(reader *in, char c) {
    skip_spaces(in);
    if (in->at == in->size || in->bytes[in->at] != c) return false;
    in->at++;
    return true;
}

// Reads the four hexadecimal digits after \u; UINT32_MAX where they are not all there.
static uint32_t read_unit(reader *in) {
    uint32_t unit = 0;
    for (int i = 0; i < 4; i++, in->at++) {
        char c = in->at < in->size ? in->bytes[in->at] : '\0', letter = (char)(c | 0x20);
        if (c >= '0' && c <= '9') unit = unit << 4 | (uint32_t)(c - '0');
        else if (letter >= 'a' && letter <= 'f') unit = unit << 4 | (uint32_t)(letter - 'a' + 10);
        else return UINT32_MAX;
    }
    return unit;
}

// Reads the escape after a backslash and writes its character, in UTF-8. U+0000 would end the text, and half of a
// surrogate pair is no character, so both are wrong.
static bool read_escape(reader *in) {
    static const char names[] = "\"\\/bfnrt", characters[] = "\"\\/\b\f\n\r\t";
    char name = in->at < in->size ? in->bytes[in->at] : '\0';
    const char *found = name ? strchr(names, name) : nullptr;
    if (!found && name != 'u') return false;
    in->at++;
    if (found) {
        *in->text++ = characters[found - names];
        return true;
    }
    uint32_t code = read_unit(in);
    if (code >= 0xd800 && code < 0xdc00 && in->size - in->at >= 2 && memcmp(in->bytes + in->at, "\\u", 2) == 0) {
        in->at += 2;
        uint32_t low = read_unit(in);
        code = low >= 0xdc00 && low < 0xe000 ? 0x10000 + ((code - 0xd800) << 10) + (low - 0xdc00) : UINT32_MAX;
    }
    if (!code || code > 0x10ffff || (code >= 0xd800 && code < 0xe000)) return false;
    if (code < 0x80) {
        *in->text++ = (char)code;
        return true;
    }
    int more = code < 0x800 ? 1 : code < 0x10000 ? 2 : 3; // the bytes after the first
    *in->text++ = (char)(0xf80u >> more | code >> 6 * more);
    while (more--) *in->text++ = (char)(0x80 | (code >> 6 * more & 0x3f));
    return true;
}

// Reads a string; NULL where there is none or it is wrong.
static const char *read_string(reader *in) {
    const char *start = in->text;
    if (!take(in, '"')) {
        fail(in, "expected a string");
        return nullptr;
    }
    while (in->at < in->size && (unsigned char)in->bytes[in->at] >= ' ') {
        char c = in->bytes[in->at++];
        if (c == '"') {
            *in->text++ = '\0';
            return start;
        }
        if (c != '\\') {
            *in->text++ = c;
        } else if (!read_escape(in)) {
            fail(in, "wrong escape in a string");
            return nullptr;
        }
    }
    fail(in, "a string holds a control character or does not end");
    return nullptr;
}

// Reads an object: the languages', each with an object of its own, or, given a language, its keys' and texts'.
static bool read_object(reader *in, const char *language) {
    if (!take(in, '{')) return fail(in, "expected {");
    if (take(in, '}')) return true;
    do {
        cog_translation entry = {.key = read_string(in)};
        if (!entry.key) return false;
        if (!take(in, ':')) return fail(in, "expected :");
        if (!language) {
            if (!read_object(in, entry.key)) return false;
            continue;
        }
        entry.text = read_string(in);
        if (!entry.text) return false;
        localization_table_insert(in->res, language, &entry, 1);
    } while (take(in, ','));
    return take(in, '}') || fail(in, "expected , or }");
}

void localization_load_strings_file(void *, cog_resource res, const char *, cog_bytes file, cog_bytes, bool) {
    char *texts = core_api->alloc(file.size);
    reader in = {.res = res, .bytes = file.ptr, .size = file.size, .text = texts};
    // Makes the table for a file with no texts too.
    localization_table_insert(res, "", nullptr, 0);
    if (read_object(&in, nullptr)) {
        skip_spaces(&in);
        if (in.at < in.size) fail(&in, "expected the end of the file");
    }
    core_api->free(texts);
    if (!in.problem) return;
    uint32_t line = 1;
    for (size_t i = 0; i < in.at; i++) line += in.bytes[i] == '\n';
    core_api->resource_fail(res, "line %" PRIu32 ": %s", line, in.problem);
}
