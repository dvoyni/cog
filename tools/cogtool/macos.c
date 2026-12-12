// cogtool bundle macos (architecture.md, Shipping: macOS): <name>.app from a built arm64 executable,
//
//     <name>.app/Contents/
//         Info.plist
//         MacOS/<executable>, and libcog.dylib beside it where the executable loads it, by the rpath of the macOS
//             zip's link line, @executable_path
//         Resources/: the --files folder's files, NOTICES.txt and AppIcon.icns, where cog_fs_create_disk("") reads
//
// signed ad hoc, or with --sign's identity, the hardened runtime and a secure timestamp, then notarized and stapled
// with --notarize, on a Mac. Off a Mac it is written unsigned, with a warning.

#include "cogtool.h"

#include <stdlib.h>
#include <string.h>

#if defined(__APPLE__)
#include <unistd.h>
#endif

// ---- the executable

// What Mach-O's headers hold, from <mach-o/loader.h> and <mach-o/fat.h>.
enum : uint32_t {
    mh_magic = 0xfeedface,
    mh_magic_64 = 0xfeedfacf,
    fat_magic = 0xcafebabe,
    fat_magic_64 = 0xcafebabf,
    cpu_type_x86_64 = 0x01000007,
    cpu_type_arm64 = 0x0100000c,
    mh_execute = 2,
    lc_load_dylib = 0x0c,
    lc_load_weak_dylib = 0x80000018,
    lc_reexport_dylib = 0x8000001f,
    lc_lazy_load_dylib = 0x20,
    lc_load_upward_dylib = 0x80000023,
};

// The name of the dynamic libcog, in the macOS zip's lib/ and beside the executable.
static const char libcog[] = "libcog.dylib";

static uint32_t be32(const uint8_t *at) {
    return (uint32_t)at[0] << 24 | (uint32_t)at[1] << 16 | (uint32_t)at[2] << 8 | (uint32_t)at[3];
}

[[noreturn]] static void not_arm64(const char *path, const char *why) {
    fail("%s: not an arm64 Mach-O executable: %s", path, why);
}

// Whether a load command of the size bytes at commands loads a library named libcog.dylib.
static bool loads_libcog(const uint8_t *command, uint32_t size) {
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

// Fails naming path unless it is an arm64 Mach-O executable; whether it loads libcog.dylib.
static bool check_executable(const char *path) {
    FILE *in = system_open(path, "rb");
    if (!in) fail("%s: cannot read it: %s", path, system_error());
    uint8_t header[32];
    size_t got = fread(header, 1, sizeof header, in);
    // Each failure exits, closing the file.
    uint32_t magic = got >= 4 ? read_le32(header) : 0;
    if (got >= 4 && (be32(header) == fat_magic || be32(header) == fat_magic_64))
        not_arm64(path, "a universal binary; give its arm64 one alone, as lipo -thin arm64 makes it");
    if (magic == mh_magic) not_arm64(path, "a 32-bit Mach-O");
    if (got < sizeof header || magic != mh_magic_64) not_arm64(path, "not Mach-O");
    uint32_t cpu = read_le32(header + 4), type = read_le32(header + 12), count = read_le32(header + 16),
             size = read_le32(header + 20);
    if (cpu == cpu_type_x86_64) not_arm64(path, "a Mach-O for x86_64");
    if (cpu != cpu_type_arm64) {
        char why[64];
        snprintf(why, sizeof why, "a Mach-O for CPU type %#x", cpu);
        not_arm64(path, why);
    }
    if (type != mh_execute) {
        char why[64];
        snprintf(why, sizeof why, "a Mach-O of file type %u, a library or an object", type);
        not_arm64(path, why);
    }
    uint8_t *commands = allocate(size ? size : 1);
    got = fread(commands, 1, size, in);
    fclose(in);
    if (got != size) not_arm64(path, "its load commands are cut short");
    bool loads = false;
    uint32_t at = 0;
    for (uint32_t i = 0; i < count; i++) {
        uint32_t command_size = size - at >= 8 ? read_le32(commands + at + 4) : 0;
        if (command_size < 8 || command_size > size - at) not_arm64(path, "its load commands are cut short");
        loads = loads || loads_libcog(commands + at, command_size);
        at += command_size;
    }
    free(commands);
    return loads;
}

void macos_check(bundle *b) {
    if (b->notarize && !b->sign)
        fail("--notarize %s needs --sign: Apple notarizes only apps signed with a Developer ID", b->notarize);
#if !defined(__APPLE__)
    if (b->sign) fail("--sign %s: signing runs on a Mac, with Apple's codesign", b->sign);
#endif
    if (!check_executable(b->binaries[0])) return;
    char *library = join(b->cog, "lib/libcog.dylib");
    if (system_kind(library) != entry_file)
        fail("%s: it loads %s, and --cog %s holds no lib/%s; give the folder the macOS cog zip was unpacked into",
             b->binaries[0], libcog, b->cog, libcog);
    b->library = library;
}

// ---- AppIcon.icns

// Each image of the icon, in the order iconutil writes them: its type, and its width and height in pixels. With the
// @2x ones, they are an iconset's ten sizes, as the Go engine's cogship wrote them.
static const struct {
    char type[5];
    int size;
} icns_images[] = {
    {"icp4", 16},  {"icp5", 32},  {"ic11", 32}, /* 16 px @2x */ {"ic12", 64}, /* 32 px @2x */ {"ic07", 128},
    {"ic13", 256}, /* 128 px @2x */ {"ic08", 256}, {"ic14", 512}, /* 256 px @2x */ {"ic09", 512},
    {"ic10", 1024}, /* 512 px @2x */
};

static void put_be32(uint8_t *at, uint32_t value) {
    at[0] = (uint8_t)(value >> 24), at[1] = (uint8_t)(value >> 16), at[2] = (uint8_t)(value >> 8), at[3] = (uint8_t)value;
}

// Writes the icon at path: "icns" and its length, then each image's type, its length and its PNG, every length
// counting its own 8 bytes of header, big-endian. A size the image before it has too takes the same PNG.
static void write_icns(icons *icons, const char *path) {
    size_t length = 8, capacity = 0, png_size = 0;
    uint8_t *icns = nullptr, *png = nullptr;
    for (size_t i = 0; i < sizeof icns_images / sizeof *icns_images; i++) {
        if (i == 0 || icns_images[i].size != icns_images[i - 1].size) {
            free(png);
            image made = icons_make(icons, icns_images[i].size);
            png = png_encode(made, &png_size);
            free(made.rgba);
        }
        if (length + 8 + png_size > capacity) {
            capacity = (length + 8 + png_size) * 2;
            icns = reallocate(icns, capacity);
        }
        memcpy(icns + length, icns_images[i].type, 4);
        put_be32(icns + length + 4, (uint32_t)(8 + png_size));
        memcpy(icns + length + 8, png, png_size);
        length += 8 + png_size;
    }
    free(png);
    memcpy(icns, "icns", 4);
    put_be32(icns + 4, (uint32_t)length);
    write_whole(path, icns, length);
    free(icns);
}

// ---- the app

static void write_info_plist(const bundle *b, const char *executable, const char *path) {
    plist p = plist_begin();
    plist_string(&p, "CFBundleExecutable", executable);
    plist_string(&p, "CFBundleIdentifier", b->id);
    plist_string(&p, "CFBundleName", b->name);
    plist_string(&p, "CFBundleDisplayName", b->name);
    plist_string(&p, "CFBundlePackageType", "APPL");
    plist_string(&p, "CFBundleShortVersionString", b->version);
    plist_string(&p, "CFBundleVersion", b->version);
    plist_string(&p, "CFBundleInfoDictionaryVersion", "6.0");
    plist_string(&p, "CFBundleIconFile", "AppIcon");
    static const char prefix[] = "public.app-category.";
    char *category = allocate(sizeof prefix + strlen(b->category));
    strcat(strcpy(category, prefix), b->category);
    plist_string(&p, "LSApplicationCategoryType", category);
    free(category);
    plist_string(&p, "LSMinimumSystemVersion", "13.0");
    plist_bool(&p, "NSHighResolutionCapable", true);
    plist_write(&p, path);
}

#if defined(__APPLE__)
// Notarizes the signed app: notarytool submits a zip of it with the credentials notarytool store-credentials saved
// in the keychain under profile, and waits for Apple's answer; stapler then staples the ticket to the app.
static void notarize(const char *app, const char *profile) {
    const char *temporary = getenv("TMPDIR");
    char zip[1024];
    snprintf(zip, sizeof zip, "%s/cogtool-notarize-%ld.zip", temporary && temporary[0] ? temporary : "/tmp",
             (long)getpid());
    apple_run((const char *const[]){"/usr/bin/ditto", "-c", "-k", "--keepParent", app, zip, nullptr});
    apple_run((const char *const[]){"/usr/bin/xcrun", "notarytool", "submit", zip, "--keychain-profile", profile,
                                    "--wait", nullptr});
    system_remove(zip);
    apple_run((const char *const[]){"/usr/bin/xcrun", "stapler", "staple", app, nullptr});
}
#endif

void macos_write(bundle *b) {
    make_folders(b->out);
    char *app_name = allocate(strlen(b->name) + sizeof ".app");
    strcat(strcpy(app_name, b->name), ".app");
    char *app = join(b->out, app_name);
    if (system_kind(app) != entry_missing && !system_remove_tree(app))
        fail("%s: cannot replace it: %s", app, system_error());
    char *contents = join(app, "Contents"), *macos = join(contents, "MacOS"), *resources = join(contents, "Resources");

    // The executable, and the library beside it.
    const char *executable = base_name(b->binaries[0]);
    found_file code[2] = {file_at(b->binaries[0], executable)};
    size_t code_count = 1;
    if (b->library) code[code_count++] = file_at(b->library, libcog);
    copy_files(code, code_count, macos);
    for (size_t i = 0; i < code_count; i++) {
        char *path = join(macos, code[i].path);
        if (!system_make_executable(path)) fail("%s: cannot make it executable: %s", path, system_error());
        free(path);
    }

    copy_files(b->shipped, b->shipped_count, resources);
    char *icns = join(resources, "AppIcon.icns");
    write_icns(&b->icons, icns);
    char *info = join(contents, "Info.plist");
    write_info_plist(b, executable, info);

#if defined(__APPLE__)
    // Code inside the app is signed before the app that seals it.
    if (b->library) {
        char *library = join(macos, libcog);
        apple_sign(library, b->sign);
        free(library);
    }
    apple_sign(app, b->sign);
    if (b->notarize) notarize(app, b->notarize);
#else
    fprintf(stderr, "cogtool: warning: %s is unsigned: codesign runs on a Mac alone, and macOS opens the app once it "
                    "is signed there\n",
            app);
#endif
    free(info);
    free(icns);
    free(resources);
    free(macos);
    free(contents);
    free(app);
    free(app_name);
}
