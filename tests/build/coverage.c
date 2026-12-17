// zig build test -Dkcov's check of the report it merges (architecture.md, Testing).
//
//   coverage <cobertura.xml> <folders> <others> [<source> <text>]...
//       Fails on a file in the report outside the folders, or inside a directory named as one of the others, both
//       separated by commas, and unless the one line of each source that holds its text was run. Paths are from the
//       build root.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char *read_file(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) {
        perror(path);
        exit(2);
    }
    fseek(f, 0, SEEK_END);
    size_t size = (size_t)ftell(f);
    fseek(f, 0, SEEK_SET);
    char *text = malloc(size + 1);
    if (!text || fread(text, 1, size, f) != size) {
        perror(path);
        exit(2);
    }
    text[size] = '\0';
    fclose(f);
    return text;
}

// The number, from 1, of the source's one line holding text; 0 where none or several do.
static int line_of(const char *source, const char *text) {
    const char *found = strstr(source, text);
    if (!found || strstr(found + 1, text)) return 0;
    int line = 1;
    for (const char *c = source; c < found; c++) line += *c == '\n';
    return line;
}

// The times the report says line of file was run, or -1 where it lists no such line.
static int hits_of(const char *report, const char *file, int line) {
    char text[512];
    snprintf(text, sizeof text, " filename=\"%s\"", file);
    const char *class = strstr(report, text);
    if (!class) return -1;
    const char *end = strstr(class, "</class>");
    snprintf(text, sizeof text, "<line number=\"%d\" hits=\"", line);
    const char *found = strstr(class, text);
    return found && found < end ? atoi(found + strlen(text)) : -1;
}

// Whether any of the comma-separated names, put between before and "/", is in path: at its start, or anywhere.
static bool names_any(const char *names, const char *before, const char *path, bool at_start) {
    for (size_t length; *names; names += length + (names[length] == ',')) {
        length = strcspn(names, ",");
        char text[128];
        snprintf(text, sizeof text, "%s%.*s/", before, (int)length, names);
        const char *found = strstr(path, text);
        if (found && (!at_start || found == path)) return true;
    }
    return false;
}

int main(int argc, char **argv) {
    if (argc < 4 || argc % 2 != 0) {
        fprintf(stderr, "usage: coverage <cobertura.xml> <folders> <others> [<source> <text>]...\n");
        return 2;
    }
    const char *report = read_file(argv[1]), *folders = argv[2], *others = argv[3];
    int failures = 0;
    static const char attribute[] = " filename=\"";
    for (const char *at = report; (at = strstr(at, attribute));) {
        at += sizeof attribute - 1;
        char path[512];
        snprintf(path, sizeof path, "%.*s", (int)strcspn(at, "\""), at);
        if (names_any(folders, "", path, true) && !names_any(others, "/", path, false)) continue;
        fprintf(stderr, "%s is in the coverage report, which is of cog's own code for this system alone\n", path);
        failures++;
    }
    for (int i = 4; i < argc; i += 2) {
        const char *file = argv[i], *text = argv[i + 1];
        int line = line_of(read_file(file), text);
        if (!line) {
            fprintf(stderr, "%s: not one line, but none or several, holds \"%s\": give the check another\n", file,
                    text);
            failures++;
        } else if (hits_of(report, file, line) <= 0) {
            fprintf(stderr, "%s:%d: \"%s\", which only the tests' child processes run, is not counted as run\n", file,
                    line, text);
            failures++;
        }
    }
    return failures ? 1 : 0;
}
