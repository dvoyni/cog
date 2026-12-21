// zig build check-plugins: a module a game leaves out of its composition is never linked into it (architecture.md,
// Plugins).
//
//   plugins <nm --extern-only --defined-only output of audio's library> <the program's symbols>
//       The program's symbols are nm --defined-only's output for it, or on Windows llvm-pdbutil dump -publics's for
//       its PDB, since Zig's linker writes no symbol table into a Windows program. Fails where the program holds any symbol audio's library defines globally, its vendored miniaudio's included:
//       audio's own sources, compiled alone as libcog.a's are. Linking makes those symbols local, which nm still reads.
//       It fails too where audio's list lacks cog_audio_builtin_plugin or the program's lacks cog_plugin_register, since then
//       nm read neither as it should and the check would see nothing.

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
// signature, so that platform's and audio's alike share one, such as ___block_descriptor_32_e24_v16@?0@"NSNotification"8l.
static bool is_toolchain_symbol(const char *symbol) {
    static const char *const made[] = {"__block_descriptor_", "__copy_helper_block_", "__destroy_helper_block_"};
    for (const char *at = symbol; *at; at++)
        if (!(*at == '_' || *at == '$' || (*at >= '0' && *at <= '9') || (*at >= 'a' && *at <= 'z') ||
              (*at >= 'A' && *at <= 'Z')))
            return true;
    for (size_t i = 0; i < sizeof made / sizeof *made; i++)
        if (!strncmp(get_c_name(symbol), made[i], strlen(made[i]))) return true;
    return false;
}

// The symbols of nm's output at path, sorted, or false where it cannot be read.
static bool read_names(const char *path, names *out) {
    FILE *file = fopen(path, "r");
    if (!file) {
        perror(path);
        return false;
    }
    char line[4096];
    while (fgets(line, sizeof line, file)) {
        const char *symbol = symbol_of(line);
        if (!symbol || !*symbol || is_toolchain_symbol(symbol)) continue;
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

int main(int argc, char **argv) {
    if (argc != 3) {
        fprintf(stderr, "usage: plugins <audio's symbols> <the program's symbols>\n");
        return 2;
    }
    names audio = {0}, program = {0};
    if (!read_names(argv[1], &audio) || !read_names(argv[2], &program)) return 2;
    if (!holds(&audio, "cog_audio_builtin_plugin")) {
        fprintf(stderr, "%s: audio's symbols lack cog_audio_builtin_plugin\n", argv[1]);
        return 2;
    }
    if (!holds(&program, "cog_plugin_register")) {
        fprintf(stderr, "%s: the program's symbols lack cog_plugin_register: none of them were read; the web's need llvm-nm 19 or later, "
                "which reads a linked module's name section\n", argv[2]);
        return 2;
    }
    size_t found = 0;
    for (size_t i = 0; i < program.count; i++) {
        if (i > 0 && !strcmp(program.items[i], program.items[i - 1])) continue;
        if (bsearch(&program.items[i], audio.items, audio.count, sizeof *audio.items, compare)) {
            if (found < 20) fprintf(stderr, "composed without audio, the program holds audio's %s\n", program.items[i]);
            found++;
        }
    }
    if (found > 20) fprintf(stderr, "and %zu more of audio's symbols\n", found - 20);
    return found ? 1 : 0;
}
