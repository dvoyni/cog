// cogtool bundle macos (architecture.md, Shipping: macOS), through its command line: its refusals and the .app's
// layout on every host; off a Mac, the app unsigned with a warning; on a Mac, Apple's own tools reading what it wrote,
// and the bundled game run from Contents/MacOS. The build passes, after cogtool's arguments, the game linked
// statically and dynamically, then the dynamic library, which on macOS is libcog.dylib, then the game that uses Steam's
// plugin, linked statically and dynamically.

// stat, which glibc declares under -std=c23 only when asked, before the first header.
#define _DEFAULT_SOURCE

#include "scratch.h"

#include "cogtool.h"

#include <stdlib.h>
#include <string.h>

#if !defined(_WIN32)
#include <sys/stat.h>
#endif

// ---- the inputs, in the scratch folder

static const char notices_text[] = "cog's licence, and every notice inside the libraries";
static const char level_text[] = "the first level";

// Where a bundle is written, from what, and the app it makes.
typedef struct inputs {
    const char *out, *cog, *files, *game;
    path_buffer app;
} inputs;

// The game's name, which names the app, with what XML escapes.
#define GAME_NAME "Tom & Jerry"

// Copies the file at source to name in the scratch folder, making the folders it is in; its path.
static const char *copy_to_scratch(const char *name, const char *source) {
    size_t size;
    uint8_t *bytes = read_file(source, &size);
    const char *path = bytes ? write_scratch(name, "") : nullptr;
    bool ok = path && write_file(path, bytes, size);
    free(bytes);
    return ok ? path : nullptr;
}

// A bundle into out, of game, from a cog zip's folder holding NOTICES.txt, and lib/libcog.dylib copied from library
// where given, and a files folder holding level.txt and sub/data.bin.
static inputs make_inputs(const char *out, const char *game, const char *library) {
    inputs in = {in_scratch(out), in_scratch("cog/"), in_scratch("files/"), game};
    write_file(in_scratch("cog/NOTICES.txt"), notices_text, sizeof notices_text - 1);
    if (library) copy_to_scratch("cog/lib/libcog.dylib", library);
    write_file(in_scratch("files/level.txt"), level_text, sizeof level_text - 1);
    in_scratch("files/sub/");
    write_file(in_scratch("files/sub/data.bin"), "\x00\x01\x02", 3);
    snprintf(in.app, sizeof in.app, "%s/" GAME_NAME ".app", in.out);
    return in;
}

// A fake game: an arm64 Mach-O executable's header, loading library where given, which only a Mac would refuse to
// sign.
static const char *fake_game(const char *library) {
    const char *path = in_scratch("game");
    return write_macho(path, macho_arm64, macho_execute, macho_macos, library) ? path : nullptr;
}

// The path of name inside the app.
static const char *in_app(const inputs *in, const char *name) {
    static path_buffer paths[8];
    static int next;
    char *path = paths[next++ % 8];
    snprintf(path, sizeof(path_buffer), "%s/%s", in->app, name);
    return path;
}

// Runs cogtool bundle macos for in, with the given flags and the binary, into *child.
#define BUNDLE(child, in, ...)                                                                                       \
    COGTOOL(child, "bundle", "macos", "--out", (in).out, "--cog", (in).cog, "--name", GAME_NAME, "--id",             \
            "com.example.tomandjerry", "--version", "1.2.3", "--files", (in).files, __VA_ARGS__)

// Checks bundling in with the given flags and binary fails in one line naming text, and writes nothing.
#define BUNDLE_FAILS(in, text, ...)                                                                                  \
    do {                                                                                                             \
        struct test_child child_;                                                                                    \
        BUNDLE(&child_, in, __VA_ARGS__);                                                                            \
        CHECK(failed_in_one_line(&child_, 1));                                                                       \
        if (!strstr(child_.output, (text))) printf("    no \"%s\" in it\n", (text));                                 \
        CHECK(strstr(child_.output, (text)));                                                                        \
        CHECK(!exists((in).out));                                                                                    \
    } while (0)

// Bundles the game in, checking cogtool exits with 0.
#define BUNDLE_OK(in, ...)                                                                                           \
    do {                                                                                                             \
        struct test_child child_;                                                                                    \
        BUNDLE(&child_, in, __VA_ARGS__);                                                                            \
        if (child_.exit_code != 0) printf("    %s", child_.output);                                                  \
        CHECK_EQ_INT(0, child_.exit_code);                                                                           \
    } while (0)

// ---- what the app holds, read on every host

// Each key of the Info.plist: its value as the plist's XML has it, and as plutil reads it.
typedef struct plist_key {
    const char *key, *xml, *raw;
} plist_key;

static const plist_key plist_keys[] = {
    {"CFBundleIdentifier", "<string>com.example.tomandjerry</string>", "com.example.tomandjerry"},
    {"CFBundleName", "<string>Tom &amp; Jerry</string>", "Tom & Jerry"},
    {"CFBundleDisplayName", "<string>Tom &amp; Jerry</string>", "Tom & Jerry"},
    {"CFBundlePackageType", "<string>APPL</string>", "APPL"},
    {"CFBundleShortVersionString", "<string>1.2.3</string>", "1.2.3"},
    {"CFBundleVersion", "<string>1.2.3</string>", "1.2.3"},
    {"CFBundleInfoDictionaryVersion", "<string>6.0</string>", "6.0"},
    {"CFBundleIconFile", "<string>AppIcon</string>", "AppIcon"},
    {"LSApplicationCategoryType", "<string>public.app-category.puzzle-games</string>",
     "public.app-category.puzzle-games"},
    {"LSMinimumSystemVersion", "<string>13.0</string>", "13.0"},
    {"NSHighResolutionCapable", "<true/>", "true"},
};
constexpr size_t plist_key_count = sizeof plist_keys / sizeof *plist_keys;

// The icon's images, in order: their types and sizes, an iconset's ten.
static const struct {
    char type[5];
    int size;
} icns_images[] = {{"icp4", 16}, {"icp5", 32}, {"ic11", 32},  {"ic12", 64},  {"ic07", 128},
                   {"ic13", 256}, {"ic08", 256}, {"ic14", 512}, {"ic09", 512}, {"ic10", 1024}};

// Checks the .icns at path: its header and length, then each image in turn, a PNG of its size.
static void check_icns(const char *path) {
    size_t size;
    uint8_t *icns = read_file(path, &size);
    CHECK(icns && size >= 8);
    CHECK(memcmp(icns, "icns", 4) == 0);
    CHECK_EQ_UINT(size, read_be32(icns + 4));
    size_t at = 8;
    for (size_t i = 0; i < sizeof icns_images / sizeof *icns_images; i++) {
        CHECK(at + 8 + 24 <= size);
        CHECK(memcmp(icns + at, icns_images[i].type, 4) == 0);
        uint32_t length = read_be32(icns + at + 4);
        CHECK(length >= 8 + 24 && at + length <= size);
        const uint8_t *png = icns + at + 8;
        CHECK(memcmp(png, "\x89PNG\r\n\x1a\n", 8) == 0 && memcmp(png + 12, "IHDR", 4) == 0);
        CHECK_EQ_UINT(icns_images[i].size, read_be32(png + 16));
        CHECK_EQ_UINT(icns_images[i].size, read_be32(png + 20));
        at += length;
    }
    CHECK_EQ_UINT(size, at);
    free(icns);
}

// Whether the code at copy is the one at original: byte for byte, unless on a Mac, where signing it changed it.
static bool same_code(const char *original, const char *copy) {
#if defined(__APPLE__)
    (void)original;
    return exists(copy);
#else
    return same_file(original, copy);
#endif
}

// Checks the app in holds: the game as its executable, named executable, and the library beside it where given;
// the files, the notices and the icon in Resources; and the Info.plist with every key.
static void check_app(const inputs *in, const char *executable, const char *library) {
    path_buffer name;
    snprintf(name, sizeof name, "Contents/MacOS/%s", executable);
    CHECK(same_code(in->game, in_app(in, name)));
#if !defined(_WIN32)
    struct stat info;
    CHECK(stat(in_app(in, name), &info) == 0 && (info.st_mode & 0111) == 0111);
#endif
    if (library) CHECK(same_code(library, in_app(in, "Contents/MacOS/libcog.dylib")));
    else CHECK(!exists(in_app(in, "Contents/MacOS/libcog.dylib")));
    CHECK(holds(in_app(in, "Contents/Resources/level.txt"), level_text, sizeof level_text - 1));
    CHECK(holds(in_app(in, "Contents/Resources/sub/data.bin"), "\x00\x01\x02", 3));
    CHECK(holds(in_app(in, "Contents/Resources/NOTICES.txt"), notices_text, sizeof notices_text - 1));
    check_icns(in_app(in, "Contents/Resources/AppIcon.icns"));

    size_t size;
    char *plist = (char *)read_file(in_app(in, "Contents/Info.plist"), &size);
    CHECK(plist);
    plist = realloc(plist, size + 1);
    plist[size] = '\0';
    char entry[256];
    snprintf(entry, sizeof entry, "<key>CFBundleExecutable</key><string>%s</string>", executable);
    CHECK(strstr(plist, entry));
    for (size_t i = 0; i < plist_key_count; i++) {
        snprintf(entry, sizeof entry, "<key>%s</key>%s", plist_keys[i].key, plist_keys[i].xml);
        if (!strstr(plist, entry)) printf("    no %s in the Info.plist\n", entry);
        CHECK(strstr(plist, entry));
    }
    free(plist);
}

// The game the tests bundle: on a Mac, the one the build passes, linked dynamically where dynamic, else statically;
// elsewhere a fake one, loading libcog.dylib where dynamic. NULL on a Mac without the build's.
static const char *game(bool dynamic) {
#if defined(__APPLE__)
    return test_arg(dynamic ? 4 : 3);
#else
    return fake_game(dynamic ? "@rpath/libcog.dylib" : nullptr);
#endif
}

#define NEEDS_GAME(path)                                                                                             \
    do {                                                                                                             \
        if (!(path)) SKIP("no game given: zig build test passes the game its macOS bundles are made of");            \
    } while (0)

// ---- every host

SCRATCH_TEST(bundle_macos_refuses_notarize_without_sign_a_binary_not_arm64_mach_o_and_a_category_outside_apples) {
    inputs in = make_inputs("out", fake_game(nullptr), nullptr);
    BUNDLE_FAILS(in, "--notarize", "--notarize", "my-profile", in.game);
    BUNDLE_FAILS(in, "--category public.app-category.games", "--category", "public.app-category.games", in.game);

    const char *text = in_scratch("text game");
    CHECK(write_file(text, "#!/bin/sh\n", 10));
    BUNDLE_FAILS(in, "text game: not an arm64 Mach-O executable", text);
    const char *intel = in_scratch("intel game");
    CHECK(write_macho(intel, macho_x86_64, macho_execute, macho_macos, nullptr));
    BUNDLE_FAILS(in, "intel game: not an arm64 Mach-O executable: a Mach-O for x86_64", intel);
    const char *library = in_scratch("libgame.dylib");
    CHECK(write_macho(library, macho_arm64, macho_dylib, macho_macos, nullptr));
    BUNDLE_FAILS(in, "libgame.dylib: not an arm64 Mach-O executable", library);
    const char *universal = in_scratch("universal game");
    CHECK(write_file(universal, "\xca\xfe\xba\xbe\x00\x00\x00\x02", 8));
    BUNDLE_FAILS(in, "universal game: not an arm64 Mach-O executable: a universal binary", universal);
    const char *cut = in_scratch("cut game");
    CHECK(write_file(cut, "\xcf\xfa\xed\xfe\x0c\x00\x00\x01", 8));
    BUNDLE_FAILS(in, "cut game: not an arm64 Mach-O executable", cut);
}

SCRATCH_TEST(bundle_macos_refuses_a_game_loading_libcog_without_the_zips_and_an_icns_in_the_icons_place) {
    inputs in = make_inputs("out", fake_game("@rpath/libcog.dylib"), nullptr);
    BUNDLE_FAILS(in, "lib/libcog.dylib", in.game);

    in = make_inputs("out", fake_game(nullptr), nullptr);
    CHECK(write_file(in_scratch("files/AppIcon.icns"), "icns", 4));
    BUNDLE_FAILS(in, "AppIcon.icns", in.game);
}

SCRATCH_TEST(the_app_holds_the_game_its_files_the_notices_the_icon_and_the_info_plist_replacing_the_one_there) {
    inputs in = make_inputs("out", game(false), nullptr);
    NEEDS_GAME(in.game);
    // An app there already, and something else beside it.
    make_folder(in.out);
    make_folder(in.app);
    CHECK(write_file(in_app(&in, "stale.txt"), "stale", 5));
    path_buffer beside;
    snprintf(beside, sizeof beside, "%s/beside.txt", in.out);
    CHECK(write_file(beside, "kept", 4));

    BUNDLE_OK(in, "--category", "puzzle-games", in.game);
    check_app(&in, base_name(in.game), nullptr);
    CHECK(!exists(in_app(&in, "stale.txt")));
    CHECK(holds(beside, "kept", 4));
}

SCRATCH_TEST(off_a_mac_the_app_is_written_unsigned_with_a_warning_and_sign_is_refused) {
#if defined(__APPLE__)
    SKIP("on a Mac the app is signed");
#else
    const char *library = in_scratch("libcog.dylib");
    CHECK(write_file(library, "a library", 9));
    inputs in = make_inputs("out", game(true), library);
    struct test_child child;
    BUNDLE(&child, in, "--category", "puzzle-games", in.game);
    CHECK_EQ_INT(0, child.exit_code);
    const char *newline = strchr(child.output, '\n');
    CHECK(newline && newline[1] == '\0');
    CHECK(strncmp(child.output, "cogtool: warning: ", 18) == 0);
    CHECK(strstr(child.output, GAME_NAME ".app is unsigned"));
    check_app(&in, "game", in_scratch("cog/lib/libcog.dylib"));
    CHECK(!exists(in_app(&in, "Contents/_CodeSignature/CodeResources")));

    in = make_inputs("refused", game(false), nullptr);
    BUNDLE_FAILS(in, "--sign Developer ID Application: Example", "--sign", "Developer ID Application: Example",
                 in.game);
    BUNDLE_FAILS(in, "--sign", "--sign", "Example", "--notarize", "my-profile", in.game);
#endif
}

// ---- --plugin-files

// Writes a plugin's folder: a library for every Mac and one for its CPU, copied from the one at source, and a file in
// every part of res/, with those of another system.
static const char *make_plugin(const char *source) {
    copy_to_scratch("plugin/macos/lib/libother.dylib", source);
    copy_to_scratch("plugin/macos-aarch64/lib/libstore.dylib", source);
    write_scratch("plugin/linux-x86_64/lib/libstore.so", "linux's");
    write_scratch("plugin/all/res/licenses/store.txt", "every system's");
    write_scratch("plugin/macos/res/macos.txt", "macos's");
    // Named as a library is, in a place of its own.
    write_scratch("plugin/macos-aarch64/res/libstore.dylib", "no library");
    write_scratch("plugin/linux/res/linux.txt", "linux's");
    return in_scratch("plugin");
}

// Checks the app holds what make_plugin's folder has for it, its libraries those at source.
static void check_plugin(const inputs *in, const char *source) {
    CHECK(same_code(source, in_app(in, "Contents/Frameworks/libother.dylib")));
    CHECK(same_code(source, in_app(in, "Contents/Frameworks/libstore.dylib")));
    CHECK(has_text(in_app(in, "Contents/Resources/licenses/store.txt"), "every system's"));
    CHECK(has_text(in_app(in, "Contents/Resources/macos.txt"), "macos's"));
    CHECK(has_text(in_app(in, "Contents/Resources/libstore.dylib"), "no library"));
    CHECK(!exists(in_app(in, "Contents/Frameworks/libstore.so")));
    CHECK(!exists(in_app(in, "Contents/Resources/linux.txt")));
}

// The library the tests' plugin carries: on a Mac, the one the build passes, since codesign signs only real code;
// elsewhere a stand-in. NULL on a Mac without the build's.
static const char *plugin_library(void) {
#if defined(__APPLE__)
    return test_arg(5);
#else
    return write_scratch("a library", "a stand-in");
#endif
}

SCRATCH_TEST(the_apps_frameworks_hold_the_plugin_files_libraries_and_its_resources_their_res) {
    inputs in = make_inputs("out", game(false), nullptr);
    NEEDS_GAME(in.game);
    const char *library = plugin_library();
    BUNDLE_OK(in, "--category", "puzzle-games", "--plugin-files", make_plugin(library), in.game);
    check_app(&in, base_name(in.game), nullptr);
    check_plugin(&in, library);

    // None without a library.
    in = make_inputs("without", in.game, nullptr);
    CHECK(write_scratch("resources/all/res/font.txt", "a font"));
    BUNDLE_OK(in, "--plugin-files", in_scratch("resources"), in.game);
    CHECK(has_text(in_app(&in, "Contents/Resources/font.txt"), "a font"));
    CHECK(!exists(in_app(&in, "Contents/Frameworks")));
}

SCRATCH_TEST(bundle_macos_refuses_a_plugin_library_brought_twice_in_either_case_and_a_res_file_in_the_icons_place) {
    inputs in = make_inputs("out", fake_game(nullptr), nullptr);
    const char *one = write_scratch("first/macos/lib/libstore.dylib", "one");
    const char *two = write_scratch("second/macos-aarch64/lib/libStore.dylib", "two");
    char text[2 * sizeof(path_buffer) + 64];
    snprintf(text, sizeof text, "%s: in the place of %s in the bundle; keep one", two, one);
    BUNDLE_FAILS(in, text, "--plugin-files", in_scratch("first"), "--plugin-files", in_scratch("second"), in.game);
    CHECK(write_scratch("icon/all/res/AppIcon.icns", "icns"));
    BUNDLE_FAILS(in, "AppIcon.icns: in the place of AppIcon.icns, which", "--plugin-files", in_scratch("icon"),
                 in.game);
}

SCRATCH_TEST(a_mac_game_using_steams_plugin_needs_steams_library_in_its_frameworks) {
    static const char needs[] = "no --plugin-files folder holds Steam's library, libsteam_api.dylib; copy it from the "
                                "Steamworks SDK into macos-aarch64/lib/ of one";
    const char *library = write_scratch("libcog.dylib", "a library");
    // Linked statically, a game holds the mark, and dynamically it imports the register function.
    inputs in = make_inputs("out", fake_game(nullptr), nullptr);
    CHECK(add_steam_mark(in.game));
    BUNDLE_FAILS(in, needs, in.game);
    in = make_inputs("out", fake_game("@rpath/libcog.dylib"), library);
    CHECK(add_import(in.game, "cog_storefront_steam_register"));
    BUNDLE_FAILS(in, needs, in.game);
    // Its symbols' names cut short.
    size_t size;
    uint8_t *bytes = read_file(in.game, &size);
    CHECK(bytes);
    const char *cut = in_scratch("cut game");
    bool written = write_file(cut, bytes, size - 1);
    free(bytes);
    CHECK(written);
    BUNDLE_FAILS(in, "cut game: not an arm64 Mach-O executable: its symbol table is cut short", cut);
    // Beside the files, where the game does not look for it, it is not there.
    CHECK(write_scratch("resources/all/res/libsteam_api.dylib", "a stand-in"));
    BUNDLE_FAILS(in, needs, "--plugin-files", in_scratch("resources"), in.game);

#if !defined(__APPLE__)
    // On a Mac, the build's game shows it, below, since codesign signs only real code.
    CHECK(write_scratch("plugin/macos-aarch64/lib/libsteam_api.dylib", "a stand-in"));
    BUNDLE_OK(in, "--plugin-files", in_scratch("plugin"), in.game);
    CHECK(has_text(in_app(&in, "Contents/Frameworks/libsteam_api.dylib"), "a stand-in"));
    // Another function, its name holding the register function's.
    in = make_inputs("another", fake_game("@rpath/libcog.dylib"), library);
    CHECK(add_import(in.game, "my_cog_storefront_steam_register"));
    BUNDLE_OK(in, in.game);
#endif
}

// ---- on a Mac, with Apple's tools

SCRATCH_TEST(plutil_accepts_the_info_plist_and_reads_back_each_key) {
    ON_A_MAC();
    inputs in = make_inputs("out", game(false), nullptr);
    NEEDS_GAME(in.game);
    BUNDLE_OK(in, "--category", "puzzle-games", in.game);
    const char *info = in_app(&in, "Contents/Info.plist");
    struct test_child child;
    APPLE(&child, "/usr/bin/plutil", "-lint", info);
    CHECK_EQ_INT(0, child.exit_code);
    for (size_t i = 0; i < plist_key_count + 1; i++) {
        const char *key = i < plist_key_count ? plist_keys[i].key : "CFBundleExecutable";
        const char *raw = i < plist_key_count ? plist_keys[i].raw : base_name(in.game);
        CHECK(plutil_reads(info, key, raw));
    }
}

SCRATCH_TEST(iconutil_turns_the_icns_into_an_iconsets_ten_pngs_each_of_its_size) {
    ON_A_MAC();
    inputs in = make_inputs("out", game(false), nullptr);
    NEEDS_GAME(in.game);
    BUNDLE_OK(in, in.game);
    const char *iconset = in_scratch("AppIcon.iconset");
    struct test_child child;
    APPLE(&child, "/usr/bin/iconutil", "-c", "iconset", "-o", iconset,
          in_app(&in, "Contents/Resources/AppIcon.icns"));
    CHECK_EQ_INT(0, child.exit_code);
    static const struct {
        const char *name;
        uint32_t size;
    } pngs[] = {
        {"icon_16x16.png", 16},       {"icon_16x16@2x.png", 32},   {"icon_32x32.png", 32},
        {"icon_32x32@2x.png", 64},    {"icon_128x128.png", 128},   {"icon_128x128@2x.png", 256},
        {"icon_256x256.png", 256},    {"icon_256x256@2x.png", 512}, {"icon_512x512.png", 512},
        {"icon_512x512@2x.png", 1024},
    };
    for (size_t i = 0; i < sizeof pngs / sizeof *pngs; i++) {
        path_buffer path;
        snprintf(path, sizeof path, "%s/%s", iconset, pngs[i].name);
        size_t size;
        uint8_t *png = read_file(path, &size);
        if (!png) printf("    no %s\n", pngs[i].name);
        CHECK(png && size >= 24 && memcmp(png + 12, "IHDR", 4) == 0);
        CHECK_EQ_UINT(pngs[i].size, read_be32(png + 16));
        CHECK_EQ_UINT(pngs[i].size, read_be32(png + 20));
        free(png);
    }
}

SCRATCH_TEST(codesign_accepts_the_ad_hoc_app_and_rejects_it_once_a_file_in_resources_changes) {
    ON_A_MAC();
    inputs in = make_inputs("out", game(false), nullptr);
    NEEDS_GAME(in.game);
    BUNDLE_OK(in, in.game);
    struct test_child child;
    APPLE(&child, "/usr/bin/codesign", "--verify", "--strict", in.app);
    CHECK_EQ_INT(0, child.exit_code);
    APPLE(&child, "/usr/bin/codesign", "-dv", in.app);
    CHECK(strstr(child.output, "Signature=adhoc"));
    CHECK(write_file(in_app(&in, "Contents/Resources/level.txt"), "changed", 7));
    APPLE(&child, "/usr/bin/codesign", "--verify", "--strict", in.app);
    CHECK(child.exit_code != 0);
}

SCRATCH_TEST(codesign_accepts_an_app_with_plugin_libraries_each_signed_ad_hoc_and_rejects_it_once_one_changes) {
    ON_A_MAC();
    inputs in = make_inputs("out", game(false), nullptr);
    NEEDS_GAME(in.game);
    BUNDLE_OK(in, "--plugin-files", make_plugin(plugin_library()), in.game);
    struct test_child child;
    APPLE(&child, "/usr/bin/codesign", "--verify", "--deep", "--strict", in.app);
    if (child.exit_code != 0) printf("    %s", child.output);
    CHECK_EQ_INT(0, child.exit_code);
    static const char *const libraries[] = {"Contents/Frameworks/libother.dylib", "Contents/Frameworks/libstore.dylib"};
    for (size_t i = 0; i < sizeof libraries / sizeof *libraries; i++) {
        APPLE(&child, "/usr/bin/codesign", "--verify", "--strict", in_app(&in, libraries[i]));
        CHECK_EQ_INT(0, child.exit_code);
        // Signed by codesign, not by the linker, whose signature has linker-signed among its flags.
        APPLE(&child, "/usr/bin/codesign", "-dv", in_app(&in, libraries[i]));
        CHECK(strstr(child.output, "Signature=adhoc") && !strstr(child.output, "linker-signed"));
    }
    CHECK(write_file(in_app(&in, libraries[1]), "changed", 7));
    APPLE(&child, "/usr/bin/codesign", "--verify", "--deep", "--strict", in.app);
    CHECK(child.exit_code != 0);
}

// Checks the code at path has the two entitlements Valve asks for, and no other, where has; else none at all.
static void check_entitlements(const char *path, bool has) {
    struct test_child child;
    if (!has) {
        APPLE(&child, "/usr/bin/codesign", "-d", "--entitlements", "-", "--xml", path);
        CHECK_EQ_INT(0, child.exit_code);
        if (strstr(child.output, "<key>")) printf("    %s: %s\n", path, child.output);
        CHECK(!strstr(child.output, "<key>"));
        return;
    }
    const char *signed_with = in_scratch("signed.plist"), *valves = in_scratch("valves.plist");
    APPLE(&child, "/usr/bin/codesign", "-d", "--entitlements", signed_with, "--xml", path);
    CHECK_EQ_INT(0, child.exit_code);
    plist p = plist_begin();
    plist_bool(&p, "com.apple.security.cs.allow-dyld-environment-variables", true);
    plist_bool(&p, "com.apple.security.cs.disable-library-validation", true);
    plist_write(&p, valves);
    // Both as plutil writes them, their keys sorted.
    APPLE(&child, "/usr/bin/plutil", "-convert", "xml1", signed_with, valves);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK(same_file(valves, signed_with));
}

// --sign takes - as codesign does, for ad hoc, so no keychain is needed. Steam's library is stood in for by the
// tests' own.
SCRATCH_TEST(with_sign_the_builds_mac_game_using_steams_plugin_gets_valves_entitlements_and_no_other_app_does) {
    ON_A_MAC();
    const struct {
        const char *out, *game, *library;
        bool uses_steam;
    } games[] = {
        {"steam static", test_arg(6), nullptr, true},
        {"steam dynamic", test_arg(7), test_arg(5), true},
        {"static", test_arg(3), nullptr, false},
        {"dynamic", test_arg(4), test_arg(5), false},
    };
    for (size_t i = 0; i < sizeof games / sizeof *games; i++) {
        inputs in = make_inputs(games[i].out, games[i].game, games[i].library);
        NEEDS_GAME(in.game);
        // The dynamic libcog holds the mark for every game, and asks nothing of one that does not use the plugin.
        if (games[i].uses_steam) BUNDLE_FAILS(in, "no --plugin-files folder holds Steam's library", in.game);
        else BUNDLE_OK(in, in.game);
        CHECK(copy_to_scratch("plugin/macos-aarch64/lib/libsteam_api.dylib", plugin_library()));
        BUNDLE_OK(in, "--sign", "-", "--plugin-files", in_scratch("plugin"), in.game);
        struct test_child child;
        APPLE(&child, "/usr/bin/codesign", "--verify", "--deep", "--strict", in.app);
        if (child.exit_code != 0) printf("    %s", child.output);
        CHECK_EQ_INT(0, child.exit_code);
        APPLE(&child, "/usr/bin/codesign", "-dvv", in.app);
        CHECK(strstr(child.output, "runtime"));
        check_entitlements(in.app, games[i].uses_steam);
        check_entitlements(in_app(&in, "Contents/Frameworks/libsteam_api.dylib"), false);
        // Without --sign, ad hoc and with no hardened runtime, the app needs none.
        BUNDLE_OK(in, "--plugin-files", in_scratch("plugin"), in.game);
        check_entitlements(in.app, false);
    }
}

// Bundles the game, linked dynamically where dynamic, runs it from Contents/MacOS, windowless, and checks it read the
// files' level.txt and NOTICES.txt from Contents/Resources.
static void bundle_and_run(bool dynamic) {
    const char *library = dynamic ? test_arg(5) : nullptr;
    inputs in = make_inputs("out", game(dynamic), library);
    NEEDS_GAME(in.game);
    BUNDLE_OK(in, "--category", "puzzle-games", in.game);
    check_app(&in, base_name(in.game), library);
    struct test_child child;
    APPLE(&child, "/usr/bin/codesign", "--verify", "--strict", in.app);
    CHECK_EQ_INT(0, child.exit_code);

    path_buffer executable;
    snprintf(executable, sizeof executable, "Contents/MacOS/%s", base_name(in.game));
    APPLE(&child, in_app(&in, executable));
    if (child.exit_code != 0) printf("    %s", child.output);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK(strstr(child.output, "level.txt: " "the first level" "\n"));
    CHECK(strstr(child.output, "NOTICES.txt: " "cog's licence, and every notice inside the libraries" "\n"));
}

SCRATCH_TEST(the_bundled_game_reads_a_files_file_and_the_notices_through_the_disk_at_contents_resources) {
    ON_A_MAC();
    bundle_and_run(false);
}

SCRATCH_TEST(linked_dynamically_the_bundled_game_finds_libcog_dylib_beside_it_in_contents_macos) {
    ON_A_MAC();
    bundle_and_run(true);
}

SCRATCH_TEST(the_plist_writer_nests_dicts_and_arrays_and_escapes_text_as_plutil_reads_them) {
    ON_A_MAC();
    const char *path = in_scratch("Info.plist");
    plist p = plist_begin();
    plist_string(&p, "Name", "<A & B>");
    plist_open(&p, "List", "array");
    plist_string(&p, nullptr, "first");
    plist_string(&p, nullptr, "second");
    plist_close(&p, "array");
    plist_open(&p, "Nested", "dict");
    plist_bool(&p, "Yes", true);
    plist_bool(&p, "No", false);
    plist_close(&p, "dict");
    plist_write(&p, path);

    static const struct {
        const char *key, *raw;
    } expected[] = {{"Name", "<A & B>"}, {"List.1", "second"}, {"Nested.Yes", "true"}, {"Nested.No", "false"}};
    struct test_child child;
    APPLE(&child, "/usr/bin/plutil", "-lint", path);
    CHECK_EQ_INT(0, child.exit_code);
    for (size_t i = 0; i < sizeof expected / sizeof *expected; i++)
        CHECK(plutil_reads(path, expected[i].key, expected[i].raw));
}

// ---- --sign, on GitHub Actions' macOS runner alone

SCRATCH_TEST(sign_with_a_self_signed_identity_in_a_temporary_keychain_signs_with_the_hardened_runtime) {
    ON_A_MAC();
    NEEDS_A_DISPOSABLE_RUNNER();
    CHECK(make_signer());
    inputs in = make_inputs("out", game(true), test_arg(5));
    NEEDS_GAME(in.game);
    BUNDLE_OK(in, "--sign", SIGNER, "--plugin-files", make_plugin(plugin_library()), in.game);
    // Its flags at the first verbosity, its authorities at the second.
    struct test_child child;
    APPLE(&child, "/usr/bin/codesign", "-dvv", in.app);
    if (!strstr(child.output, "(runtime)")) printf("    %s", child.output);
    CHECK(strstr(child.output, "(runtime)"));
    CHECK(strstr(child.output, "Authority=" SIGNER));
    static const char *const libraries[] = {"Contents/MacOS/libcog.dylib", "Contents/Frameworks/libother.dylib",
                                            "Contents/Frameworks/libstore.dylib"};
    for (size_t i = 0; i < sizeof libraries / sizeof *libraries; i++) {
        APPLE(&child, "/usr/bin/codesign", "-dvv", in_app(&in, libraries[i]));
        CHECK(strstr(child.output, "(runtime)"));
        CHECK(strstr(child.output, "Authority=" SIGNER));
    }
    APPLE(&child, "/usr/bin/codesign", "--verify", "--deep", "--strict", in.app);
    if (child.exit_code != 0) printf("    %s", child.output);
    CHECK_EQ_INT(0, child.exit_code);
}
