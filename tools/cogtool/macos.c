// cogtool bundle macos (architecture.md, Shipping: macOS): <name>.app from a built arm64 executable,
//
//     <name>.app/Contents/
//         Info.plist
//         MacOS/<executable>, and libcog.dylib beside it where the executable loads it, by the rpath of the macOS
//             zip's link line, @executable_path
//         Frameworks/: the libraries of the --plugin-files folders, where there are any
//         Resources/: the --files folder's files, those of the --plugin-files folders' res/, NOTICES.txt and
//             AppIcon.icns, where fs_api->create_disk("") reads
//
// signed, the libraries before the app, ad hoc, or with --sign's identity, the hardened runtime and a secure timestamp,
// and, where the game uses Steam's plugin, the two entitlements Valve asks for, then notarized and stapled with
// --notarize, on a Mac. Off a Mac it is written unsigned, with a warning.

#include "cogtool.h"

#include <stdlib.h>
#include <string.h>

// The name of the dynamic libcog, in the macOS zip's lib/ and beside the executable.
static const char libcog[] = "libcog.dylib";

void macos_check(bundle *b) {
    if (b->notarize && !b->sign)
        fail("--notarize %s needs --sign: Apple notarizes only apps signed with a Developer ID", b->notarize);
#if !defined(__APPLE__)
    if (b->sign) fail("--sign %s: signing runs on a Mac, with Apple's codesign", b->sign);
#endif
    apple_executable executable;
    const char *problem = apple_read_executable(b->binaries[0], &executable);
    if (problem) fail("%s: not an arm64 Mach-O executable: %s", b->binaries[0], problem);
    ship_plugin_files(b, "macos-aarch64");
    ship_plugin_libraries(b, "macos-aarch64", "");
    if (executable.loads_libcog) {
        char *library = join(b->cog, "lib/libcog.dylib");
        if (system_kind(library) != entry_file)
            fail("%s: it loads %s, and --cog %s holds no lib/%s; give the folder the macOS cog zip was unpacked into",
                 b->binaries[0], libcog, b->cog, libcog);
        b->library = library;
    }
    check_steam(b, executable.imports_steam_plugin, "libsteam_api.dylib", "macos-aarch64");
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
// Signs the library at path in folder as the app is.
static void sign_library(const bundle *b, const char *folder, const char *path) {
    char *library = join(folder, path);
    apple_sign(library, b->sign, true, nullptr);
    free(library);
}

// Signs the app: where the game uses Steam's plugin, with --sign, with the entitlements Valve asks for, which let it load
// libraries its own team did not sign, and take Steam's overlay through dyld's environment variables.
static void sign_app(const bundle *b, const char *app) {
    if (!b->sign || !b->uses_steam) {
        apple_sign(app, b->sign, true, nullptr);
        return;
    }
    plist p = plist_begin();
    plist_bool(&p, "com.apple.security.cs.disable-library-validation", true);
    plist_bool(&p, "com.apple.security.cs.allow-dyld-environment-variables", true);
    char *entitlements = make_temporary_path("entitlements.plist");
    remove_on_failure(entitlements);
    plist_write(&p, entitlements);
    apple_sign(app, b->sign, true, entitlements);
    system_remove(entitlements);
    remove_on_failure(nullptr);
    free(entitlements);
}

// Notarizes the signed app: notarytool submits a zip of it with the credentials notarytool store-credentials saved
// in the keychain under profile, and waits for Apple's answer; stapler then staples the ticket to the app.
static void notarize(const char *app, const char *profile) {
    char *zip = make_temporary_path("notarize.zip");
    system_run((const char *const[]){"/usr/bin/ditto", "-c", "-k", "--keepParent", app, zip, nullptr});
    system_run((const char *const[]){"/usr/bin/xcrun", "notarytool", "submit", zip, "--keychain-profile", profile,
                                     "--wait", nullptr});
    system_remove(zip);
    free(zip);
    system_run((const char *const[]){"/usr/bin/xcrun", "stapler", "staple", app, nullptr});
}
#endif

void macos_write(bundle *b) {
    make_folders(b->out);
    char *app_name = allocate(strlen(b->name) + sizeof ".app");
    strcat(strcpy(app_name, b->name), ".app");
    char *app = join(b->out, app_name);
    if (system_kind(app) != entry_missing && !system_remove_tree(app))
        fail("%s: cannot replace it: %s", app, system_error());
    char *contents = join(app, "Contents"), *macos = join(contents, "MacOS"), *resources = join(contents, "Resources"),
         *frameworks = join(contents, "Frameworks");

    // The executable, and the library beside it.
    const char *executable = base_name(b->binaries[0]);
    copy_executable_and_library(b, macos, libcog);

    if (b->library_count) copy_files(b->libraries, b->library_count, frameworks);
    copy_files(b->shipped, b->shipped_count, resources);
    char *icns = join(resources, "AppIcon.icns");
    write_icns(&b->icons, icns);
    char *info = join(contents, "Info.plist");
    write_info_plist(b, executable, info);

#if defined(__APPLE__)
    // Code inside the app is signed before the app that seals it.
    if (b->library) sign_library(b, macos, libcog);
    for (size_t i = 0; i < b->library_count; i++) sign_library(b, frameworks, b->libraries[i].path);
    sign_app(b, app);
    if (b->notarize) notarize(app, b->notarize);
#else
    fprintf(stderr, "cogtool: warning: %s is unsigned: codesign runs on a Mac alone, and macOS opens the app once it "
                    "is signed there\n",
            app);
#endif
    free(info);
    free(icns);
    free(frameworks);
    free(resources);
    free(macos);
    free(contents);
    free(app);
    free(app_name);
}
