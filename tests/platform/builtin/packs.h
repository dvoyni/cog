// Packs that the tests of packs and of disks make in memory, as cogtool would but unaligned.

#pragma once

#include "platform/builtin/platform.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef struct item {
    const char *path;
    const char *data;
} item;

static inline uint8_t *put_u32(uint8_t *at, uint32_t value) {
    at[0] = (uint8_t)value;
    at[1] = (uint8_t)(value >> 8);
    at[2] = (uint8_t)(value >> 16);
    at[3] = (uint8_t)(value >> 24);
    return at + 4;
}

// Writes a pack of items into out, in their order, and gives its size.
static inline size_t write_pack(uint8_t *out, const item *items, uint32_t count) {
    uint32_t table_size = 0;
    for (uint32_t i = 0; i < count; i++) table_size += 12 + (uint32_t)strlen(items[i].path);
    memcpy(out, "cogp", 4);
    uint8_t *at = put_u32(put_u32(out + 4, table_size), count);
    uint32_t offset = (uint32_t)cog_pack_header_size + table_size;
    for (uint32_t i = 0; i < count; i++) {
        size_t length = strlen(items[i].path), size = strlen(items[i].data);
        at = put_u32(at, (uint32_t)length);
        memcpy(at, items[i].path, length);
        at = put_u32(put_u32(at + length, offset), (uint32_t)size);
        memcpy(out + offset, items[i].data, size);
        offset += (uint32_t)size;
    }
    return offset;
}

#define WRITE_PACK(out, items) write_pack((out), (items), sizeof(items) / sizeof *(items))

// Counts the messages that hold the text it is given, logged from any thread, keeping the last.
typedef struct counted {
    const char *text;
    volatile int count;
    char last[512];
} counted;

static inline void count_messages(void *payload, cog_log_level, const char *message) {
    counted *c = payload;
    if (!strstr(message, c->text)) return;
    snprintf(c->last, sizeof c->last, "%s", message);
    c->count++;
}
