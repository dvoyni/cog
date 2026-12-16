// check-tools-zip's check of a tools zip's program (build.zig, addToolsZips):
//
//     check-tools <program> <host>
//
// fails unless the program's header is an executable for the host, named as the tools zips name it: Mach-O for
// macos-aarch64, PE for windows-x86_64 and windows-aarch64, ELF for linux-x86_64 and linux-aarch64, each for its CPU.

#include <stdint.h>
#include <stdio.h>
#include <string.h>

static uint32_t u16(const uint8_t *at) {
    return (uint32_t)at[0] | (uint32_t)at[1] << 8;
}

static uint32_t u32(const uint8_t *at) {
    return u16(at) | u16(at + 2) << 16;
}

// The host the program's header says it runs on, or NULL.
static const char *host_of(const uint8_t *bytes, size_t size) {
    // Mach-O 64-bit, its CPU type ARM64.
    if (size >= 8 && u32(bytes) == 0xfeedfacf && u32(bytes + 4) == 0x0100000c) return "macos-aarch64";
    // ELF, 64-bit and little-endian, an executable or a position-independent one, and its machine.
    if (size >= 20 && memcmp(bytes, "\x7f" "ELF", 4) == 0 && bytes[4] == 2 && bytes[5] == 1 &&
        (u16(bytes + 16) == 2 || u16(bytes + 16) == 3)) {
        if (u16(bytes + 18) == 62) return "linux-x86_64";
        if (u16(bytes + 18) == 183) return "linux-aarch64";
    }
    // PE: "MZ", the offset of "PE\0\0", then the machine.
    if (size >= 64 && bytes[0] == 'M' && bytes[1] == 'Z') {
        uint32_t pe = u32(bytes + 60);
        if (pe <= size - 6 && memcmp(bytes + pe, "PE\0\0", 4) == 0) {
            if (u16(bytes + pe + 4) == 0x8664) return "windows-x86_64";
            if (u16(bytes + pe + 4) == 0xaa64) return "windows-aarch64";
        }
    }
    return nullptr;
}

int main(int argc, char **argv) {
    if (argc != 3) {
        fprintf(stderr, "usage: check-tools <program> <host>\n");
        return 2;
    }
    FILE *f = fopen(argv[1], "rb");
    if (!f) {
        fprintf(stderr, "%s: cannot read it\n", argv[1]);
        return 1;
    }
    static uint8_t bytes[4096];
    size_t size = fread(bytes, 1, sizeof bytes, f);
    fclose(f);
    const char *host = host_of(bytes, size);
    if (!host || strcmp(host, argv[2]) != 0) {
        fprintf(stderr, "%s: built for %s, not %s\n", argv[1], host ? host : "no desktop host", argv[2]);
        return 1;
    }
    return 0;
}
