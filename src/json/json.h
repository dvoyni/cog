// The JSON reader's and writer's private header: what they share, and what MCP needs of the writer (architecture.md,
// JSON).

#ifndef COG_JSON_H
#define COG_JSON_H

#include "cog/json.h"

// The bytes the character past ASCII at at takes, or 0 where it is not UTF-8.
size_t cog_json_get_character_size(const char *at, const char *end);

// digits, a whole number, by 10 to the power of exponent, as a number is read: a few of its last bits off at worst.
double cog_json_scale(double digits, int64_t exponent);

// Adds fields that are JSON already, one or more with the commas between them, to the object that is open, not checked.
void cog_json_write_fields(cog_json_writer *out, cog_bytes fields);

#endif // COG_JSON_H
