// Checks nm's output for cog's libraries against how cog compiles its vendored
// C libraries (architecture.md, Libraries):
//
//   symbols <nm --extern-only --defined-only output>
//       Fails on any global symbol of a library cog compiles with internal
//       linkage, or of the Wayland protocols' code under its own names,
//       which cog renames.
//   symbols renamed <member>... <nm --extern-only --defined-only output of libcog.a>
//       Fails where an archive member named <member> (with any extension), of
//       a vendored library of several files, defines a global symbol under a
//       name that is not cog's.
//   symbols allocations <member>... <nm --undefined-only output of libcog.a>
//       Fails where an archive member named <member> (with any extension)
//       calls malloc's family by name: the vendored libraries allocate through
//       cog's allocator (architecture.md, Errors). Nor may it call anything
//       of a C++ library, which a game in C does not link.

#include <stdio.h>
#include <string.h>

static const char *const prefixes[] = { "stbi_", "stb_vorbis_", "stbtt_", "ma_", "drwav_", "drmp3_", "wl_", "xdg_", "zxdg_", "wp_", "zwp_" };

static const char *const allocators[] = { "malloc", "calloc", "realloc", "free" };

static FILE *open_or_complain(const char *path) {
    FILE *f = fopen(path, "r");
    if (!f) perror(path);
    return f;
}

// The symbol in one line of nm's output: its last field, without the '_' Mach-O puts before C names.
static const char *symbol_of(const char *line) {
    const char *sym = strrchr(line, ' ');
    sym = sym ? sym + 1 : line;
    return sym + (sym[0] == '_');
}

static int check_globals(const char *path) {
    FILE *f = open_or_complain(path);
    if (!f) return 2;
    int found = 0;
    char line[4096];
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        const char *sym = symbol_of(line);
        for (size_t i = 0; i < sizeof prefixes / sizeof *prefixes; i++) {
            if (!strncmp(sym, prefixes[i], strlen(prefixes[i]))) {
                fprintf(stderr, "%s: global vendored symbol: %s\n", path, line);
                found = 1;
                break;
            }
        }
    }
    fclose(f);
    return found;
}

// Whether the member header `name` ("dir/miniaudio.o", or "libcog.a(miniaudio.o)") names one of members.
static bool is_member(const char *name, int count, char **members) {
    const char *paren = strchr(name, '(');
    if (paren) name = paren + 1;
    const char *slash = strrchr(name, '/');
    if (slash) name = slash + 1;
    size_t stem = strcspn(name, ".)");
    for (int i = 0; i < count; i++)
        if (strlen(members[i]) == stem && !strncmp(name, members[i], stem)) return true;
    return false;
}

// Whether sym is mangled as C++ names are, however many '_' the target puts before it.
static bool is_cxx_name(const char *sym) {
    return sym[strspn(sym, "_")] == 'Z';
}

static bool complain_of_need(const char *path, const char *member, const char *sym) {
    for (size_t i = 0; i < sizeof allocators / sizeof *allocators; i++) {
        if (strcmp(sym, allocators[i]) != 0) continue;
        fprintf(stderr, "%s: %s calls %s, not cog's allocator\n", path, member, sym);
        return true;
    }
    const char *bare = sym + strspn(sym, "_");
    if (!is_cxx_name(sym) && strncmp(bare, "cxa_", 4) != 0 && strncmp(bare, "gxx_", 4) != 0) return false;
    fprintf(stderr, "%s: %s calls %s, of a C++ library\n", path, member, sym);
    return true;
}

static bool complain_of_name(const char *path, const char *member, const char *sym) {
    // Windows' compiler points at each symbol another file may define, its stack protector's too, by one it names .refptr.
    // and that symbol's name.
    if (!strncmp(sym, ".refptr.", 8)) {
        sym += 8;
        if (!strcmp(sym, "__stack_chk_guard")) return false;
    }
    if (!strncmp(sym, "cog_", 4)) return false;
    // A C++ one in a namespace or a class of cog's.
    if (is_cxx_name(sym) && strstr(sym, "cog_")) return false;
    fprintf(stderr, "%s: %s defines %s, not under a name of cog's\n", path, member, sym);
    return true;
}

// Fails where complain does of a symbol of one of members.
static int check_members(const char *path, int count, char **members, bool (*complain)(const char *path, const char *member, const char *sym)) {
    FILE *f = open_or_complain(path);
    if (!f) return 2;
    int found = 0;
    char member[1024] = "";
    bool checked = false;
    char line[4096];
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        size_t length = strlen(line);
        // A member's symbols follow a line of its name and a colon.
        if (length > 0 && line[length - 1] == ':' && !strchr(line, ' ')) {
            snprintf(member, sizeof member, "%.*s", (int)(length - 1), line);
            checked = is_member(member, count, members);
            continue;
        }
        if (!checked) continue;
        if (length > 0 && complain(path, member, symbol_of(line))) found = 1;
    }
    fclose(f);
    return found;
}

int main(int argc, char **argv) {
    if (argc == 2) return check_globals(argv[1]);
    if (argc >= 3 && !strcmp(argv[1], "allocations"))
        return check_members(argv[argc - 1], argc - 3, argv + 2, complain_of_need);
    if (argc >= 3 && !strcmp(argv[1], "renamed"))
        return check_members(argv[argc - 1], argc - 3, argv + 2, complain_of_name);
    fprintf(stderr, "usage: see the top of %s\n", __FILE__);
    return 2;
}
