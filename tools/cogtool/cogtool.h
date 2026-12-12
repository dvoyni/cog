// cogtool's own header: its commands, which main.c calls, what they share, and what they take from the system's file,
// posix.c or windows.c. cogtool's tests include it.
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

// ---- the commands, in cogtool.c and bundle.c

// cogtool pack <folder> <out.pack>, cogtool list <pack>, and cogtool bundle with the arguments after "bundle".
int pack_command(const char *folder, const char *out_path);
int list_command(const char *path);
int bundle_command(int argc, char **args);

// ---- files, in cogtool.c

// A file under a folder.
typedef struct found_file {
    char *path;   // relative to the folder, with forward slashes
    char *source; // where it is read from
    uint64_t size;
} found_file;

// Every file under folder, recursively, its path relative to it with forward slashes, sorted by its bytes, leaving out
// every name that starts with a dot, folders' too, as a pack does. Fails naming a path cog's reader refuses, or an
// entry that is neither a file nor a folder.
found_file *find_files(const char *folder, size_t *count);

// Copies f's bytes to out, written at out_path, failing where f cannot be read or no longer has its size.
void copy_file_into(FILE *out, const char *out_path, const found_file *f);

// Makes the folder at path, and each above it, where missing; fails naming the one it cannot make.
void make_folders(const char *path);

// ---- icons, in icons.c

// A square image, 8-bit RGBA, unpremultiplied.
typedef struct image {
    int size;      // its width and height, in pixels
    uint8_t *rgba; // size * size pixels, row by row, from allocate
} image;

// A PNG icons are made from.
typedef struct icon_source {
    const char *name; // its path, or cog's own icon
    image image;
} icon_source;

typedef struct icons {
    icon_source *sources; // smallest first
    size_t count;
    int *warned; // the sizes warned of, each once
    size_t warned_count, warned_capacity;
} icons;

// The name of cog's own icon, embedded in cogtool, which icons_read takes when given no PNG.
extern const char cog_icon_name[];

// Reads the square PNGs at paths, or cog's own icon when count is 0. Fails naming --icon and the file that cannot be
// read, is not a PNG or is not square, or both files of one size.
icons icons_read(const char *const *paths, size_t count);

// The size px icon: the PNG of that size, pixel for pixel; else one scaled down from the next larger with Catmull-Rom,
// in linear light with premultiplied alpha; else one scaled up from the largest, with a warning on stderr, once per
// size, naming the size and the file.
image icons_make(icons *icons, int size);

// image as a PNG, from allocate, its size in *png_size.
uint8_t *png_encode(image image, size_t *png_size);

// ---- bundles, in bundle.c

// A platform cogtool bundles for (architecture.md, Shipping).
typedef struct platform platform;

// What cogtool bundle is given, checked.
typedef struct bundle {
    const platform *platform;
    const char *out, *cog, *name, *id, *version, *category, *files; // id, version and files NULL when not given
    const char **binaries;
    size_t binary_count;
    icons icons;
    found_file *shipped; // the files at the read-only disk root, as shipped_files gives them
    size_t shipped_count;
} bundle;

// Reads cogtool bundle's arguments, those after "bundle", and checks every input before anything is written: the
// first bad one fails, naming the flag or the file.
bundle bundle_read(int argc, char **args);

// NULL where id is two or more dot-joined words, each an ASCII letter followed by ASCII letters and digits; else what
// it lacks.
const char *id_problem(const char *id);

// The files a bundle ships at its read-only disk root: every file under files, as find_files gives them, none where
// files is NULL, then the cog zip's NOTICES.txt, from the folder cog. Fails naming both files where files holds a
// NOTICES.txt of its own, and cog where it holds none.
found_file *shipped_files(const char *files, const char *cog, size_t *count);

// Copies each file to its path under root, making folders where missing.
void copy_files(const found_file *files, size_t count, const char *root);

// ---- the system's file

// Readies stdout and stderr to write UTF-8 bytes as they are, and gives the command line's arguments in UTF-8,
// their count in *argc.
char **system_start(int *argc, char **argv);

typedef enum entry_kind { entry_file, entry_folder, entry_other, entry_missing } entry_kind;

// One entry of a folder. A link is what it points to.
typedef struct entry {
    char *name; // from allocate
    entry_kind kind;
    uint64_t size; // a file's
} entry;

// The entries of folder whose names start with no dot, in no order, their count in *count; fails naming the folder
// or the entry it cannot read.
entry *system_list(const char *folder, size_t *count);

// What is at path, following links; entry_missing with system_error() saying why where it cannot be found.
entry_kind system_kind(const char *path);

// Makes the folder at path, whose parent is there; false with system_error() saying why, unless it is there already.
bool system_make_folder(const char *path);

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
