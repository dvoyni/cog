// cogtool's own header: what its commands, in cogtool.c, take from the system's file, posix.c or windows.c.
//
// Paths and names are UTF-8 everywhere; on Windows the system's file converts them to and from the wide API's.

#pragma once

#include <stdint.h>
#include <stdio.h>

// Prints "cogtool: " and the message as one line on stderr, removes the pack being written, if any, and exits with 1.
[[noreturn, gnu::format(printf, 1, 2)]] void fail(const char *format, ...);

// malloc and realloc, failing when out of memory.
void *allocate(size_t size);
void *reallocate(void *block, size_t size);

// items, of item_size bytes each and room for *capacity, with room for count + 1, growing *capacity.
void *grow(void *items, size_t *capacity, size_t count, size_t item_size);

// base, then "/" unless it is empty or ends in a separator, then name, from allocate.
char *join(const char *base, const char *name);

// ---- the system's file

// Readies stdout and stderr to write UTF-8 bytes as they are, and gives the command line's arguments in UTF-8,
// their count in *argc.
char **system_start(int *argc, char **argv);

typedef enum entry_kind { entry_file, entry_folder, entry_other } entry_kind;

// One entry of a folder. A link is what it points to.
typedef struct entry {
    char *name; // from allocate
    entry_kind kind;
    uint64_t size; // a file's
} entry;

// The entries of folder whose names start with no dot, in no order, their count in *count; fails naming the folder
// or the entry it cannot read.
entry *system_list(const char *folder, size_t *count);

// fopen with the path in UTF-8; NULL with system_error() saying why.
FILE *system_open(const char *path, const char *mode);

// The size of an open file in *size; false with system_error() saying why.
bool system_size(FILE *file, uint64_t *size);

// Moves the file at from to to, replacing what is there; false with system_error() saying why.
bool system_replace(const char *from, const char *to);

// Removes the file at path, if it can.
void system_remove(const char *path);

// Why the last system call failed, as the system says it.
const char *system_error(void);
