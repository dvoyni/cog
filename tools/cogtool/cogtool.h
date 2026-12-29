// cogtool's own header: its commands, which main.c calls, what they share, and what they take from the system's file,
// posix.c or windows.c. cogtool's tests include it.
//
// Paths and names are UTF-8 everywhere; on Windows the system's file converts them to and from the wide API's.

#pragma once

#include <stdint.h>
#include <stdio.h>

// Prints "cogtool: " and the message as one line on stderr, removes the pack, the new file or the folder being written,
// if any, and exits with 1.
[[noreturn, gnu::format(printf, 1, 2)]] void fail(const char *format, ...);

// Prints "cogtool: warning: " and the message as one line on stderr, after what stdout holds.
[[gnu::format(printf, 1, 2)]] void warn(const char *format, ...);

// Makes fail remove the folder at path, with everything in it, until called again; NULL for none.
void remove_on_failure(const char *path);

// malloc and realloc, failing when out of memory.
void *allocate(size_t size);
void *reallocate(void *block, size_t size);

// items, of item_size bytes each and room for *capacity, with room for count + 1, growing *capacity.
void *grow(void *items, size_t *capacity, size_t count, size_t item_size);

// base, then "/" unless it is empty or ends in a separator, then name, from allocate.
char *join(const char *base, const char *name);

// ---- the commands, in cogtool.c, bundle.c, traits.c and landscape.c

// cogtool pack <folder> <out.pack>, with --resource-set's set or NULL, cogtool list <pack>, and cogtool bundle with the
// arguments after "bundle".
int pack_command(const char *folder, const char *out_path, const char *set);
int list_command(const char *path);
int bundle_command(int argc, char **args);

// cogtool write-traits <folder>, with --dry-run where is_dry_run: 1 where a model under the folder is damaged, once the
// others are done, else 0.
int write_traits_command(const char *folder, bool is_dry_run);

// cogtool cut-landscape <name>.landscape.json <folder>: cuts the landscape at path into terrains, written into folder
// with a prefab of them all, over what is there of their names.
int cut_landscape_command(const char *path, const char *folder);

// ---- files, in cogtool.c

// A file under a folder.
typedef struct found_file {
    char *path;   // relative to the folder, with forward slashes
    const char *source; // where it is read from
    uint64_t size;
} found_file;

// Every file under folder, recursively, its path relative to it with forward slashes, sorted by its bytes, leaving out
// every name that starts with a dot, folders' too, as a pack does. Fails naming a path cog's reader refuses, or an
// entry that is neither a file nor a folder.
found_file *find_files(const char *folder, size_t *count);

// Whether files at the paths a and b cannot both ship: they are one path, ASCII letters in either case where
// ignore_case, or one is a folder the other needs.
bool has_path_conflict(const char *a, const char *b, bool ignore_case);

// Fails naming --resource-set where set, its value, is empty or holds a dot, a slash or an @; NULL, for none given,
// passes.
void check_resource_set(const char *set);

// How many of the files shipped are a resource set's versions, by whether an original was beside them.
typedef struct version_counts {
    size_t replaced, added;
} version_counts;

// The files under folder a pack or a bundle ships, as find_files gives them, but for those named
// <name>.@<set>.<extension>, resource sets' versions of files: those of set, where not NULL, ship as
// <name>.<extension>, in the place of the original of that name beside them where there is one, and are counted in
// *counts, added to; all others are left out. Fails naming a name holding ".@" that is not a version's, whatever set
// is, and both files where a version with no original has a path conflict with another that ships, by ignore_case.
found_file *find_files_to_ship(const char *folder, const char *set, bool ignore_case, size_t *count,
                               version_counts *counts);

// Prints how many files set's versions replaced and how many they added; nothing where set is NULL.
void print_version_counts(const char *set, version_counts counts);

// Writes the size bytes to out, written at out_path; fails naming it.
void put_bytes(FILE *out, const char *out_path, const void *bytes, size_t size);

// Copies f's bytes to out, written at out_path, failing where f cannot be read or no longer has its size.
void copy_file_into(FILE *out, const char *out_path, const found_file *f);

// Makes the folder at path, and each above it, where missing; fails naming the one it cannot make.
void make_folders(const char *path);

// Writes the size bytes at path, replacing what is there; fails naming it.
void write_whole(const char *path, const void *bytes, size_t size);

// Writes the size bytes to a new file at path, whole or not at all; fails naming it, also where one is there, which
// stays as it is.
void write_new(const char *path, const void *bytes, size_t size);

// The whole file at path, from allocate, its size in *size; fails naming it where it cannot be read.
uint8_t *read_whole(const char *path, size_t *size);

// The little-endian 32-bit number at at.
uint32_t read_le32(const uint8_t *at);

// The last part of path, after its last separator.
const char *base_name(const char *path);

// Whether a table of symbols' names, the size bytes at names, each name ended by a NUL, has Steam's plugin's register
// function: in one of names a binary imports, that the game uses the plugin of a dynamic libcog.
bool has_steam_register_name(const uint8_t *names, size_t size);

// ---- ELF files, in cogtool.c

// What an ELF file's headers hold, from <elf.h>.
enum : uint16_t { elf_type_executable = 2, elf_type_shared = 3, elf_machine_x86_64 = 62, elf_machine_aarch64 = 183 };

// What cogtool reads of an ELF file.
typedef struct elf_file {
    uint16_t type, machine;
    bool interpreter;          // a segment names one, as an executable's does
    bool position_independent; // its dynamic section's flags say it is a position-independent executable
    bool needs_libcog;         // its dynamic section needs libcog.so
    bool origin;               // its rpath or runpath holds $ORIGIN
    bool imports_steam_plugin; // it needs libcog.so, and its symbols' names have Steam's plugin's register function
} elf_file;

// Reads the ELF file at path into *elf; NULL, else why it cannot: it is no ELF, a 32-bit or big-endian one, or its
// headers are cut short.
const char *read_elf(const char *path, elf_file *elf);

// ---- icons, in icons.c

// A square image, 8-bit RGBA, unpremultiplied.
typedef struct image {
    int size;      // its width and height, in pixels
    uint8_t *rgba; // size * size pixels, row by row, from allocate
} image;

// A PNG icons are made from.
typedef struct icon_source {
    const char *name; // its path, or cog's own icon
    image image;
} icon_source;

typedef struct icons {
    icon_source *sources; // smallest first
    size_t count;
    int *warned; // the sizes warned of, each once
    size_t warned_count, warned_capacity;
} icons;

// The name of cog's own icon, embedded in cogtool, which icons_read takes when given no PNG.
extern const char cog_icon_name[];

// Reads the square PNGs at paths, or cog's own icon when count is 0. Fails naming --icon and the file that cannot be
// read, is not a PNG or is not square, or both files of one size.
icons icons_read(const char *const *paths, size_t count);

// The size px icon: the PNG of that size, pixel for pixel; else one scaled down from the next larger with Catmull-Rom,
// in linear light with premultiplied alpha; else one scaled up from the largest, with a warning on stderr, once per
// size, naming the size and the file.
image icons_make(icons *icons, int size);

// image as a PNG, from allocate, its size in *png_size.
uint8_t *png_encode(image image, size_t *png_size);

// ---- PNGs, in png.c

// An image's 8-bit numbers.
typedef struct picture {
    uint32_t width, depth, channels; // depth: its rows
    uint8_t *samples;                // row by row, from allocate
} picture;

// The PNG png, of size bytes, INT32_MAX at most, as 8-bit RGBA, from allocate; NULL where it cannot be read, *problem
// then saying why.
uint8_t *png_decode_rgba(const uint8_t *png, size_t size, int *width, int *height, const char **problem);

// pixels as a PNG, from allocate, its size in *png_size; NULL where they are too many for one.
uint8_t *png_encode_picture(picture pixels, size_t *png_size);

// The numbers of the 16-bit grey PNG at path, row by row, from allocate. Fails naming it where it cannot be read or is
// no such PNG, an 8-bit one among them.
uint16_t *png_read_grey_16(const char *path, uint32_t *width, uint32_t *depth);

// The PNG at path as it stands, its alpha a number like any other. Each fails naming it where it cannot be read or is
// another PNG than it reads: for weights an 8-bit RGB or RGBA one, 3 or 4 channels, and for colours one of up to 8 bits
// of any kind, 1 to 4.
picture png_read_weights(const char *path);
picture png_read_colors(const char *path);

// ---- bundles, in bundle.c

// A platform cogtool bundles for (architecture.md, Shipping).
typedef struct platform platform;

// What cogtool bundle is given, checked.
typedef struct bundle {
    const platform *platform;
    const char *out, *cog, *name, *id, *version, *category, *files; // id, version and files NULL when not given
    const char *resource_set;                          // NULL when not given
    version_counts version_counts;                     // resource_set's versions among the files it ships
    const char *sign, *notarize, *resources, *profile; // a platform's own flags, NULL when not given
    bool simulator;                                    // iOS's --simulator
    // Android's own flags, NULL when not given: the orientation, the target SDK and the release key, its passwords
    // each in apksigner's env:<variable> or file:<path> form.
    const char *orientation, *target_sdk, *keystore, *key_alias, *keystore_password, *key_password;
    const char *wasm_opt;     // the web's --wasm-opt, NULL when not given
    const char **permissions; // each --permission, in order
    size_t permission_count;
    const char **plugin_folders; // each --plugin-files, in order
    size_t plugin_folder_count;
    const char **binaries;
    size_t binary_count; // 0 only for bundle windows given --resources
    const char *library; // the dynamic libcog the binary loads, which the bundle ships, from --cog; NULL for none
    icons icons;
    // The files at the read-only disk root, as shipped_files gives them, then those ship_plugin_files adds.
    found_file *shipped;
    size_t shipped_count;
    // The libraries that sit apart from them, each by its path in the libraries' place: --plugin-files' in a Mac app's
    // Contents/Frameworks, and every one in an APK's lib/, the game's too.
    found_file *libraries;
    size_t library_count;
    bool uses_steam; // the game uses cog's Steam plugin, as check_steam finds
} bundle;

// Reads cogtool bundle's arguments, those after "bundle", and checks every input before anything is written: the
// first bad one fails, naming the flag or the file.
bundle bundle_read(int argc, char **args);

// NULL where id is two or more dot-joined words, each an ASCII letter followed by ASCII letters and digits; else what
// it lacks.
const char *id_problem(const char *id);

// The files a bundle ships at its read-only disk root: every file under files, as find_files_to_ship gives them for
// set and ignore_case, none where files is NULL, then the cog zip's NOTICES.txt, from the folder cog. Fails naming both
// files where files holds a NOTICES.txt of its own, and cog where it holds none.
found_file *shipped_files(const char *files, const char *cog, const char *set, bool ignore_case, size_t *count,
                          version_counts *counts);

// The file at source, to be copied to path, with its size; fails naming source where it cannot be read.
found_file file_at(const char *source, const char *path);

// Copies each file to its path under root, making folders where missing.
void copy_files(const found_file *files, size_t count, const char *root);

// Adds to b->shipped the files of the part named part of each --plugin-files folder, those under its res/ and, where
// libraries sit beside them, its lib/, each by its path under them. bundle_read takes the parts all/ and <os>/, and
// each platform's check <os>-<cpu>/, named as cog's zips are, once it knows the binary's CPU and before its
// check_place. Fails naming a bin/, a library where the platform takes none, or both files where one is in the place of
// another.
void ship_plugin_files(bundle *b, const char *part);

// Adds the library at source to b->libraries, at path. Fails naming both where it is in the place of another.
void ship_library(bundle *b, const char *source, const char *path);

// Adds to b->libraries every library the --plugin-files folders hold for one CPU, those under the lib/ of the parts
// all/, <os>/ and cpu_part, each by its path under place. Fails as ship_library does.
void ship_plugin_libraries(bundle *b, const char *cpu_part, const char *place);

// Fails where a file the bundle ships from a folder it is given is in the place of path, which it writes: at path,
// in a folder path needs, or beneath path as a folder.
void check_place(const bundle *b, const char *path);

// Sets b->uses_steam where the binary imports Steam's plugin, as its platform's check read, or holds the plugin's mark,
// cog linked in. Then fails where no --plugin-files folder has library, Steam's by its name, in the lib/ of a part the
// target takes, naming it and cpu_part, the part it belongs in; only warns where library is NULL, Steam having none for
// the target. Called last of the checks, so that a warning is of a game that is bundled.
void check_steam(bundle *b, bool imports_steam_plugin, const char *library, const char *cpu_part);

// The outermost of path and the folders above it that are missing, which making path makes, from allocate; NULL
// where path is there.
char *find_outermost_missing(const char *path);

// Copies the binary into folder, under its own name, and b->library beside it as library_name, where there is one,
// making both executable.
void copy_executable_and_library(const bundle *b, const char *folder, const char *library_name);

// ---- macOS, in macos.c

// Checks what bundle macos alone takes: --notarize only with --sign, and both only on a Mac; the binary an arm64
// Mach-O executable, and the cog zip's lib/libcog.dylib, as b->library, where it loads libcog.dylib; and no
// AppIcon.icns at the top of the files, in the icon's place. Ships the plugin files of macos-aarch64, Steam's library
// among them where the game uses Steam's plugin.
void macos_check(bundle *b);

// Writes <name>.app into b->out, replacing one there, and signs it on a Mac (architecture.md, Shipping: macOS).
void macos_write(bundle *b);

// ---- Windows and Linux, in folder.c

// Checks what bundle windows alone takes: --version's leading numbers each 65535 at most; the binary, where given, a
// PE executable for x86_64 or arm64, and the cog zip's lib/cog.dll, as b->library, where it imports cog.dll; and no
// file of the files in the place of either. Ships the plugin files of the exe's CPU, Steam's library among them where
// the game uses Steam's plugin, but for arm64.
void windows_check(bundle *b);

// Writes icon.ico and resources.rc into --resources' folder where given, and the folder into b->out where there is a
// binary (architecture.md, Shipping: Windows).
void windows_write(bundle *b);

// Checks what bundle linux alone takes: the binary an ELF executable for x86_64 or arm64, and the cog zip's
// lib/libcog.so, as b->library, where it loads libcog.so, with an rpath of $ORIGIN; and no file of the files in the
// place of what the bundle writes. Ships the plugin files of the executable's CPU, Steam's library among them where the
// game uses Steam's plugin.
void linux_check(bundle *b);

// Writes the folder into b->out, with the .desktop entry and the hicolor icons (architecture.md, Shipping: Linux).
void linux_write(bundle *b);

// ---- Android, in android.c

// The programs and the file an APK is made with, from the Android SDK and a JDK.
typedef struct android_tools {
    char *aapt2, *zipalign, *apksigner_jar; // apksigner.jar, which java runs, from the newest build-tools
    char *android_jar;                  // the platform's of the target SDK
    char *java, *keytool;               // the JDK's
} android_tools;

// Finds the tools: the SDK where ANDROID_HOME, then ANDROID_SDK_ROOT, names it, and the JDK where JAVA_HOME names it,
// else java and keytool on PATH. NULL, else what is missing and what installs it.
const char *android_find_tools(android_tools *tools);

// Checks what bundle android alone takes: each binary a shared library for arm64-v8a or x86_64, one for each ABI, all
// named lib<name>.so alike, and the cog zip's lib/libcog.so, of that ABI, where one loads libcog.so; the cog zip's
// classes.dex; and the SDK's tools and a JDK. Ships each ABI's libraries, the game's and libcog.so, then the plugin
// files of each ABI's CPU, each of their libraries a shared one for that ABI named lib<name>.so.
void android_check(bundle *b);

// Writes <name>.apk into b->out, signed with the debug key, made where missing (architecture.md, Shipping: Android).
void android_write(bundle *b);

// ---- the web, in web.c

// Checks what bundle web alone takes: the binary a wasm module exporting _initialize, as a reactor does, the
// cog zip's cog.js, and --wasm-opt a file. Ships the plugin files of web-wasm32.
void web_check(bundle *b);

// Writes the page, cog.js, game.wasm, made smaller by --wasm-opt where given, the favicon, the files and the notices
// into b->out (architecture.md, Shipping: Web).
void web_write(bundle *b);

// ---- iOS, in ios.c

// Checks what bundle ios alone takes: --profile and --sign together, and neither with --simulator; --orientation's
// value; the binary an arm64 Mach-O executable for iOS devices, or for the Simulator with --simulator, loading no
// libcog.dylib; and no file of the files in the place of what the bundle writes. Ships the plugin files of ios-aarch64,
// for devices and the Simulator alike, failing at a library. Then, on a Mac alone, Xcode's actool, and the profile,
// read and checked against --id and --sign's identity.
void ios_check(bundle *b);

// Writes <name>.app into b->out, replacing one there, signed with --profile and --sign where given (architecture.md,
// Shipping: iOS).
void ios_write(bundle *b);

// What cogtool reads of a provisioning profile: the plist inside it, as plutil reads it.
typedef struct ios_profile {
    // Its entitlements' application-identifier: the team's prefix, a dot, then the app's id, or a prefix of ids ending
    // in a * wildcard.
    const char *app_id;
    const char *expiration;    // its ExpirationDate, in UTC, such as 2027-12-15T10:00:00Z
    const char **certificates; // the base64 of each of its DeveloperCertificates
    size_t certificate_count;
} ios_profile;

// NULL where the profile lets the identity whose certificate's SHA-1 hash is certificate, 40 hex digits, sign the app
// id at now, a time in expiration's form; else why it cannot: it has expired, its app id does not match id, or it
// holds no certificate of that hash.
const char *ios_profile_problem(const ios_profile *profile, const char *id, const char *certificate, const char *now);

// Finds the code-signing identity codesign takes for identity in listing, which security find-identity -p codesigning
// prints, as codesign does (man codesign, Signing identities): given 40 hex digits, the one whose certificate's SHA-1
// hash they are; else the one named identity, else the one whose name holds it. Its hash goes into hash, in upper-case
// hex; NULL, else why none is taken: none matches, or several do.
const char *ios_find_identity(const char *listing, const char *identity, char hash[41]);

// A provisioning profile's plist: the content of the CMS signed data (RFC 5652) in the size bytes at profile, in BER,
// as Apple encodes them, or in DER. From allocate, its size in *plist_size; NULL where profile holds none.
uint8_t *ios_profile_plist(const uint8_t *profile, size_t size, size_t *plist_size);

#if defined(__APPLE__)
// Reads the provisioning profile at path, its plist written at decoded for plutil, which reads it. Fails naming
// --profile and path where it holds no plist, or the plist lacks a key. Unlike security cms -D, which imports the
// certificates it finds into the user's keychain, it touches no keychain.
ios_profile ios_profile_read(const char *path, const char *decoded);
#endif

// ---- what macOS and iOS share, in apple.c

// The platforms a Mach-O's build version names, from <mach-o/loader.h>.
enum : uint32_t {
    apple_platform_none = 0,
    apple_platform_macos = 1,
    apple_platform_ios = 2,
    apple_platform_ios_simulator = 7,
};

// What cogtool reads of an arm64 Mach-O executable.
typedef struct apple_executable {
    uint32_t platform;         // the one its build version or minimum version names, apple_platform_none where none does
    bool loads_libcog;         // a load command loads a library named libcog.dylib
    bool imports_steam_plugin; // it loads libcog.dylib, and its symbols' names have Steam's plugin's register function
} apple_executable;

// Reads the arm64 Mach-O executable at path into *executable; NULL, else why it is not one. Fails naming path where it
// cannot be read.
const char *apple_read_executable(const char *path, apple_executable *executable);

// The platform's name, such as "the iOS Simulator", for messages.
const char *apple_platform_name(uint32_t platform);

// An Info.plist being written: a dict of keys and their values, nested dicts and arrays among them.
typedef struct plist {
    char *text; // from allocate
    size_t length, capacity;
    int depth; // of the dicts and arrays open
} plist;

// A plist whose top dict is open.
plist plist_begin(void);

// Adds a string, a bool or an integer, keyed in a dict; key is NULL in an array.
void plist_string(plist *p, const char *key, const char *value);
void plist_bool(plist *p, const char *key, bool value);
void plist_integer(plist *p, const char *key, int value);

// Opens a value of kind "dict" or "array", keyed as plist_string's are, and closes the last opened.
void plist_open(plist *p, const char *key, const char *kind);
void plist_close(plist *p, const char *kind);

// Closes the top dict, writes the plist at path, failing naming it, and frees it.
void plist_write(plist *p, const char *path);

#if defined(__APPLE__)
// The path of a temporary file of this run's, ending in name, from allocate.
char *make_temporary_path(const char *name);

// Signs the code or the bundle at path with codesign: ad hoc where identity is NULL; else with that identity, the
// entitlements in the plist at the path entitlements, where not NULL, and, where hardened, as macOS's are, the hardened
// runtime and a secure timestamp.
void apple_sign(const char *path, const char *identity, bool hardened, const char *entitlements);
#endif

// ---- the system's file

// Readies stdout and stderr to write UTF-8 bytes as they are, and gives the command line's arguments in UTF-8,
// their count in *argc.
char **system_start(int *argc, char **argv);

typedef enum entry_kind { entry_file, entry_folder, entry_other, entry_missing } entry_kind;

// One entry of a folder. A link is what it points to.
typedef struct entry {
    char *name; // from allocate
    entry_kind kind;
    uint64_t size; // a file's
} entry;

// The entries of folder whose names start with no dot, in no order, their count in *count; fails naming the folder
// or the entry it cannot read.
entry *system_list(const char *folder, size_t *count);

// What is at path, following links; entry_missing with system_error() saying why where it cannot be found.
entry_kind system_kind(const char *path);

// Makes the folder at path, whose parent is there; false with system_error() saying why, unless it is there already.
bool system_make_folder(const char *path);

// path from the root: joined with the current folder where it is relative, from allocate. For messages, so path as it
// is where the system gives none.
char *system_make_full_path(const char *path);

// fopen with the path in UTF-8; NULL with system_error() saying why.
FILE *system_open(const char *path, const char *mode);

// The size of an open file in *size; false with system_error() saying why.
bool system_size(FILE *file, uint64_t *size);

// Moves the file at from to to, replacing what is there; false with system_error() saying why.
bool system_replace(const char *from, const char *to);

// Removes the file at path, if it can.
void system_remove(const char *path);

// Removes the file or the folder at path, with everything in it, links themselves and not what they point to; false
// with system_error() saying why.
bool system_remove_tree(const char *path);

// Makes the file at path executable where the system marks it so; false with system_error() saying why.
bool system_make_executable(const char *path);

// Runs the program at argv[0], with its arguments up to a NULL, its output going to cogtool's, and waits for it;
// fails naming the command unless it exits with 0.
void system_run(const char *const *argv);

// Runs the program as system_run does, but with its input and output going nowhere: whether it exits with 0. Fails
// only where it cannot be run.
bool system_run_quietly(const char *const *argv);

#if defined(__APPLE__)
// Runs the program as system_run_quietly does, but with what it writes to stdout in *output, NUL-terminated, from
// allocate: whether it exits with 0. Fails only where it cannot be run.
bool system_run_reading(const char *const *argv, char **output);
#endif

// The path of the program named name in a folder PATH names, with Windows' .exe after it there, from allocate; NULL
// where none holds it.
char *system_find_program(const char *name);

// The user's home folder: HOME, or USERPROFILE on Windows; NULL where it names none.
const char *system_home(void);

// Why the last system call failed, as the system says it.
const char *system_error(void);
