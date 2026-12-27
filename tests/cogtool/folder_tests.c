// cogtool bundle windows and linux (architecture.md, Shipping: Windows and Linux), through its command line: their
// refusals, the folders, --plugin-files, icon.ico, resources.rc, the .desktop entry and the hicolor icons on every
// host, with fake binaries; on Windows and Linux, the game the build passes bundled and run from its folder, and on
// Windows its exe, which links the resources cogtool wrote for it, read by PowerShell; and desktop-file-validate where
// it is installed. The build passes, after cogtool's arguments, the game linked statically and dynamically, then the
// dynamic library, then the game that uses Steam's plugin, linked statically and dynamically.

// getenv, setenv and unsetenv, which glibc declares under -std=c23 only when asked, before the first header.
#define _DEFAULT_SOURCE

#include "scratch.h"

#include "cogtool.h"

#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#include <direct.h>
#else
#include <sys/stat.h>
#include <unistd.h>
#endif

// ---- the inputs, in the scratch folder

static const char notices_text[] = "cog's licence, and every notice inside the libraries";
static const char level_text[] = "the first level";

// Where a bundle is written, from what.
typedef struct inputs {
    const char *out, *cog, *files;
} inputs;

// A bundle into out, from a cog zip's folder holding NOTICES.txt, and lib/<library_name> copied from library where
// given, and a files folder holding level.txt and sub/data.bin.
static inputs make_inputs(const char *out, const char *library, const char *library_name) {
    inputs in = {in_scratch(out), in_scratch("cog/"), in_scratch("files/")};
    write_file(in_scratch("cog/NOTICES.txt"), notices_text, sizeof notices_text - 1);
    if (library) {
        in_scratch("cog/lib/");
        path_buffer path;
        snprintf(path, sizeof path, "%s/lib/%s", in.cog, library_name);
        size_t size;
        uint8_t *bytes = read_file(library, &size);
        if (bytes) write_file(path, bytes, size);
        free(bytes);
    }
    write_file(in_scratch("files/level.txt"), level_text, sizeof level_text - 1);
    in_scratch("files/sub/");
    write_file(in_scratch("files/sub/data.bin"), "\x00\x01\x02", 3);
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

// The game's name, with what a resource script and a desktop entry take as they are.
#define GAME_NAME "Tom & Jerry"

// Runs cogtool bundle on platform for in, with the given flags and the binary, into *child.
#define BUNDLE(child, platform, in, ...)                                                                             \
    COGTOOL(child, "bundle", platform, "--out", (in).out, "--cog", (in).cog, "--name", GAME_NAME, "--files",          \
            (in).files, __VA_ARGS__)

// Checks bundling in with the given flags and binary fails in one line naming text, and writes nothing.
#define BUNDLE_FAILS(platform, in, text, ...)                                                                        \
    do {                                                                                                             \
        struct test_child child_;                                                                                    \
        BUNDLE(&child_, platform, in, __VA_ARGS__);                                                                  \
        CHECK(failed_in_one_line(&child_, 1));                                                                       \
        if (!strstr(child_.output, (text))) printf("    no \"%s\" in it\n", (text));                                 \
        CHECK(strstr(child_.output, (text)));                                                                        \
        CHECK(!exists((in).out));                                                                                    \
    } while (0)

// Bundles the game in, checking cogtool exits with 0 and prints nothing.
#define BUNDLE_OK(platform, in, ...)                                                                                 \
    do {                                                                                                             \
        struct test_child child_;                                                                                    \
        BUNDLE(&child_, platform, in, __VA_ARGS__);                                                                  \
        if (child_.exit_code != 0) printf("    %s", child_.output);                                                  \
        CHECK_EQ_INT(0, child_.exit_code);                                                                           \
        CHECK_EQ_STR("", child_.output);                                                                             \
    } while (0)

// Checks the folder in.out holds the binary as executable, the library beside it as library_name where given, the
// files and the notices.
static void check_folder(const inputs *in, const char *binary, const char *library, const char *library_name) {
    const char *executable = in_folder(in->out, base_name(binary));
    CHECK(same_file(binary, executable));
#if !defined(_WIN32)
    struct stat info;
    CHECK(stat(executable, &info) == 0 && (info.st_mode & 0111) == 0111);
#endif
    if (library) CHECK(same_file(library, in_folder(in->out, library_name)));
    else CHECK(!exists(in_folder(in->out, library_name)));
    CHECK(holds(in_folder(in->out, "level.txt"), level_text, sizeof level_text - 1));
    CHECK(holds(in_folder(in->out, "sub/data.bin"), "\x00\x01\x02", 3));
    CHECK(holds(in_folder(in->out, "NOTICES.txt"), notices_text, sizeof notices_text - 1));
}

// The whole text file at path, from malloc, ended by a NUL; NULL where it cannot be read.
static char *read_text(const char *path) {
    size_t size;
    char *text = (char *)read_file(path, &size);
    if (!text) return nullptr;
    text = realloc(text, size + 1);
    text[size] = '\0';
    return text;
}

// Checks text holds line, printing it where it does not.
#define HOLDS_LINE(text, line)                                                                                       \
    do {                                                                                                             \
        if (!strstr((text), (line))) printf("    no \"%s\" in:\n%s\n", (line), (text));                              \
        CHECK(strstr((text), (line)));                                                                               \
    } while (0)

// ---- Windows, on every host

// A fake exe, importing the DLL named import where given.
static const char *fake_exe(const char *name, const char *import) {
    const char *path = in_scratch(name);
    return write_pe(path, pe_amd64, false, import) ? path : nullptr;
}

SCRATCH_TEST(bundle_windows_refuses_a_binary_not_a_pe_exe_a_category_and_a_version_number_above_65535) {
    inputs in = make_inputs("out", nullptr, nullptr);
    const char *text = in_scratch("game.exe");
    CHECK(write_file(text, "#!/bin/sh\n", 10));
    BUNDLE_FAILS("windows", in, "game.exe: not a PE executable for x86_64 or arm64: not a PE file", text);
    const char *dll = in_scratch("game.dll");
    CHECK(write_pe(dll, pe_amd64, true, nullptr));
    BUNDLE_FAILS("windows", in, "game.dll: not a PE executable for x86_64 or arm64: a DLL", dll);
    const char *i386 = in_scratch("old.exe");
    CHECK(write_pe(i386, pe_i386, false, nullptr));
    BUNDLE_FAILS("windows", in, "old.exe: not a PE executable for x86_64 or arm64: a PE for machine 0x14c", i386);
    const char *cut = in_scratch("cut.exe");
    CHECK(write_file(cut, "MZ\x90\x00", 4));
    BUNDLE_FAILS("windows", in, "cut.exe: not a PE executable", cut);

    const char *game = fake_exe("game.exe", nullptr);
    BUNDLE_FAILS("windows", in, "--category Game", "--category", "Game", game);
    BUNDLE_FAILS("windows", in, "--version 1.70000.3: 70000 is above 65535", "--version", "1.70000.3", game);
    BUNDLE_FAILS("windows", in, "--version 123456789012345678901234567890: 123456789012345678901234567890 is above",
                 "--version", "123456789012345678901234567890", game);
    BUNDLE_FAILS("windows", in, "--resources", "--resources", in_scratch("resources"), "--resources",
                 in_scratch("resources"), game);
    BUNDLE_FAILS("linux", in, "--resources: not a flag of bundle linux", "--resources", in_scratch("resources"), game);
}

SCRATCH_TEST(bundle_windows_refuses_an_exe_importing_cog_dll_without_the_zips_and_a_file_in_the_exes_place) {
    inputs in = make_inputs("out", nullptr, nullptr);
    BUNDLE_FAILS("windows", in, "lib/cog.dll", fake_exe("game.exe", "cog.dll"));

    const char *game = fake_exe("game.exe", nullptr);
    CHECK(write_file(in_scratch("files/game.exe"), "x", 1));
    BUNDLE_FAILS("windows", in, "in the place of game.exe", game);
}

SCRATCH_TEST(the_windows_folder_holds_the_exe_cog_dll_the_files_and_the_notices_keeping_what_else_is_there) {
    const char *library = in_scratch("cog.dll");
    CHECK(write_pe(library, pe_amd64, true, nullptr));
    inputs in = make_inputs("out", library, "cog.dll");
    // Windows matches a DLL's name in either case.
    const char *game = fake_exe("game.exe", "COG.DLL");
    make_folder(in.out);
    const char *beside = in_folder(in.out, "beside.txt");
    CHECK(write_file(beside, "kept", 4));
    CHECK(write_file(in_folder(in.out, "level.txt"), "stale", 5));

    BUNDLE_OK("windows", in, "--version", "1.2.3", game);
    check_folder(&in, game, library, "cog.dll");
    CHECK(holds(beside, "kept", 4));
    // The resources are linked, not shipped.
    CHECK(!exists(in_folder(in.out, "icon.ico")));
    CHECK(!exists(in_folder(in.out, "resources.rc")));

    in = make_inputs("static", nullptr, nullptr);
    game = fake_exe("static game.exe", "kernel32.dll");
    BUNDLE_OK("windows", in, game);
    check_folder(&in, game, nullptr, "cog.dll");
}

// The sizes of the exe's icon, as an .ico's entries give them: 0 for 256.
static const uint8_t ico_widths[] = {16, 20, 24, 32, 40, 48, 64, 0};

// Checks the .ico at path: its header, an entry for each of the eight sizes, each a PNG of its size.
static void check_ico(const char *path) {
    size_t size;
    uint8_t *ico = read_file(path, &size);
    CHECK(ico && size >= 6 + 16 * 8);
    CHECK(ico[0] == 0 && ico[1] == 0 && ico[2] == 1 && ico[3] == 0 && ico[4] == 8 && ico[5] == 0);
    for (int i = 0; i < 8; i++) {
        const uint8_t *entry = ico + 6 + 16 * i;
        CHECK_EQ_UINT(ico_widths[i], entry[0]);
        CHECK_EQ_UINT(ico_widths[i], entry[1]);
        uint32_t length = read_le32(entry + 8), offset = read_le32(entry + 12);
        CHECK(offset <= size && length <= size - offset);
        CHECK(png_of_size(ico + offset, length, ico_widths[i] ? ico_widths[i] : 256));
    }
    free(ico);
}

SCRATCH_TEST(resources_alone_write_icon_ico_of_eight_pngs_and_resources_rc_with_the_fixed_version_and_no_folder) {
    inputs in = make_inputs("out", nullptr, nullptr);
    const char *resources = in_scratch("resources");
    BUNDLE_OK("windows", in, "--version", "1.2.3-beta", "--resources", resources);
    CHECK(!exists(in.out));
    check_ico(in_folder(resources, "icon.ico"));
    char *rc = read_text(in_folder(resources, "resources.rc"));
    CHECK(rc);
    HOLDS_LINE(rc, "\n#pragma code_page(65001)\n");
    HOLDS_LINE(rc, "\n1 ICON \"icon.ico\"\n");
    HOLDS_LINE(rc, "\n1 VERSIONINFO\nFILEVERSION 1,2,3,0\nPRODUCTVERSION 1,2,3,0\n");
    HOLDS_LINE(rc, "VALUE \"FileDescription\", \"" GAME_NAME "\"\n");
    HOLDS_LINE(rc, "VALUE \"ProductName\", \"" GAME_NAME "\"\n");
    HOLDS_LINE(rc, "VALUE \"FileVersion\", \"1.2.3-beta\"\n");
    HOLDS_LINE(rc, "VALUE \"ProductVersion\", \"1.2.3-beta\"\n");
    free(rc);

    // Fewer numbers, the rest 0, and a quote and a backslash escaped; with no version, 0.0.0.0 and no strings of it.
    BUNDLE_OK("windows", in, "--version", "7 \"quoted\" \\", "--resources", resources);
    rc = read_text(in_folder(resources, "resources.rc"));
    HOLDS_LINE(rc, "FILEVERSION 7,0,0,0\n");
    HOLDS_LINE(rc, "VALUE \"FileVersion\", \"7 \"\"quoted\"\" \\\\\"\n");
    free(rc);
    BUNDLE_OK("windows", in, "--version", "2.0.1.9.4", "--resources", resources);
    rc = read_text(in_folder(resources, "resources.rc"));
    HOLDS_LINE(rc, "FILEVERSION 2,0,1,9\n");
    free(rc);
    BUNDLE_OK("windows", in, "--resources", resources);
    rc = read_text(in_folder(resources, "resources.rc"));
    HOLDS_LINE(rc, "FILEVERSION 0,0,0,0\n");
    CHECK(!strstr(rc, "FileVersion"));
    free(rc);
    CHECK(!exists(in.out));

    // With an exe too, both.
    BUNDLE_OK("windows", in, "--resources", in_scratch("both"), fake_exe("game.exe", nullptr));
    CHECK(exists(in_folder(in.out, "game.exe")));
    CHECK(exists(in_scratch("both/resources.rc")));
}

// ---- Linux, on every host

// A fake executable, needing the library named needed and with the runpath where given.
static const char *fake_elf(const char *name, const char *needed, const char *runpath) {
    const char *path = in_scratch(name);
    return write_elf(path, 2, elf_x86_64, elf_dyn, true, needed, runpath) ? path : nullptr;
}

SCRATCH_TEST(bundle_linux_refuses_a_binary_not_an_elf_executable_and_a_category_outside_the_main_ones_listing_them) {
    inputs in = make_inputs("out", nullptr, nullptr);
    const char *text = in_scratch("text game");
    CHECK(write_file(text, "#!/bin/sh\n", 10));
    BUNDLE_FAILS("linux", in, "text game: not an ELF executable for x86_64 or arm64: not an ELF file", text);
    const char *library = in_scratch("libgame.so");
    CHECK(write_elf(library, 2, elf_x86_64, elf_dyn, false, "libc.so.6", nullptr));
    BUNDLE_FAILS("linux", in, "libgame.so: not an ELF executable for x86_64 or arm64: a shared library", library);
    const char *narrow = in_scratch("game32");
    CHECK(write_elf(narrow, 1, elf_x86_64, elf_exec, false, nullptr, nullptr));
    BUNDLE_FAILS("linux", in, "game32: not an ELF executable for x86_64 or arm64: a 32-bit ELF", narrow);
    const char *arm = in_scratch("arm game");
    CHECK(write_elf(arm, 2, elf_arm, elf_exec, false, nullptr, nullptr));
    BUNDLE_FAILS("linux", in, "arm game: not an ELF executable for x86_64 or arm64: an ELF for machine 40", arm);
    const char *object = in_scratch("game.o");
    CHECK(write_elf(object, 2, elf_x86_64, 1, false, nullptr, nullptr));
    BUNDLE_FAILS("linux", in, "game.o: not an ELF executable for x86_64 or arm64: an object file", object);

    const char *game = fake_elf("game", nullptr, nullptr);
    BUNDLE_FAILS("linux", in, "--category Games: not one of linux's: AudioVideo, Audio, Video, Development, Education, "
                              "Game, Graphics, Network, Office, Science, Settings, System or Utility",
                 "--category", "Games", game);
}

SCRATCH_TEST(bundle_linux_refuses_libcog_so_without_the_zips_or_an_rpath_of_origin_and_a_file_where_it_writes) {
    inputs in = make_inputs("out", nullptr, nullptr);
    BUNDLE_FAILS("linux", in, "lib/libcog.so", fake_elf("game", "libcog.so", "$ORIGIN"));
    const char *library = in_scratch("libcog.so");
    CHECK(write_file(library, "a library", 9));
    in = make_inputs("out", library, "libcog.so");
    BUNDLE_FAILS("linux", in, "game: it loads libcog.so without an rpath of $ORIGIN",
                 fake_elf("game", "libcog.so", "/usr/lib:$ORIGIN/lib"));

    const char *game = fake_elf("game", nullptr, nullptr);
    CHECK(write_file(in_scratch("files/game.desktop"), "x", 1));
    BUNDLE_FAILS("linux", in, "in the place of game.desktop", game);
    system_remove(in_scratch("files/game.desktop"));
    // A file where the icons' folder goes.
    CHECK(write_file(in_scratch("files/icons"), "x", 1));
    BUNDLE_FAILS("linux", in, "in the place of icons/hicolor/16x16/apps/game.png", game);
    system_remove(in_scratch("files/icons"));
    in_scratch("files/libcog.so/");
    CHECK(write_file(in_scratch("files/libcog.so/inside"), "x", 1));
    BUNDLE_FAILS("linux", in, "in the place of libcog.so", fake_elf("game", "libcog.so", "${ORIGIN}"));
}

// The sizes of the hicolor icons.
static const int hicolor_sizes[] = {16, 24, 32, 48, 64, 128, 256, 512};

// Checks the folder holds executable's hicolor icon at each size, a PNG of its folder's size.
static void check_hicolor(const char *folder, const char *executable) {
    for (size_t i = 0; i < sizeof hicolor_sizes / sizeof *hicolor_sizes; i++) {
        path_buffer name;
        snprintf(name, sizeof name, "icons/hicolor/%dx%d/apps/%s.png", hicolor_sizes[i], hicolor_sizes[i], executable);
        size_t size;
        uint8_t *png = read_file(in_folder(folder, name), &size);
        if (!png) printf("    no %s\n", name);
        CHECK(png && png_of_size(png, size, (uint32_t)hicolor_sizes[i]));
        free(png);
    }
}

SCRATCH_TEST(the_linux_folder_holds_the_executable_libcog_so_the_files_the_desktop_entry_and_each_hicolor_icon) {
    const char *library = in_scratch("libcog.so");
    CHECK(write_file(library, "a library", 9));
    inputs in = make_inputs("out", library, "libcog.so");
    const char *game = fake_elf("game", "libcog.so", "/opt/lib:$ORIGIN");
    BUNDLE_OK("linux", in, "--version", "1.2.3", game);
    check_folder(&in, game, library, "libcog.so");
    char *entry = read_text(in_folder(in.out, "game.desktop"));
    CHECK_EQ_STR("[Desktop Entry]\nType=Application\nName=" GAME_NAME "\nExec=game\nIcon=game\nCategories=Game;\n",
                 entry);
    free(entry);
    check_hicolor(in.out, "game");

    in = make_inputs("static", nullptr, nullptr);
    game = fake_elf("static game", "libc.so.6", nullptr);
    BUNDLE_OK("linux", in, game);
    check_folder(&in, game, nullptr, "libcog.so");
}

// ---- --plugin-files, on every host

// What cogtool says of a file, at path, in the place of another.
static const char *format_in_place_of(const char *path, const char *other) {
    static char text[2 * sizeof(path_buffer) + 64];
    snprintf(text, sizeof text, "%s: in the place of %s in the bundle", path, other);
    return text;
}

SCRATCH_TEST(plugin_files_ship_what_all_the_system_and_its_cpu_hold_beside_the_executable_and_nothing_else) {
    // A file of its own in every part, a library or not, each at a path under lib/ or res/.
    static const char *const parts[] = {
        "all",     "linux",          "linux-x86_64",    "linux-aarch64", "linux-riscv64",
        "windows", "windows-x86_64", "windows-aarch64", "macos-aarch64", "web",
    };
    constexpr size_t part_count = sizeof parts / sizeof *parts;
    for (size_t i = 0; i < part_count; i++) {
        path_buffer name;
        snprintf(name, sizeof name, "plugin/%s/lib/lib-%s", parts[i], parts[i]);
        CHECK(write_scratch(name, parts[i]));
        snprintf(name, sizeof name, "plugin/%s/res/licenses/res-%s", parts[i], parts[i]);
        CHECK(write_scratch(name, parts[i]));
    }
    CHECK(write_scratch("plugin/all/res/.hidden", "hidden"));
    CHECK(write_scratch("plugin/all/readme.txt", "of no kind"));
    CHECK(write_scratch("second/all/res/second.txt", "second"));

    const char *amd64 = in_scratch("amd64.exe"), *arm64 = in_scratch("arm64.exe");
    const char *x86_64 = in_scratch("x86_64 game"), *aarch64 = in_scratch("aarch64 game");
    CHECK(write_pe(amd64, pe_amd64, false, nullptr) && write_pe(arm64, pe_arm64, false, nullptr));
    CHECK(write_elf(x86_64, 2, elf_x86_64, elf_dyn, true, nullptr, nullptr));
    CHECK(write_elf(aarch64, 2, elf_aarch64, elf_dyn, true, nullptr, nullptr));
    const struct {
        const char *platform, *binary, *cpu;
    } targets[] = {
        {"windows", amd64, "windows-x86_64"},
        {"windows", arm64, "windows-aarch64"},
        {"linux", x86_64, "linux-x86_64"},
        {"linux", aarch64, "linux-aarch64"},
    };
    for (size_t t = 0; t < sizeof targets / sizeof *targets; t++) {
        inputs in = make_inputs(targets[t].cpu, nullptr, nullptr);
        BUNDLE_OK(targets[t].platform, in, "--plugin-files", in_scratch("plugin"), "--plugin-files",
                  in_scratch("second"), targets[t].binary);
        check_folder(&in, targets[t].binary, nullptr, "libcog.so");
        CHECK(has_text(in_folder(in.out, "second.txt"), "second"));
        CHECK(!exists(in_folder(in.out, ".hidden")));
        CHECK(!exists(in_folder(in.out, "readme.txt")));
        for (size_t i = 0; i < part_count; i++) {
            bool taken = strcmp(parts[i], "all") == 0 || strcmp(parts[i], targets[t].platform) == 0 ||
                         strcmp(parts[i], targets[t].cpu) == 0;
            path_buffer library, resource;
            snprintf(library, sizeof library, "lib-%s", parts[i]);
            snprintf(resource, sizeof resource, "licenses/res-%s", parts[i]);
            CHECK_EQ_INT(taken, exists(in_folder(in.out, library)));
            CHECK_EQ_INT(taken, exists(in_folder(in.out, resource)));
            if (!taken) continue;
            CHECK(has_text(in_folder(in.out, library), parts[i]));
            CHECK(has_text(in_folder(in.out, resource), parts[i]));
        }
    }
}

SCRATCH_TEST(a_resource_set_reaches_the_plugin_files_libraries_and_prints_its_count_with_no_files_replaced_too) {
    inputs in = make_inputs("bundle", nullptr, nullptr);
    const char *game = fake_elf("game", nullptr, nullptr);
    CHECK(write_scratch("plugin/linux/lib/libstore.so", "the original"));
    CHECK(write_scratch("plugin/linux/lib/libstore.@beta.so", "the beta's"));
    struct test_child child;
    BUNDLE(&child, "linux", in, "--plugin-files", in_scratch("plugin"), "--resource-set", "beta", game);
    CHECK_EQ_STR("resource set beta: 1 file replaced, 0 added\n", child.output);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK(has_text(in_folder(in.out, "libstore.so"), "the beta's"));
    CHECK(!exists(in_folder(in.out, "libstore.@beta.so")));
    BUNDLE(&child, "linux", in, "--plugin-files", in_scratch("plugin"), "--resource-set", "web", game);
    CHECK_EQ_STR("resource set web: 0 files replaced, 0 added\n", child.output);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK(has_text(in_folder(in.out, "libstore.so"), "the original"));
}

SCRATCH_TEST(plugin_files_refuses_a_folder_not_there_with_its_full_path_a_file_and_a_bin_in_what_the_target_takes) {
    inputs in = make_inputs("out", nullptr, nullptr);
    const char *game = fake_elf("game", nullptr, nullptr);
    path_buffer current, full;
#if defined(_WIN32)
    CHECK(_getcwd(current, sizeof current));
    snprintf(full, sizeof full, "--plugin-files no such/folder: cannot find %s\\no such\\folder: ", current);
#else
    CHECK(getcwd(current, sizeof current));
    snprintf(full, sizeof full, "--plugin-files no such/folder: cannot find %s/no such/folder: ", current);
#endif
    BUNDLE_FAILS("linux", in, full, "--plugin-files", "no such/folder", game);
    BUNDLE_FAILS("linux", in, "--plugin-files: needs a value", game, "--plugin-files");
    BUNDLE_FAILS("linux", in, "not a folder", "--plugin-files", write_scratch("a file", "x"), game);

    static const char *const bins[] = {"top/bin", "every/all/bin", "system/linux/bin", "cpu/linux-x86_64/bin"};
    for (size_t i = 0; i < sizeof bins / sizeof *bins; i++) {
        path_buffer tool, folder;
        snprintf(tool, sizeof tool, "%s/tool", bins[i]);
        CHECK(write_scratch(tool, "x"));
        snprintf(folder, sizeof folder, "%.*s", (int)strcspn(bins[i], "/"), bins[i]);
        BUNDLE_FAILS("linux", in, bins[i], "--plugin-files", in_scratch(folder), game);
    }
    // Another target's is not read.
    CHECK(write_scratch("other/windows/bin/tool.exe", "x"));
    BUNDLE_OK("linux", in, "--plugin-files", in_scratch("other"), game);
}

SCRATCH_TEST(plugin_files_refuses_a_file_brought_twice_naming_both_and_one_the_bundle_writes) {
    inputs in = make_inputs("out", nullptr, nullptr);
    const char *game = fake_elf("game", nullptr, nullptr);
    const char *first = in_scratch("first"), *second = in_scratch("second");
    const char *one = write_scratch("first/all/res/font.txt", "one");

    // By two folders, by two parts of one, as a library and not, and by one and --files.
    const char *two = write_scratch("second/linux/res/font.txt", "two");
    BUNDLE_FAILS("linux", in, format_in_place_of(two, one), "--plugin-files", first, "--plugin-files", second, game);
    two = write_scratch("first/linux-x86_64/res/font.txt", "two");
    BUNDLE_FAILS("linux", in, format_in_place_of(two, one), "--plugin-files", first, game);
    system_remove(two);
    two = write_scratch("first/linux/lib/font.txt", "two");
    BUNDLE_FAILS("linux", in, format_in_place_of(two, one), "--plugin-files", first, game);
    system_remove(two);
    BUNDLE_OK("linux", in, "--plugin-files", first, game);
    CHECK(system_remove_tree(in.out));
    two = write_scratch("files/font.txt", "the game's");
    BUNDLE_FAILS("linux", in, format_in_place_of(one, two), "--plugin-files", first, game);
    system_remove(two);

    // A file where another's folder goes.
    one = write_scratch("above/all/res/place", "a file");
    two = write_scratch("beneath/all/res/place/inside.txt", "in a folder");
    BUNDLE_FAILS("linux", in, format_in_place_of(two, one), "--plugin-files", in_scratch("above"), "--plugin-files",
                 in_scratch("beneath"), game);

    // What the bundle writes itself, and the notices.
    CHECK(write_scratch("executable/all/lib/game", "x"));
    BUNDLE_FAILS("linux", in, "in the place of game,", "--plugin-files", in_scratch("executable"), game);
    CHECK(write_scratch("notices/all/res/NOTICES.txt", "x"));
    BUNDLE_FAILS("linux", in, "cog/NOTICES.txt in the bundle", "--plugin-files", in_scratch("notices"), game);
}

SCRATCH_TEST(windows_plugin_files_differing_only_in_case_are_one_file_and_linux_ones_two) {
    inputs in = make_inputs("out", nullptr, nullptr);
    const char *one = write_scratch("first/all/res/Licenses/LICENSE.txt", "one");
    const char *two = write_scratch("second/all/res/licenses/License.txt", "two");
    const char *first = in_scratch("first"), *second = in_scratch("second"), *exe = fake_exe("game.exe", nullptr);
    BUNDLE_FAILS("windows", in, format_in_place_of(two, one), "--plugin-files", first, "--plugin-files", second, exe);
    CHECK(write_scratch("third/windows/lib/GAME.EXE", "x"));
    BUNDLE_FAILS("windows", in, "in the place of game.exe,", "--plugin-files", in_scratch("third"), exe);
#if defined(__linux__)
    BUNDLE_OK("linux", in, "--plugin-files", first, "--plugin-files", second, fake_elf("game", nullptr, nullptr));
    CHECK(has_text(in_folder(in.out, "Licenses/LICENSE.txt"), "one"));
    CHECK(has_text(in_folder(in.out, "licenses/License.txt"), "two"));
#endif
}

SCRATCH_TEST(plugin_files_beside_resources_alone_are_checked_in_all_and_windows) {
    inputs in = make_inputs("out", nullptr, nullptr);
    const char *resources = in_scratch("resources");
    const char *one = write_scratch("plugin/all/res/font.txt", "one");
    CHECK(write_scratch("plugin/windows-x86_64/lib/steam_api64.dll", "a stand-in"));
    BUNDLE_OK("windows", in, "--resources", resources, "--plugin-files", in_scratch("plugin"));
    // No file ships, so no count of those a set replaces is printed.
    BUNDLE_OK("windows", in, "--resources", resources, "--resource-set", "web");
    CHECK(!exists(in.out));
    CHECK(system_remove_tree(resources));
    const char *two = write_scratch("plugin/windows/res/font.txt", "two");
    BUNDLE_FAILS("windows", in, format_in_place_of(two, one), "--resources", resources, "--plugin-files",
                 in_scratch("plugin"));
    CHECK(!exists(resources));
}

// ---- a game that uses Steam's plugin

#define STEAM_REGISTER "cog_storefront_steam_register"

SCRATCH_TEST(a_game_using_steams_plugin_needs_steams_library_for_its_target_but_for_windows_arm64_which_has_none) {
    const char *cog_dll = in_scratch("cog.dll"), *libcog = in_scratch("libcog.so");
    CHECK(write_pe(cog_dll, pe_amd64, true, nullptr) && write_file(libcog, "a library", 9));
    // Linked statically, a game holds the mark, and dynamically it imports the register function.
    const char *exe = fake_exe("static.exe", nullptr), *importing_exe = fake_exe("dynamic.exe", "cog.dll");
    const char *elf = fake_elf("static", nullptr, nullptr), *importing_elf = fake_elf("dynamic", "libcog.so", "$ORIGIN");
    const char *aarch64 = in_scratch("aarch64");
    CHECK(write_elf(aarch64, 2, elf_aarch64, elf_dyn, true, nullptr, nullptr));
    CHECK(add_steam_mark(exe) && add_steam_mark(elf) && add_steam_mark(aarch64));
    CHECK(add_import(importing_exe, STEAM_REGISTER) && add_import(importing_elf, STEAM_REGISTER));
    const struct {
        const char *platform, *binary, *library, *cpu;
    } targets[] = {
        {"windows", exe, "steam_api64.dll", "windows-x86_64"},
        {"windows", importing_exe, "steam_api64.dll", "windows-x86_64"},
        {"linux", elf, "libsteam_api.so", "linux-x86_64"},
        {"linux", importing_elf, "libsteam_api.so", "linux-x86_64"},
        {"linux", aarch64, "libsteam_api.so", "linux-aarch64"},
    };
    for (size_t i = 0; i < sizeof targets / sizeof *targets; i++) {
        bool windows = strcmp(targets[i].platform, "windows") == 0;
        path_buffer out, text, library, plugin;
        snprintf(out, sizeof out, "out %zu", i);
        inputs in = make_inputs(out, windows ? cog_dll : libcog, windows ? "cog.dll" : "libcog.so");
        snprintf(text, sizeof text, "%s: it uses cog's Steam plugin, and no --plugin-files folder holds Steam's library, "
                                    "%s; copy it from the Steamworks SDK into %s/lib/ of one",
                 targets[i].binary, targets[i].library, targets[i].cpu);
        BUNDLE_FAILS(targets[i].platform, in, text, targets[i].binary);
        // Another target's is not it.
        snprintf(plugin, sizeof plugin, "other %zu", i);
        snprintf(library, sizeof library, "%s/macos-aarch64/lib/%s", plugin, targets[i].library);
        CHECK(write_scratch(library, "a stand-in"));
        BUNDLE_FAILS(targets[i].platform, in, text, "--plugin-files", in_scratch(plugin), targets[i].binary);

        snprintf(plugin, sizeof plugin, "plugin %zu", i);
        snprintf(library, sizeof library, "%s/%s/lib/%s", plugin, targets[i].cpu, targets[i].library);
        CHECK(write_scratch(library, "a stand-in"));
        BUNDLE_OK(targets[i].platform, in, "--plugin-files", in_scratch(plugin), targets[i].binary);
        CHECK(has_text(in_folder(in.out, targets[i].library), "a stand-in"));
    }

    const char *arm64 = in_scratch("arm64.exe");
    CHECK(write_pe(arm64, pe_arm64, false, nullptr) && add_steam_mark(arm64));
    inputs in = make_inputs("arm64", nullptr, nullptr);
    struct test_child child;
    BUNDLE(&child, "windows", in, arm64);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK(strncmp(child.output, "cogtool: warning: ", 18) == 0);
    CHECK(strstr(child.output, "arm64.exe: it uses cog's Steam plugin, and Steam has no library for windows-aarch64"));
    CHECK(exists(in_folder(in.out, "arm64.exe")));
}

SCRATCH_TEST(a_version_whose_plain_name_differs_from_a_files_in_case_alone_is_in_its_place_on_windows_disks) {
    inputs in = make_inputs("bundle", nullptr, nullptr);
    const char *exe = fake_exe("game.exe", nullptr), *elf = fake_elf("game", nullptr, nullptr);
    const char *original = write_scratch("files/hero.png", "the original");
    const char *version = write_scratch("files/Hero.@web.png", "the web's");
    CHECK(original && version);
    path_buffer text;
    snprintf(text, sizeof text, "%s: ships as Hero.png, in the place of %s", version, original);
    BUNDLE_FAILS("windows", in, text, "--resource-set", "web", exe);
#if defined(__linux__)
    // Two files on Linux's.
    struct test_child child;
    BUNDLE(&child, "linux", in, "--resource-set", "web", elf);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK(has_text(in_folder(in.out, "hero.png"), "the original"));
    CHECK(has_text(in_folder(in.out, "Hero.png"), "the web's"));
#else
    (void)elf;
#endif
}

SCRATCH_TEST(steams_library_shipped_by_a_resource_set_alone_is_found_for_that_set) {
    inputs in = make_inputs("bundle", nullptr, nullptr);
    const char *elf = fake_elf("game", nullptr, nullptr), *plugin = in_scratch("plugin");
    CHECK(add_steam_mark(elf));
    CHECK(write_scratch("plugin/linux-x86_64/lib/libsteam_api.@steam.so", "a stand-in"));
    BUNDLE_FAILS("linux", in, "libsteam_api.so", "--plugin-files", plugin, elf);
    struct test_child child;
    BUNDLE(&child, "linux", in, "--plugin-files", plugin, "--resource-set", "steam", elf);
    CHECK_EQ_STR("resource set steam: 0 files replaced, 1 added\n", child.output);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK(has_text(in_folder(in.out, "libsteam_api.so"), "a stand-in"));
}

SCRATCH_TEST(steams_library_among_the_files_is_not_a_plugin_folders) {
    inputs in = make_inputs("out", nullptr, nullptr);
    const char *exe = fake_exe("game.exe", nullptr);
    CHECK(add_steam_mark(exe));
    CHECK(write_scratch("files/steam_api64.dll", "a stand-in"));
    CHECK(write_scratch("resources/windows-x86_64/res/lib/steam_api64.dll", "a stand-in"));
    BUNDLE_FAILS("windows", in, "holds Steam's library", "--plugin-files", in_scratch("resources"), exe);
}

SCRATCH_TEST(an_exe_with_no_import_lookup_table_importing_steams_plugin_needs_steams_library) {
    const char *cog_dll = in_scratch("cog.dll"), *importing_exe = fake_exe("dynamic.exe", "cog.dll");
    CHECK(write_pe(cog_dll, pe_amd64, true, nullptr) && add_import(importing_exe, STEAM_REGISTER));
    // Its imports are named by its import address table alone.
    size_t size;
    uint8_t *bytes = read_file(importing_exe, &size);
    CHECK(bytes);
    memcpy(bytes + 0x210, bytes + 0x200, 4);
    memset(bytes + 0x200, 0, 4);
    const char *unlooked = in_scratch("no lookup table.exe");
    bool written = write_file(unlooked, bytes, size);
    free(bytes);
    CHECK(written);
    inputs in = make_inputs("no lookup table", cog_dll, "cog.dll");
    BUNDLE_FAILS("windows", in, "it uses cog's Steam plugin", unlooked);
}

SCRATCH_TEST(a_game_importing_another_function_whose_name_holds_the_register_functions_is_not_asked_for_steams_library) {
    const char *library = in_scratch("cog library");
    CHECK(write_pe(library, pe_amd64, true, nullptr));
    static const char *const names[] = {"my_" STEAM_REGISTER, STEAM_REGISTER "_again"};
    for (size_t i = 0; i < sizeof names / sizeof *names; i++) {
        const char *exe = fake_exe("game.exe", "cog.dll"), *elf = fake_elf("game", "libcog.so", "$ORIGIN");
        CHECK(add_import(exe, names[i]) && add_import(elf, names[i]));
        inputs in = make_inputs("windows", library, "cog.dll");
        BUNDLE_OK("windows", in, exe);
        in = make_inputs("linux", library, "libcog.so");
        BUNDLE_OK("linux", in, elf);
    }
    // Nor one importing a function of that name from another library.
    const char *exe = fake_exe("other.exe", "other.dll");
    CHECK(add_import(exe, STEAM_REGISTER));
    inputs in = make_inputs("other", nullptr, nullptr);
    BUNDLE_OK("windows", in, exe);
}

SCRATCH_TEST(the_desktop_entry_quotes_an_exec_with_reserved_characters_and_puts_audio_video_before_audio) {
    inputs in = make_inputs("out", nullptr, nullptr);
    // Characters every host's file names take.
#define ODD_NAME "my $game's (100%)"
    BUNDLE_OK("linux", in, "--category", "Audio", fake_elf(ODD_NAME, nullptr, nullptr));
    char *entry = read_text(in_folder(in.out, ODD_NAME ".desktop"));
    CHECK(entry);
    // Quoted, its dollar sign escaped and its percent sign doubled, then the backslash escaped as a string's.
    HOLDS_LINE(entry, "\nExec=\"my \\\\$game's (100%%)\"\n");
    HOLDS_LINE(entry, "\nIcon=" ODD_NAME "\n");
    HOLDS_LINE(entry, "\nCategories=AudioVideo;Audio;\n");
    free(entry);
    check_hicolor(in.out, ODD_NAME);
}

// Runs the program named name, found on PATH, with its arguments, into *child; false where PATH has none of it.
static bool run_on_path(const char *name, const char *const *args, struct test_child *child) {
    const char *path = getenv("PATH");
#if defined(_WIN32)
    const char separator = ';';
#else
    const char separator = ':';
#endif
    for (const char *at = path; at && *at;) {
        size_t length = strcspn(at, (char[]){separator, '\0'});
        path_buffer program;
        snprintf(program, sizeof program, "%.*s/%s", (int)length, at, name);
        if (length && exists(program)) {
            const char *argv[8] = {program};
            for (int i = 0; args[i]; i++) argv[i + 1] = args[i];
            return test_run_program(argv, child, __FILE__, __LINE__);
        }
        at += length + (at[length] != '\0');
    }
    return false;
}

static bool on_github_actions(void) {
    const char *actions = getenv("GITHUB_ACTIONS");
    return actions && strcmp(actions, "true") == 0;
}

SCRATCH_TEST(desktop_file_validate_accepts_the_desktop_entry) {
    inputs in = make_inputs("out", nullptr, nullptr);
    BUNDLE_OK("linux", in, "--category", "Video", fake_elf("game", nullptr, nullptr));
    struct test_child child;
    if (!run_on_path("desktop-file-validate", (const char *[]){in_folder(in.out, "game.desktop"), nullptr}, &child)) {
#if defined(__linux__)
        if (on_github_actions()) CHECK(!"desktop-file-validate on PATH, which CI's Linux jobs install");
#endif
        SKIP("no desktop-file-validate on PATH; desktop-file-utils has it, which CI's Linux jobs install");
    }
    // It accepts with hints, but neither an error nor a warning.
    if (child.exit_code != 0 || child.output[0]) printf("    %s", child.output);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK(!strstr(child.output, "error:") && !strstr(child.output, "warning:"));
}

// ---- the game the build passes, bundled and run, on Windows and Linux

#if defined(_WIN32)
#define LIBRARY_NAME "cog.dll"
#define STEAM_LIBRARY "steam_api64.dll"
#define PLATFORM "windows"
#elif defined(__linux__)
#define LIBRARY_NAME "libcog.so"
#define STEAM_LIBRARY "libsteam_api.so"
#define PLATFORM "linux"
#endif

#if defined(PLATFORM)
#define ON_WINDOWS_OR_LINUX()
#else
#define ON_WINDOWS_OR_LINUX() SKIP("the build passes a Windows or Linux game on those systems alone")
#endif

#define NEEDS_GAME(path)                                                                                             \
    do {                                                                                                             \
        if (!(path)) SKIP("no game given: zig build test passes the game its bundles are made of");                  \
    } while (0)

#if defined(PLATFORM)
// Bundles the game, linked dynamically where dynamic, runs it from its folder, windowless, with no LD_LIBRARY_PATH,
// and checks it read the files' level.txt and NOTICES.txt beside it.
static void bundle_and_run(bool dynamic) {
    const char *game = test_arg(dynamic ? 4 : 3), *library = dynamic ? test_arg(5) : nullptr;
    NEEDS_GAME(game);
    inputs in = make_inputs("out", library, LIBRARY_NAME);
    BUNDLE_OK(PLATFORM, in, game);
    check_folder(&in, game, library, LIBRARY_NAME);

    struct test_child child;
    const char *argv[] = {in_folder(in.out, base_name(game)), nullptr};
#if defined(__linux__)
    const char *kept = getenv("LD_LIBRARY_PATH");
    path_buffer library_path = "";
    if (kept) snprintf(library_path, sizeof library_path, "%s", kept);
    unsetenv("LD_LIBRARY_PATH");
#endif
    bool ran = test_run_program(argv, &child, __FILE__, __LINE__);
#if defined(__linux__)
    if (kept) setenv("LD_LIBRARY_PATH", library_path, 1);
#endif
    if (!ran) return;
    if (child.exit_code != 0) printf("    %s", child.output);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK(strstr(child.output, "level.txt: " "the first level" "\n"));
    CHECK(strstr(child.output, "NOTICES.txt: " "cog's licence, and every notice inside the libraries" "\n"));
}
#endif

SCRATCH_TEST(the_bundled_game_reads_a_files_file_and_the_notices_through_the_disk_beside_it) {
    ON_WINDOWS_OR_LINUX();
#if defined(PLATFORM)
    bundle_and_run(false);
#endif
}

SCRATCH_TEST(linked_dynamically_the_bundled_game_finds_the_dynamic_libcog_beside_it) {
    ON_WINDOWS_OR_LINUX();
#if defined(PLATFORM)
    bundle_and_run(true);
#endif
}

// The build's game that uses Steam's plugin: its real code holds the mark or the import, whatever the build's mode. The
// game above, linked both ways, is bundled with no Steam's library, though its dynamic libcog holds the mark.
SCRATCH_TEST(the_builds_game_using_steams_plugin_linked_statically_or_dynamically_needs_steams_library) {
    ON_WINDOWS_OR_LINUX();
#if defined(PLATFORM)
    for (int dynamic = 0; dynamic < 2; dynamic++) {
        const char *game = test_arg(dynamic ? 7 : 6), *library = dynamic ? test_arg(5) : nullptr;
        NEEDS_GAME(game);
        inputs in = make_inputs(dynamic ? "dynamic" : "static", library, LIBRARY_NAME);
        struct test_child child;
        BUNDLE(&child, PLATFORM, in, game);
#if defined(_WIN32) && defined(__aarch64__)
        CHECK_EQ_INT(0, child.exit_code);
        CHECK(strstr(child.output, "Steam has no library for windows-aarch64"));
#else
        CHECK(failed_in_one_line(&child, 1));
        CHECK(strstr(child.output, "no --plugin-files folder holds Steam's library, " STEAM_LIBRARY));
        CHECK(!exists(in.out));
        CHECK(write_scratch("plugin/" PLATFORM "/lib/" STEAM_LIBRARY, "a stand-in"));
        BUNDLE_OK(PLATFORM, in, "--plugin-files", in_scratch("plugin"), game);
        CHECK(has_text(in_folder(in.out, STEAM_LIBRARY), "a stand-in"));
#endif
    }
#endif
}

// ---- the exe linked with resources.rc, on Windows

// The offset in the PE's size bytes of the address, in the section holding it; 0 where none does.
static size_t pe_offset(const uint8_t *pe, size_t size, uint32_t address) {
    uint32_t header = read_le32(pe + 0x3c);
    size_t count = pe[header + 6] | pe[header + 7] << 8, optional_size = pe[header + 20] | pe[header + 21] << 8;
    const uint8_t *sections = pe + header + 24 + optional_size;
    for (size_t i = 0; i < count; i++) {
        uint32_t start = read_le32(sections + 40 * i + 12), length = read_le32(sections + 40 * i + 16);
        if (address >= start && address - start < length) {
            size_t offset = read_le32(sections + 40 * i + 20) + (size_t)(address - start);
            return offset < size ? offset : 0;
        }
    }
    return 0;
}

// The entry of id in the resource directory at offset directory of the resource section at resources, the entry's
// data's offset in the section, or 0 where it has none; any entry where id is 0.
static uint32_t resource_entry(const uint8_t *resources, uint32_t directory, uint16_t id) {
    const uint8_t *table = resources + directory;
    size_t count = (size_t)(table[12] | table[13] << 8) + (size_t)(table[14] | table[15] << 8);
    for (size_t i = 0; i < count; i++) {
        const uint8_t *entry = table + 16 + 8 * i;
        if (id == 0 || read_le32(entry) == id) return read_le32(entry + 4);
    }
    return 0;
}

// The data of the resource of type and id in the PE at pe, in any language, its size in *length; NULL where it has
// none.
static const uint8_t *pe_resource(const uint8_t *pe, size_t size, uint16_t type, uint16_t id, uint32_t *length) {
    uint32_t header = read_le32(pe + 0x3c);
    // The resource table, the third data directory of the PE32+ optional header.
    size_t at = pe_offset(pe, size, read_le32(pe + header + 24 + 112 + 16));
    if (!at) return nullptr;
    const uint8_t *resources = pe + at;
    // Its levels: the type, the id and the language, each a subdirectory but the last, which is the data's entry.
    uint32_t entry = resource_entry(resources, 0, type);
    if (!(entry & 0x80000000)) return nullptr;
    entry = resource_entry(resources, entry & 0x7fffffff, id);
    if (!(entry & 0x80000000)) return nullptr;
    entry = resource_entry(resources, entry & 0x7fffffff, 0);
    if (!entry || (entry & 0x80000000)) return nullptr;
    *length = read_le32(resources + entry + 4);
    at = pe_offset(pe, size, read_le32(resources + entry));
    return at ? pe + at : nullptr;
}

SCRATCH_TEST(the_exe_linked_with_resources_rc_has_an_icon_group_of_eight_sizes_and_powershell_reads_its_version) {
#if !defined(_WIN32)
    SKIP("the build links the resources into a Windows exe alone");
#else
    const char *game = test_arg(3);
    NEEDS_GAME(game);
    size_t size;
    uint8_t *pe = read_file(game, &size);
    CHECK(pe);
    // The icon group, resource 1 of type RT_GROUP_ICON: an ICONDIR's header, then an entry of 14 bytes for each size.
    uint32_t length = 0;
    const uint8_t *group = pe_resource(pe, size, 14, 1, &length);
    CHECK(group && length == 6 + 14 * 8);
    CHECK(group[2] == 1 && group[4] == 8);
    for (int i = 0; i < 8; i++) {
        CHECK_EQ_UINT(ico_widths[i], group[6 + 14 * i]);
        CHECK_EQ_UINT(ico_widths[i], group[6 + 14 * i + 1]);
    }
    free(pe);

    // PowerShell's VersionInfo: its strings, and the fixed version's four numbers.
    path_buffer powershell, script;
    const char *root = getenv("SystemRoot");
    snprintf(powershell, sizeof powershell, "%s\\System32\\WindowsPowerShell\\v1.0\\powershell.exe", root ? root : "C:\\Windows");
    snprintf(script, sizeof script,
             "$v = (Get-Item -LiteralPath '%s').VersionInfo; '{0}|{1}|{2}.{3}.{4}.{5}|{6}' -f $v.ProductVersion, "
             "$v.FileVersion, $v.FileMajorPart, $v.FileMinorPart, $v.FileBuildPart, $v.FilePrivatePart, $v.ProductName",
             game);
    struct test_child child;
    const char *argv[] = {powershell, "-NoProfile", "-NonInteractive", "-Command", script, nullptr};
    RUN_PROGRAM(argv, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK_EQ_STR("1.2.3-beta|1.2.3-beta|1.2.3.0|" GAME_NAME "\n", child.output);
#endif
}
