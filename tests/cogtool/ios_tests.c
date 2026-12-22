// cogtool bundle ios (architecture.md, Shipping: iOS): its refusals through its command line, which every host makes,
// and off a Mac its refusal to run at all; a profile's checks and the keychains' listing through cogtool's private
// header. On a Mac with Xcode, Apple's own tools read the app it writes, and a profile signed as Apple's are reads
// back. On GitHub Actions' disposable macOS runner alone, a device app is signed with a self-signed identity in a
// keychain of the test's own and a test profile made for it.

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

// The game's name, which names the app, with what XML escapes, and its id.
#define GAME_NAME "Tom & Jerry"
#define GAME_ID "com.example.tomandjerry"

// The team's prefix of the test profiles' app ids.
#define TEAM "ABCDE12345"

// Where a bundle is written, from what, and the app it makes.
typedef struct inputs {
    const char *out, *cog, *files, *game;
    path_buffer app;
} inputs;

// A bundle into out, of game, from a cog zip's folder holding NOTICES.txt, and a files folder holding level.txt and
// sub/data.bin.
static inputs make_inputs(const char *out, const char *game) {
    inputs in = {in_scratch(out), in_scratch("cog/"), in_scratch("files/"), game};
    write_file(in_scratch("cog/NOTICES.txt"), notices_text, sizeof notices_text - 1);
    write_file(in_scratch("files/level.txt"), level_text, sizeof level_text - 1);
    in_scratch("files/sub/");
    write_file(in_scratch("files/sub/data.bin"), "\x00\x01\x02", 3);
    snprintf(in.app, sizeof in.app, "%s/" GAME_NAME ".app", in.out);
    return in;
}

// A fake game at the scratch folder's name: an arm64 Mach-O executable's header, built for platform.
static const char *fake_game(const char *name, uint32_t platform) {
    const char *path = in_scratch(name);
    return write_macho(path, macho_arm64, macho_execute, platform, nullptr) ? path : nullptr;
}

// The path of name inside the app.
static const char *in_app(const inputs *in, const char *name) {
    static path_buffer paths[8];
    static int next;
    char *path = paths[next++ % 8];
    snprintf(path, sizeof(path_buffer), "%s/%s", in->app, name);
    return path;
}

// Runs cogtool bundle ios for in, with the given flags and the binary, into *child.
#define BUNDLE(child, in, ...)                                                                                       \
    COGTOOL(child, "bundle", "ios", "--out", (in).out, "--cog", (in).cog, "--name", GAME_NAME, "--id", GAME_ID,      \
            "--version", "1.2.3", "--files", (in).files, __VA_ARGS__)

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

// Bundles the game in, checking cogtool exits with 0 and writes nothing to its output.
#define BUNDLE_OK(in, ...)                                                                                           \
    do {                                                                                                             \
        struct test_child child_;                                                                                    \
        BUNDLE(&child_, in, __VA_ARGS__);                                                                            \
        if (child_.exit_code != 0 || child_.output[0]) printf("    %s", child_.output);                             \
        CHECK_EQ_INT(0, child_.exit_code);                                                                           \
        CHECK_EQ_STR("", child_.output);                                                                             \
    } while (0)

// ---- every host: the command line's refusals

SCRATCH_TEST(bundle_ios_refuses_profile_without_sign_sign_without_profile_and_either_with_simulator) {
    inputs in = make_inputs("out", fake_game("game", macho_ios));
    const char *simulator = fake_game("simulator game", macho_ios_simulator);
    const char *profile = in_scratch("game.mobileprovision");
    CHECK(write_file(profile, "a profile", 9));
    BUNDLE_FAILS(in, "--profile", "--profile", profile, in.game);
    BUNDLE_FAILS(in, "--sign Apple Development: Example needs --profile", "--sign", "Apple Development: Example",
                 in.game);
    BUNDLE_FAILS(in, "--sign Apple Development: Example: --simulator", "--simulator", "--sign",
                 "Apple Development: Example", "--profile", profile, simulator);
    BUNDLE_FAILS(in, "--profile", "--simulator", "--profile", profile, simulator);
    BUNDLE_FAILS(in, "--simulator: given twice", "--simulator", "--simulator", simulator);
    BUNDLE_FAILS(in, "--orientation sideways", "--orientation", "sideways", in.game);
    BUNDLE_FAILS(in, "--category games", "--category", "games", in.game);
    BUNDLE_FAILS(in, "--notarize", "--notarize", "my-profile", in.game);
}

SCRATCH_TEST(bundle_ios_refuses_a_simulator_build_for_a_device_and_the_reverse_naming_what_each_is_built_for) {
    inputs in = make_inputs("out", fake_game("device game", macho_ios));
    const char *simulator = fake_game("simulator game", macho_ios_simulator);
    BUNDLE_FAILS(in, "simulator game: built for the iOS Simulator; bundle it with --simulator", simulator);
    BUNDLE_FAILS(in, "device game: built for iOS devices; bundle it without --simulator", "--simulator", in.game);
    BUNDLE_FAILS(in, "mac game: built for macOS, not iOS", fake_game("mac game", macho_macos));
    BUNDLE_FAILS(in, "old game: built for no platform, not iOS", fake_game("old game", 0));

    const char *intel = in_scratch("intel game");
    CHECK(write_macho(intel, macho_x86_64, macho_execute, macho_ios_simulator, nullptr));
    BUNDLE_FAILS(in, "intel game: not an arm64 Mach-O executable: a Mach-O for x86_64", "--simulator", intel);
    const char *text = in_scratch("text game");
    CHECK(write_file(text, "#!/bin/sh\n", 10));
    BUNDLE_FAILS(in, "text game: not an arm64 Mach-O executable: not Mach-O", text);
    const char *dynamic = in_scratch("dynamic game");
    CHECK(write_macho(dynamic, macho_arm64, macho_execute, macho_ios, "@rpath/libcog.dylib"));
    BUNDLE_FAILS(in, "dynamic game: it loads libcog.dylib", dynamic);
}

SCRATCH_TEST(bundle_ios_refuses_a_file_in_the_place_of_one_it_writes_at_the_apps_root) {
    inputs in = make_inputs("out", fake_game("game", macho_ios));
    // A file of the files, and the place it is in, which the bundle writes.
    static const struct {
        const char *file, *place;
    } places[] = {
        {"game", "game"},
        {"Info.plist", "Info.plist"},
        {"Assets.car", "Assets.car"},
        {"AppIcon60x60@2x.png", "AppIcon60x60@2x.png"},
        {"embedded.mobileprovision", "embedded.mobileprovision"},
        {"_CodeSignature/CodeResources", "_CodeSignature"},
    };
    in_scratch("files/_CodeSignature/");
    for (size_t i = 0; i < sizeof places / sizeof *places; i++) {
        path_buffer path, text;
        snprintf(path, sizeof path, "%s/%s", in.files, places[i].file);
        snprintf(text, sizeof text, "in the place of %s, which the bundle writes beside the files", places[i].place);
        CHECK(write_file(path, "x", 1));
        BUNDLE_FAILS(in, text, in.game);
        system_remove(path);
    }
}

SCRATCH_TEST(bundle_ios_refuses_a_plugins_library_to_be_linked_statically_and_a_res_file_in_the_place_of_its_own) {
    inputs in = make_inputs("out", fake_game("game", macho_ios));
    const char *simulator = fake_game("simulator game", macho_ios_simulator), *plugin = in_scratch("plugin");
    static const char *const parts[] = {"all", "ios", "ios-aarch64"};
    for (size_t i = 0; i < sizeof parts / sizeof *parts; i++) {
        path_buffer name, text;
        snprintf(name, sizeof name, "plugin/%s/lib/libstore.a", parts[i]);
        const char *library = write_scratch(name, "a stand-in");
        CHECK(library);
        snprintf(text, sizeof text, "%s: bundle ios takes no library; link it statically into the game", library);
        BUNDLE_FAILS(in, text, "--plugin-files", plugin, in.game);
        BUNDLE_FAILS(in, text, "--plugin-files", plugin, "--simulator", simulator);
        system_remove(library);
    }
    // Another system's library is nothing to it. A Mac's disk takes the name in either case.
    CHECK(write_scratch("plugin/macos-aarch64/lib/libstore.dylib", "a stand-in"));
    const char *info = write_scratch("plugin/ios-aarch64/res/info.plist", "mine");
    BUNDLE_FAILS(in, "ios-aarch64/res/info.plist: in the place of Info.plist, which", "--plugin-files", plugin,
                 in.game);
    system_remove(info);
}

SCRATCH_TEST(off_a_mac_bundle_ios_is_refused_since_actool_and_codesign_come_with_xcode) {
#if defined(__APPLE__)
    SKIP("on a Mac, bundle ios runs");
#else
    inputs in = make_inputs("out", fake_game("game", macho_ios_simulator));
    BUNDLE_FAILS(in, "bundle ios runs on a Mac alone", "--simulator", in.game);
    in = make_inputs("device", fake_game("device game", macho_ios));
    BUNDLE_FAILS(in, "bundle ios runs on a Mac alone", in.game);
#endif
}

// ---- every host: the profile and the identity, through cogtool's private header

// The SHA-1 hashes of FIPS 180's examples, "abc" and two blocks' message, which the test profile's certificates hold
// as their bytes.
static const char abc_hash[] = "A9993E364706816ABA3E25717850C26C9CD0D89D";
static const char two_blocks_hash[] = "84983E441C3BD26EBAAE4AA1F95129E5E54670F1";

TEST(a_profile_is_refused_once_expired_for_another_app_id_or_without_the_identitys_certificate_naming_why) {
    // "abc", and "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq", in base64.
    const char *certificates[] = {"YWJj",
                                  "YWJjZGJjZGVjZGVmZGVmZ2VmZ2hmZ2hpZ2hpamhpamtpamtsamtsbWtsbW5sbW5vbW5vcG5vcHE="};
    ios_profile profile = {TEAM "." GAME_ID, "2027-12-15T10:00:00Z", certificates, 2};
    const char *now = "2026-12-15T12:00:00Z";
    CHECK_EQ_PTR(nullptr, ios_profile_problem(&profile, GAME_ID, abc_hash, now));
    CHECK_EQ_PTR(nullptr, ios_profile_problem(&profile, GAME_ID, two_blocks_hash, now));
    CHECK_EQ_PTR(nullptr, ios_profile_problem(&profile, GAME_ID, "a9993e364706816aba3e25717850c26c9cd0d89d", now));

    const char *problem = ios_profile_problem(&profile, GAME_ID, abc_hash, "2027-12-15T10:00:00Z");
    CHECK(problem && strstr(problem, "expired at 2027-12-15T10:00:00Z"));
    problem = ios_profile_problem(&profile, GAME_ID, abc_hash, "2028-01-01T00:00:00Z");
    CHECK(problem && strstr(problem, "expired"));

    problem = ios_profile_problem(&profile, "com.example.other", abc_hash, now);
    CHECK(problem && strstr(problem, TEAM "." GAME_ID) && strstr(problem, "--id com.example.other"));
    CHECK(ios_profile_problem(&profile, "com.example.tomandjerry2", abc_hash, now));

    problem = ios_profile_problem(&profile, GAME_ID, "0123456789ABCDEF0123456789ABCDEF01234567", now);
    CHECK(problem && strstr(problem, "no certificate") && strstr(problem, "0123456789ABCDEF0123456789ABCDEF01234567"));

    // A wildcard's app id matches every id it is a prefix of.
    profile.app_id = TEAM ".*";
    CHECK_EQ_PTR(nullptr, ios_profile_problem(&profile, "org.example.anything", abc_hash, now));
    profile.app_id = TEAM ".com.example.*";
    CHECK_EQ_PTR(nullptr, ios_profile_problem(&profile, GAME_ID, abc_hash, now));
    CHECK(ios_profile_problem(&profile, "org.example.game", abc_hash, now));
}

// What security find-identity -p codesigning prints: every identity, then the valid ones again.
static const char listing[] =
    "Policy: Code Signing\n"
    "  Matching identities\n"
    "  1) 0123456789ABCDEF0123456789ABCDEF01234567 \"Apple Development: Jane Doe (ABCDE12345)\"\n"
    "  2) 89ABCDEF0123456789ABCDEF0123456789ABCDEF \"Apple Development: Jane Doe (FGHIJ67890)\" "
    "(CSSMERR_TP_CERT_EXPIRED)\n"
    "  3) FEDCBA9876543210FEDCBA9876543210FEDCBA98 \"Apple Distribution: Jane Doe (ABCDE12345)\"\n"
    "  4) 1111111111111111111111111111111111111111 \"cogtool test signer\" (CSSMERR_TP_NOT_TRUSTED)\n"
    "  5) 2222222222222222222222222222222222222222 \"cogtool test signer 2\" (CSSMERR_TP_NOT_TRUSTED)\n"
    "     5 identities found\n"
    "\n"
    "  Valid identities only\n"
    "  1) 0123456789ABCDEF0123456789ABCDEF01234567 \"Apple Development: Jane Doe (ABCDE12345)\"\n"
    "  2) FEDCBA9876543210FEDCBA9876543210FEDCBA98 \"Apple Distribution: Jane Doe (ABCDE12345)\"\n"
    "     2 valid identities found\n";

TEST(the_identity_taken_for_sign_is_codesigns_by_hash_then_whole_name_then_part_of_one) {
    char hash[41];
    CHECK_EQ_PTR(nullptr, ios_find_identity(listing, "Apple Development: Jane Doe (ABCDE12345)", hash));
    CHECK_EQ_STR("0123456789ABCDEF0123456789ABCDEF01234567", hash);
    CHECK_EQ_PTR(nullptr, ios_find_identity(listing, "Distribution", hash));
    CHECK_EQ_STR("FEDCBA9876543210FEDCBA9876543210FEDCBA98", hash);
    // A whole name before a part of another's.
    CHECK_EQ_PTR(nullptr, ios_find_identity(listing, "cogtool test signer", hash));
    CHECK_EQ_STR("1111111111111111111111111111111111111111", hash);
    CHECK_EQ_PTR(nullptr, ios_find_identity(listing, "89abcdef0123456789abcdef0123456789abcdef", hash));
    CHECK_EQ_STR("89ABCDEF0123456789ABCDEF0123456789ABCDEF", hash);

    const char *problem = ios_find_identity(listing, "Apple Development: Jane Doe", hash);
    CHECK(problem && strstr(problem, "several"));
    problem = ios_find_identity(listing, "Nobody", hash);
    CHECK(problem && strstr(problem, "no code-signing identity"));
    problem = ios_find_identity(listing, "3333333333333333333333333333333333333333", hash);
    CHECK(problem && strstr(problem, "no code-signing identity"));
    CHECK(ios_find_identity("", "cogtool test signer", hash));
    CHECK(ios_find_identity("  1) 1111 \"cut short\"", "cut short", hash));
}

// A profile as Apple encodes them, in BER with indefinite lengths, its plist in an OCTET STRING of chunks, the second's
// length in the long form; its signer's certificates and signature, after its content, left out.
static const uint8_t apple_encoded[] = {
    0x30, 0x80,                                                       // ContentInfo
    0x06, 0x09, 0x2a, 0x86, 0x48, 0x86, 0xf7, 0x0d, 0x01, 0x07, 0x02, // signedData
    0xa0, 0x80, 0x30, 0x80,                                           // [0] SignedData
    0x02, 0x01, 0x01,                                                 // its version
    0x31, 0x0f, 0x30, 0x0d, 0x06, 0x09, 0x60, 0x86, 0x48, 0x01, 0x65, 0x03, 0x04, 0x02, 0x01, 0x05, 0x00, // SHA-256
    0x30, 0x80,                                                       // EncapsulatedContentInfo
    0x06, 0x09, 0x2a, 0x86, 0x48, 0x86, 0xf7, 0x0d, 0x01, 0x07, 0x01, // data
    0xa0, 0x80, 0x24, 0x80,                                           // [0] OCTET STRING, in chunks
    0x04, 0x04, '<', 'p', 'l', 'i',                                   //
    0x04, 0x82, 0x00, 0x05, 's', 't', '/', '>', '\n',                 //
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00,                               // the chunks', [0]'s and its info's ends
    0x31, 0x00,                                                       // SignerInfos
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00,                               // SignedData's, [0]'s and ContentInfo's ends
};

TEST(a_profiles_plist_is_read_from_its_signed_data_in_apples_ber_and_none_from_what_is_not_one) {
    size_t size;
    uint8_t *plist = ios_profile_plist(apple_encoded, sizeof apple_encoded, &size);
    CHECK(plist);
    CHECK_EQ_UINT(9, size);
    CHECK(memcmp(plist, "<plist/>\n", 9) == 0);
    free(plist);

    // The same, in DER: definite lengths, and the octets whole.
    static const uint8_t der[] = {
        0x30, 0x2c, 0x06, 0x09, 0x2a, 0x86, 0x48, 0x86, 0xf7, 0x0d, 0x01, 0x07, 0x02, 0xa0, 0x1f, 0x30, 0x1d, 0x02,
        0x01, 0x01, 0x31, 0x00, 0x30, 0x16, 0x06, 0x09, 0x2a, 0x86, 0x48, 0x86, 0xf7, 0x0d, 0x01, 0x07, 0x01, 0xa0,
        0x09, 0x04, 0x07, '<', 'p', 'l', 'i', 's', 't', '>',
    };
    plist = ios_profile_plist(der, sizeof der, &size);
    CHECK(plist);
    CHECK_EQ_UINT(7, size);
    CHECK(memcmp(plist, "<plist>", 7) == 0);
    free(plist);

    // Cut short anywhere, of data of another type, and not BER at all.
    for (size_t cut = 0; cut < sizeof der; cut++) CHECK_EQ_PTR(nullptr, ios_profile_plist(der, cut, &size));
    for (size_t cut = 0; cut < sizeof apple_encoded; cut++)
        CHECK_EQ_PTR(nullptr, ios_profile_plist(apple_encoded, cut, &size));
    uint8_t other[sizeof der];
    memcpy(other, der, sizeof der);
    other[34] = 0x03;
    CHECK_EQ_PTR(nullptr, ios_profile_plist(other, sizeof other, &size));
    CHECK_EQ_PTR(nullptr, ios_profile_plist((const uint8_t *)"<plist/>", 8, &size));
}

// ---- on a Mac with Xcode, with Apple's tools

// Skips unless on a Mac with Xcode's actool, which bundle ios needs.
#define NEEDS_XCODE()                                                                                                \
    do {                                                                                                             \
        ON_A_MAC();                                                                                                  \
        struct test_child xcode_;                                                                                    \
        APPLE(&xcode_, "/usr/bin/xcrun", "--find", "actool");                                                        \
        if (xcode_.exit_code != 0) SKIP("no Xcode, whose actool bundle ios needs");                                  \
    } while (0)

// Each key of the Info.plist and its value as plutil reads it raw, an array's being its count and a dict's its keys,
// in a Simulator app locked to landscape.
static const struct {
    const char *key, *raw;
} plist_keys[] = {
    {"CFBundleExecutable", "game"},
    {"CFBundleIdentifier", GAME_ID},
    {"CFBundleName", GAME_NAME},
    {"CFBundleDisplayName", GAME_NAME},
    {"CFBundlePackageType", "APPL"},
    {"CFBundleShortVersionString", "1.2.3"},
    {"CFBundleVersion", "1.2.3"},
    {"CFBundleInfoDictionaryVersion", "6.0"},
    {"CFBundleSupportedPlatforms", "1"},
    {"CFBundleSupportedPlatforms.0", "iPhoneSimulator"},
    {"LSRequiresIPhoneOS", "true"},
    {"MinimumOSVersion", "15.0"},
    {"UIDeviceFamily", "2"},
    {"UIDeviceFamily.0", "1"},
    {"UIDeviceFamily.1", "2"},
    {"UIRequiredDeviceCapabilities", "2"},
    {"UIRequiredDeviceCapabilities.0", "arm64"},
    {"UIRequiredDeviceCapabilities.1", "metal"},
    {"UILaunchScreen", ""},
    {"UIApplicationSceneManifest.UIApplicationSupportsMultipleScenes", "false"},
    {"UIApplicationSceneManifest.UISceneConfigurations.UIWindowSceneSessionRoleApplication", "1"},
    {"UIApplicationSceneManifest.UISceneConfigurations.UIWindowSceneSessionRoleApplication.0.UISceneConfigurationName",
     "Default"},
    {"UIApplicationSceneManifest.UISceneConfigurations.UIWindowSceneSessionRoleApplication.0.UISceneDelegateClassName",
     "CogSceneDelegate"},
    {"UISupportedInterfaceOrientations", "2"},
    {"UISupportedInterfaceOrientations.0", "UIInterfaceOrientationLandscapeLeft"},
    {"UISupportedInterfaceOrientations.1", "UIInterfaceOrientationLandscapeRight"},
    {"UISupportedInterfaceOrientations~ipad", "2"},
    {"UISupportedInterfaceOrientations~ipad.0", "UIInterfaceOrientationLandscapeLeft"},
    {"UISupportedInterfaceOrientations~ipad.1", "UIInterfaceOrientationLandscapeRight"},
    {"CADisableMinimumFrameDurationOnPhone", "true"},
    // actool's.
    {"CFBundleIcons.CFBundlePrimaryIcon.CFBundleIconName", "AppIcon"},
    {"CFBundleIcons~ipad.CFBundlePrimaryIcon.CFBundleIconName", "AppIcon"},
};

// The icon's sizes in the catalog, in pixels.
static const int catalog_sizes[] = {20, 29, 40, 58, 60, 80, 87, 120, 152, 167, 180, 1024};

// Checks the file at path is a PNG of size px.
static void check_png(const char *path, uint32_t size) {
    size_t byte_size;
    uint8_t *png = read_file(path, &byte_size);
    CHECK(png);
    CHECK(png_of_size(png, byte_size, size));
    free(png);
}

SCRATCH_TEST(the_simulator_app_holds_the_game_its_files_the_notices_the_icon_and_every_info_plist_key_unsigned) {
    NEEDS_XCODE();
    inputs in = make_inputs("out", fake_game("game", macho_ios_simulator));
    // An app there already, and something else beside it.
    make_folder(in.out);
    make_folder(in.app);
    CHECK(write_file(in_app(&in, "stale.txt"), "stale", 5));
    path_buffer beside, work;
    snprintf(beside, sizeof beside, "%s/beside.txt", in.out);
    CHECK(write_file(beside, "kept", 4));
    BUNDLE_OK(in, "--simulator", "--orientation", "landscape", in.game);

    CHECK(same_file(in.game, in_app(&in, "game")));
#if !defined(_WIN32)
    struct stat info;
    CHECK(stat(in_app(&in, "game"), &info) == 0 && (info.st_mode & 0111) == 0111);
#endif
    CHECK(holds(in_app(&in, "level.txt"), level_text, sizeof level_text - 1));
    CHECK(holds(in_app(&in, "sub/data.bin"), "\x00\x01\x02", 3));
    CHECK(holds(in_app(&in, "NOTICES.txt"), notices_text, sizeof notices_text - 1));
    CHECK(!exists(in_app(&in, "stale.txt")));
    CHECK(holds(beside, "kept", 4));
    snprintf(work, sizeof work, "%s.tmp", in.app);
    CHECK(!exists(work));
    CHECK(!exists(in_app(&in, "_CodeSignature")));
    CHECK(!exists(in_app(&in, "embedded.mobileprovision")));

    const char *plist = in_app(&in, "Info.plist");
    struct test_child child;
    APPLE(&child, "/usr/bin/plutil", "-lint", plist);
    CHECK_EQ_INT(0, child.exit_code);
    for (size_t i = 0; i < sizeof plist_keys / sizeof *plist_keys; i++)
        CHECK(plutil_reads(plist, plist_keys[i].key, plist_keys[i].raw));

    // The catalog, as assetutil reads it: the icon at every size; and the two icons actool copies beside it.
    const char *dump = in_scratch("catalog.json");
    APPLE(&child, "/usr/bin/xcrun", "assetutil", "--info", in_app(&in, "Assets.car"), "-o", dump);
    CHECK_EQ_INT(0, child.exit_code);
    size_t size;
    char *json = (char *)read_file(dump, &size);
    CHECK(json);
    json = realloc(json, size + 1);
    json[size] = '\0';
    CHECK(strstr(json, "\"Name\" : \"AppIcon\""));
    for (size_t i = 0; i < sizeof catalog_sizes / sizeof *catalog_sizes; i++) {
        char width[64];
        snprintf(width, sizeof width, "\"PixelWidth\" : %d,", catalog_sizes[i]);
        if (!strstr(json, width)) printf("    no %s in the catalog\n", width);
        CHECK(strstr(json, width));
    }
    free(json);
    check_png(in_app(&in, "AppIcon60x60@2x.png"), 120);
    check_png(in_app(&in, "AppIcon76x76@2x~ipad.png"), 152);
}

SCRATCH_TEST(the_app_holds_the_plugin_files_res_at_its_root_for_the_simulator_and_a_device) {
    NEEDS_XCODE();
    CHECK(write_scratch("plugin/all/res/licenses/font.txt", "every system's"));
    CHECK(write_scratch("plugin/ios/res/ios.txt", "ios's"));
    CHECK(write_scratch("plugin/ios-aarch64/res/aarch64.txt", "its cpu's"));
    CHECK(write_scratch("plugin/macos/res/macos.txt", "macos's"));
    for (int simulator = 0; simulator < 2; simulator++) {
        inputs in = make_inputs(simulator ? "simulator" : "device",
                                fake_game("game", simulator ? macho_ios_simulator : macho_ios));
        struct test_child child;
        if (simulator) BUNDLE(&child, in, "--plugin-files", in_scratch("plugin"), "--simulator", in.game);
        else BUNDLE(&child, in, "--plugin-files", in_scratch("plugin"), in.game);
        if (child.exit_code != 0) printf("    %s", child.output);
        CHECK_EQ_INT(0, child.exit_code);
        CHECK(has_text(in_app(&in, "licenses/font.txt"), "every system's"));
        CHECK(has_text(in_app(&in, "ios.txt"), "ios's"));
        CHECK(has_text(in_app(&in, "aarch64.txt"), "its cpu's"));
        CHECK(has_text(in_app(&in, "level.txt"), level_text));
        CHECK(!exists(in_app(&in, "macos.txt")));
    }
}

SCRATCH_TEST(a_device_app_given_no_profile_is_written_unsigned_with_a_warning_for_any_orientation) {
    NEEDS_XCODE();
    inputs in = make_inputs("out", fake_game("game", macho_ios));
    struct test_child child;
    BUNDLE(&child, in, in.game);
    CHECK_EQ_INT(0, child.exit_code);
    const char *newline = strchr(child.output, '\n');
    CHECK(newline && newline[1] == '\0');
    CHECK(strncmp(child.output, "cogtool: warning: ", 18) == 0);
    CHECK(strstr(child.output, GAME_NAME ".app is unsigned"));
    const char *plist = in_app(&in, "Info.plist");
    CHECK(plutil_reads(plist, "CFBundleSupportedPlatforms.0", "iPhoneOS"));
    CHECK(plutil_reads(plist, "UISupportedInterfaceOrientations", "3"));
    CHECK(plutil_reads(plist, "UISupportedInterfaceOrientations.0", "UIInterfaceOrientationPortrait"));
    CHECK(plutil_reads(plist, "UISupportedInterfaceOrientations~ipad", "4"));
    CHECK(plutil_reads(plist, "UISupportedInterfaceOrientations~ipad.1", "UIInterfaceOrientationPortraitUpsideDown"));
    CHECK(exists(in_app(&in, "Assets.car")));
    CHECK(!exists(in_app(&in, "_CodeSignature")));
}

// Writes a provisioning profile at the scratch folder's name, as Apple's are made: a plist with the app id and the
// entitlements a development profile grants, the expiration, and the certificate signer.pem, which
// make_signer_certificate made, signed in CMS with signer.key, here by openssl. The plist is beside it, as
// <name>.plist. Its path, else NULL.
static const char *write_profile(const char *name, const char *app_id, const char *expiration) {
    const char *certificate = in_scratch("signer.pem"), *key = in_scratch("signer.key"),
               *der = in_scratch("signer.der"), *base64 = in_scratch("signer.base64");
    struct test_child child;
    const char *to_der[] = {"/usr/bin/openssl", "x509", "-in", certificate, "-outform", "der", "-out", der, nullptr};
    const char *to_base64[] = {"/usr/bin/openssl", "base64", "-A", "-in", der, "-out", base64, nullptr};
    if (!test_run_program(to_der, &child, __FILE__, __LINE__) || child.exit_code != 0 ||
        !test_run_program(to_base64, &child, __FILE__, __LINE__) || child.exit_code != 0)
        return nullptr;
    size_t size;
    char *text = (char *)read_file(base64, &size);
    if (!text) return nullptr;
    static char plist[8192];
    int length = snprintf(plist, sizeof plist,
                          "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                          "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" "
                          "\"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
                          "<plist version=\"1.0\">\n<dict>\n"
                          "<key>AppIDName</key><string>cogtool test</string>\n"
                          "<key>CreationDate</key><date>2026-01-01T00:00:00Z</date>\n"
                          "<key>DeveloperCertificates</key><array><data>%.*s</data></array>\n"
                          "<key>Entitlements</key><dict>\n"
                          "<key>application-identifier</key><string>%s</string>\n"
                          "<key>com.apple.developer.team-identifier</key><string>" TEAM "</string>\n"
                          "<key>get-task-allow</key><true/>\n"
                          "<key>keychain-access-groups</key><array><string>" TEAM ".*</string></array>\n"
                          "</dict>\n"
                          "<key>ExpirationDate</key><date>%s</date>\n"
                          "<key>Name</key><string>cogtool test profile</string>\n"
                          "<key>TeamIdentifier</key><array><string>" TEAM "</string></array>\n"
                          "<key>UUID</key><string>00000000-0000-0000-0000-000000000000</string>\n"
                          "<key>Version</key><integer>1</integer>\n"
                          "</dict>\n</plist>\n",
                          (int)size, text, app_id, expiration);
    free(text);
    path_buffer plist_path;
    const char *profile = in_scratch(name);
    snprintf(plist_path, sizeof plist_path, "%s.plist", profile);
    if (length <= 0 || (size_t)length >= sizeof plist || !write_file(plist_path, plist, (size_t)length)) return nullptr;
    const char *sign[] = {"/usr/bin/openssl", "smime", "-sign", "-nodetach", "-binary", "-outform", "der", "-in",
                          plist_path, "-signer", certificate, "-inkey", key, "-out", profile, nullptr};
    return test_run_program(sign, &child, __FILE__, __LINE__) && child.exit_code == 0 ? profile : nullptr;
}

#if defined(__APPLE__)
// The SHA-1 hash of signer.pem's certificate, as openssl gives its fingerprint, without colons, into hash.
static bool signer_hash(char hash[41]) {
    struct test_child child;
    const char *argv[] = {"/usr/bin/openssl", "x509", "-noout", "-fingerprint", "-sha1", "-in",
                          in_scratch("signer.pem"), nullptr};
    if (!test_run_program(argv, &child, __FILE__, __LINE__) || child.exit_code != 0) return false;
    const char *at = strchr(child.output, '=');
    size_t length = 0;
    for (at = at ? at + 1 : ""; *at && *at != '\n' && length < 40; at++)
        if (*at != ':') hash[length++] = *at;
    hash[length] = '\0';
    return length == 40;
}
#endif

SCRATCH_TEST(a_profile_signed_as_apples_are_reads_back_its_app_id_expiration_and_certificate) {
#if !defined(__APPLE__)
    SKIP("plutil, which reads the profile's plist, runs on a Mac alone");
#else
    CHECK(make_signer_certificate());
    const char *profile = write_profile("test.mobileprovision", TEAM "." GAME_ID, "2027-12-15T10:00:00Z");
    CHECK(profile);
    ios_profile read = ios_profile_read(profile, in_scratch("decoded.plist"));
    CHECK_EQ_STR(TEAM "." GAME_ID, read.app_id);
    CHECK_EQ_STR("2027-12-15T10:00:00Z", read.expiration);
    CHECK_EQ_UINT(1, read.certificate_count);
    size_t size;
    char *base64 = (char *)read_file(in_scratch("signer.base64"), &size);
    CHECK(base64 && strlen(read.certificates[0]) == size && memcmp(base64, read.certificates[0], size) == 0);
    free(base64);
    // The certificate it holds is signer.pem's, by the hash codesign names an identity by.
    char hash[41];
    CHECK(signer_hash(hash));
    CHECK_EQ_PTR(nullptr, ios_profile_problem(&read, GAME_ID, hash, "2026-12-15T12:00:00Z"));
#endif
}

SCRATCH_TEST(on_a_mac_a_file_that_is_no_profile_and_an_identity_in_no_keychain_are_refused) {
    NEEDS_XCODE();
    inputs in = make_inputs("out", fake_game("game", macho_ios));
    const char *text = in_scratch("text.mobileprovision");
    CHECK(write_file(text, "not a profile", 13));
    BUNDLE_FAILS(in, "not a provisioning profile", "--profile", text, "--sign", "Nobody", in.game);
    CHECK(make_signer_certificate());
    const char *profile = write_profile("test.mobileprovision", TEAM "." GAME_ID, "2099-01-01T00:00:00Z");
    CHECK(profile);
    BUNDLE_FAILS(in, "--sign cogtool test signer nowhere: no code-signing identity", "--profile", profile, "--sign",
                 "cogtool test signer nowhere", in.game);
}

// ---- --profile and --sign, on GitHub Actions' disposable macOS runner alone

// A game for iOS devices, compiled by Xcode's clang into the scratch folder, since codesign signs only real code; NULL
// where it cannot be.
static const char *device_game(void) {
    static const char source_text[] = "int main(void) { return 0; }\n";
    const char *source = in_scratch("game.c"), *game = in_scratch("game");
    if (!write_file(source, source_text, sizeof source_text - 1)) return nullptr;
    struct test_child child;
    const char *argv[] = {"/usr/bin/xcrun", "--sdk", "iphoneos", "clang", "-target", "arm64-apple-ios15.0", source,
                          "-o", game, nullptr};
    if (!test_run_program(argv, &child, __FILE__, __LINE__)) return nullptr;
    if (child.exit_code != 0) printf("    %s", child.output);
    return child.exit_code == 0 ? game : nullptr;
}

// Checks the entitlements the app at app is signed with are the plist's Entitlements, the one at plist: both as plutil
// writes them.
static void check_entitlements(const char *app, const char *plist) {
    const char *signed_with = in_scratch("signed.plist"), *granted = in_scratch("granted.plist");
    struct test_child child;
    APPLE(&child, "/usr/bin/codesign", "-d", "--entitlements", signed_with, "--xml", app);
    CHECK_EQ_INT(0, child.exit_code);
    APPLE(&child, "/usr/bin/plutil", "-convert", "xml1", signed_with);
    CHECK_EQ_INT(0, child.exit_code);
    APPLE(&child, "/usr/bin/plutil", "-extract", "Entitlements", "xml1", "-o", granted, plist);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK(same_file(granted, signed_with));
}

SCRATCH_TEST(a_device_app_signed_with_a_self_signed_identity_and_a_test_profile_passes_codesign_with_its_entitlements) {
    NEEDS_XCODE();
    NEEDS_A_DISPOSABLE_RUNNER();
    CHECK(make_signer());
    const char *compiled = device_game();
    CHECK(compiled);
    path_buffer game;
    snprintf(game, sizeof game, "%s", compiled);
    inputs in = make_inputs("out", game);
    const char *profile = write_profile("test.mobileprovision", TEAM "." GAME_ID, "2099-01-01T00:00:00Z");
    CHECK(profile);
    BUNDLE_OK(in, "--profile", profile, "--sign", SIGNER, in.game);
    struct test_child child;
    APPLE(&child, "/usr/bin/codesign", "--verify", "--strict", in.app);
    if (child.exit_code != 0) printf("    %s", child.output);
    CHECK_EQ_INT(0, child.exit_code);
    APPLE(&child, "/usr/bin/codesign", "-dvv", in.app);
    CHECK(strstr(child.output, "Authority=" SIGNER));
    CHECK(same_file(profile, in_app(&in, "embedded.mobileprovision")));
    path_buffer plist;
    snprintf(plist, sizeof plist, "%s.plist", profile);
    check_entitlements(in.app, plist);

    // A wildcard's: the app is signed for its own id.
    in = make_inputs("wildcard", game);
    profile = write_profile("wildcard.mobileprovision", TEAM ".*", "2099-01-01T00:00:00Z");
    CHECK(profile);
    BUNDLE_OK(in, "--profile", profile, "--sign", SIGNER, in.game);
    const char *signed_with = in_scratch("wildcard signed.plist");
    APPLE(&child, "/usr/bin/codesign", "-d", "--entitlements", signed_with, "--xml", in.app);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK(plutil_reads(signed_with, "application-identifier", TEAM "." GAME_ID));

    // An expired one, through the whole command.
    in = make_inputs("expired", game);
    profile = write_profile("expired.mobileprovision", TEAM "." GAME_ID, "2020-01-01T00:00:00Z");
    CHECK(profile);
    BUNDLE_FAILS(in, "expired at 2020-01-01T00:00:00Z", "--profile", profile, "--sign", SIGNER, in.game);
}
