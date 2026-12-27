// cogtool bundle, which packages a built game for a platform (architecture.md, Shipping):
//
//     cogtool bundle <platform> --out <folder> --cog <folder> --name <name> [--id <id>] [--version <version>]
//                    [--category <category>] [--icon <png>]... [--files <folder>] [--plugin-files <folder>]...
//                    [--resource-set <set>] [platform's flags] <binary>...
//
// The platforms' own flags: macOS's --sign and --notarize, Windows' --resources, iOS's --orientation, --profile, --sign
// and --simulator, which takes no value, Android's --orientation, --permission, repeatable, --target-sdk, and the
// release key's --keystore, --key-alias, --keystore-password and --key-password, and the web's --wasm-opt.
//
// What every platform shares: the flags, read and checked before anything is written, the files at the read-only
// disk root with NOTICES.txt, those of the --plugin-files folders, and the icons (icons.c). Each platform checks its
// own flags and binaries, then writes its own layout and formats: macOS in macos.c, iOS in ios.c, Windows and Linux in
// folder.c, Android in android.c, the web in web.c.

#include "cogtool.h"
#include "storefront/steam/mark.h"

#include <stdlib.h>
#include <string.h>

// What a platform does with --plugin-files.
typedef enum plugin_files_support {
    plugin_files_together,          // res/ and lib/ ship at the read-only disk root, where the executable is
    plugin_files_libraries_apart,   // res/ ships there, and lib/ where its check says, by ship_plugin_libraries
    plugin_files_without_libraries, // res/ ships there, and lib/ is refused: the game links libraries statically
} plugin_files_support;

struct platform {
    const char *name;
    const char *const *categories; // NULL where it takes no --category
    const char *default_category;
    size_t most_binaries;
    bool needs_id_and_version; // where they are written into the app
    unsigned own_flags;        // the bits of the flags only it takes, by their flag
    // The names it writes beside NOTICES.txt at the read-only disk root, which the files may not hold at their top.
    const char *const *reserved;
    plugin_files_support plugin_files;
    // Checks what only it takes, once the rest is checked, before anything is written; where it takes --plugin-files,
    // it ships their part for the binary's CPU before its own check_place. NULL where there is nothing.
    void (*check)(bundle *b);
    // Writes the bundle into b->out.
    void (*write)(bundle *b);
    // Names differing only in case are one file's on its disks, or on the Mac's its app is made on.
    bool ignores_case;
};

// The Desktop Menu Specification's main categories.
static const char *const linux_categories[] = {
    "AudioVideo", "Audio",    "Video",  "Development", "Education", "Game",    "Graphics",
    "Network",    "Office",   "Science", "Settings",   "System",    "Utility", nullptr,
};

// Apple's LSApplicationCategoryType values, without "public.app-category.".
static const char *const macos_categories[] = {
    "business",          "developer-tools",  "education",     "entertainment",   "finance",
    "games",             "graphics-design",  "healthcare-fitness", "lifestyle",  "medical",
    "music",             "news",             "photography",   "productivity",    "reference",
    "social-networking", "sports",           "travel",        "utilities",       "video",
    "weather",           "action-games",     "adventure-games", "arcade-games",  "board-games",
    "card-games",        "casino-games",     "dice-games",    "educational-games", "family-games",
    "kids-games",        "music-games",      "puzzle-games",  "racing-games",    "role-playing-games",
    "simulation-games",  "sports-games",     "strategy-games", "trivia-games",   "word-games",
    nullptr,
};

// Android's android:appCategory values.
static const char *const android_categories[] = {
    "accessibility", "audio", "game", "image", "maps", "news", "productivity", "social", "video", nullptr,
};

// ---- the flags

typedef enum flag {
    flag_out, flag_cog, flag_name, flag_id, flag_version, flag_category, flag_icon, flag_files,
    flag_plugin_files, flag_resource_set,
    // Some platforms' own.
    flag_sign, flag_notarize, flag_resources, flag_orientation, flag_permission, flag_target_sdk, flag_keystore,
    flag_key_alias, flag_keystore_password, flag_key_password, flag_profile, flag_simulator, flag_wasm_opt,
} flag;

static const char *const flags[] = {
    "--out",        "--cog",        "--name",       "--id",       "--version",           "--category",
    "--icon",       "--files",      "--plugin-files", "--resource-set",
    "--sign",       "--notarize",   "--resources",  "--orientation",
    "--permission", "--target-sdk", "--keystore",   "--key-alias", "--keystore-password", "--key-password",
    "--profile",    "--simulator",  "--wasm-opt",
};
constexpr size_t flag_count = sizeof flags / sizeof *flags;

static const platform platforms[] = {
    {"windows", nullptr, nullptr, 1, false, 1u << flag_resources, nullptr, plugin_files_together, windows_check,
     windows_write, true},
    {"linux", linux_categories, "Game", 1, false, 0, nullptr, plugin_files_together, linux_check, linux_write,
     false},
    // Its icon sits in Contents/Resources, beside the files.
    {"macos", macos_categories, "games", 1, true, 1u << flag_sign | 1u << flag_notarize,
     (const char *const[]){"AppIcon.icns", nullptr}, plugin_files_libraries_apart, macos_check, macos_write, true},
    // Its own files sit beside the files, at the bundle's root: ios_check refuses them there.
    {"ios", nullptr, nullptr, 1, true,
     1u << flag_sign | 1u << flag_orientation | 1u << flag_profile | 1u << flag_simulator, nullptr,
     plugin_files_without_libraries, ios_check, ios_write, true},
    // A library for each ABI: arm64-v8a and x86_64.
    {"android", android_categories, "game", 2, true,
     1u << flag_orientation | 1u << flag_permission | 1u << flag_target_sdk | 1u << flag_keystore |
         1u << flag_key_alias | 1u << flag_keystore_password | 1u << flag_key_password,
     nullptr, plugin_files_libraries_apart, android_check, android_write, false},
    // The page, the game and the favicon sit beside the files, at the page's URL.
    {"web", nullptr, nullptr, 1, false, 1u << flag_wasm_opt,
     (const char *const[]){"index.html", "cog.js", "game.wasm", "favicon.png", nullptr},
     plugin_files_without_libraries, web_check, web_write, false},
};
constexpr size_t platform_count = sizeof platforms / sizeof *platforms;

static const char platform_names[] = "windows, linux, macos, ios, android or web";

// ---- checking the flags

// Fails naming given, no flag of any platform's, with the flags p takes.
[[noreturn]] static void refuse_unknown_flag(const platform *p, const char *given) {
    char own[256] = "";
    for (size_t f = flag_sign; f < flag_count; f++)
        if (p->own_flags & 1u << f) strcat(strcat(own, own[0] ? ", " : ", and its own "), flags[f]);
    fail("%s: not a flag of bundle %s, whose flags are --out, --cog, --name, --id, --version, --category, --icon, "
         "--files, --plugin-files and --resource-set%s",
         given, p->name, own);
}

const char *id_problem(const char *id) {
    size_t words = 0;
    for (const char *at = id;; at++) {
        if (!((*at >= 'a' && *at <= 'z') || (*at >= 'A' && *at <= 'Z')))
            return "each of its words must start with an ASCII letter";
        while ((*at >= 'a' && *at <= 'z') || (*at >= 'A' && *at <= 'Z') || (*at >= '0' && *at <= '9')) at++;
        words++;
        if (*at == '\0') break;
        if (*at != '.') return "its words may hold only ASCII letters and digits, joined by dots";
    }
    return words < 2 ? "it needs two or more words joined by dots" : nullptr;
}

// Fails unless name is one cogtool can name a file with on every host.
static void check_name(const char *name) {
    if (!name[0]) fail("--name: empty");
    for (const char *at = name; *at; at++)
        if ((unsigned char)*at < 0x20 || *at == 0x7f || strchr("/\\:*?\"<>|", *at))
            fail("--name \"%s\": a file's name cannot hold '%c'", name, (unsigned char)*at < 0x20 ? '?' : *at);
    if (name[0] == '.' || name[0] == ' ' || name[strlen(name) - 1] == '.' || name[strlen(name) - 1] == ' ')
        fail("--name \"%s\": a file's name cannot start or end with a dot or a space", name);
}

// The category given, checked against p's list, or p's default.
static const char *check_category(const platform *p, const char *category) {
    if (!p->categories) {
        if (category) fail("--category %s: %s bundles take no category", category, p->name);
        return nullptr;
    }
    if (!category) return p->default_category;
    for (const char *const *c = p->categories; *c; c++)
        if (strcmp(*c, category) == 0) return category;
    char list[2048] = "";
    for (const char *const *c = p->categories; *c; c++) {
        strcat(list, c == p->categories ? "" : c[1] ? ", " : " or ");
        strcat(list, *c);
    }
    fail("--category %s: not one of %s's: %s", category, p->name, list);
}

// Fails naming flag and path unless path is a folder.
static void check_folder(const char *flag, const char *path) {
    entry_kind kind = system_kind(path);
    if (kind == entry_missing) fail("%s %s: cannot find it: %s", flag, path, system_error());
    if (kind != entry_folder) fail("%s %s: not a folder", flag, path);
}

// Fails where folder, a --plugin-files folder or one of its parts, holds a bin/.
static void refuse_bin(const char *folder) {
    char *bin = join(folder, "bin");
    if (system_kind(bin) == entry_folder)
        fail("%s: a folder of --plugin-files holds no bin/, only lib/ for libraries and res/ for other files", bin);
    free(bin);
}

// Fails naming --plugin-files and folder where it is not a folder, or is not there, with its full path,
// or where it holds a bin/.
static void check_plugin_folder(const char *folder) {
    if (system_kind(folder) == entry_missing) {
        const char *why = system_error();
        fail("--plugin-files %s: cannot find %s: %s", folder, system_make_full_path(folder), why);
    }
    check_folder("--plugin-files", folder);
    refuse_bin(folder);
}

bundle bundle_read(int argc, char **args) {
    if (argc < 1) fail("bundle needs a platform: %s", platform_names);
    bundle b = {};
    for (size_t i = 0; i < platform_count; i++)
        if (strcmp(args[0], platforms[i].name) == 0) b.platform = &platforms[i];
    if (!b.platform) fail("bundle %s: not a platform; give %s", args[0], platform_names);
    const platform *p = b.platform;

    const char *values[flag_count] = {};
    const char **icons = allocate((size_t)argc * sizeof *icons);
    size_t icon_count = 0;
    b.permissions = allocate((size_t)argc * sizeof *b.permissions);
    b.plugin_folders = allocate((size_t)argc * sizeof *b.plugin_folders);
    b.binaries = allocate((size_t)argc * sizeof *b.binaries);
    for (int i = 1; i < argc; i++) {
        if (strncmp(args[i], "--", 2) != 0) {
            b.binaries[b.binary_count++] = args[i];
            continue;
        }
        size_t f = 0;
        while (f < flag_count && strcmp(args[i], flags[f]) != 0) f++;
        if (f == flag_count) refuse_unknown_flag(p, args[i]);
        if (f >= flag_sign && !(p->own_flags & 1u << f)) fail("%s: not a flag of bundle %s", args[i], p->name);
        // The one flag without a value.
        if (f == flag_simulator) {
            if (b.simulator) fail("%s: given twice", flags[f]);
            b.simulator = true;
            continue;
        }
        if (i + 1 == argc) fail("%s: needs a value", args[i]);
        const char *value = args[++i];
        if (f == flag_icon) {
            icons[icon_count++] = value;
        } else if (f == flag_plugin_files) {
            b.plugin_folders[b.plugin_folder_count++] = value;
        } else if (f == flag_permission) {
            b.permissions[b.permission_count++] = value;
        } else {
            if (values[f]) fail("%s: given twice", flags[f]);
            values[f] = value;
        }
    }

    // What every bundle needs, then what this platform does.
    for (flag f = flag_out; f <= flag_version; f++)
        if (!values[f] && (f <= flag_name || p->needs_id_and_version))
            fail("bundle %s needs %s", p->name, flags[f]);
    b.out = values[flag_out], b.cog = values[flag_cog], b.name = values[flag_name];
    b.id = values[flag_id], b.version = values[flag_version], b.files = values[flag_files];
    b.sign = values[flag_sign], b.notarize = values[flag_notarize], b.resources = values[flag_resources];
    b.profile = values[flag_profile], b.resource_set = values[flag_resource_set];
    b.orientation = values[flag_orientation], b.target_sdk = values[flag_target_sdk];
    b.keystore = values[flag_keystore], b.key_alias = values[flag_key_alias];
    b.keystore_password = values[flag_keystore_password], b.key_password = values[flag_key_password];
    b.wasm_opt = values[flag_wasm_opt];
    check_name(b.name);
    check_resource_set(b.resource_set);
    if (b.id) {
        const char *problem = id_problem(b.id);
        if (problem) fail("--id %s: %s", b.id, problem);
    }
    if (b.version && !b.version[0]) fail("--version: empty");
    b.category = check_category(p, values[flag_category]);

    // The binaries, none where Windows' resources are written before the exe is linked, the cog zip's folder, the
    // files and the icons.
    if (b.binary_count == 0 && !b.resources) fail("bundle %s needs the game's binary", p->name);
    if (b.binary_count > p->most_binaries)
        fail("bundle %s takes %s, given %zu", p->name, p->most_binaries == 1 ? "one binary" : "a binary for each ABI",
             b.binary_count);
    for (size_t i = 0; i < b.binary_count; i++) {
        entry_kind kind = system_kind(b.binaries[i]);
        if (kind == entry_missing) fail("%s: cannot find it: %s", b.binaries[i], system_error());
        if (kind != entry_file) fail("%s: not a file", b.binaries[i]);
    }
    check_folder("--cog", b.cog);
    if (b.files) check_folder("--files", b.files);
    b.shipped = shipped_files(b.files, b.cog, b.resource_set, p->ignores_case, &b.shipped_count, &b.version_counts);
    for (size_t i = 0; i < b.plugin_folder_count; i++) check_plugin_folder(b.plugin_folders[i]);
    ship_plugin_files(&b, "all");
    ship_plugin_files(&b, p->name);
    b.icons = icons_read(icons, icon_count);
    free(icons);

    entry_kind out = system_kind(b.out);
    if (out != entry_missing && out != entry_folder) fail("--out %s: not a folder", b.out);
    if (p->check) p->check(&b);
    // Once every file it ships is known.
    for (const char *const *name = p->reserved; name && *name; name++) check_place(&b, *name);
    return b;
}

int bundle_command(int argc, char **args) {
    bundle b = bundle_read(argc, args);
    b.platform->write(&b);
    // None where Windows' resources alone are written, which ships no file.
    if (b.binary_count) print_version_counts(b.resource_set, b.version_counts);
    return 0;
}

// ---- the files

found_file *shipped_files(const char *files, const char *cog, const char *set, bool ignore_case, size_t *count,
                          version_counts *counts) {
    found_file *found = nullptr;
    *count = 0;
    if (files) found = find_files_to_ship(files, set, ignore_case, count, counts);
    char *notices = join(cog, "NOTICES.txt");
    for (size_t i = 0; i < *count; i++)
        if (has_path_conflict(found[i].path, "NOTICES.txt", ignore_case))
            fail("%s: in the place of %s, which every bundle carries beside the files; rename it", found[i].source,
                 notices);
    entry_kind kind = system_kind(notices);
    if (kind == entry_missing)
        fail("--cog %s: holds no NOTICES.txt; give the folder the target's cog zip was unpacked into", cog);
    if (kind != entry_file) fail("%s: not a file", notices);
    size_t capacity = *count;
    found = grow(found, &capacity, *count, sizeof *found);
    found[(*count)++] = file_at(notices, "NOTICES.txt");
    return found;
}

found_file file_at(const char *source, const char *path) {
    FILE *in = system_open(source, "rb");
    uint64_t size;
    if (!in || !system_size(in, &size)) fail("%s: cannot read it: %s", source, system_error());
    fclose(in);
    return (found_file){join("", path), source, size};
}

// The one of files that cannot be in b's bundle with one at path, in the same place; NULL for none.
static const found_file *find_in_place(const bundle *b, const found_file *files, size_t count, const char *path) {
    for (size_t i = 0; i < count; i++)
        if (has_path_conflict(files[i].path, path, b->platform->ignores_case)) return &files[i];
    return nullptr;
}

void check_place(const bundle *b, const char *path) {
    const found_file *shipped = find_in_place(b, b->shipped, b->shipped_count, path);
    if (shipped)
        fail("%s: in the place of %s, which the bundle writes beside the files; rename it", shipped->source, path);
}

// Adds file to *files, those of b's bundle in one place, their count in *count; fails naming both where it is in the
// place of another.
static void ship_file(const bundle *b, found_file **files, size_t *count, found_file file) {
    const found_file *shipped = find_in_place(b, *files, *count, file.path);
    if (shipped) fail("%s: in the place of %s in the bundle; keep one", file.source, shipped->source);
    *files = reallocate(*files, (*count + 1) * sizeof **files);
    (*files)[(*count)++] = file;
}

// Adds the files under folder, a part's lib/ or res/, to *files as ship_file does, each by its path under place, those
// of b's resource set under their plain names. Nothing where the folder is missing.
static void ship_files_under(bundle *b, found_file **files, size_t *count, const char *folder,
                             const char *place) {
    if (system_kind(folder) == entry_missing) return;
    size_t found_count;
    found_file *found =
        find_files_to_ship(folder, b->resource_set, b->platform->ignores_case, &found_count, &b->version_counts);
    for (size_t i = 0; i < found_count; i++) {
        found_file file = found[i];
        file.path = join(place, found[i].path);
        ship_file(b, files, count, file);
        free(found[i].path);
    }
    free(found);
}

// Fails naming the first file under folder, a part's lib/, where there is one.
static void refuse_libraries(const bundle *b, const char *folder) {
    if (system_kind(folder) == entry_missing) return;
    size_t count;
    found_file *files = find_files(folder, &count);
    if (count)
        fail("%s: bundle %s takes no library; link it statically into the game", files[0].source, b->platform->name);
    free(files);
}

void ship_plugin_files(bundle *b, const char *part) {
    for (size_t i = 0; i < b->plugin_folder_count; i++) {
        char *folder = join(b->plugin_folders[i], part);
        refuse_bin(folder);
        char *libraries = join(folder, "lib"), *resources = join(folder, "res");
        plugin_files_support support = b->platform->plugin_files;
        if (support == plugin_files_without_libraries) refuse_libraries(b, libraries);
        if (support == plugin_files_together) ship_files_under(b, &b->shipped, &b->shipped_count, libraries, "");
        ship_files_under(b, &b->shipped, &b->shipped_count, resources, "");
        free(resources);
        free(libraries);
        free(folder);
    }
}

void ship_library(bundle *b, const char *source, const char *path) {
    ship_file(b, &b->libraries, &b->library_count, file_at(source, path));
}

void ship_plugin_libraries(bundle *b, const char *cpu_part, const char *place) {
    const char *const parts[] = {"all", b->platform->name, cpu_part};
    for (size_t p = 0; p < sizeof parts / sizeof *parts; p++)
        for (size_t i = 0; i < b->plugin_folder_count; i++) {
            char *part = join(b->plugin_folders[i], parts[p]), *folder = join(part, "lib");
            ship_files_under(b, &b->libraries, &b->library_count, folder, place);
            free(folder);
            free(part);
        }
}

// Whether the file at path holds the mark Steam's plugin keeps in a program it is linked into.
static bool has_steam_mark(const char *path) {
    static const char mark[] = COG_STEAM_MARK;
    size_t size;
    uint8_t *bytes = read_whole(path, &size);
    const uint8_t *end = bytes + size;
    bool found = false;
    for (const uint8_t *at = bytes; !found && (at = memchr(at, mark[0], (size_t)(end - at))); at++)
        found = (size_t)(end - at) >= sizeof mark && memcmp(at, mark, sizeof mark) == 0;
    free(bytes);
    return found;
}

// Whether b ships library, in the libraries' place, from folder, a part's lib/, as itself or as its resource set's
// version of it.
static bool has_library_from(const bundle *b, const char *folder, const char *library) {
    size_t folder_length = strlen(folder), length = strlen(library);
    for (size_t i = 0; i < b->shipped_count + b->library_count; i++) {
        const found_file *f = i < b->shipped_count ? &b->shipped[i] : &b->libraries[i - b->shipped_count];
        if (strncmp(f->source, folder, folder_length) == 0 && f->source[folder_length] == '/' &&
            strlen(f->path) == length && has_path_conflict(f->path, library, b->platform->ignores_case))
            return true;
    }
    return false;
}

void check_steam(bundle *b, bool imports_steam_plugin, const char *library, const char *cpu_part) {
    const char *binary = b->binaries[0];
    b->uses_steam = imports_steam_plugin || has_steam_mark(binary);
    if (!b->uses_steam) return;
    if (!library) {
        fprintf(stderr, "cogtool: warning: %s: it uses cog's Steam plugin, and Steam has no library for %s, so the game "
                        "runs there without Steam\n",
                binary, cpu_part);
        return;
    }
    const char *const parts[] = {"all", b->platform->name, cpu_part};
    for (size_t p = 0; p < sizeof parts / sizeof *parts; p++)
        for (size_t i = 0; i < b->plugin_folder_count; i++) {
            char *part = join(b->plugin_folders[i], parts[p]), *folder = join(part, "lib");
            bool there = has_library_from(b, folder, library);
            free(folder);
            free(part);
            if (there) return;
        }
    fail("%s: it uses cog's Steam plugin, and no --plugin-files folder holds Steam's library, %s; copy it from the "
         "Steamworks SDK into %s/lib/ of one",
         binary, library, cpu_part);
}

// The outermost of path and the folders above it that are missing, which making path makes, from allocate; NULL
// where path is there.
char *find_outermost_missing(const char *path) {
    if (system_kind(path) != entry_missing) return nullptr;
    char *outermost = join("", path);
    for (;;) {
        // Its parent, after its last separator but one at its end.
        size_t length = strlen(outermost);
        while (length > 1 && (outermost[length - 1] == '/' || outermost[length - 1] == '\\')) length--;
        while (length > 0 && outermost[length - 1] != '/' && outermost[length - 1] != '\\') length--;
        while (length > 1 && (outermost[length - 1] == '/' || outermost[length - 1] == '\\')) length--;
        if (length == 0) return outermost;
        char *parent = allocate(length + 1);
        memcpy(parent, outermost, length);
        parent[length] = '\0';
        if (system_kind(parent) != entry_missing) {
            free(parent);
            return outermost;
        }
        free(outermost);
        outermost = parent;
    }
}

void copy_executable_and_library(const bundle *b, const char *folder, const char *library_name) {
    found_file code[2] = {file_at(b->binaries[0], base_name(b->binaries[0]))};
    size_t code_count = 1;
    if (b->library) code[code_count++] = file_at(b->library, library_name);
    copy_files(code, code_count, folder);
    for (size_t i = 0; i < code_count; i++) {
        char *path = join(folder, code[i].path);
        if (!system_make_executable(path)) fail("%s: cannot make it executable: %s", path, system_error());
        free(path);
    }
}

void copy_files(const found_file *files, size_t count, const char *root) {
    make_folders(root);
    for (size_t i = 0; i < count; i++) {
        char *path = join(root, files[i].path);
        // Its folder, made where missing.
        char *slash = strrchr(path, '/');
        if (slash > path + strlen(root)) {
            *slash = '\0';
            make_folders(path);
            *slash = '/';
        }
        FILE *out = system_open(path, "wb");
        if (!out) fail("%s: cannot write it: %s", path, system_error());
        copy_file_into(out, path, &files[i]);
        if (fclose(out) != 0) fail("%s: cannot write it: %s", path, system_error());
        free(path);
    }
}
