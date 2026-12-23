// What macOS and iOS bundles share (architecture.md, Shipping): reading the executable, the Info.plist writer, and
// codesign, run on a Mac.

#include "cogtool.h"

#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#if defined(__APPLE__)
#include <unistd.h>
#endif

// ---- the executable

// The size of a 64-bit Mach-O's header, which its load commands follow.
constexpr size_t header_size = 32;

// What Mach-O's headers hold, from <mach-o/loader.h> and <mach-o/fat.h>.
enum : uint32_t {
    mh_magic = 0xfeedface,
    mh_magic_64 = 0xfeedfacf,
    fat_magic = 0xcafebabe,
    fat_magic_64 = 0xcafebabf,
    cpu_type_x86_64 = 0x01000007,
    cpu_type_arm64 = 0x0100000c,
    mh_execute = 2,
    lc_symtab = 0x02,
    lc_load_dylib = 0x0c,
    lc_load_weak_dylib = 0x80000018,
    lc_reexport_dylib = 0x8000001f,
    lc_lazy_load_dylib = 0x20,
    lc_load_upward_dylib = 0x80000023,
    lc_version_min_macosx = 0x24,
    lc_version_min_iphoneos = 0x25,
    lc_build_version = 0x32,
};

static uint32_t be32(const uint8_t *at) {
    return (uint32_t)at[0] << 24 | (uint32_t)at[1] << 16 | (uint32_t)at[2] << 8 | (uint32_t)at[3];
}

// Whether a load command of the size bytes at command loads a library named libcog.dylib.
static bool loads_libcog(const uint8_t *command, uint32_t size) {
    static const char libcog[] = "libcog.dylib";
    uint32_t kind = read_le32(command);
    if (kind != lc_load_dylib && kind != lc_load_weak_dylib && kind != lc_reexport_dylib &&
        kind != lc_lazy_load_dylib && kind != lc_load_upward_dylib)
        return false;
    uint32_t name = size >= 12 ? read_le32(command + 8) : size;
    if (name >= size) return false;
    // Its name, up to its NUL or the command's end, and the last part of it.
    const char *start = (const char *)command + name;
    const char *end = memchr(start, '\0', size - name);
    size_t length = end ? (size_t)(end - start) : size - name;
    const char *base = start;
    for (size_t i = 0; i < length; i++)
        if (start[i] == '/') base = start + i + 1;
    return (size_t)(start + length - base) == sizeof libcog - 1 && memcmp(base, libcog, sizeof libcog - 1) == 0;
}

// The platform a load command of the size bytes at command names, or apple_platform_none where it names none.
static uint32_t names_platform(const uint8_t *command, uint32_t size) {
    uint32_t kind = read_le32(command);
    if (kind == lc_build_version && size >= 12) return read_le32(command + 8);
    if (kind == lc_version_min_macosx) return apple_platform_macos;
    if (kind == lc_version_min_iphoneos) return apple_platform_ios;
    return apple_platform_none;
}

// Why the header of a 64-bit Mach-O for cpu, of file type, is not an arm64 executable's; NULL where it is.
static const char *executable_problem(uint32_t cpu, uint32_t type) {
    static char why[64];
    if (cpu == cpu_type_x86_64) return "a Mach-O for x86_64";
    if (cpu != cpu_type_arm64) snprintf(why, sizeof why, "a Mach-O for CPU type %#x", cpu);
    else if (type != mh_execute) snprintf(why, sizeof why, "a Mach-O of file type %u, a library or an object", type);
    else return nullptr;
    return why;
}

// Reads the size bytes of an arm64 Mach-O executable into *executable; NULL, else why they are not one.
static const char *read_executable_bytes(const uint8_t *bytes, size_t size, apple_executable *executable) {
    *executable = (apple_executable){};
    uint32_t magic = size >= 4 ? read_le32(bytes) : 0;
    const char *problem = nullptr;
    if (size >= 4 && (be32(bytes) == fat_magic || be32(bytes) == fat_magic_64))
        problem = "a universal binary; give its arm64 one alone, as lipo -thin arm64 makes it";
    else if (magic == mh_magic) problem = "a 32-bit Mach-O";
    else if (size < header_size || magic != mh_magic_64) problem = "not Mach-O";
    else problem = executable_problem(read_le32(bytes + 4), read_le32(bytes + 12));
    if (problem) return problem;
    static const char cut_short[] = "its load commands are cut short";
    uint32_t count = read_le32(bytes + 16), commands_size = read_le32(bytes + 20);
    if (commands_size > size - header_size) return cut_short;
    const uint8_t *commands = bytes + header_size;
    bool names_steam = false;
    uint32_t at = 0;
    for (uint32_t i = 0; i < count; i++) {
        const uint8_t *command = commands + at;
        uint32_t command_size = commands_size - at >= 8 ? read_le32(command + 4) : 0;
        if (command_size < 8 || command_size > commands_size - at) return cut_short;
        executable->loads_libcog = executable->loads_libcog || loads_libcog(command, command_size);
        uint32_t platform = names_platform(command, command_size);
        if (platform != apple_platform_none) executable->platform = platform;
        // The symbol table's names, which a stripped executable keeps for what it imports.
        if (read_le32(command) == lc_symtab && command_size >= 24) {
            uint32_t names_offset = read_le32(command + 16), names_size = read_le32(command + 20);
            if (names_offset > size || names_size > size - names_offset) return "its symbol table is cut short";
            names_steam = has_steam_register_name(bytes + names_offset, names_size);
        }
        at += command_size;
    }
    executable->imports_steam_plugin = executable->loads_libcog && names_steam;
    return nullptr;
}

const char *apple_read_executable(const char *path, apple_executable *executable) {
    size_t size;
    uint8_t *bytes = read_whole(path, &size);
    const char *problem = read_executable_bytes(bytes, size, executable);
    free(bytes);
    return problem;
}

const char *apple_platform_name(uint32_t platform) {
    static char name[32];
    switch (platform) {
    case apple_platform_none: return "no platform";
    case apple_platform_macos: return "macOS";
    case apple_platform_ios: return "iOS devices";
    case apple_platform_ios_simulator: return "the iOS Simulator";
    default: snprintf(name, sizeof name, "Apple's platform %u", platform); return name;
    }
}

// ---- Info.plist

// Appends the formatted text to p.
[[gnu::format(printf, 2, 3)]] static void put(plist *p, const char *format, ...) {
    va_list args;
    va_start(args, format);
    int length = vsnprintf(nullptr, 0, format, args);
    va_end(args);
    while (p->length + (size_t)length + 1 > p->capacity) {
        p->capacity = p->capacity ? p->capacity * 2 : 1024;
        p->text = reallocate(p->text, p->capacity);
    }
    va_start(args, format);
    vsnprintf(p->text + p->length, (size_t)length + 1, format, args);
    va_end(args);
    p->length += (size_t)length;
}

// Appends text with XML's &, < and > escaped.
static void put_escaped(plist *p, const char *text) {
    for (const char *at = text; *at; at++) {
        if (*at == '&') put(p, "&amp;");
        else if (*at == '<') put(p, "&lt;");
        else if (*at == '>') put(p, "&gt;");
        else put(p, "%c", *at);
    }
}

// Indents the next line to p's depth, then writes the key, if any.
static void put_key(plist *p, const char *key) {
    put(p, "%*s", 4 * p->depth, "");
    if (!key) return;
    put(p, "<key>");
    put_escaped(p, key);
    put(p, "</key>");
}

plist plist_begin(void) {
    plist p = {};
    put(&p, "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
            "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" \"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
            "<plist version=\"1.0\">\n"
            "<dict>\n");
    p.depth = 1;
    return p;
}

void plist_string(plist *p, const char *key, const char *value) {
    put_key(p, key);
    put(p, "<string>");
    put_escaped(p, value);
    put(p, "</string>\n");
}

void plist_bool(plist *p, const char *key, bool value) {
    put_key(p, key);
    put(p, value ? "<true/>\n" : "<false/>\n");
}

void plist_integer(plist *p, const char *key, int value) {
    put_key(p, key);
    put(p, "<integer>%d</integer>\n", value);
}

void plist_open(plist *p, const char *key, const char *kind) {
    put_key(p, key);
    put(p, "<%s>\n", kind);
    p->depth++;
}

void plist_close(plist *p, const char *kind) {
    p->depth--;
    put(p, "%*s</%s>\n", 4 * p->depth, "", kind);
}

void plist_write(plist *p, const char *path) {
    put(p, "</dict>\n</plist>\n");
    write_whole(path, p->text, p->length);
    free(p->text);
    *p = (plist){};
}

// ---- codesign

#if defined(__APPLE__)
char *make_temporary_path(const char *name) {
    const char *folder = getenv("TMPDIR");
    char file[64];
    snprintf(file, sizeof file, "cogtool-%ld-%s", (long)getpid(), name);
    return join(folder && folder[0] ? folder : "/tmp", file);
}

void apple_sign(const char *path, const char *identity, bool hardened, const char *entitlements) {
    if (!identity) {
        const char *const argv[] = {"/usr/bin/codesign", "--force", "--sign", "-", path, nullptr};
        // Quietly, since codesign reports each signature it replaces, and the linker signs every program; where it
        // fails it runs again to say why.
        if (!system_run_quietly(argv)) system_run(argv);
        return;
    }
    const char *argv[12] = {"/usr/bin/codesign", "--force", "--sign", identity};
    size_t count = 4;
    if (hardened) argv[count++] = "--options", argv[count++] = "runtime", argv[count++] = "--timestamp";
    else argv[count++] = "--timestamp=none";
    if (entitlements) argv[count++] = "--entitlements", argv[count++] = entitlements;
    argv[count++] = path;
    system_run(argv);
}
#endif
