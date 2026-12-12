// cogtool bundle macos (architecture.md, Shipping: macOS), through its command line: its refusals and the .app's
// layout on every host; off a Mac, the app unsigned with a warning; on a Mac, Apple's own tools reading what it wrote,
// and the bundled game run from Contents/MacOS. The build passes, after cogtool's arguments, the game linked
// statically and dynamically, then libcog.dylib, on macOS alone.

// getenv and stat, which glibc declares under -std=c23 only when asked, before the first header.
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

// A bundle into out, of game, from a cog zip's folder holding NOTICES.txt, and lib/libcog.dylib copied from library
// where given, and a files folder holding level.txt and sub/data.bin.
static inputs make_inputs(const char *out, const char *game, const char *library) {
    inputs in = {in_scratch(out), in_scratch("cog/"), in_scratch("files/"), game};
    write_file(in_scratch("cog/NOTICES.txt"), notices_text, sizeof notices_text - 1);
    if (library) {
        in_scratch("cog/lib/");
        size_t size;
        uint8_t *bytes = read_file(library, &size);
        if (bytes) write_file(in_scratch("cog/lib/libcog.dylib"), bytes, size);
        free(bytes);
    }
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
    return write_macho(path, macho_arm64, macho_execute, library) ? path : nullptr;
}

// The path of name inside the app.
static const char *in_app(const inputs *in, const char *name) {
    static path_buffer paths[8];
    static int next;
    char *path = paths[next++ % 8];
    snprintf(path, sizeof(path_buffer), "%s/%s", in->app, name);
    return path;
}

// Whether the file at path holds exactly the size bytes.
static bool holds(const char *path, const void *bytes, size_t size) {
    size_t got;
    uint8_t *read = read_file(path, &got);
    bool same = read && got == size && memcmp(read, bytes, size) == 0;
    if (!same) printf("    %s does not hold what it should\n", path);
    free(read);
    return same;
}

// Whether the files at a and b hold the same bytes.
static bool same_file(const char *a, const char *b) {
    size_t size;
    uint8_t *bytes = read_file(a, &size);
    bool same = bytes && holds(b, bytes, size);
    free(bytes);
    return same;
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

static uint32_t be32(const uint8_t *at) {
    return (uint32_t)at[0] << 24 | (uint32_t)at[1] << 16 | (uint32_t)at[2] << 8 | (uint32_t)at[3];
}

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
    CHECK_EQ_UINT(size, be32(icns + 4));
    size_t at = 8;
    for (size_t i = 0; i < sizeof icns_images / sizeof *icns_images; i++) {
        CHECK(at + 8 + 24 <= size);
        CHECK(memcmp(icns + at, icns_images[i].type, 4) == 0);
        uint32_t length = be32(icns + at + 4);
        CHECK(length >= 8 + 24 && at + length <= size);
        const uint8_t *png = icns + at + 8;
        CHECK(memcmp(png, "\x89PNG\r\n\x1a\n", 8) == 0 && memcmp(png + 12, "IHDR", 4) == 0);
        CHECK_EQ_UINT(icns_images[i].size, be32(png + 16));
        CHECK_EQ_UINT(icns_images[i].size, be32(png + 20));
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
    CHECK(write_macho(intel, macho_x86_64, macho_execute, nullptr));
    BUNDLE_FAILS(in, "intel game: not an arm64 Mach-O executable: a Mach-O for x86_64", intel);
    const char *library = in_scratch("libgame.dylib");
    CHECK(write_macho(library, macho_arm64, macho_dylib, nullptr));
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

// ---- on a Mac, with Apple's tools

#if defined(__APPLE__)
#define ON_A_MAC()
#else
#define ON_A_MAC() SKIP("Apple's tools run on a Mac alone")
#endif

// Runs one of Apple's tools, at its path, with its arguments, into *child.
#define APPLE(child, ...)                                                                                            \
    do {                                                                                                             \
        const char *argv_[] = {__VA_ARGS__, nullptr};                                                                \
        RUN_PROGRAM(argv_, (child));                                                                                 \
    } while (0)

// Checks plutil reads key from the plist at path as raw.
static void check_plutil_reads(const char *path, const char *key, const char *raw) {
    struct test_child child;
    APPLE(&child, "/usr/bin/plutil", "-extract", key, "raw", "-o", "-", path);
    CHECK_EQ_INT(0, child.exit_code);
    char *newline = strchr(child.output, '\n');
    if (newline) *newline = '\0';
    CHECK_EQ_STR(raw, child.output);
}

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
        check_plutil_reads(info, key, raw);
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
        CHECK_EQ_UINT(pngs[i].size, be32(png + 16));
        CHECK_EQ_UINT(pngs[i].size, be32(png + 20));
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
    for (size_t i = 0; i < sizeof expected / sizeof *expected; i++) check_plutil_reads(path, expected[i].key, expected[i].raw);
}

// ---- --sign, on GitHub Actions' macOS runner alone

// The identity --sign's test signs with, self-signed for code signing.
#define SIGNER "cogtool test signer"

static const char signer_config[] = "[req]\n"
                                    "distinguished_name = dn\n"
                                    "x509_extensions = ext\n"
                                    "prompt = no\n"
                                    "[dn]\n"
                                    "CN = " SIGNER "\n"
                                    "[ext]\n"
                                    "basicConstraints = critical,CA:false\n"
                                    "keyUsage = critical,digitalSignature\n"
                                    "extendedKeyUsage = critical,codeSigning\n";

// The user's keychain search list as it was before the test, restored after it.
static path_buffer search_list[16];
static int search_list_count;

// Reads the user's keychain search list into search_list: security prints each keychain on its line, quoted.
static bool read_search_list(void) {
    struct test_child child;
    const char *argv[] = {"/usr/bin/security", "list-keychains", "-d", "user", nullptr};
    if (!test_run_program(argv, &child, __FILE__, __LINE__) || child.exit_code != 0) return false;
    search_list_count = 0;
    for (const char *at = child.output; (at = strchr(at, '"')) && search_list_count < 16;) {
        const char *end = strchr(at + 1, '"');
        if (!end) break;
        snprintf(search_list[search_list_count++], sizeof(path_buffer), "%.*s", (int)(end - at - 1), at + 1);
        at = end + 1;
    }
    return search_list_count > 0;
}

// Sets the user's keychain search list to first, where given, then search_list.
static void set_search_list(const char *first) {
    const char *argv[24] = {"/usr/bin/security", "list-keychains", "-d", "user", "-s"};
    int count = 5;
    if (first) argv[count++] = first;
    for (int i = 0; i < search_list_count; i++) argv[count++] = search_list[i];
    struct test_child child;
    if (test_run_program(argv, &child, __FILE__, __LINE__) && child.exit_code != 0) printf("    %s", child.output);
}

// Makes the self-signed identity in a new keychain at keychain, puts it on the search list, and signs the app with it.
static void sign_with_a_keychain(const char *keychain) {
    const char *config = in_scratch("signer.cnf"), *key = in_scratch("signer.key"), *cert = in_scratch("signer.pem"),
               *p12 = in_scratch("signer.p12");
    CHECK(write_file(config, signer_config, sizeof signer_config - 1));
    struct test_child child;
    APPLE(&child, "/usr/bin/openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-keyout", key, "-out", cert,
          "-days", "2", "-config", config);
    CHECK_EQ_INT(0, child.exit_code);
    APPLE(&child, "/usr/bin/openssl", "pkcs12", "-export", "-inkey", key, "-in", cert, "-out", p12, "-passout",
          "pass:cogtool");
    CHECK_EQ_INT(0, child.exit_code);
    APPLE(&child, "/usr/bin/security", "create-keychain", "-p", "cogtool", keychain);
    CHECK_EQ_INT(0, child.exit_code);
    set_search_list(keychain);
    APPLE(&child, "/usr/bin/security", "unlock-keychain", "-p", "cogtool", keychain);
    CHECK_EQ_INT(0, child.exit_code);
    APPLE(&child, "/usr/bin/security", "import", p12, "-k", keychain, "-P", "cogtool", "-T", "/usr/bin/codesign");
    CHECK_EQ_INT(0, child.exit_code);
    APPLE(&child, "/usr/bin/security", "set-key-partition-list", "-S", "apple-tool:,apple:,codesign:", "-s", "-k",
          "cogtool", keychain);
    CHECK_EQ_INT(0, child.exit_code);

    inputs in = make_inputs("out", game(true), test_arg(5));
    NEEDS_GAME(in.game);
    BUNDLE_OK(in, "--sign", SIGNER, in.game);
    // Its flags at the first verbosity, its authorities at the second.
    APPLE(&child, "/usr/bin/codesign", "-dvv", in.app);
    if (!strstr(child.output, "(runtime)")) printf("    %s", child.output);
    CHECK(strstr(child.output, "(runtime)"));
    CHECK(strstr(child.output, "Authority=" SIGNER));
    APPLE(&child, "/usr/bin/codesign", "-dvv", in_app(&in, "Contents/MacOS/libcog.dylib"));
    CHECK(strstr(child.output, "(runtime)"));
    CHECK(strstr(child.output, "Authority=" SIGNER));
}

SCRATCH_TEST(sign_with_a_self_signed_identity_in_a_temporary_keychain_signs_with_the_hardened_runtime) {
    ON_A_MAC();
    const char *actions = getenv("GITHUB_ACTIONS");
    if (!actions || strcmp(actions, "true") != 0)
        SKIP("it puts a temporary keychain on the user's search list, so it runs on GitHub Actions' disposable macOS "
             "runner alone");
    CHECK(read_search_list());
    path_buffer keychain;
    snprintf(keychain, sizeof keychain, "%s/cogtool.keychain-db", scratch_root);
    sign_with_a_keychain(keychain);
    // However it ended: the search list as it was, and the keychain gone.
    set_search_list(nullptr);
    struct test_child child;
    const char *argv[] = {"/usr/bin/security", "delete-keychain", keychain, nullptr};
    test_run_program(argv, &child, __FILE__, __LINE__);
}
