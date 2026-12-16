// Checks which of cog's libraries embed SDL_GameControllerDB: Windows' and Linux's alone (architecture.md, Input and
// Repository).
//
//   database <held|absent> <gamecontrollerdb.txt> <library>
//       Fails where the library holds the database's first mapping line and should not, or should and does not.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// The file's bytes, terminated, and their count; NULL where it cannot be read.
static char *read_all(const char *path, size_t *size) {
    FILE *f = fopen(path, "rb");
    if (!f) {
        perror(path);
        return NULL;
    }
    size_t capacity = 1 << 20, length = 0;
    char *data = malloc(capacity + 1);
    for (size_t n; data && (n = fread(data + length, 1, capacity - length, f)) > 0;) {
        length += n;
        if (length == capacity) data = realloc(data, (capacity *= 2) + 1);
    }
    fclose(f);
    if (!data) return NULL;
    data[length] = 0;
    *size = length;
    return data;
}

// The database's first line that is not a comment or blank, terminated in place.
static const char *find_first_mapping(char *text) {
    for (char *line = text; *line;) {
        size_t length = strcspn(line, "\r\n");
        char *next = line + length + strspn(line + length, "\r\n");
        if (length && line[0] != '#') {
            line[length] = 0;
            return line;
        }
        line = next;
    }
    return NULL;
}

static bool holds(const char *data, size_t size, const char *needle) {
    size_t length = strlen(needle);
    for (size_t i = 0; i + length <= size; i++)
        if (data[i] == needle[0] && !memcmp(data + i, needle, length)) return true;
    return false;
}

int main(int argc, char **argv) {
    if (argc != 4 || (strcmp(argv[1], "held") && strcmp(argv[1], "absent"))) {
        fprintf(stderr, "usage: see the top of %s\n", __FILE__);
        return 2;
    }
    size_t database_size, library_size;
    char *database = read_all(argv[2], &database_size), *library = read_all(argv[3], &library_size);
    if (!database || !library) return 2;
    const char *needle = find_first_mapping(database);
    if (!needle) {
        fprintf(stderr, "%s: no mapping line\n", argv[2]);
        return 2;
    }
    bool held = holds(library, library_size, needle), wanted = !strcmp(argv[1], "held");
    if (held == wanted) return 0;
    fprintf(stderr, "%s: %s SDL_GameControllerDB\n", argv[3], held ? "holds" : "does not hold");
    return 1;
}
