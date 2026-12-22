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

int main(int argc, char **argv) {
    if (argc < 7 || (argc - 3) % 4) {
        fprintf(stderr, "usage: plugins <program> <its symbols> [<owner> <marker> <text> <a library's symbols>]...\n");
        return 2;
    }
    names program = {0};
    if (!read_names(argv[2], "", &program)) return 2;
    if (!holds(&program, "cog_api_register")) {
        fprintf(stderr, "%s: %s's symbols lack cog_api_register: none of them were read; the web's need llvm-nm 19 or later, "
                "which reads a linked module's name section\n", argv[2], argv[1]);
        return 2;
    }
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
