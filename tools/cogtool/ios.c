// cogtool bundle ios (architecture.md, Shipping: iOS): <name>.app from a built arm64 executable, for iOS devices or,
// with --simulator, for the Simulator,
//
//     <name>.app/
//         <executable>
//         Info.plist                   the app's keys, and the icon's that actool adds
//         Assets.car, AppIcon60x60@2x.png, AppIcon76x76@2x~ipad.png
//                                      the icon, from the asset catalog actool compiles
//         the --files folder's files, those of the --plugin-files folders' res/ and NOTICES.txt, where
//                                      fs_api->create_disk("") reads
//         embedded.mobileprovision     --profile, in a device app signed with --sign
//
// signed by codesign with --sign's identity and the entitlements --profile grants. A Simulator app, and a device app
// given neither, is unsigned. It is made in <name>.app.tmp beside the app, then moved into its place, so a failure
// leaves no partial app. actool comes with Xcode, so it runs on a Mac alone.

#include "cogtool.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#if defined(__APPLE__)
#include <time.h>
#include <unistd.h>
#endif

// The oldest iOS cog runs on (architecture.md, Targets).
static const char minimum_os[] = "15.0";

// ---- the checks

static const char portrait[] = "UIInterfaceOrientationPortrait",
                  upside_down[] = "UIInterfaceOrientationPortraitUpsideDown",
                  landscape_left[] = "UIInterfaceOrientationLandscapeLeft",
                  landscape_right[] = "UIInterfaceOrientationLandscapeRight";

// The orientations --orientation takes, as cog_set_window_orientation names them, with those the Info.plist lists for
// each on an iPhone and on an iPad, as Xcode's templates list them: an iPhone is never upside down.
static const struct orientation {
    const char *name;
    const char *const *iphone, *const *ipad;
} orientations[] = {
    {"landscape", (const char *const[]){landscape_left, landscape_right, nullptr},
     (const char *const[]){landscape_left, landscape_right, nullptr}},
    {"portrait", (const char *const[]){portrait, nullptr}, (const char *const[]){portrait, upside_down, nullptr}},
    {"any", (const char *const[]){portrait, landscape_left, landscape_right, nullptr},
     (const char *const[]){portrait, upside_down, landscape_left, landscape_right, nullptr}},
};

// The orientation --orientation names, any's where it is NULL; fails naming a value of another name.
static const struct orientation *find_orientation(const char *name) {
    if (!name) name = "any";
    for (size_t i = 0; i < sizeof orientations / sizeof *orientations; i++)
        if (strcmp(orientations[i].name, name) == 0) return &orientations[i];
    fail("--orientation %s: not landscape, portrait or any, as cog_set_window_orientation names them", name);
}

// What the bundle writes at its root, beside the files: the executable's name aside, Info.plist, actool's catalog and
// the icons it copies beside it, the profile, and codesign's folder.
static const char *const own_files[] = {
    "Info.plist", "Assets.car", "AppIcon60x60@2x.png", "AppIcon76x76@2x~ipad.png", "embedded.mobileprovision",
    "_CodeSignature",
};

// The SHA-1 digest of the size bytes, in 40 upper-case hex digits, into hex (FIPS 180-4).
static void sha1_hex(const uint8_t *bytes, size_t size, char hex[41]) {
    uint32_t state[5] = {0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476, 0xc3d2e1f0};
    // The message, a 1 bit, zeros, then its length in bits, big-endian, to a whole number of 64-byte blocks.
    size_t padded = (size + 9 + 63) / 64 * 64;
    uint8_t *message = allocate(padded);
    memcpy(message, bytes, size);
    memset(message + size, 0, padded - size);
    message[size] = 0x80;
    for (int i = 0; i < 8; i++) message[padded - 1 - i] = (uint8_t)((uint64_t)size * 8 >> 8 * i);
    for (size_t block = 0; block < padded; block += 64) {
        uint32_t schedule[80];
        for (int i = 0; i < 16; i++)
            schedule[i] = (uint32_t)message[block + 4 * i] << 24 | (uint32_t)message[block + 4 * i + 1] << 16 |
                          (uint32_t)message[block + 4 * i + 2] << 8 | message[block + 4 * i + 3];
        for (int i = 16; i < 80; i++) {
            uint32_t mixed = schedule[i - 3] ^ schedule[i - 8] ^ schedule[i - 14] ^ schedule[i - 16];
            schedule[i] = mixed << 1 | mixed >> 31;
        }
        // The working variables, a to e as FIPS 180-4 names them.
        uint32_t a = state[0], b = state[1], c = state[2], d = state[3], e = state[4];
        for (int i = 0; i < 80; i++) {
            uint32_t function = i < 20                ? (b & c) | (~b & d)
                                : i < 40 || i >= 60 ? b ^ c ^ d
                                                    : (b & c) | (b & d) | (c & d);
            uint32_t constant = i < 20 ? 0x5a827999 : i < 40 ? 0x6ed9eba1 : i < 60 ? 0x8f1bbcdc : 0xca62c1d6;
            uint32_t next = (a << 5 | a >> 27) + function + e + constant + schedule[i];
            e = d, d = c, c = b << 30 | b >> 2, b = a, a = next;
        }
        state[0] += a, state[1] += b, state[2] += c, state[3] += d, state[4] += e;
    }
    free(message);
    for (int i = 0; i < 5; i++) snprintf(hex + 8 * i, 9, "%08X", state[i]);
}

// The bytes base64 text holds, from allocate, their count in *size, skipping whitespace and ending at its padding.
static uint8_t *base64_decode(const char *text, size_t *size) {
    uint8_t *bytes = allocate(strlen(text) / 4 * 3 + 3);
    uint32_t bits = 0;
    int bit_count = 0;
    *size = 0;
    for (const char *at = text; *at && *at != '='; at++) {
        char digit = *at;
        int value = digit >= 'A' && digit <= 'Z'   ? digit - 'A'
                    : digit >= 'a' && digit <= 'z' ? digit - 'a' + 26
                    : digit >= '0' && digit <= '9' ? digit - '0' + 52
                    : digit == '+'                 ? 62
                    : digit == '/'                 ? 63
                                                   : -1;
        if (value < 0) continue;
        bits = bits << 6 | (uint32_t)value;
        bit_count += 6;
        if (bit_count >= 8) {
            bit_count -= 8;
            bytes[(*size)++] = (uint8_t)(bits >> bit_count);
        }
    }
    return bytes;
}

// Whether a and b are the same hex digits, whatever their case.
static bool same_hex(const char *a, const char *b) {
    for (; *a && *b; a++, b++)
        if (toupper((unsigned char)*a) != toupper((unsigned char)*b)) return false;
    return *a == *b;
}

const char *ios_profile_problem(const ios_profile *profile, const char *id, const char *certificate, const char *now) {
    static char why[512];
    if (strcmp(profile->expiration, now) <= 0) {
        snprintf(why, sizeof why, "it expired at %s; download a new one", profile->expiration);
        return why;
    }
    // After the team's prefix, the app's id, or a prefix of ids and a wildcard.
    const char *dot = strchr(profile->app_id, '.');
    const char *app = dot ? dot + 1 : "";
    size_t length = strlen(app);
    bool wildcard = length > 0 && app[length - 1] == '*';
    if (wildcard ? strncmp(app, id, length - 1) != 0 : strcmp(app, id) != 0) {
        snprintf(why, sizeof why, "it is for the app id %s, which --id %s is not", profile->app_id, id);
        return why;
    }
    for (size_t i = 0; i < profile->certificate_count; i++) {
        size_t size;
        uint8_t *der = base64_decode(profile->certificates[i], &size);
        char hash[41];
        sha1_hex(der, size, hash);
        free(der);
        if (same_hex(hash, certificate)) return nullptr;
    }
    snprintf(why, sizeof why, "it holds no certificate of --sign's identity, whose SHA-1 hash is %s", certificate);
    return why;
}

// Whether text is 40 hex digits, a certificate's SHA-1 hash.
static bool is_hash(const char *text) {
    size_t length = strspn(text, "0123456789abcdefABCDEF");
    return length == 40 && text[40] == '\0';
}

const char *ios_find_identity(const char *listing, const char *identity, char hash[41]) {
    // Those matching identity: by its hash, else by name, else by part of it. Of each kind, the first match's hash,
    // and whether another's differs from it.
    char found[2][41] = {}; // [0] by hash or name, [1] by part of the name
    bool several[2] = {};
    bool by_hash = is_hash(identity);
    size_t identity_length = strlen(identity);
    for (const char *line = listing; *line;) {
        size_t line_length = strcspn(line, "\n");
        const char *end = line + line_length;
        // Each identity's line: "  <n>) <hash> "<name>"", maybe followed by why it is not valid.
        const char *at = line + strspn(line, " ");
        at += strspn(at, "0123456789");
        const char *close = nullptr;
        if (end - at >= 44 && memcmp(at, ") ", 2) == 0 && memcmp(at + 42, " \"", 2) == 0)
            for (const char *character = at + 44; character < end; character++)
                if (*character == '"') close = character;
        char line_hash[41] = {};
        if (close) memcpy(line_hash, at + 2, 40);
        if (close && is_hash(line_hash)) {
            const char *name = at + 44;
            size_t name_length = (size_t)(close - name);
            int kind = -1;
            if (by_hash ? same_hex(line_hash, identity)
                        : name_length == identity_length && memcmp(name, identity, name_length) == 0)
                kind = 0;
            for (size_t i = 0; kind < 0 && !by_hash && i + identity_length <= name_length; i++)
                if (memcmp(name + i, identity, identity_length) == 0) kind = 1;
            if (kind >= 0 && !found[kind][0]) memcpy(found[kind], line_hash, sizeof line_hash);
            else if (kind >= 0 && !same_hex(found[kind], line_hash)) several[kind] = true;
        }
        line = *end ? end + 1 : end;
    }
    int kind = found[0][0] ? 0 : 1;
    if (!found[kind][0])
        return by_hash ? "no code-signing identity in the keychains has that certificate hash; security find-identity "
                         "-p codesigning lists them"
                       : "no code-signing identity in the keychains is named so, or holds it in its name; security "
                         "find-identity -p codesigning lists them";
    if (several[kind])
        return "several code-signing identities in the keychains match it; give one's certificate hash, as security "
               "find-identity -p codesigning lists it";
    for (int i = 0; i < 41; i++) hash[i] = (char)toupper((unsigned char)found[kind][i]);
    return nullptr;
}

// ---- the profile's plist, the content of its CMS signed data (RFC 5652)

// An element of BER (X.690), in which Apple's profiles are encoded: its tag, and its contents, which for an indefinite
// length are those up to its end-of-contents octets.
typedef struct ber_element {
    uint8_t tag;
    const uint8_t *contents;
    size_t size;
} ber_element;

// Reads the element at *at, before end, nested depth deep, moving *at past it; false where it is cut short, or nested
// past any profile's depth.
static bool read_ber(const uint8_t **at, const uint8_t *end, ber_element *element, int depth) {
    const uint8_t *next = *at;
    // A tag number of more than one octet is never a profile's.
    if (depth > 32 || end - next < 2 || (next[0] & 0x1f) == 0x1f) return false;
    element->tag = next[0];
    size_t length = next[1];
    next += 2;
    element->contents = next;
    if (length == 0x80) {
        // An indefinite length, a constructed element's alone: its elements, then 00 00.
        if (!(element->tag & 0x20)) return false;
        ber_element inner;
        while (end - next >= 2 && (next[0] || next[1]))
            if (!read_ber(&next, end, &inner, depth + 1)) return false;
        if (end - next < 2) return false;
        element->size = (size_t)(next - element->contents);
        *at = next + 2;
        return true;
    }
    if (length & 0x80) {
        size_t count = length & 0x7f;
        if (count > sizeof(size_t) || (size_t)(end - next) < count) return false;
        length = 0;
        for (size_t i = 0; i < count; i++) length = length << 8 | *next++;
        element->contents = next;
    }
    if ((size_t)(end - next) < length) return false;
    element->size = length;
    *at = next + length;
    return true;
}

// Reads the element at *at, before *end, and goes into it: *at and *end become its contents'. False where it is cut
// short or of another tag than tag, or where an object identifier's, another than oid's, of oid_size bytes.
static bool enter(const uint8_t **at, const uint8_t **end, uint8_t tag, const uint8_t *oid, size_t oid_size) {
    ber_element element;
    if (!read_ber(at, *end, &element, 0) || element.tag != tag) return false;
    if (oid) return element.size == oid_size && memcmp(element.contents, oid, oid_size) == 0;
    *at = element.contents, *end = element.contents + element.size;
    return true;
}

uint8_t *ios_profile_plist(const uint8_t *profile, size_t size, size_t *plist_size) {
    // The object identifiers of signed data, and of data, its content's type.
    static const uint8_t signed_data[] = {0x2a, 0x86, 0x48, 0x86, 0xf7, 0x0d, 0x01, 0x07, 0x02},
                         data[] = {0x2a, 0x86, 0x48, 0x86, 0xf7, 0x0d, 0x01, 0x07, 0x01};
    enum : uint8_t { sequence = 0x30, set = 0x31, integer = 0x02, oid = 0x06, octets = 0x04, explicit0 = 0xa0 };
    // ContentInfo { signedData, [0] SignedData { version, digestAlgorithms, EncapsulatedContentInfo { data, [0]
    // OCTET STRING } } }, the octets whole or in chunks.
    const uint8_t *at = profile, *end = profile + size;
    ber_element skipped, content;
    if (!enter(&at, &end, sequence, nullptr, 0) || !enter(&at, &end, oid, signed_data, sizeof signed_data) ||
        !enter(&at, &end, explicit0, nullptr, 0) || !enter(&at, &end, sequence, nullptr, 0) ||
        !read_ber(&at, end, &skipped, 0) || skipped.tag != integer || !read_ber(&at, end, &skipped, 0) ||
        skipped.tag != set || !enter(&at, &end, sequence, nullptr, 0) || !enter(&at, &end, oid, data, sizeof data) ||
        !enter(&at, &end, explicit0, nullptr, 0))
        return nullptr;
    // The octets' chunks: those inside it where it is constructed, else the octets themselves.
    const uint8_t *octets_start = at;
    if (!read_ber(&at, end, &content, 0) || (content.tag != octets && content.tag != (octets | 0x20))) return nullptr;
    end = content.contents + content.size;
    at = content.tag == octets ? octets_start : content.contents;
    uint8_t *plist = allocate(content.size);
    *plist_size = 0;
    while (at < end) {
        ber_element chunk;
        if (!read_ber(&at, end, &chunk, 0) || chunk.tag != octets) {
            free(plist);
            return nullptr;
        }
        memcpy(plist + *plist_size, chunk.contents, chunk.size);
        *plist_size += chunk.size;
    }
    return plist;
}

#if defined(__APPLE__)
// The value at key in the plist at path as plutil prints it raw, its line's end cut, from allocate; NULL where there
// is none.
static char *read_plist_value(const char *path, const char *key) {
    char *value;
    if (!system_run_reading((const char *const[]){"/usr/bin/plutil", "-extract", key, "raw", "-o", "-", path, nullptr},
                            &value)) {
        free(value);
        return nullptr;
    }
    value[strcspn(value, "\r\n")] = '\0';
    return value;
}

ios_profile ios_profile_read(const char *path, const char *decoded) {
    size_t size, plist_size;
    uint8_t *bytes = read_whole(path, &size), *plist = ios_profile_plist(bytes, size, &plist_size);
    if (!plist) fail("--profile %s: not a provisioning profile: it holds no plist signed in CMS", path);
    write_whole(decoded, plist, plist_size);
    free(plist);
    free(bytes);
    ios_profile profile = {.app_id = read_plist_value(decoded, "Entitlements.application-identifier"),
                           .expiration = read_plist_value(decoded, "ExpirationDate")};
    char *count = read_plist_value(decoded, "DeveloperCertificates");
    if (!profile.app_id) fail("--profile %s: holds no application-identifier entitlement", path);
    if (!profile.expiration) fail("--profile %s: holds no ExpirationDate", path);
    if (!count) fail("--profile %s: holds no DeveloperCertificates", path);
    profile.certificate_count = strtoul(count, nullptr, 10);
    free(count);
    profile.certificates = allocate(profile.certificate_count * sizeof *profile.certificates);
    for (size_t i = 0; i < profile.certificate_count; i++) {
        char key[64];
        snprintf(key, sizeof key, "DeveloperCertificates.%zu", i);
        profile.certificates[i] = read_plist_value(decoded, key);
        if (!profile.certificates[i]) fail("--profile %s: its certificate %zu cannot be read", path, i);
    }
    return profile;
}

// A path for the profile's plist while it is checked, in the user's temporary folder.
static void temporary_path(char *path, size_t size) {
    const char *folder = getenv("TMPDIR");
    snprintf(path, size, "%s/cogtool-profile-%ld.plist", folder && folder[0] ? folder : "/tmp", (long)getpid());
}

// Checks the profile against --id and --sign's identity, at this moment.
static void check_profile(const bundle *b) {
    char decoded[1024];
    temporary_path(decoded, sizeof decoded);
    remove_on_failure(decoded);
    ios_profile profile = ios_profile_read(b->profile, decoded);
    system_remove(decoded);
    remove_on_failure(nullptr);

    char *listing;
    if (!system_run_reading((const char *const[]){"/usr/bin/security", "find-identity", "-p", "codesigning", nullptr},
                            &listing))
        fail("--sign %s: security find-identity cannot list the keychains' code-signing identities", b->sign);
    char hash[41];
    const char *problem = ios_find_identity(listing, b->sign, hash);
    free(listing);
    if (problem) fail("--sign %s: %s", b->sign, problem);

    char now[32];
    time_t seconds = time(nullptr);
    strftime(now, sizeof now, "%Y-%m-%dT%H:%M:%SZ", gmtime(&seconds));
    problem = ios_profile_problem(&profile, b->id, hash, now);
    if (problem) fail("--profile %s: %s", b->profile, problem);
}
#endif

void ios_check(bundle *b) {
    if (b->simulator && b->sign) fail("--sign %s: --simulator makes an unsigned app, so it takes no --sign", b->sign);
    if (b->simulator && b->profile)
        fail("--profile %s: --simulator makes an unsigned app, so it takes no --profile", b->profile);
    if (b->profile && !b->sign) fail("--profile %s needs --sign, the identity whose certificate it holds", b->profile);
    if (b->sign && !b->profile)
        fail("--sign %s needs --profile: a device runs an app signed with an identity its profile names alone",
             b->sign);
    if (b->profile && system_kind(b->profile) != entry_file) fail("--profile %s: not a file", b->profile);
    find_orientation(b->orientation);

    const char *path = b->binaries[0];
    apple_executable executable;
    const char *problem = apple_read_executable(path, &executable);
    if (problem) fail("%s: not an arm64 Mach-O executable: %s", path, problem);
    if (executable.platform == apple_platform_ios && b->simulator)
        fail("%s: built for iOS devices; bundle it without --simulator, or build it for aarch64-ios-simulator", path);
    if (executable.platform == apple_platform_ios_simulator && !b->simulator)
        fail("%s: built for the iOS Simulator; bundle it with --simulator, or build it for aarch64-ios", path);
    if (executable.platform != apple_platform_ios && executable.platform != apple_platform_ios_simulator)
        fail("%s: built for %s, not iOS; build it for aarch64-ios, or for aarch64-ios-simulator with --simulator", path,
             apple_platform_name(executable.platform));
    if (executable.loads_libcog)
        fail("%s: it loads libcog.dylib, which an iOS app never ships; link the iOS cog zip's libcog.a", path);

    ship_plugin_files(b, "ios-aarch64");
    check_place(b, base_name(path));
    for (size_t i = 0; i < sizeof own_files / sizeof *own_files; i++) check_place(b, own_files[i]);
#if defined(__APPLE__)
    if (!system_run_quietly((const char *const[]){"/usr/bin/xcrun", "--find", "actool", nullptr}))
        fail("bundle ios needs Xcode's actool, which xcrun cannot find: install Xcode and select it with xcode-select "
             "--switch");
    if (b->profile) check_profile(b);
#else
    fail("bundle ios runs on a Mac alone, with Xcode's actool and codesign");
#endif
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
    plist_open(&p, "CFBundleSupportedPlatforms", "array");
    plist_string(&p, nullptr, b->simulator ? "iPhoneSimulator" : "iPhoneOS");
    plist_close(&p, "array");
    plist_bool(&p, "LSRequiresIPhoneOS", true);
    plist_string(&p, "MinimumOSVersion", minimum_os);
    // iPhones and iPads.
    plist_open(&p, "UIDeviceFamily", "array");
    plist_integer(&p, nullptr, 1);
    plist_integer(&p, nullptr, 2);
    plist_close(&p, "array");
    plist_open(&p, "UIRequiredDeviceCapabilities", "array");
    plist_string(&p, nullptr, "arm64");
    plist_string(&p, nullptr, "metal");
    plist_close(&p, "array");
    // Without a launch screen, iOS runs the app letterboxed, at an old iPhone's size.
    plist_open(&p, "UILaunchScreen", "dict");
    plist_close(&p, "dict");
    // The scene manifest naming cog's scene delegate, which UIKit's launch looks up by name (architecture.md, Entry
    // points).
    plist_open(&p, "UIApplicationSceneManifest", "dict");
    plist_bool(&p, "UIApplicationSupportsMultipleScenes", false);
    plist_open(&p, "UISceneConfigurations", "dict");
    plist_open(&p, "UIWindowSceneSessionRoleApplication", "array");
    plist_open(&p, nullptr, "dict");
    plist_string(&p, "UISceneConfigurationName", "Default");
    plist_string(&p, "UISceneDelegateClassName", "CogSceneDelegate");
    plist_close(&p, "dict");
    plist_close(&p, "array");
    plist_close(&p, "dict");
    plist_close(&p, "dict");
    const struct orientation *orientation = find_orientation(b->orientation);
    plist_open(&p, "UISupportedInterfaceOrientations", "array");
    for (const char *const *name = orientation->iphone; *name; name++) plist_string(&p, nullptr, *name);
    plist_close(&p, "array");
    plist_open(&p, "UISupportedInterfaceOrientations~ipad", "array");
    for (const char *const *name = orientation->ipad; *name; name++) plist_string(&p, nullptr, *name);
    plist_close(&p, "array");
    // ProMotion iPhones hold the display link to 60 Hz without it.
    plist_bool(&p, "CADisableMinimumFrameDurationOnPhone", true);
    plist_write(&p, path);
}

#if defined(__APPLE__)
// The icon's images in its asset catalog: the device, its size in points, its scale, and its size in pixels. They are
// an app icon set's for iPhones and iPads from iOS 15 on, each made by icons_make, and the 1024 px one of the App
// Store.
static const struct catalog_icon {
    const char *idiom, *points;
    int scale, size;
} catalog_icons[] = {
    {"iphone", "20x20", 2, 40},   {"iphone", "20x20", 3, 60},          {"iphone", "29x29", 2, 58},
    {"iphone", "29x29", 3, 87},   {"iphone", "40x40", 2, 80},          {"iphone", "40x40", 3, 120},
    {"iphone", "60x60", 2, 120},  {"iphone", "60x60", 3, 180},         {"ipad", "20x20", 1, 20},
    {"ipad", "20x20", 2, 40},     {"ipad", "29x29", 1, 29},            {"ipad", "29x29", 2, 58},
    {"ipad", "40x40", 1, 40},     {"ipad", "40x40", 2, 80},            {"ipad", "76x76", 2, 152},
    {"ipad", "83.5x83.5", 2, 167}, {"ios-marketing", "1024x1024", 1, 1024},
};

// Writes the asset catalog of the icon in work, compiles it with actool into the app, and adds the icon's keys actool
// gives to the Info.plist at info.
static void compile_icon(bundle *b, const char *work, const char *app, const char *info) {
    char *catalog = join(work, "Assets.xcassets"), *set = join(catalog, "AppIcon.appiconset");
    make_folders(set);
    static const char catalog_contents[] = "{\"info\":{\"author\":\"cogtool\",\"version\":1}}\n";
    char *catalog_json = join(catalog, "Contents.json");
    write_whole(catalog_json, catalog_contents, sizeof catalog_contents - 1);
    char json[4096] = "{\"images\":[";
    size_t length = strlen(json);
    for (size_t i = 0; i < sizeof catalog_icons / sizeof *catalog_icons; i++) {
        const struct catalog_icon *icon = &catalog_icons[i];
        char name[32];
        snprintf(name, sizeof name, "icon-%d.png", icon->size);
        length += (size_t)snprintf(json + length, sizeof json - length,
                                   "%s{\"idiom\":\"%s\",\"size\":\"%s\",\"scale\":\"%dx\",\"filename\":\"%s\"}",
                                   i ? "," : "", icon->idiom, icon->points, icon->scale, name);
        char *png_path = join(set, name);
        if (system_kind(png_path) == entry_missing) {
            image made = icons_make(&b->icons, icon->size);
            size_t png_size;
            uint8_t *png = png_encode(made, &png_size);
            write_whole(png_path, png, png_size);
            free(png);
            free(made.rgba);
        }
        free(png_path);
    }
    length += (size_t)snprintf(json + length, sizeof json - length,
                               "],\"info\":{\"author\":\"cogtool\",\"version\":1}}\n");
    char *set_json = join(set, "Contents.json");
    write_whole(set_json, json, length);

    char *partial = join(work, "partial.plist"), *output;
    if (!system_run_reading(
            (const char *const[]){"/usr/bin/xcrun", "actool", "--compile", app, "--platform",
                                  b->simulator ? "iphonesimulator" : "iphoneos", "--minimum-deployment-target",
                                  minimum_os, "--app-icon", "AppIcon", "--output-partial-info-plist", partial,
                                  "--target-device", "iphone", "--target-device", "ipad", "--output-format",
                                  "human-readable-text", "--errors", "--warnings", catalog, nullptr},
            &output)) {
        fputs(output, stderr);
        fail("%s: actool cannot compile it", catalog);
    }
    free(output);

    // PlistBuddy's Merge, which reads its file's path after a backslash before each space or mark.
    char *command = allocate(sizeof "Merge " + 2 * strlen(partial));
    char *at = command + strlen(strcpy(command, "Merge "));
    for (const char *character = partial; *character; character++) {
        if ((unsigned char)*character < 0x80 && !isalnum((unsigned char)*character)) *at++ = '\\';
        *at++ = *character;
    }
    *at = '\0';
    system_run((const char *const[]){"/usr/libexec/PlistBuddy", "-c", command, info, nullptr});
    free(command);
    free(partial);
    free(set_json);
    free(catalog_json);
    free(set);
    free(catalog);
}

// Embeds the profile in the app and signs it with --sign's identity and the entitlements the profile grants, read from
// it in work: its application-identifier ends in --id where the profile's ends in a wildcard.
static void sign(const bundle *b, const char *work, const char *app) {
    found_file profile = file_at(b->profile, "embedded.mobileprovision");
    copy_files(&profile, 1, app);
    char *decoded = join(work, "profile.plist"), *entitlements = join(work, "entitlements.plist");
    ios_profile read = ios_profile_read(b->profile, decoded);
    system_run((const char *const[]){"/usr/bin/plutil", "-extract", "Entitlements", "xml1", "-o", entitlements, decoded,
                                     nullptr});
    size_t length = strlen(read.app_id);
    if (length > 0 && read.app_id[length - 1] == '*') {
        const char *dot = strchr(read.app_id, '.');
        size_t prefix = dot ? (size_t)(dot - read.app_id) + 1 : 0;
        char *app_id = allocate(prefix + strlen(b->id) + 1);
        memcpy(app_id, read.app_id, prefix);
        strcpy(app_id + prefix, b->id);
        system_run((const char *const[]){"/usr/bin/plutil", "-replace", "application-identifier", "-string", app_id,
                                         entitlements, nullptr});
        free(app_id);
    }
    apple_sign(app, b->sign, entitlements);
    free(entitlements);
    free(decoded);
}
#endif

void ios_write(bundle *b) {
    // A failure from here on removes what this run made: --out and the folders above it it made, else the work
    // folder alone, so nothing is left.
    char *made_out = find_outermost_missing(b->out);
    remove_on_failure(made_out);
    make_folders(b->out);
    char *app_name = allocate(strlen(b->name) + sizeof ".app");
    strcat(strcpy(app_name, b->name), ".app");
    char *app = join(b->out, app_name);
    char *work = allocate(strlen(app) + sizeof ".tmp");
    strcat(strcpy(work, app), ".tmp");
    if (system_kind(work) != entry_missing && !system_remove_tree(work))
        fail("%s: cannot remove it: %s", work, system_error());
    if (!made_out) remove_on_failure(work);

    // The app, made in the work folder: the executable, the files, the Info.plist and the icon, then the signature.
    char *made = join(work, app_name), *info = join(made, "Info.plist");
    copy_executable_and_library(b, made, nullptr);
    copy_files(b->shipped, b->shipped_count, made);
    write_info_plist(b, base_name(b->binaries[0]), info);
#if defined(__APPLE__)
    compile_icon(b, work, made, info);
    if (b->sign) sign(b, work, made);
#endif

    if (system_kind(app) != entry_missing && !system_remove_tree(app))
        fail("%s: cannot replace it: %s", app, system_error());
    if (!system_replace(made, app)) fail("%s: cannot write it: %s", app, system_error());
    remove_on_failure(nullptr);
    if (!system_remove_tree(work)) fail("%s: cannot remove it: %s", work, system_error());
    if (!b->simulator && !b->sign)
        fprintf(stderr,
                "cogtool: warning: %s is unsigned: a device runs an app signed with --profile and --sign alone\n", app);
    free(info);
    free(made);
    free(work);
    free(app);
    free(app_name);
    free(made_out);
}
