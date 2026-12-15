// cogtool bundle android (architecture.md, Shipping: Android), through its command line: its refusals, each in one
// line with nothing written, with fake libraries and, for the tools, a fake SDK and JDK; and, where the Android SDK's
// tools and a JDK are installed, the APK it makes of fake libraries, read back by aapt2, zipalign and apksigner, and
// the debug key it makes and reuses. Each test keeps the debug key in its scratch folder, never in the user's home.
// A bundled game installed and started on a device is zig build test-apk's.

// setenv and unsetenv, which glibc declares under -std=c23 only when asked, before the first header.
#define _DEFAULT_SOURCE

#include "scratch.h"

#include "cogtool.h"

#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#include <windows.h>
#define EXECUTABLE_SUFFIX ".exe"
#else
#define EXECUTABLE_SUFFIX ""
#endif

// ---- environment variables, given back as each test ends

typedef struct saved_variable {
    const char *name;
    char *value; // NULL where it was unset
} saved_variable;

static saved_variable saved_variables[16];
static int saved_count;

// Sets the variable, for this program and the programs it runs, or unsets it where value is NULL.
static void put_variable(const char *name, const char *value) {
#if defined(_WIN32)
    _putenv_s(name, value ? value : "");
    wide_buffer wide_name, wide_value;
    SetEnvironmentVariableW(wide(name, wide_name), value ? wide(value, wide_value) : nullptr);
#else
    if (value) setenv(name, value, 1);
    else unsetenv(name);
#endif
}

static void restore_variables(void) {
    while (saved_count > 0) {
        saved_variable *s = &saved_variables[--saved_count];
        put_variable(s->name, s->value);
        free(s->value);
    }
}

// Sets the variable, or unsets it where value is NULL, until the test ends.
static void set_variable(const char *name, const char *value) {
    if (saved_count == 0) test_at_end(restore_variables);
    const char *old = getenv(name);
    saved_variables[saved_count++] = (saved_variable){name, old ? strdup(old) : nullptr};
    put_variable(name, value);
}

// The variable naming the home folder, whose .android/debug.keystore holds the debug key.
#if defined(_WIN32)
static const char home_variable[] = "USERPROFILE";
#else
static const char home_variable[] = "HOME";
#endif

// ---- the inputs, in the scratch folder

static const char notices_text[] = "cog's licence, and every notice inside the libraries";
static const char dex_text[] = "dex\n035\0CogActivity";
static const char level_text[] = "the first level";

// The game's name, with what the manifest escapes.
#define GAME_NAME "Tom & Jerry's"

// Writes a fake library at name in the scratch folder, giving its path: an ELF of the class, for machine, of type,
// needing the library needed where given.
static const char *write_library(const char *name, int elf_class, uint16_t machine, uint16_t type, const char *needed) {
    const char *path = in_scratch(name);
    return write_elf(path, elf_class, machine, type, type == elf_exec, needed, nullptr) ? path : nullptr;
}

// Where a bundle is written, from what.
typedef struct inputs {
    const char *out, *cog, *files, *arm64, *x86_64, *home;
} inputs;

// A bundle into out, of a library for each ABI, named libgame.so, from a cog zip's folder holding NOTICES.txt and
// classes.dex, and a files folder holding level.txt and sub/data.bin, with the debug key kept in home, the test's
// home folder.
static inputs make_inputs(void) {
    in_scratch("arm64/");
    in_scratch("x86_64/");
    inputs in = {
        in_scratch("out"),
        in_scratch("cog/"),
        in_scratch("files/"),
        write_library("arm64/libgame.so", 2, elf_machine_aarch64, elf_dyn, nullptr),
        write_library("x86_64/libgame.so", 2, elf_x86_64, elf_dyn, nullptr),
        in_scratch("home/"),
    };
    write_file(in_scratch("cog/NOTICES.txt"), notices_text, sizeof notices_text - 1);
    write_file(in_scratch("cog/classes.dex"), dex_text, sizeof dex_text - 1);
    write_file(in_scratch("files/level.txt"), level_text, sizeof level_text - 1);
    in_scratch("files/sub/");
    write_file(in_scratch("files/sub/data.bin"), "\x00\x01\x02", 3);
    set_variable(home_variable, in.home);
    return in;
}

// The path of name inside the folder.
static const char *in_folder(const char *folder, const char *name) {
    static path_buffer paths[8];
    static int next;
    char *path = paths[next++ % 8];
    snprintf(path, sizeof(path_buffer), "%s/%s", folder, name);
    return path;
}

// The APK bundling in writes.
static const char *apk_path(const inputs *in) {
    return in_folder(in->out, GAME_NAME ".apk");
}

// Runs cogtool bundle android for in, with the given binaries, into *child.
#define BUNDLE(child, in, ...)                                                                                       \
    COGTOOL(child, "bundle", "android", "--out", (in).out, "--cog", (in).cog, "--name", GAME_NAME, "--id",          \
            "com.example.game", "--version", "1.2.3", "--files", (in).files, __VA_ARGS__)

#define TEXTS(...) ((const char *const[]){__VA_ARGS__, nullptr})

// Checks bundling in with the given binaries fails in one line naming each text, and writes nothing.
#define BUNDLE_FAILS(in, texts, ...)                                                                                 \
    do {                                                                                                             \
        struct test_child child_;                                                                                    \
        BUNDLE(&child_, in, __VA_ARGS__);                                                                            \
        CHECK(failed_in_one_line(&child_, 1));                                                                       \
        for (const char *const *text_ = (texts); *text_; text_++) {                                                  \
            if (!strstr(child_.output, *text_)) printf("    no \"%s\" in %s", *text_, child_.output);                \
            CHECK(strstr(child_.output, *text_));                                                                    \
        }                                                                                                            \
        CHECK(!exists((in).out));                                                                                    \
    } while (0)

// Bundles in, checking cogtool exits with 0.
#define BUNDLE_OK(in, ...)                                                                                           \
    do {                                                                                                             \
        struct test_child child_;                                                                                    \
        BUNDLE(&child_, in, __VA_ARGS__);                                                                            \
        if (child_.exit_code != 0) printf("    %s", child_.output);                                                  \
        CHECK_EQ_INT(0, child_.exit_code);                                                                           \
    } while (0)

// ---- refusals

SCRATCH_TEST(bundle_android_refuses_a_library_of_another_abi_or_two_for_one_abi) {
    inputs in = make_inputs();
    in_scratch("arm/");
    const char *arm = write_library("arm/libgame.so", 1, elf_arm, elf_dyn, nullptr);
    BUNDLE_FAILS(in, TEXTS("libgame.so: not a shared library for arm64-v8a or x86_64: a 32-bit ELF",
                           "build it for aarch64-linux-android or x86_64-linux-android"),
                 arm);
    in_scratch("riscv/");
    const char *riscv = write_library("riscv/libgame.so", 2, 243, elf_dyn, nullptr);
    BUNDLE_FAILS(in, TEXTS("libgame.so: a library for machine 243, not arm64-v8a or x86_64",
                           "build it for aarch64-linux-android or x86_64-linux-android"),
                 in.arm64, riscv);
    in_scratch("again/");
    const char *again = write_library("again/libgame.so", 2, elf_machine_aarch64, elf_dyn, nullptr);
    BUNDLE_FAILS(in, TEXTS("both for arm64-v8a", "give one library for each ABI"), in.arm64, again);
    BUNDLE_FAILS(in, TEXTS("bundle android takes a binary for each ABI, given 3"), in.arm64, in.x86_64, again);
}

SCRATCH_TEST(bundle_android_refuses_libraries_named_apart_one_not_named_lib_so_and_an_executable) {
    inputs in = make_inputs();
    const char *other = write_library("x86_64/libother.so", 2, elf_x86_64, elf_dyn, nullptr);
    BUNDLE_FAILS(in, TEXTS("libother.so: named apart", "share one name, which CogActivity loads"), in.arm64, other);
    const char *plain = write_library("arm64/game.so", 2, elf_machine_aarch64, elf_dyn, nullptr);
    BUNDLE_FAILS(in, TEXTS("game.so: not named lib<name>.so"), plain);
    const char *executable = write_library("arm64/libgame", 2, elf_machine_aarch64, elf_exec, nullptr);
    BUNDLE_FAILS(in, TEXTS("libgame: an executable, not a shared library", "-shared"), executable);
}

SCRATCH_TEST(bundle_android_refuses_a_cog_folder_without_classes_dex_or_the_libcog_so_a_library_loads) {
    inputs in = make_inputs();
    system_remove(in_scratch("cog/classes.dex"));
    BUNDLE_FAILS(in, TEXTS("--cog", "holds no classes.dex", "Android cog zip"), in.arm64);
    write_file(in_scratch("cog/classes.dex"), dex_text, sizeof dex_text - 1);

    in_scratch("dynamic/");
    const char *dynamic = write_library("dynamic/libgame.so", 2, elf_machine_aarch64, elf_dyn, "libcog.so");
    BUNDLE_FAILS(in, TEXTS("libgame.so: it loads libcog.so", "holds no lib/libcog.so"), dynamic);
    // The cog zip of the other ABI.
    in_scratch("cog/lib/");
    write_library("cog/lib/libcog.so", 2, elf_x86_64, elf_dyn, nullptr);
    BUNDLE_FAILS(in, TEXTS("libgame.so: it loads libcog.so", "of another ABI than arm64-v8a",
                           "give the aarch64-linux-android cog zip, or link libcog.a"),
                 dynamic);
}

// Writes a fake file at name in the scratch folder.
static void write_fake(const char *name) {
    write_file(in_scratch(name), "", 0);
}

SCRATCH_TEST(bundle_android_refuses_a_missing_sdk_build_tools_platform_or_jdk_saying_what_to_install) {
    inputs in = make_inputs();
    set_variable("ANDROID_HOME", nullptr);
    set_variable("ANDROID_SDK_ROOT", nullptr);
    BUNDLE_FAILS(in, TEXTS("no Android SDK", "ANDROID_HOME", "sdkmanager"), in.arm64);
    set_variable("ANDROID_HOME", in_scratch("missing"));
    BUNDLE_FAILS(in, TEXTS("ANDROID_HOME", "missing: not a folder"), in.arm64);

    // ANDROID_SDK_ROOT where ANDROID_HOME names none, and build-tools older than 35, whose zipalign has no -P.
    set_variable("ANDROID_HOME", nullptr);
    set_variable("ANDROID_SDK_ROOT", in_scratch("sdk/"));
    BUNDLE_FAILS(in, TEXTS("holds no build-tools 35 or later", "sdkmanager \"build-tools;37.0.0\""), in.arm64);
    in_scratch("sdk/build-tools/");
    in_scratch("sdk/build-tools/34.0.0/");
    BUNDLE_FAILS(in, TEXTS("holds no build-tools 35 or later"), in.arm64);
    // The newest, 35.0.1 over 35.0.0 and 34.0.0, missing a tool.
    in_scratch("sdk/build-tools/35.0.0/");
    in_scratch("sdk/build-tools/35.0.0/lib/");
    in_scratch("sdk/build-tools/35.0.1/");
    in_scratch("sdk/build-tools/35.0.1/lib/");
    write_fake("sdk/build-tools/35.0.0/aapt2" EXECUTABLE_SUFFIX);
    write_fake("sdk/build-tools/35.0.0/zipalign" EXECUTABLE_SUFFIX);
    write_fake("sdk/build-tools/35.0.0/lib/apksigner.jar");
    write_fake("sdk/build-tools/35.0.1/aapt2" EXECUTABLE_SUFFIX);
    write_fake("sdk/build-tools/35.0.1/lib/apksigner.jar");
    BUNDLE_FAILS(in, TEXTS("35.0.1 hold no zipalign", "sdkmanager \"build-tools;37.0.0\" installs whole ones"),
                 in.arm64);
    write_fake("sdk/build-tools/35.0.1/zipalign" EXECUTABLE_SUFFIX);
    BUNDLE_FAILS(in, TEXTS("platforms/android-35/android.jar", "sdkmanager \"platforms;android-35\""), in.arm64);
    in_scratch("sdk/platforms/");
    in_scratch("sdk/platforms/android-35/");
    write_fake("sdk/platforms/android-35/android.jar");

    // A JDK without keytool, then none at all.
    set_variable("JAVA_HOME", in_scratch("jdk/"));
    in_scratch("jdk/bin/");
    write_fake("jdk/bin/java" EXECUTABLE_SUFFIX);
    BUNDLE_FAILS(in, TEXTS("JAVA_HOME", "holds no JDK", "bin/keytool", "install a JDK"), in.arm64);
    set_variable("JAVA_HOME", nullptr);
    set_variable("PATH", in_scratch("empty/"));
    BUNDLE_FAILS(in, TEXTS("no JDK", "PATH holds no java", "install a JDK"), in.arm64);
}

// ---- the APK, where the tools are installed

// Skips the test unless the Android SDK's tools and a JDK are installed, finding them in *tools.
#define NEEDS_ANDROID_TOOLS(tools)                                                                                   \
    do {                                                                                                             \
        const char *missing_ = android_find_tools(tools);                                                            \
        if (missing_) SKIP("%s", missing_);                                                                          \
    } while (0)

static uint16_t read_le16(const uint8_t *at) {
    return (uint16_t)(at[0] | at[1] << 8);
}

// The data of the entry named name in the zip of size bytes, its size in *entry_size, where it is stored; NULL where
// it has no such entry or it is compressed.
static const uint8_t *find_stored_entry(const uint8_t *zip, size_t size, const char *name, size_t *entry_size) {
    if (size < 22) return nullptr;
    size_t end = size - 22;
    while (read_le32(zip + end) != 0x06054b50)
        if (end-- == 0) return nullptr;
    size_t count = read_le16(zip + end + 10), at = read_le32(zip + end + 16);
    for (size_t i = 0; i < count && at + 46 <= size; i++) {
        uint16_t method = read_le16(zip + at + 10), name_length = read_le16(zip + at + 28);
        size_t next = at + 46 + name_length + read_le16(zip + at + 30) + read_le16(zip + at + 32);
        if (name_length == strlen(name) && memcmp(zip + at + 46, name, name_length) == 0) {
            if (method != 0) return nullptr;
            size_t local = read_le32(zip + at + 42);
            *entry_size = read_le32(zip + at + 20);
            return zip + local + 30 + read_le16(zip + local + 26) + read_le16(zip + local + 28);
        }
        at = next;
    }
    return nullptr;
}

// Whether the zip holds the entry named name stored, its bytes the size at bytes, printing its name where not.
static bool holds_stored(const uint8_t *zip, size_t size, const char *name, const void *bytes, size_t byte_size) {
    size_t entry_size = 0;
    const uint8_t *entry = find_stored_entry(zip, size, name, &entry_size);
    bool ok = entry && entry_size == byte_size && memcmp(entry, bytes, byte_size) == 0;
    if (!ok) printf("    %s: not stored with its bytes\n", name);
    return ok;
}

// Whether the zip holds the entry named name stored, its bytes those of the file at path.
static bool holds_stored_file(const uint8_t *zip, size_t size, const char *name, const char *path) {
    size_t byte_size;
    uint8_t *bytes = read_file(path, &byte_size);
    bool ok = bytes && holds_stored(zip, size, name, bytes, byte_size);
    free(bytes);
    return ok;
}

// Runs the tool with its arguments up to a NULL, checking it exits with 0, into *child.
#define RUN_TOOL(child, ...)                                                                                         \
    do {                                                                                                             \
        const char *argv_[] = {__VA_ARGS__, nullptr};                                                                \
        RUN_PROGRAM(argv_, (child));                                                                                 \
        if ((child)->exit_code != 0) printf("    %s", (child)->output);                                              \
        CHECK_EQ_INT(0, (child)->exit_code);                                                                         \
    } while (0)

// Checks text holds line, printing it where it does not.
#define HOLDS_LINE(text, line)                                                                                       \
    do {                                                                                                             \
        if (!strstr((text), (line))) printf("    no \"%s\" in:\n%s\n", (line), (text));                              \
        CHECK(strstr((text), (line)));                                                                               \
    } while (0)

SCRATCH_TEST(the_apk_holds_the_libraries_stored_by_abi_classes_dex_and_the_files_in_its_assets) {
    android_tools tools;
    NEEDS_ANDROID_TOOLS(&tools);
    inputs in = make_inputs();
    // Something there already, replaced, and something else beside it, kept.
    make_folder(in.out);
    CHECK(write_file(apk_path(&in), "stale", 5));
    CHECK(write_file(in_folder(in.out, "beside.txt"), "kept", 4));
    BUNDLE_OK(in, in.arm64, in.x86_64);
    CHECK(holds(in_folder(in.out, "beside.txt"), "kept", 4));
    CHECK(!exists(in_folder(in.out, GAME_NAME ".apk.tmp")));
    CHECK(!exists(in_folder(in.out, GAME_NAME ".apk.idsig")));

    size_t size;
    uint8_t *apk = read_file(apk_path(&in), &size);
    CHECK(apk);
    if (!apk) return;
    size_t entry_size;
    CHECK(find_stored_entry(apk, size, "AndroidManifest.xml", &entry_size));
    CHECK(find_stored_entry(apk, size, "resources.arsc", &entry_size));
    CHECK(holds_stored_file(apk, size, "lib/arm64-v8a/libgame.so", in.arm64));
    CHECK(holds_stored_file(apk, size, "lib/x86_64/libgame.so", in.x86_64));
    CHECK(!find_stored_entry(apk, size, "lib/arm64-v8a/libcog.so", &entry_size));
    CHECK(holds_stored(apk, size, "classes.dex", dex_text, sizeof dex_text - 1));
    CHECK(holds_stored(apk, size, "assets/level.txt", level_text, sizeof level_text - 1));
    CHECK(holds_stored(apk, size, "assets/sub/data.bin", "\x00\x01\x02", 3));
    CHECK(holds_stored(apk, size, "assets/NOTICES.txt", notices_text, sizeof notices_text - 1));
    free(apk);
}

SCRATCH_TEST(aapt2_shows_the_apks_package_label_version_sdks_abis_and_cogactivity_as_its_launchable_activity) {
    android_tools tools;
    NEEDS_ANDROID_TOOLS(&tools);
    inputs in = make_inputs();
    BUNDLE_OK(in, in.arm64, in.x86_64);
    struct test_child child;
    RUN_TOOL(&child, tools.aapt2, "dump", "badging", apk_path(&in));
    HOLDS_LINE(child.output, "package: name='com.example.game' versionCode='");
    HOLDS_LINE(child.output, "versionName='1.2.3'");
    HOLDS_LINE(child.output, "minSdkVersion:'29'");
    HOLDS_LINE(child.output, "targetSdkVersion:'35'");
    HOLDS_LINE(child.output, "application: label='" GAME_NAME "'");
    HOLDS_LINE(child.output, "launchable-activity: name='com.dvoyni.cog.CogActivity'");
    HOLDS_LINE(child.output, "native-code: 'arm64-v8a' 'x86_64'");

    // The libraries left unextracted, Back kept a key, the fullscreen theme, and the activity: single, handling every
    // configuration change Android 15 has, and loading the library by its name.
    RUN_TOOL(&child, tools.aapt2, "dump", "xmltree", "--file", "AndroidManifest.xml", apk_path(&in));
    HOLDS_LINE(child.output, ":extractNativeLibs(0x010104ea)=false");
    HOLDS_LINE(child.output, ":enableOnBackInvokedCallback(0x0101066c)=false");
    HOLDS_LINE(child.output, ":theme(0x01010000)=@0x01030007");
    HOLDS_LINE(child.output, ":exported(0x01010010)=true");
    HOLDS_LINE(child.output, ":launchMode(0x0101001d)=2");
    HOLDS_LINE(child.output, ":configChanges(0x0101001f)=0x5000ffff");
    HOLDS_LINE(child.output, ":name(0x01010003)=\"android.app.lib_name\"");
    HOLDS_LINE(child.output, ":value(0x01010024)=\"game\"");
}

SCRATCH_TEST(the_apk_is_aligned_to_16_kb_pages_and_signed_with_the_debug_key) {
    android_tools tools;
    NEEDS_ANDROID_TOOLS(&tools);
    inputs in = make_inputs();
    BUNDLE_OK(in, in.arm64, in.x86_64);
    struct test_child child;
    RUN_TOOL(&child, tools.zipalign, "-c", "-P", "16", "4", apk_path(&in));
    RUN_TOOL(&child, tools.java, "-jar", tools.apksigner_jar, "verify", "--print-certs", apk_path(&in));
    HOLDS_LINE(child.output, "certificate DN: CN=Android Debug, O=Android, C=US");
}

SCRATCH_TEST(without_a_debug_keystore_cogtool_makes_one_and_the_next_bundle_reuses_it) {
    android_tools tools;
    NEEDS_ANDROID_TOOLS(&tools);
    inputs in = make_inputs();
    const char *keystore = in_folder(in.home, ".android/debug.keystore");
    CHECK(!exists(keystore));
    BUNDLE_OK(in, in.arm64);
    size_t size, again_size;
    uint8_t *made = read_file(keystore, &size);
    CHECK(made);
    struct test_child child;
    RUN_TOOL(&child, tools.java, "-jar", tools.apksigner_jar, "verify", "--print-certs", apk_path(&in));
    char *certificate = strdup(child.output);

    inputs again = in;
    again.out = in_scratch("again");
    BUNDLE_OK(again, in.arm64);
    uint8_t *kept = read_file(keystore, &again_size);
    CHECK(made && kept && size == again_size && memcmp(made, kept, size) == 0);
    RUN_TOOL(&child, tools.java, "-jar", tools.apksigner_jar, "verify", "--print-certs", apk_path(&again));
    CHECK_EQ_STR(certificate, child.output);
    free(certificate);
    free(kept);
    free(made);
}

SCRATCH_TEST(a_library_loading_libcog_so_has_the_cog_zips_beside_it_in_the_apk) {
    android_tools tools;
    NEEDS_ANDROID_TOOLS(&tools);
    inputs in = make_inputs();
    in_scratch("dynamic/");
    const char *dynamic = write_library("dynamic/libgame.so", 2, elf_machine_aarch64, elf_dyn, "libcog.so");
    in_scratch("cog/lib/");
    const char *libcog = write_library("cog/lib/libcog.so", 2, elf_machine_aarch64, elf_dyn, nullptr);
    BUNDLE_OK(in, dynamic);
    size_t size;
    uint8_t *apk = read_file(apk_path(&in), &size);
    CHECK(apk);
    if (!apk) return;
    CHECK(holds_stored_file(apk, size, "lib/arm64-v8a/libgame.so", dynamic));
    CHECK(holds_stored_file(apk, size, "lib/arm64-v8a/libcog.so", libcog));
    free(apk);
    struct test_child child;
    RUN_TOOL(&child, tools.aapt2, "dump", "badging", apk_path(&in));
    HOLDS_LINE(child.output, "native-code: 'arm64-v8a'\n");
}
