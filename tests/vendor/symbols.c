// Reads `nm --extern-only --defined-only` output from the file it is given and
// fails on any symbol of a library cog compiles with internal linkage
// (architecture.md, Libraries).

#include <stdio.h>
#include <string.h>

static const char *const prefixes[] = { "stbi_", "stb_vorbis_", "stbtt_", "ma_", "drwav_", "drmp3_" };

int main(int argc, char **argv) {
    if (argc != 2) {
        fprintf(stderr, "usage: %s NM_OUTPUT\n", argv[0]);
        return 2;
    }
    FILE *f = fopen(argv[1], "r");
    if (!f) {
        perror(argv[1]);
        return 2;
    }
    int found = 0;
    char line[4096];
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        // The symbol is the line's last field; Mach-O prefixes C names with '_'.
        const char *sym = strrchr(line, ' ');
        sym = sym ? sym + 1 : line;
        sym += sym[0] == '_';
        for (size_t i = 0; i < sizeof prefixes / sizeof *prefixes; i++) {
            if (!strncmp(sym, prefixes[i], strlen(prefixes[i]))) {
                fprintf(stderr, "%s: global vendored symbol: %s\n", argv[1], line);
                found = 1;
                break;
            }
        }
    }
    fclose(f);
    return found;
}
