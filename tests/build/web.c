// zig build check-web's checks of the web build (architecture.md, Build).
//
//   web imports <module.wasm> [with|without <prefix>]
//       Fails on any import from WASI, naming each, and where none of cog.js's functions it imports starts with prefix,
//       or, for without, on any that does.
//   web left-out <ar t output> <nm --defined-only output>
//       Fails if libcog.a holds what the browser stands in for: stb_image, or miniaudio's device code.

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char wasi[] = "wasi_snapshot_preview1";

static unsigned char *read_file(const char *path, size_t *size) {
    FILE *f = fopen(path, "rb");
    if (!f) {
        perror(path);
        exit(2);
    }
    fseek(f, 0, SEEK_END);
    *size = (size_t)ftell(f);
    fseek(f, 0, SEEK_SET);
    unsigned char *data = malloc(*size + 1);
    if (fread(data, 1, *size, f) != *size) {
        perror(path);
        exit(2);
    }
    data[*size] = 0;
    fclose(f);
    return data;
}

// ---- imports

typedef struct {
    const unsigned char *at, *end;
    const char *path;
} reader;

static void malformed(const reader *r) {
    fprintf(stderr, "%s: not a wasm module this reads\n", r->path);
    exit(2);
}

static uint64_t leb(reader *r) {
    uint64_t value = 0;
    for (unsigned shift = 0; shift < 64; shift += 7) {
        if (r->at >= r->end) malformed(r);
        unsigned char byte = *r->at++;
        value |= (uint64_t)(byte & 0x7f) << shift;
        if (!(byte & 0x80)) return value;
    }
    malformed(r);
    return 0;
}

static unsigned char byte(reader *r) {
    if (r->at >= r->end) malformed(r);
    return *r->at++;
}

static const unsigned char *bytes(reader *r, size_t n) {
    if ((size_t)(r->end - r->at) < n) malformed(r);
    const unsigned char *start = r->at;
    r->at += n;
    return start;
}

static void limits(reader *r) {
    unsigned char flags = byte(r);
    leb(r);
    if (flags & 1) leb(r);
}

static int run_imports(const char *path, bool is_wanted, const char *prefix) {
    size_t size;
    unsigned char *data = read_file(path, &size);
    reader r = {data, data + size, path};
    if (memcmp(bytes(&r, 8), "\0asm\1\0\0\0", 8) != 0) malformed(&r);
    int found = 0;
    bool is_imported = false;
    while (r.at < r.end) {
        unsigned char id = byte(&r);
        size_t length = (size_t)leb(&r);
        reader section = {bytes(&r, length), r.at, path};
        if (id != 2) continue;
        for (uint64_t n = leb(&section); n > 0; n--) {
            size_t module_length = (size_t)leb(&section);
            const char *module = (const char *)bytes(&section, module_length);
            size_t name_length = (size_t)leb(&section);
            const char *name = (const char *)bytes(&section, name_length);
            switch (byte(&section)) {
            case 0: leb(&section); break; // function: its type
            case 1: byte(&section), limits(&section); break; // table: its element type and limits
            case 2: limits(&section); break; // memory
            case 3: byte(&section), byte(&section); break; // global: its type and mutability
            case 4: byte(&section), leb(&section); break; // tag: its attribute and type
            default: malformed(&section);
            }
            if (module_length == sizeof wasi - 1 && memcmp(module, wasi, module_length) == 0) {
                fprintf(stderr, "%s imports %s.%.*s\n", path, wasi, (int)name_length, name);
                found = 1;
            }
            if (!prefix || name_length < strlen(prefix) || memcmp(name, prefix, strlen(prefix)) != 0) continue;
            is_imported = true;
            if (!is_wanted) fprintf(stderr, "%s imports %.*s, which it leaves out\n", path, (int)name_length, name);
        }
    }
    if (prefix && is_wanted && !is_imported) fprintf(stderr, "%s imports no %s*\n", path, prefix);
    if (prefix && is_wanted != is_imported) found = 1;
    free(data);
    return found;
}

// ---- left-out

static const char left_out_member[] = "stb_image.o";
static const char *const left_out_prefixes[] = {"stbi_", "ma_device_", "ma_context_"};

static int run_left_out(const char *members_path, const char *symbols_path) {
    size_t size;
    int found = 0;
    char *members = (char *)read_file(members_path, &size);
    for (char *line = strtok(members, "\r\n"); line; line = strtok(nullptr, "\r\n")) {
        const char *base = strrchr(line, '/');
        base = base ? base + 1 : line;
        if (strcmp(base, left_out_member) == 0) fprintf(stderr, "libcog.a holds %s\n", line), found = 1;
    }
    char *symbols = (char *)read_file(symbols_path, &size);
    for (char *line = strtok(symbols, "\r\n"); line; line = strtok(nullptr, "\r\n")) {
        // The symbol is the line's last field.
        const char *symbol = strrchr(line, ' ');
        symbol = symbol ? symbol + 1 : line;
        for (size_t i = 0; i < sizeof left_out_prefixes / sizeof *left_out_prefixes; i++)
            if (strncmp(symbol, left_out_prefixes[i], strlen(left_out_prefixes[i])) == 0)
                fprintf(stderr, "libcog.a holds %s\n", symbol), found = 1;
    }
    free(members);
    free(symbols);
    return found;
}

int main(int argc, char **argv) {
    if (argc == 3 && strcmp(argv[1], "imports") == 0) return run_imports(argv[2], false, nullptr);
    if (argc == 5 && strcmp(argv[1], "imports") == 0 && (!strcmp(argv[3], "with") || !strcmp(argv[3], "without")))
        return run_imports(argv[2], !strcmp(argv[3], "with"), argv[4]);
    if (argc == 4 && strcmp(argv[1], "left-out") == 0) return run_left_out(argv[2], argv[3]);
    fprintf(stderr, "usage: see the top of web.c\n");
    return 2;
}
