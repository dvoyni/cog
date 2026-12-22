// cogtool bundle android (architecture.md, Shipping: Android): <name>.apk from the game's shared library for each
// ABI given,
//
//     AndroidManifest.xml      from manifest_template, linked by aapt2 against API 35's android.jar
//     resources.arsc           aapt2's
//     res/mipmap-<density>-v4/ic_launcher.png
//                              the launcher icon at each density, from --icon, compiled and linked by aapt2
//     classes.dex              CogActivity's, from the Android cog zip, given as --cog
//     lib/<abi>/lib<name>.so   each library, in arm64-v8a or x86_64 by its ELF header, and libcog.so beside it where
//                              it loads it, and those of the --plugin-files folders for the ABI
//     assets/                  the --files folder's files, those of the --plugin-files folders' res/ and NOTICES.txt,
//                              where fs_api->create_disk("") reads
//
// every entry stored, so the libraries load from the APK and the assets read in place, aligned by zipalign to 16 KB
// pages and signed by apksigner with the release key the flags give, else the debug key, ~/.android/debug.keystore,
// which keytool makes where missing, as Android Studio does. It is made in <name>.apk.tmp beside the APK, then moved
// over it, so a failure leaves no partial APK.

#include "cogtool.h"

#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

// The oldest Android cog runs on, and the one the APK targets unless --target-sdk raises it, whose android.jar the
// manifest links against.
constexpr int min_sdk = 29;
constexpr int target_sdk = 35;

// The orientations --orientation takes, as cog_set_window_orientation names them, with the screenOrientation each
// writes: each follows the system's rotation lock, as the Go engine's cogship wrote them.
static const struct orientation {
    const char *name, *screen_orientation;
} orientations[] = {{"landscape", "userLandscape"}, {"portrait", "userPortrait"}, {"any", "fullUser"}};

// The launcher icon's densities, with its size in pixels at each, smallest first.
static const struct launcher_icon {
    const char *density;
    int size;
} launcher_icons[] = {{"mdpi", 48}, {"hdpi", 72}, {"xhdpi", 96}, {"xxhdpi", 144}, {"xxxhdpi", 192}};

// The oldest build-tools whose zipalign aligns to 16 KB pages, with -P, and the ones to install, which cog's dex is
// made with.
constexpr unsigned oldest_build_tools = 35;
static const char build_tools_package[] = "build-tools;37.0.0";

#if defined(_WIN32)
static const char executable_suffix[] = ".exe";
#else
static const char executable_suffix[] = "";
#endif

// The ABIs cog builds for Android, the Zig target each is built with, and its part of a --plugin-files folder, named as
// its cog zip is.
typedef struct abi {
    uint16_t machine;
    const char *name, *target, *part;
} abi;

static const abi abis[] = {
    {elf_machine_aarch64, "arm64-v8a", "aarch64-linux-android", "android-aarch64"},
    {elf_machine_x86_64, "x86_64", "x86_64-linux-android", "android-x86_64"},
};
constexpr size_t abi_count = sizeof abis / sizeof *abis;

// The debug key, as Android Studio makes it.
static const char debug_alias[] = "androiddebugkey";
static const char debug_password[] = "android";

// ---- the tools

// The formatted problem, in a buffer the next call reuses.
[[gnu::format(printf, 1, 2)]] static const char *format_problem(const char *format, ...) {
    static char text[2048];
    va_list args;
    va_start(args, format);
    vsnprintf(text, sizeof text, format, args);
    va_end(args);
    return text;
}

// The file named name in folder, with the suffix after it, from allocate; NULL where it is no file.
static char *find_file(const char *folder, const char *name, const char *suffix) {
    char *named = allocate(strlen(name) + strlen(suffix) + 1);
    strcat(strcpy(named, name), suffix);
    char *path = join(folder, named);
    free(named);
    if (system_kind(path) == entry_file) return path;
    free(path);
    return nullptr;
}

// The leading number of a build-tools folder's name, its major version; 0 where it has none.
static unsigned major_version(const char *name) {
    return *name >= '0' && *name <= '9' ? (unsigned)strtoul(name, nullptr, 10) : 0;
}

// Whether version a, dot-joined numbers, is older than b, number by number.
static bool is_older_version(const char *a, const char *b) {
    while (*a || *b) {
        char *a_end, *b_end;
        unsigned long x = strtoul(a, &a_end, 10), y = strtoul(b, &b_end, 10);
        if (x != y) return x < y;
        if (a_end == a || b_end == b) return strcmp(a, b) < 0;
        a = a_end + (*a_end == '.'), b = b_end + (*b_end == '.');
    }
    return false;
}

// The newest build-tools folder in sdk of oldest_build_tools or later, from allocate; NULL where there is none.
static char *find_newest_build_tools(const char *sdk) {
    char *all = join(sdk, "build-tools");
    const char *newest = nullptr;
    entry *entries = nullptr;
    size_t count = 0;
    if (system_kind(all) == entry_folder) entries = system_list(all, &count);
    for (size_t i = 0; i < count; i++)
        if (entries[i].kind == entry_folder && major_version(entries[i].name) >= oldest_build_tools &&
            (!newest || is_older_version(newest, entries[i].name)))
            newest = entries[i].name;
    char *path = newest ? join(all, newest) : nullptr;
    for (size_t i = 0; i < count; i++) free(entries[i].name);
    free(entries);
    free(all);
    return path;
}

// Finds the build-tools and android.jar in the SDK; NULL, else what is missing.
static const char *find_sdk_tools(android_tools *tools) {
    const char *variable = "ANDROID_HOME", *sdk = getenv(variable);
    if (!sdk || !sdk[0]) variable = "ANDROID_SDK_ROOT", sdk = getenv(variable);
    if (!sdk || !sdk[0])
        return "no Android SDK: neither ANDROID_HOME nor ANDROID_SDK_ROOT names one; install one with Android Studio "
               "or the command-line tools' sdkmanager, and set ANDROID_HOME to it";
    if (system_kind(sdk) != entry_folder)
        return format_problem("%s %s: not a folder; set it to the Android SDK's folder", variable, sdk);
    char *build_tools = find_newest_build_tools(sdk);
    if (!build_tools)
        return format_problem("the Android SDK %s holds no build-tools %u or later, whose zipalign aligns to 16 KB "
                              "pages; sdkmanager \"%s\" installs them",
                              sdk, oldest_build_tools, build_tools_package);
    char *lib = join(build_tools, "lib");
    tools->aapt2 = find_file(build_tools, "aapt2", executable_suffix);
    tools->zipalign = find_file(build_tools, "zipalign", executable_suffix);
    tools->apksigner_jar = find_file(lib, "apksigner.jar", "");
    free(lib);
    const char *missing = !tools->aapt2           ? "aapt2"
                          : !tools->zipalign      ? "zipalign"
                          : !tools->apksigner_jar ? "lib/apksigner.jar"
                                                  : nullptr;
    if (missing)
        return format_problem("the Android build-tools %s hold no %s; sdkmanager \"%s\" installs whole ones",
                              build_tools, missing, build_tools_package);
    free(build_tools);
    char platform[64];
    snprintf(platform, sizeof platform, "platforms/android-%d", target_sdk);
    char *platform_folder = join(sdk, platform);
    tools->android_jar = find_file(platform_folder, "android.jar", "");
    free(platform_folder);
    if (!tools->android_jar)
        return format_problem("the Android SDK %s holds no %s/android.jar, which the manifest is linked against; "
                              "sdkmanager \"platforms;android-%d\" installs it",
                              sdk, platform, target_sdk);
    return nullptr;
}

// Finds java and keytool; NULL, else what is missing.
static const char *find_jdk(android_tools *tools) {
    static const char how_to_install[] = "install a JDK of version 17 or later and set JAVA_HOME to it";
    const char *jdk = getenv("JAVA_HOME");
    if (!jdk || !jdk[0]) {
        tools->java = system_find_program("java");
        tools->keytool = system_find_program("keytool");
        if (!tools->java || !tools->keytool)
            return format_problem("no JDK, which apksigner and keytool run on: JAVA_HOME names none, and PATH holds "
                                  "no %s; %s",
                                  tools->java ? "keytool" : "java", how_to_install);
        return nullptr;
    }
    char *bin = join(jdk, "bin");
    tools->java = find_file(bin, "java", executable_suffix);
    tools->keytool = find_file(bin, "keytool", executable_suffix);
    free(bin);
    if (!tools->java || !tools->keytool)
        return format_problem("JAVA_HOME %s: holds no JDK, as it has no bin/%s%s, which apksigner and keytool run "
                              "on; %s",
                              jdk, tools->java ? "keytool" : "java", executable_suffix, how_to_install);
    return nullptr;
}

const char *android_find_tools(android_tools *tools) {
    *tools = (android_tools){};
    const char *missing = find_sdk_tools(tools);
    return missing ? missing : find_jdk(tools);
}

// ---- the libraries

// The ABI of the library at path, from its ELF header, its file in *elf; fails naming a file that is not a shared
// library for one of cog's ABIs.
static const abi *read_library_abi(const char *path, elf_file *elf) {
    static const char how_to_build[] = "build it for aarch64-linux-android or x86_64-linux-android";
    const char *why = read_elf(path, elf);
    if (why) fail("%s: not a shared library for arm64-v8a or x86_64: %s; %s", path, why, how_to_build);
    const abi *found = nullptr;
    for (size_t i = 0; i < abi_count; i++)
        if (abis[i].machine == elf->machine) found = &abis[i];
    if (!found)
        fail("%s: a library for machine %u, not arm64-v8a or x86_64, the ABIs cog builds for Android; %s", path,
             elf->machine, how_to_build);
    if (elf->type != elf_type_shared || elf->interpreter)
        fail("%s: an executable, not a shared library, which Android loads; link it with -shared", path);
    return found;
}

// Whether the library's file name is lib<name>.so, the name Android loads a library by.
static bool is_library_name(const char *file_name) {
    size_t length = strlen(file_name);
    return length > 6 && strncmp(file_name, "lib", 3) == 0 && strcmp(file_name + length - 3, ".so") == 0;
}

// The cog zip's lib/libcog.so, from allocate, checked to be for the ABI of the library at path, which loads it.
static char *find_libcog_for(const bundle *b, const char *path, const abi *library) {
    char *libcog = join(b->cog, "lib/libcog.so");
    if (system_kind(libcog) != entry_file)
        fail("%s: it loads libcog.so, and --cog %s holds no lib/libcog.so; give the folder the Android cog zip it "
             "linked against was unpacked into",
             path, b->cog);
    elf_file elf;
    const char *why = read_elf(libcog, &elf);
    if (why) fail("%s: %s", libcog, why);
    if (elf.machine != library->machine)
        fail("%s: it loads libcog.so, and --cog %s holds the libcog.so of another ABI than %s; give the %s cog zip, "
             "or link libcog.a to bundle both ABIs",
             path, b->cog, library->name, library->target);
    return libcog;
}

// Adds to b->libraries the library at source, in the APK's lib/<abi>/ as file_name.
static void ship_library_for(bundle *b, const abi *library, const char *source, const char *file_name) {
    char *path = join(library->name, file_name);
    ship_library(b, source, path);
    free(path);
}

// Ships the plugin files for the ABI: its CPU's part, and the libraries of every part it takes, in the APK's
// lib/<abi>/. Fails naming a library that is not a shared one for the ABI, or that is not lib<name>.so right in lib/,
// where Android finds it and zipalign aligns it.
static void ship_plugin_files_for(bundle *b, const abi *library) {
    ship_plugin_files(b, library->part);
    size_t first = b->library_count;
    ship_plugin_libraries(b, library->part, library->name);
    for (size_t i = first; i < b->library_count; i++) {
        const char *source = b->libraries[i].source, *file_name = b->libraries[i].path + strlen(library->name) + 1;
        if (strchr(file_name, '/') || !is_library_name(file_name))
            fail("%s: not named lib<name>.so right in lib/, as Android loads a library; rename it", source);
        elf_file elf;
        const abi *built_for = read_library_abi(source, &elf);
        if (built_for != library)
            fail("%s: a library for %s, which the APK would hold for %s; it belongs in %s/lib/", source,
                 built_for->name, library->name, built_for->part);
    }
}

// ---- the flags

// The screenOrientation --orientation writes, any's where it is NULL; fails naming a value of another name.
static const char *find_screen_orientation(const char *orientation) {
    if (!orientation) orientation = "any";
    for (size_t i = 0; i < sizeof orientations / sizeof *orientations; i++)
        if (strcmp(orientations[i].name, orientation) == 0) return orientations[i].screen_orientation;
    fail("--orientation %s: not landscape, portrait or any, as cog_set_window_orientation names them", orientation);
}

// The targetSdkVersion, --target-sdk's where given, else target_sdk; fails naming one that is no API level or is
// below target_sdk.
static int read_target_sdk(const char *value) {
    if (!value) return target_sdk;
    size_t digits = strspn(value, "0123456789");
    if (digits == 0 || digits > 4 || value[digits] != '\0')
        fail("--target-sdk %s: not an API level, a number such as %d", value, target_sdk + 1);
    int level = atoi(value);
    if (level < target_sdk) fail("--target-sdk %s: below %d, the oldest an APK of cog's targets", value, target_sdk);
    return level;
}

// A password's source, given to apksigner as it is and to keytool as an option such as -storepass:env and its value.
typedef struct password_source {
    char keytool_option[32];
    const char *keytool_value; // the variable's name or the file's path
} password_source;

// The source of the password flag gives, in apksigner's env:<variable> or file:<path> form, keytool's option for it
// being keytool_option. Fails naming the flag where it is in neither form, without its value, which may be the
// password itself, or names a variable that is not set or a file that is not there.
static password_source read_password_source(const char *flag, const char *keytool_option, const char *source) {
    password_source found = {};
    const char *form = strncmp(source, "env:", 4) == 0 ? "env" : strncmp(source, "file:", 5) == 0 ? "file" : nullptr;
    if (!form || !source[strlen(form) + 1])
        fail("%s: give env:<variable> or file:<path>, which apksigner reads the password from, so it stays off the "
             "command line",
             flag);
    snprintf(found.keytool_option, sizeof found.keytool_option, "%s:%s", keytool_option, form);
    found.keytool_value = source + strlen(form) + 1;
    if (form[0] == 'e' && !getenv(found.keytool_value))
        fail("%s %s: the variable %s is not set", flag, source, found.keytool_value);
    entry_kind kind = form[0] == 'f' ? system_kind(found.keytool_value) : entry_file;
    if (kind == entry_missing) fail("%s %s: cannot find it: %s", flag, source, system_error());
    if (kind != entry_file) fail("%s %s: not a file", flag, source);
    return found;
}

// The release key's password sources, read from the flags.
typedef struct release_key {
    password_source keystore_password, key_password; // key_password's option empty where --key-password is not given
} release_key;

// Reads the release key's flags, where given: the keystore, its alias and its password together, and each password
// in apksigner's env: or file: form. Fails naming a flag given without the others, or a bad one.
static release_key read_release_key(const bundle *b) {
    release_key key = {};
    if (!b->keystore) {
        const char *flag_without_keystore = b->key_alias           ? "--key-alias"
                             : b->keystore_password ? "--keystore-password"
                             : b->key_password      ? "--key-password"
                                                    : nullptr;
        if (flag_without_keystore)
            fail("%s: given without --keystore, the release key's keystore", flag_without_keystore);
        return key;
    }
    if (!b->key_alias || !b->keystore_password)
        fail("--keystore %s: needs --key-alias and --keystore-password too", b->keystore);
    entry_kind kind = system_kind(b->keystore);
    if (kind == entry_missing) fail("--keystore %s: cannot find it: %s", b->keystore, system_error());
    if (kind != entry_file) fail("--keystore %s: not a file", b->keystore);
    key.keystore_password = read_password_source("--keystore-password", "-storepass", b->keystore_password);
    if (b->key_password) key.key_password = read_password_source("--key-password", "-keypass", b->key_password);
    return key;
}

// Checks, through keytool, that the release key the flags give, where they give one, opens: the keystore with its
// password, holding the alias, and the alias's private key with its password, the keystore's where --key-password
// is not given.
static void check_release_key_opens(const bundle *b, const release_key *key, const android_tools *tools) {
    if (!b->keystore) return;
    const password_source *keystore_password = &key->keystore_password;
    // A certificate request reads the private key, so it checks all three; only where it fails do the lists tell
    // which is wrong.
    const char *certificate_request[12] = {tools->keytool, "-certreq", "-keystore", b->keystore, "-alias", b->key_alias,
                               keystore_password->keytool_option, keystore_password->keytool_value};
    if (b->key_password)
        certificate_request[8] = key->key_password.keytool_option,
        certificate_request[9] = key->key_password.keytool_value;
    if (system_run_quietly(certificate_request)) return;
    const char *keystore_listing[] = {tools->keytool, "-list", "-keystore", b->keystore, keystore_password->keytool_option,
                          keystore_password->keytool_value, nullptr};
    if (!system_run_quietly(keystore_listing))
        fail("--keystore %s: keytool cannot open it with --keystore-password %s: the password is wrong, or the file "
             "is no keystore",
             b->keystore, b->keystore_password);
    const char *alias_listing[] = {tools->keytool, "-list", "-keystore", b->keystore, keystore_password->keytool_option,
                                keystore_password->keytool_value, "-alias", b->key_alias, nullptr};
    if (!system_run_quietly(alias_listing))
        fail("--key-alias %s: --keystore %s holds no key by that alias", b->key_alias, b->keystore);
    fail("--key-alias %s: keytool cannot read its private key in --keystore %s with %s %s: the password is wrong, or "
         "the alias names a certificate alone",
         b->key_alias, b->keystore, b->key_password ? "--key-password" : "the keystore's password, --keystore-password",
         b->key_password ? b->key_password : b->keystore_password);
}

void android_check(bundle *b) {
    // The library given for each ABI so far.
    const char *library_for_abi[abi_count] = {};
    for (size_t i = 0; i < b->binary_count; i++) {
        const char *path = b->binaries[i];
        elf_file elf;
        const abi *library = read_library_abi(path, &elf);
        const char *name = base_name(path);
        if (!is_library_name(name))
            fail("%s: not named lib<name>.so, the name Android loads a library by; rename it", path);
        if (i > 0 && strcmp(name, base_name(b->binaries[0])) != 0)
            fail("%s and %s: named apart; the libraries for each ABI share one name, which CogActivity loads",
                 b->binaries[0], path);
        size_t index = (size_t)(library - abis);
        if (library_for_abi[index])
            fail("%s and %s: both for %s; give one library for each ABI", library_for_abi[index], path, library->name);
        library_for_abi[index] = path;
        ship_library_for(b, library, path, name);
        if (elf.needs_libcog) ship_library_for(b, library, find_libcog_for(b, path, library), "libcog.so");
    }
    for (size_t i = 0; i < abi_count; i++)
        if (library_for_abi[i]) ship_plugin_files_for(b, &abis[i]);
    char *dex = join(b->cog, "classes.dex");
    if (system_kind(dex) != entry_file)
        fail("--cog %s: holds no classes.dex; give the folder an Android cog zip was unpacked into", b->cog);
    free(dex);
    find_screen_orientation(b->orientation);
    read_target_sdk(b->target_sdk);
    for (size_t i = 0; i < b->permission_count; i++)
        if (!b->permissions[i][0]) fail("--permission: empty");
    release_key key = read_release_key(b);
    android_tools tools;
    const char *missing = android_find_tools(&tools);
    if (missing) fail("%s", missing);
    check_release_key_opens(b, &key, &tools);
}

// ---- the manifest

// The manifest, given the package, the version code, the version name, the target SDK, the permissions' lines, the
// label, the category, the screen orientation and the library's name, each text as an attribute's. Its icon is the
// launcher icon. Every configuration change Android 15 has is handled in place, so a turn or a font change never
// restarts the game, and Back stays a key, which cog reads as a close request.
static const char manifest_template[] =
    "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n"
    "<manifest xmlns:android=\"http://schemas.android.com/apk/res/android\"\n"
    "    package=\"%s\"\n"
    "    android:versionCode=\"%lld\"\n"
    "    android:versionName=\"%s\">\n"
    "    <uses-sdk android:minSdkVersion=\"%d\" android:targetSdkVersion=\"%d\"/>\n"
    "%s"
    "    <application\n"
    "        android:label=\"%s\"\n"
    "        android:icon=\"@mipmap/ic_launcher\"\n"
    "        android:appCategory=\"%s\"\n"
    "        android:hasCode=\"true\"\n"
    "        android:extractNativeLibs=\"false\"\n"
    "        android:enableOnBackInvokedCallback=\"false\"\n"
    "        android:theme=\"@android:style/Theme.NoTitleBar.Fullscreen\">\n"
    "        <activity\n"
    "            android:name=\"com.dvoyni.cog.CogActivity\"\n"
    "            android:exported=\"true\"\n"
    "            android:launchMode=\"singleTask\"\n"
    "            android:screenOrientation=\"%s\"\n"
    "            android:configChanges=\"mcc|mnc|locale|touchscreen|keyboard|keyboardHidden|navigation|screenLayout|"
    "fontScale|uiMode|orientation|density|screenSize|smallestScreenSize|layoutDirection|colorMode|"
    "fontWeightAdjustment|grammaticalGender\">\n"
    "            <meta-data android:name=\"android.app.lib_name\" android:value=\"%s\"/>\n"
    "            <intent-filter>\n"
    "                <action android:name=\"android.intent.action.MAIN\"/>\n"
    "                <category android:name=\"android.intent.category.LAUNCHER\"/>\n"
    "            </intent-filter>\n"
    "        </activity>\n"
    "    </application>\n"
    "</manifest>\n";

// text as an attribute's value that aapt2 reads back as text, from allocate: a backslash before each backslash and
// quote, which aapt2 takes as escapes, and before a leading @ or ?, which it takes for a reference; then XML's &, <,
// > and " escaped.
static char *escape_attribute_text(const char *text) {
    char *escaped = allocate(strlen(text) * 7 + 2), *at = escaped;
    if (text[0] == '@' || text[0] == '?') *at++ = '\\';
    for (const char *c = text; *c; c++) {
        if (*c == '\\' || *c == '"' || *c == '\'') *at++ = '\\';
        const char *entity = *c == '&'   ? "&amp;"
                             : *c == '<' ? "&lt;"
                             : *c == '>' ? "&gt;"
                             : *c == '"' ? "&quot;"
                                         : nullptr;
        if (entity) memcpy(at, entity, strlen(entity)), at += strlen(entity);
        else *at++ = *c;
    }
    *at = '\0';
    return escaped;
}

// The uses-permission lines of the permissions given, from allocate.
static char *make_permission_lines(const bundle *b) {
    static const char line[] = "    <uses-permission android:name=\"%s\"/>\n";
    // Each name escaped at its longest, as escape_attribute_text allocates it.
    size_t length = 1;
    for (size_t i = 0; i < b->permission_count; i++) length += sizeof line + strlen(b->permissions[i]) * 7 + 2;
    char *lines = allocate(length), *at = lines;
    *at = '\0';
    for (size_t i = 0; i < b->permission_count; i++) {
        char *name = escape_attribute_text(b->permissions[i]);
        at += sprintf(at, line, name);
        free(name);
    }
    return lines;
}

// Writes the manifest at path, for the library named name, without lib and .so. Its version code is the time it is
// bundled in minutes, so each bundle installs over the one before.
static void write_manifest(const bundle *b, const char *name, const char *path) {
    char *package = escape_attribute_text(b->id), *version = escape_attribute_text(b->version),
         *label = escape_attribute_text(b->name), *library = escape_attribute_text(name),
         *permissions = make_permission_lines(b);
    long long code = (long long)time(nullptr) / 60;
    int sdk = read_target_sdk(b->target_sdk);
    const char *orientation = find_screen_orientation(b->orientation);
#define MANIFEST_ARGUMENTS                                                                                             \
    package, code, version, min_sdk, sdk, permissions, label, b->category, orientation, library
    int length = snprintf(nullptr, 0, manifest_template, MANIFEST_ARGUMENTS);
    char *text = allocate((size_t)length + 1);
    snprintf(text, (size_t)length + 1, manifest_template, MANIFEST_ARGUMENTS);
#undef MANIFEST_ARGUMENTS
    write_whole(path, text, (size_t)length);
    free(text);
    free(permissions);
    free(library);
    free(label);
    free(version);
    free(package);
}

// ---- the zip

// The CRC-32 of zip, of the size bytes at bytes, after crc, the one of the bytes before them.
static uint32_t crc32_update(uint32_t crc, const uint8_t *bytes, size_t size) {
    static uint32_t table[256];
    if (!table[1])
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t c = i;
            for (int k = 0; k < 8; k++) c = c & 1 ? 0xedb88320 ^ c >> 1 : c >> 1;
            table[i] = c;
        }
    crc = ~crc;
    for (size_t i = 0; i < size; i++) crc = table[(crc ^ bytes[i]) & 0xff] ^ crc >> 8;
    return ~crc;
}

// The CRC-32 of f's bytes, failing where it cannot be read or no longer has its size.
static uint32_t compute_file_crc32(const found_file *f) {
    FILE *in = system_open(f->source, "rb");
    if (!in) fail("%s: cannot read it: %s", f->source, system_error());
    static uint8_t buffer[1 << 16];
    uint32_t crc = 0;
    uint64_t read = 0;
    for (size_t got; (got = fread(buffer, 1, sizeof buffer, in)) > 0; read += got)
        crc = crc32_update(crc, buffer, got);
    if (ferror(in)) fail("%s: cannot read it: %s", f->source, system_error());
    fclose(in);
    if (read != f->size) fail("%s: it changed while it was read", f->source);
    return crc;
}

static void put_le16(uint8_t *at, uint16_t value) {
    at[0] = (uint8_t)value, at[1] = (uint8_t)(value >> 8);
}

static void put_le32(uint8_t *at, uint32_t value) {
    put_le16(at, (uint16_t)value), put_le16(at + 2, (uint16_t)(value >> 16));
}

// A zip entry's fields its local header and its central directory record share, from the version it needs on: 1.0,
// UTF-8 names, stored, dated 1980-01-01 at 00:00 so the bytes depend on the files alone, its CRC-32, its sizes and its
// name's length.
static void put_entry_fields(uint8_t *at, uint32_t crc, uint32_t size, uint16_t name_length) {
    put_le16(at, 10);
    put_le16(at + 2, 0x0800);
    put_le16(at + 4, 0);
    put_le16(at + 6, 0);
    put_le16(at + 8, 1 << 5 | 1);
    put_le32(at + 10, crc);
    put_le32(at + 14, size);
    put_le32(at + 18, size);
    put_le16(at + 22, name_length);
    put_le16(at + 24, 0);
}

// Writes the zip at path holding each file at its path, stored. Fails where it would pass a zip's 4 GB or 65535
// entries, which an APK needs no ZIP64 for.
static void write_zip(const found_file *files, size_t count, const char *path) {
    if (count >= UINT16_MAX) fail("%s: more than a zip's %u files", path, UINT16_MAX - 1);
    FILE *out = system_open(path, "wb");
    if (!out) fail("%s: cannot write it: %s", path, system_error());
    uint32_t *crcs = allocate(count * sizeof *crcs), *offsets = allocate(count * sizeof *offsets);
    uint64_t at = 0;
    for (size_t i = 0; i < count; i++) {
        size_t name_length = strlen(files[i].path);
        if (at + 30 + name_length + files[i].size > UINT32_MAX)
            fail("%s: its files come to more than a zip's 4 GB", path);
        crcs[i] = compute_file_crc32(&files[i]);
        offsets[i] = (uint32_t)at;
        uint8_t header[30];
        put_le32(header, 0x04034b50);
        put_entry_fields(header + 4, crcs[i], (uint32_t)files[i].size, (uint16_t)name_length);
        put_bytes(out, path, header, sizeof header);
        put_bytes(out, path, files[i].path, name_length);
        copy_file_into(out, path, &files[i]);
        at += 30 + name_length + files[i].size;
    }
    uint64_t directory = at;
    for (size_t i = 0; i < count; i++) {
        size_t name_length = strlen(files[i].path);
        // Made by 2.0, then the shared fields, no comment, on disk 0, with no attributes, and its local header's
        // offset.
        uint8_t record[46] = {};
        put_le32(record, 0x02014b50);
        put_le16(record + 4, 20);
        put_entry_fields(record + 6, crcs[i], (uint32_t)files[i].size, (uint16_t)name_length);
        put_le32(record + 42, offsets[i]);
        put_bytes(out, path, record, sizeof record);
        put_bytes(out, path, files[i].path, name_length);
        at += sizeof record + name_length;
    }
    if (at > UINT32_MAX) fail("%s: its files come to more than a zip's 4 GB", path);
    // The end of the central directory: on disk 0, its entries, its size and where it starts, and no comment.
    uint8_t end[22] = {};
    put_le32(end, 0x06054b50);
    put_le16(end + 8, (uint16_t)count);
    put_le16(end + 10, (uint16_t)count);
    put_le32(end + 12, (uint32_t)(at - directory));
    put_le32(end + 16, (uint32_t)directory);
    put_bytes(out, path, end, sizeof end);
    if (fclose(out) != 0) fail("%s: cannot write it: %s", path, system_error());
    free(offsets);
    free(crcs);
}

// ---- the APK

// The debug key's keystore, from allocate: ~/.android/debug.keystore, which keytool makes where missing, its key
// androiddebugkey and its passwords android, as Android Studio makes it.
static char *prepare_debug_keystore(const android_tools *tools) {
    const char *home = system_home();
    if (!home)
        fail("no home folder, whose .android/debug.keystore holds the debug key: HOME, or USERPROFILE on Windows, "
             "names none");
    char *folder = join(home, ".android"), *keystore = join(folder, "debug.keystore");
    if (system_kind(keystore) == entry_missing) {
        make_folders(folder);
        system_run((const char *const[]){tools->keytool, "-genkeypair", "-keystore", keystore, "-storepass",
                                         debug_password, "-keypass", debug_password, "-alias", debug_alias, "-keyalg",
                                         "RSA", "-keysize", "2048", "-validity", "10950", "-dname",
                                         "CN=Android Debug,O=Android,C=US", nullptr});
    }
    free(folder);
    return keystore;
}

// Writes the launcher icon at each density into the folder resources, as mipmap-<density>-v4/ic_launcher.png, and
// makes the folder aapt2 links it into under linked/res. The -v4 is the one aapt2 adds to a density's folder, and
// aapt2 for Windows makes no folders under --output-to-dir, so they are named and made here.
static void write_launcher_icons(bundle *b, const char *resources, const char *linked) {
    char *linked_resources = join(linked, "res");
    for (size_t i = 0; i < sizeof launcher_icons / sizeof *launcher_icons; i++) {
        char folder_name[32];
        snprintf(folder_name, sizeof folder_name, "mipmap-%s-v4", launcher_icons[i].density);
        char *folder = join(resources, folder_name), *path = join(folder, "ic_launcher.png"),
             *linked_folder = join(linked_resources, folder_name);
        make_folders(folder);
        make_folders(linked_folder);
        image made = icons_make(&b->icons, launcher_icons[i].size);
        size_t byte_size;
        uint8_t *png = png_encode(made, &byte_size);
        write_whole(path, png, byte_size);
        free(png);
        free(made.rgba);
        free(linked_folder);
        free(path);
        free(folder);
    }
    free(linked_resources);
}

// Adds what to files, their count in *count with room for *capacity.
static found_file *add_file(found_file *files, size_t *count, size_t *capacity, found_file what) {
    files = grow(files, capacity, *count, sizeof *files);
    files[(*count)++] = what;
    return files;
}

// Adds each of the added files to files as add_file does, its path under folder.
static found_file *add_files_in(found_file *files, size_t *count, size_t *capacity, const found_file *added,
                                size_t added_count, const char *folder) {
    for (size_t i = 0; i < added_count; i++) {
        found_file file = added[i];
        file.path = join(folder, added[i].path);
        files = add_file(files, count, capacity, file);
    }
    return files;
}

void android_write(bundle *b) {
    android_tools tools;
    android_find_tools(&tools);
    // A failure from here on removes what this run made: --out and the folders above it it made, else the work
    // folder alone, so nothing is left.
    char *made_out = find_outermost_missing(b->out);
    remove_on_failure(made_out);
    make_folders(b->out);
    char *apk_name = allocate(strlen(b->name) + sizeof ".apk");
    strcat(strcpy(apk_name, b->name), ".apk");
    char *apk = join(b->out, apk_name);
    char *work = allocate(strlen(apk) + sizeof ".tmp");
    strcat(strcpy(work, apk), ".tmp");
    if (system_kind(work) != entry_missing && !system_remove_tree(work))
        fail("%s: cannot remove it: %s", work, system_error());
    if (!made_out) remove_on_failure(work);
    char *linked = join(work, "linked");
    make_folders(linked);

    // The launcher icon at each density, which aapt2 compiles, then links with the manifest into the binary one,
    // resources.arsc and the icons' entries.
    char *resources = join(work, "res"), *compiled = join(work, "compiled.zip");
    write_launcher_icons(b, resources, linked);
    system_run((const char *const[]){tools.aapt2, "compile", "--dir", resources, "-o", compiled, nullptr});
    const char *library_file = base_name(b->binaries[0]);
    char *name = join("", library_file + 3);
    name[strlen(name) - 3] = '\0';
    char *manifest = join(work, "AndroidManifest.xml");
    write_manifest(b, name, manifest);
    system_run((const char *const[]){tools.aapt2, "link", "--output-to-dir", "-o", linked, "--manifest", manifest,
                                     "-I", tools.android_jar, compiled, nullptr});

    // The APK's entries: aapt2's, the dex, the libraries, then the assets.
    size_t count = 0, capacity = 0;
    found_file *files = find_files(linked, &count);
    capacity = count;
    char *dex = join(b->cog, "classes.dex");
    files = add_file(files, &count, &capacity, file_at(dex, "classes.dex"));
    files = add_files_in(files, &count, &capacity, b->libraries, b->library_count, "lib");
    files = add_files_in(files, &count, &capacity, b->shipped, b->shipped_count, "assets");
    char *unaligned = join(work, "unaligned.apk"), *aligned = join(work, "aligned.apk"),
         *signed_apk = join(work, "signed.apk");
    write_zip(files, count, unaligned);

    // The libraries aligned to 16 KB pages and the rest to 4 bytes, then signed with the release key, its passwords
    // read by apksigner itself, or else the debug key; v4's signature, a file beside the APK for incremental installs,
    // is left out.
    system_run((const char *const[]){tools.zipalign, "-f", "-P", "16", "4", unaligned, aligned, nullptr});
    char debug_password_source[64];
    snprintf(debug_password_source, sizeof debug_password_source, "pass:%s", debug_password);
    const char *keystore = b->keystore ? b->keystore : prepare_debug_keystore(&tools),
               *alias = b->keystore ? b->key_alias : debug_alias,
               *keystore_password = b->keystore ? b->keystore_password : debug_password_source,
               *key_password = b->keystore ? b->key_password : debug_password_source;
    const char *signing_command[20] = {tools.java,      "-jar",           tools.apksigner_jar,    "sign",
                            "--ks",          keystore,         "--ks-pass",            keystore_password,
                            "--ks-key-alias", alias,           "--v4-signing-enabled", "false",
                            "--out",         signed_apk};
    size_t argument_count = 14;
    if (key_password) signing_command[argument_count++] = "--key-pass", signing_command[argument_count++] = key_password;
    signing_command[argument_count++] = aligned;
    system_run(signing_command);
    if (!system_replace(signed_apk, apk)) fail("%s: cannot write it: %s", apk, system_error());
    remove_on_failure(nullptr);
    free(made_out);
    if (!system_remove_tree(work)) fail("%s: cannot remove it: %s", work, system_error());
}
