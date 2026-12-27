// cog/json.h: a reader of JSON: walks a file once and reads each value where it stands, keeping and allocating nothing;
// and a writer of it. Plain exports, no api. Transcribed from docs/api.md, json; a change here changes api.md in the
// same commit.

#ifndef COG_PUBLIC_JSON_H
#define COG_PUBLIC_JSON_H

#include "core.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum cog_json_type {
    COG_JSON_NONE,   // no value: none is due, or what is there begins none
    COG_JSON_NULL,
    COG_JSON_BOOL,
    COG_JSON_NUMBER,
    COG_JSON_STRING,
    COG_JSON_ARRAY,
    COG_JSON_OBJECT
} cog_json_type;

#define COG_JSON_MAX_DEPTH 64   // how many objects and arrays may be inside one another; one more is a problem
#define COG_JSON_PROBLEM_SIZE 256

// A string or a field's name as it stands in the file: the bytes between its quotes, not terminated, its escapes not
// read. cog_json_is_equal and cog_json_copy_string read them. It points into the file.
typedef struct cog_json_string { const char *ptr; size_t size; } cog_json_string;

// A reading of one file: where it stands, and the first problem. A game reads problem alone. It is a plain value with
// nothing to free, and a copy of it reads on by itself from where it was copied, with the same lines, so a copy made
// where a value is due keeps the value's place, to be read later and in any order.
typedef struct cog_json {
    char        problem[COG_JSON_PROBLEM_SIZE];   // "line 12: expected , or }", cut to fit; "" while nothing is wrong
    const char *file, *file_end; // its bytes. This and the rest are cog's
    const char *at;              // what is not read yet
    const char *latest;          // what cog_json_get_line gives the line of
    uint64_t    objects;         // a bit for each object or array at is inside, the innermost lowest: 1 for an object
    uint32_t    depth;           // how many they are
    bool        is_first;        // nothing of the innermost has been taken yet, so no comma is due
    bool        is_value_due;    // the next call reads or skips a value
} cog_json;

// Begins reading a file, its one value due. Nothing is copied or allocated: the bytes stay valid until the last call on
// the reading, and for as long as a cog_json_string it gave is used. One thread's at a time.
COG_API COG_THREADSAFE cog_json cog_json_open(cog_bytes file);

// Ends the reading, and is where it is checked: true where the file held one value, read or skipped to its end, with
// nothing after it but spaces. False with problem set by the first thing wrong, whenever it was. After that every read
// has given zero and every loop has ended, so a caller checks nothing before.
COG_API COG_THREADSAFE bool cog_json_close(cog_json *in);

// Begins the object or the array that is due, whose fields or items are then taken one after another, until there is no
// other: a loop left early leaves the reading inside, and what follows is a problem.
COG_API COG_THREADSAFE void cog_json_begin_object(cog_json *in);
COG_API COG_THREADSAFE void cog_json_begin_array(cog_json *in);

// Takes the next field's name, its value then due: read or skipped, once, before the next is taken, else that is a
// problem. False at the object's end, which it takes, or once something is wrong. The fields come in the file's order,
// one of a name given twice coming twice.
COG_API COG_THREADSAFE bool cog_json_take_field(cog_json *in, cog_json_string *name);

// Takes the array's next item, a value then due, as cog_json_take_field takes an object's field.
COG_API COG_THREADSAFE bool cog_json_take_item(cog_json *in);

// What kind of value is due, which stays so.
COG_API COG_THREADSAFE cog_json_type cog_json_get_type(cog_json *in);

// Each reads the value due. One of another kind is a problem, and gives false, 0 or an empty string.
COG_API COG_THREADSAFE void cog_json_read_null(cog_json *in);
COG_API COG_THREADSAFE bool cog_json_read_bool(cog_json *in);
// The nearest float or, rarely, the one beside it; one written with 9 digits, as "%.9g" does, reads back the same. One
// past a float's range is a problem, and one too small for it is 0.
COG_API COG_THREADSAFE float cog_json_read_float(cog_json *in);
// The nearest double, as strtod gives; one written with 17 digits, as "%.17g" does, reads back the same. One past a
// double's range is a problem, and one too small for it is 0. Slower than a float's, and a static or web game that does
// not call it links none of it.
COG_API COG_THREADSAFE double cog_json_read_double(cog_json *in);
// Exact. One the type does not hold is a problem, and so is one written with a fraction or an exponent, such as 1.0.
COG_API COG_THREADSAFE int64_t cog_json_read_int64(cog_json *in);
COG_API COG_THREADSAFE uint64_t cog_json_read_uint64(cog_json *in);
// As it stands in the file, its escapes not read: see cog_json_string.
COG_API COG_THREADSAFE cog_json_string cog_json_read_string(cog_json *in);

// Passes over the value due, whatever it is, with all inside it, checked to be JSON as what is read is.
COG_API COG_THREADSAFE void cog_json_skip(cog_json *in);

// Whether a string or a name, its escapes read, is text, which is terminated and in UTF-8. Nothing is copied.
COG_API COG_THREADSAFE bool cog_json_is_equal(cog_json_string string, const char *text);

// Copies a string or a name that in gave, its escapes read, terminated, into copy, which holds size bytes, at least 1,
// and returns how many it took but for the terminator. string.size + 1 always hold it. One that does not fit, or holds
// what no terminated UTF-8 does, a \u0000 or half a surrogate pair, is a problem, and gives "" and 0, as any string
// does once something is wrong.
COG_API COG_THREADSAFE size_t cog_json_copy_string(cog_json *in, cog_json_string string, char *copy, size_t size);

// Adds a problem of the caller's, formatted as printf does, which stops the reading as any other: "line 40: no component
// named 'turet'", the line cog_json_get_line's. Where one was found before, it does nothing.
COG_API COG_THREADSAFE void cog_json_fail(cog_json *in, const char *fmt, ...);

// The line, from 1, of what was reached last: a field's name, an item, a value, an object's or an array's end, or the
// problem. For a warning, which stops nothing. It counts from the file's start at each call.
COG_API COG_THREADSAFE uint32_t cog_json_get_line(const cog_json *in);

// A text of JSON being written: one value, most often an object or an array, and what is inside it, with no spaces. It
// begins zeroed, with nothing to open, and a game reads ptr and size once it has ended what it began. ptr is
// core_api->alloc's, NULL until something is written, and the game's to free with core_api->free. One thread's at a
// time.
//
// Each call below adds one value, after a comma where one is due. name is its field's in an object, and NULL in an
// array and for the outermost value. Both strings are terminated and in UTF-8. What does not fit where it is written, a
// name in an array, none in an object, an end of what is not begun, one more than COG_JSON_MAX_DEPTH inside one
// another, or a second outermost value, is left out and sets the last error.
typedef struct cog_json_writer {
    char    *ptr;        // what is written so far, terminated
    size_t   size;       // but for the terminator
    size_t   capacity;   // this and the rest are cog's
    uint64_t objects;    // a bit for each object or array that is open, the innermost lowest: 1 for an object
    uint32_t depth;      // how many they are
} cog_json_writer;

// Begins an object or an array, whose fields or items the calls after it add until it is ended.
COG_API COG_THREADSAFE void cog_json_writer_begin_object(cog_json_writer *out, const char *name);
COG_API COG_THREADSAFE void cog_json_writer_end_object(cog_json_writer *out);
COG_API COG_THREADSAFE void cog_json_writer_begin_array(cog_json_writer *out, const char *name);
COG_API COG_THREADSAFE void cog_json_writer_end_array(cog_json_writer *out);

COG_API COG_THREADSAFE void cog_json_write_null(cog_json_writer *out, const char *name);
COG_API COG_THREADSAFE void cog_json_write_bool(cog_json_writer *out, const char *name, bool value);
// In few digits, that read back as the same number: 0.1 is written 0.1. NaN and the infinities, which JSON lacks, are
// written null.
COG_API COG_THREADSAFE void cog_json_write_float(cog_json_writer *out, const char *name, float value);
COG_API COG_THREADSAFE void cog_json_write_double(cog_json_writer *out, const char *name, double value);
// Every digit. Another reader than cog's may lose the last ones of a number past 2 to the 53rd.
COG_API COG_THREADSAFE void cog_json_write_int64(cog_json_writer *out, const char *name, int64_t value);
COG_API COG_THREADSAFE void cog_json_write_uint64(cog_json_writer *out, const char *name, uint64_t value);
// Escaped as JSON asks, and null for NULL. A byte that is not UTF-8 is written as U+FFFD.
COG_API COG_THREADSAFE void cog_json_write_string(cog_json_writer *out, const char *name, const char *value);
// A value that is JSON already, copied as it is and not checked.
COG_API COG_THREADSAFE void cog_json_write_json(cog_json_writer *out, const char *name, cog_bytes json);

#ifdef __cplusplus
}
#endif

#endif // COG_PUBLIC_JSON_H
