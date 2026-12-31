// The pack format's header and its rules for its paths, in libc alone, so that platform's reader (pack.c) and cogtool's
// writer and lister (tools/cogtool/) refuse the same packs (architecture.md, Files: Pack files).
//
// Every number is 32-bit unsigned, little-endian. A pack is its header: the mark, its table's length in bytes and its
// number of files; its table, for each file its path's length, the UTF-8 path with no terminator, its data's offset
// from the pack's start and its size; then the data.

#pragma once

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

// What a pack starts with. As the number of files that packs once started with, it is more than 4 GB hold.
static const uint8_t cog_pack_mark[4] = {'c', 'o', 'g', 'p'};

// The header's bytes.
constexpr size_t cog_pack_header_size = 12;

// The bytes a file takes in the table beside its path's.
constexpr size_t cog_pack_file_numbers_size = 12;

// The longest reason a pack is refused with, terminator included.
constexpr size_t cog_pack_reason_size = 160;

// One file of a pack.
typedef struct cog_pack_file {
    const char *path; // path_length bytes of the pack's table, not terminated
    uint32_t path_length;
    uint32_t offset, size; // its data's, in the pack
} cog_pack_file;

typedef struct cog_pack_header {
    uint32_t table_size; // the bytes of the table, which follows the header
    uint32_t file_count;
} cog_pack_header;

static inline uint32_t cog_pack_read_u32(const uint8_t *at) {
    return (uint32_t)at[0] | (uint32_t)at[1] << 8 | (uint32_t)at[2] << 16 | (uint32_t)at[3] << 24;
}

// Reads the header at bytes, the start of a pack of pack_size bytes, into *header: as many of its bytes as the pack
// has. False with the reason in reason when it is no pack's, or its table does not fit the pack or its files, so
// neither number is more than the pack backs.
static inline bool cog_pack_read_header(const uint8_t *bytes, uint64_t pack_size, cog_pack_header *header,
                                        char reason[cog_pack_reason_size]) {
    if (pack_size < cog_pack_header_size) {
        snprintf(reason, cog_pack_reason_size, "it is %llu bytes, too short for a pack", (unsigned long long)pack_size);
        return false;
    }
    if (memcmp(bytes, cog_pack_mark, sizeof cog_pack_mark) != 0) {
        snprintf(reason, cog_pack_reason_size,
                 "it does not start with \"cogp\": it is no pack, or an older cogtool's, to be packed again");
        return false;
    }
    *header = (cog_pack_header){cog_pack_read_u32(bytes + 4), cog_pack_read_u32(bytes + 8)};
    if (header->table_size > pack_size - cog_pack_header_size) {
        snprintf(reason, cog_pack_reason_size, "its table of %u bytes is cut off at %llu bytes", header->table_size,
                 (unsigned long long)pack_size);
        return false;
    }
    if (header->file_count > header->table_size / cog_pack_file_numbers_size) {
        snprintf(reason, cog_pack_reason_size, "its table of %u bytes is too short for %u files", header->table_size,
                 header->file_count);
        return false;
    }
    return true;
}

// What is wrong with a pack's path of length bytes, or NULL when it is a valid relative path.
static inline const char *cog_pack_path_problem(const char *path, size_t length) {
    if (length == 0) return "is empty";
    if (memchr(path, '\0', length)) return "holds a NUL byte";
    if (path[0] == '/') return "starts with \"/\"";
    if (path[length - 1] == '/') return "ends with \"/\"";
    for (size_t i = 0; i + 1 < length; i++) {
        if (path[i] == '.' && path[i + 1] == '.') return "contains \"..\"";
        if (path[i] == '/' && path[i + 1] == '/') return "has an empty component";
    }
    return nullptr;
}

// How much of a path of length bytes a reason shows.
static inline int cog_pack_path_shown(size_t length) {
    return length < 64 ? (int)length : 64;
}

// Reads header's files from the table of a pack of pack_size bytes into files, which has room for them, in the table's
// order; their paths point into table. False with the reason in reason when the table is cut off or longer than they
// take, a path is none, or a file's data runs past the pack's end.
static inline bool cog_pack_read_files(const uint8_t *table, cog_pack_header header, uint64_t pack_size,
                                       cog_pack_file *files, char reason[cog_pack_reason_size]) {
    const uint8_t *at = table, *end = table + header.table_size;
    for (uint32_t i = 0; i < header.file_count; i++) {
        size_t left = (size_t)(end - at);
        uint32_t length = left < cog_pack_file_numbers_size ? 0 : cog_pack_read_u32(at);
        if (left < cog_pack_file_numbers_size || left - cog_pack_file_numbers_size < length) {
            snprintf(reason, cog_pack_reason_size, "its table is cut off at file %u", i);
            return false;
        }
        const char *path = (const char *)at + 4;
        at += 4 + (size_t)length;
        uint32_t offset = cog_pack_read_u32(at), size = cog_pack_read_u32(at + 4);
        at += 8;
        const char *problem = cog_pack_path_problem(path, length);
        int shown = cog_pack_path_shown(length);
        if (problem) {
            snprintf(reason, cog_pack_reason_size, "file %u's path \"%.*s\" %s", i, shown, path, problem);
            return false;
        }
        if ((uint64_t)offset + size > pack_size) {
            snprintf(reason, cog_pack_reason_size, "\"%.*s\"'s %u bytes at %u run past the pack's %llu", shown, path,
                     size, offset, (unsigned long long)pack_size);
            return false;
        }
        files[i] = (cog_pack_file){path, length, offset, size};
    }
    if (at == end) return true;
    snprintf(reason, cog_pack_reason_size, "its table is %zu bytes longer than its %u files take", (size_t)(end - at),
             header.file_count);
    return false;
}
