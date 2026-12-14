// Checks that Linux binaries linked with cog need no library cog loads at run time (architecture.md, Platform code),
// reading their dynamic section as `readelf -d` lists it, on any host:
//
//   needed <ELF file>...
//       Fails where a 64-bit little-endian ELF file, such as libcog.so or a program linked against libcog.a, names an
//       X11, xcb, xkbcommon, Wayland, libdecor or D-Bus library as DT_NEEDED, printing each such name.

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// The names' starts of the libraries cog loads with dlopen, which no binary may need.
static const char *const loaded[] = {"libX", "libxcb", "libxkbcommon", "libwayland", "libdecor", "libdbus"};

// ELF64's fields, little-endian, read from bytes.
static uint64_t read_le(const unsigned char *bytes, int size) {
    uint64_t value = 0;
    for (int i = size - 1; i >= 0; i--) value = value << 8 | bytes[i];
    return value;
}

// The whole file, from malloc, its size in *size; NULL where it cannot be read.
static unsigned char *read_file(const char *path, size_t *size) {
    FILE *f = fopen(path, "rb");
    if (!f) {
        perror(path);
        return NULL;
    }
    fseek(f, 0, SEEK_END);
    long length = ftell(f);
    fseek(f, 0, SEEK_SET);
    unsigned char *bytes = length > 0 ? malloc((size_t)length) : NULL;
    if (bytes && fread(bytes, 1, (size_t)length, f) != (size_t)length) {
        free(bytes);
        bytes = NULL;
    }
    fclose(f);
    if (!bytes) fprintf(stderr, "%s: cannot be read\n", path);
    *size = (size_t)length;
    return bytes;
}

// 0 when the file needs none of the loaded libraries, 1 when it needs one, 2 when it is no ELF64 file this reads.
static int check(const char *path) {
    size_t size;
    unsigned char *elf = read_file(path, &size);
    if (!elf) return 2;
    int result = 2;
    if (size < 64 || memcmp(elf, "\x7f" "ELF", 4) || elf[4] != 2 || elf[5] != 1) {
        fprintf(stderr, "%s: not a 64-bit little-endian ELF file\n", path);
        goto done;
    }
    uint64_t sections = read_le(elf + 0x28, 8);
    uint64_t section_size = read_le(elf + 0x3a, 2), section_count = read_le(elf + 0x3c, 2);
    if (sections + section_size * section_count > size) {
        fprintf(stderr, "%s: its section headers lie past its end\n", path);
        goto done;
    }
    result = 0;
    bool dynamic = false;
    for (uint64_t i = 0; i < section_count; i++) {
        const unsigned char *section = elf + sections + i * section_size;
        // SHT_DYNAMIC, whose entries' strings lie in the section its sh_link names.
        if (read_le(section + 4, 4) != 6) continue;
        dynamic = true;
        uint64_t offset = read_le(section + 0x18, 8), length = read_le(section + 0x20, 8);
        uint64_t link = read_le(section + 0x28, 4);
        const unsigned char *strings_section = elf + sections + (link < section_count ? link : i) * section_size;
        uint64_t strings = read_le(strings_section + 0x18, 8), strings_length = read_le(strings_section + 0x20, 8);
        if (link >= section_count || offset + length > size || strings + strings_length > size) {
            fprintf(stderr, "%s: its dynamic section lies past its end\n", path);
            result = 2;
            break;
        }
        for (uint64_t entry = offset; entry + 16 <= offset + length; entry += 16) {
            uint64_t tag = read_le(elf + entry, 8), value = read_le(elf + entry + 8, 8);
            // DT_NEEDED, its value the name's offset in the strings.
            if (tag != 1 || value >= strings_length) continue;
            const char *name = (const char *)elf + strings + value;
            for (size_t j = 0; j < sizeof loaded / sizeof *loaded; j++) {
                if (strncmp(name, loaded[j], strlen(loaded[j]))) continue;
                fprintf(stderr, "%s: needs %s, which cog loads at run time\n", path, name);
                result = 1;
            }
        }
    }
    if (!dynamic) {
        fprintf(stderr, "%s: has no dynamic section\n", path);
        result = 2;
    }
done:
    free(elf);
    return result;
}

int main(int argc, char **argv) {
    if (argc < 2) {
        fprintf(stderr, "usage: see the top of %s\n", __FILE__);
        return 2;
    }
    int result = 0;
    for (int i = 1; i < argc; i++) {
        int checked = check(argv[i]);
        if (checked > result) result = checked;
    }
    return result;
}
