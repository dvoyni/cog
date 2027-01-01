// zig build check-plugins: what a game leaves out of its composition is never linked into it (architecture.md, Plugins
// and Headless).
//
//   plugins <program> <its symbols> [<owner> <marker> <text> <symbols of a library it may not hold>]...
//       The program's symbols are nm --defined-only's output for it, or on Windows llvm-pdbutil dump -publics's for
//       its PDB, since Zig's linker writes no symbol table into a Windows program. A library's are nm --extern-only
//       --defined-only's, of which those that hold text count. Fails where the program holds any of them: linking makes
//       them local, which nm still reads. A library's static functions are not looked for, since an object is linked
//       only for a global of its own, and a static one of another file may share their names. A static function of the
//       program's own that shares a global's name fails here, never passes in silence, and is renamed.
//       It fails too where a library's list lacks its marker, a function it is known to define, or the program's lacks
//       cog_api_register, since then it was not read as it should be and the check would see nothing.
//
//   plugins without <name> <text> <its symbols>
//       Fails where a symbol of the program or library name, static functions' included, holds text, as those of a
//       library cog compiles with internal linkage hold its name; or where its symbols were not read, as above.
//
//   plugins imports <program> <its file> <a DLL's name>
//       Fails where the Windows program's file names the DLL, as its import table does each it imports, or lacks
//       kernel32.dll's name, which every one imports.
//
//   plugins texts <program> <its file> <a text it holds> <a text it may not hold>
//       Fails where the program's file holds the text in the last file, which has no symbol to be found by, such as a
//       shader's, or lacks that of the one before, which its sources embed in the same way: then texts are not found.

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct names {
    char **items;
    size_t count, capacity;
} names;

// The symbol in one line of nm's output, its last field, or of llvm-pdbutil's, quoted in backticks; NULL for a line
// naming a member or none.
static const char *symbol_of(char *line) {
    line[strcspn(line, "\r\n")] = 0;
    char *quote = strchr(line, '`');
    if (quote) {
        char *end = strrchr(line, '`');
        if (end == quote) return nullptr;
        *end = 0;
        return quote + 1;
    }
    char *symbol = strrchr(line, ' ');
    return symbol ? symbol + 1 : nullptr;
}

// The name C gives symbol, without the '_' Mach-O puts before it.
static const char *get_c_name(const char *symbol) {
    return symbol + (symbol[0] == '_');
}

static int compare(const void *left, const void *right) {
    return strcmp(*(char *const *)left, *(char *const *)right);
}

// Whether symbol is one the toolchain makes, which any object may define under the same name: one no C identifier
// makes, such as MinGW's .refptr.__stack_chk_guard, or a block's descriptor or helper, which clang names by the block's
// signature, so that platform's and audio's alike share one, such as ___block_descriptor_32_e24_v16@?0@"NSNotification"8l,
// or an Objective-C protocol, which clang describes in each object with a class that adopts it.
static bool is_toolchain_symbol(const char *symbol) {
    static const char *const made[] = {"__block_descriptor_", "__copy_helper_block_", "__destroy_helper_block_",
                                       "_OBJC_PROTOCOL_$_", "_OBJC_LABEL_PROTOCOL_$_"};
    for (const char *at = symbol; *at; at++)
        if (!(*at == '_' || *at == '$' || (*at >= '0' && *at <= '9') || (*at >= 'a' && *at <= 'z') ||
              (*at >= 'A' && *at <= 'Z')))
            return true;
    for (size_t i = 0; i < sizeof made / sizeof *made; i++)
        if (!strncmp(get_c_name(symbol), made[i], strlen(made[i]))) return true;
    return false;
}

// The symbols of nm's output at path that hold text, sorted, or false where it cannot be read.
static bool read_names(const char *path, const char *text, names *out) {
    FILE *file = fopen(path, "r");
    if (!file) {
        perror(path);
        return false;
    }
    char line[4096];
    while (fgets(line, sizeof line, file)) {
        const char *symbol = symbol_of(line);
        if (!symbol || !*symbol || is_toolchain_symbol(symbol) || !strstr(symbol, text)) continue;
        if (out->count == out->capacity) {
            out->capacity = out->capacity ? out->capacity * 2 : 1024;
            out->items = realloc(out->items, out->capacity * sizeof *out->items);
            if (!out->items) {
                fprintf(stderr, "%s: out of memory\n", path);
                exit(2);
            }
        }
        out->items[out->count++] = strdup(symbol);
    }
    fclose(file);
    if (out->count) qsort(out->items, out->count, sizeof *out->items, compare);
    return true;
}

static bool holds(const names *list, const char *name) {
    for (size_t i = 0; i < list->count; i++)
        if (!strcmp(get_c_name(list->items[i]), name)) return true;
    return false;
}

// How many of the library's symbols the program holds, naming the first of them.
static size_t count_held(const char *program_name, const names *program, const char *owner, const names *library) {
    size_t found = 0;
    for (size_t i = 0; i < program->count; i++) {
        if (i > 0 && !strcmp(program->items[i], program->items[i - 1])) continue;
        if (!bsearch(&program->items[i], library->items, library->count, sizeof *library->items, compare)) continue;
        if (found < 20) fprintf(stderr, "%s holds %s %s\n", program_name, owner, program->items[i]);
        found++;
    }
    if (found > 20) fprintf(stderr, "and %zu more of %s symbols\n", found - 20, owner);
    return found;
}

// Whether the size bytes at bytes hold text, whatever its case.
static bool holds_text(const char *bytes, size_t size, const char *text) {
    size_t length = strlen(text);
    for (size_t i = 0; i + length <= size; i++) {
        size_t same = 0;
        while (same < length && tolower((unsigned char)bytes[i + same]) == tolower((unsigned char)text[same])) same++;
        if (same == length) return true;
    }
    return false;
}

// The size bytes of the file at path, and a 0 after them, or NULL, said why, where it cannot be read.
static char *read_bytes(const char *path, size_t *size) {
    FILE *file = fopen(path, "rb");
    if (!file || fseek(file, 0, SEEK_END) != 0) {
        perror(path);
        return nullptr;
    }
    *size = (size_t)ftell(file);
    rewind(file);
    char *bytes = malloc(*size + 1);
    if (!bytes || fread(bytes, 1, *size, file) != *size) {
        fprintf(stderr, "%s: could not be read\n", path);
        return nullptr;
    }
    fclose(file);
    bytes[*size] = 0;
    return bytes;
}

static int check_imports(const char *program_name, const char *path, const char *library) {
    size_t size;
    const char *bytes = read_bytes(path, &size);
    if (!bytes) return 2;
    if (!holds_text(bytes, size, "kernel32.dll")) {
        fprintf(stderr, "%s: %s names no kernel32.dll: its imports were not read\n", path, program_name);
        return 2;
    }
    if (!holds_text(bytes, size, library)) return 0;
    fprintf(stderr, "%s imports %s\n", program_name, library);
    return 1;
}

static int check_texts(const char *program_name, const char *path, const char *held_path, const char *left_out_path) {
    size_t size, held_size, left_out_size;
    const char *bytes = read_bytes(path, &size), *held = read_bytes(held_path, &held_size),
               *left_out = read_bytes(left_out_path, &left_out_size);
    if (!bytes || !held || !left_out) return 2;
    if (!holds_text(bytes, size, held)) {
        fprintf(stderr, "%s: %s lacks the text of %s: none would be found in it\n", path, program_name, held_path);
        return 2;
    }
    if (!holds_text(bytes, size, left_out)) return 0;
    fprintf(stderr, "%s holds the text of %s\n", program_name, left_out_path);
    return 1;
}

// Reads the program's symbols, all of them: false, said why, where they were not read as they should be.
static bool read_program(const char *program_name, const char *path, names *program) {
    if (!read_names(path, "", program)) return false;
    if (holds(program, "cog_api_register")) return true;
    fprintf(stderr, "%s: %s's symbols lack cog_api_register: none of them were read; the web's need llvm-nm 19 or later, "
            "which reads a linked module's name section\n", path, program_name);
    return false;
}

static int check_without(const char *program_name, const char *text, const char *path) {
    names program = {0};
    if (!read_program(program_name, path, &program)) return 2;
    for (size_t i = 0; i < program.count; i++) {
        if (!strstr(program.items[i], text)) continue;
        fprintf(stderr, "%s holds %s\n", program_name, program.items[i]);
        return 1;
    }
    return 0;
}

int main(int argc, char **argv) {
    if (argc == 5 && !strcmp(argv[1], "without")) return check_without(argv[2], argv[3], argv[4]);
    if (argc == 5 && !strcmp(argv[1], "imports")) return check_imports(argv[2], argv[3], argv[4]);
    if (argc == 6 && !strcmp(argv[1], "texts")) return check_texts(argv[2], argv[3], argv[4], argv[5]);
    if (argc < 7 || (argc - 3) % 4) {
        fprintf(stderr, "usage: plugins <program> <its symbols> [<owner> <marker> <text> <a library's symbols>]...\n"
                        "       plugins without <name> <text> <its symbols>\n"
                        "       plugins imports <program> <its file> <a DLL's name>\n"
                        "       plugins texts <program> <its file> <a text it holds> <a text it may not hold>\n");
        return 2;
    }
    names program = {0};
    if (!read_program(argv[1], argv[2], &program)) return 2;
    size_t found = 0;
    for (char **group = argv + 3; group < argv + argc; group += 4) {
        const char *owner = group[0], *marker = group[1], *text = group[2], *path = group[3];
        names library = {0};
        if (!read_names(path, text, &library)) return 2;
        if (!holds(&library, marker)) {
            fprintf(stderr, "%s: %s symbols lack %s\n", path, owner, marker);
            return 2;
        }
        found += count_held(argv[1], &program, owner, &library);
    }
    return found ? 1 : 0;
}
