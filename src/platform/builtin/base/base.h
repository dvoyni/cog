// platform's base header: builtin platform's code that reaches no device, which another implementation of platform may
// build on (architecture.md, Headless and Repository): the disk file systems and the reading of the machine's info,
// each system's in its folder under base/. Base calls no implementation by name, but for the file space the disks answer
// through, files.c's, until it is in base too.

#ifndef COG_PLATFORM_BASE_H
#define COG_PLATFORM_BASE_H

#include "cog.h"

#include <stddef.h>
#include <stdint.h>

#if defined(__wasm__)
// Declares a function cog.js gives game.wasm, as the "cog" module's import of name.
#define COG_JS(name) [[clang::import_module("cog"), clang::import_name(name)]]
#endif

// ---- The machine's info (architecture.md, Platform info and device): base/info.c's, over each system's info file

// What a system tells of itself, read once. What it does not tell stays "" or 0.
typedef struct cog_system_info {
    char os_name[32];
    char os_version[65]; // as long as Linux's uname release
    char device_vendor[64];
    char device_name[64];
    char cpu_name[128];
    char locale[36]; // the user's first preferred language, in the system's form: "en-US", "en_US.UTF-8"
    uint32_t cpu_cores;
    uint64_t ram_total;
} cog_system_info;

// Each system's, from any thread: fills *info, all zero when given, as the first platform_api->get_platform_info asks.
void cog_system_read_info(cog_system_info *info);

// The locale tag's form, every system's, made in place: the system's name up to any encoding or modifier, "_" made
// "-", so "en_US.UTF-8" and "en-US" both give "en-US"; "C" and "POSIX", which name no language, give "".
void cog_locale_make_tag(char *locale);

// From any thread: what the system tells of itself, its locale as a tag, read at the first call and kept for good.
const cog_system_info *cog_system_info_get(void);

// Each system's, from any thread: the RAM available now, in bytes; 0 when it cannot tell.
uint64_t cog_system_ram_available(void);

#if defined(__APPLE__)
// Platform info on macOS and iOS, base/apple/info.c's, from any thread: a sysctl's string into to, "" where it
// cannot be read or does not fit; and what both systems read alike into *info: the vendor, the CPU's name, the logical
// cores, the total RAM and the language.
void cog_apple_read_sysctl(const char *name, char *to, size_t size);
void cog_apple_read_info(cog_system_info *info);
#endif

// ---- Disks (architecture.md, Files: Disk roots)

// The disk file systems, base/native/disk.c's, and the web's base/web/disk.c's, as platform's api has them.
cog_fs platform_fs_create_disk(const char *root);
cog_fs_rw platform_fs_rw_create_disk(const char *app_name, const char *root);

// What the disks are made with and answer through: the file space's, files.c's, as platform's api has them.
cog_fs platform_fs_create(const cog_fs_reader *reader, void *payload);
cog_fs_rw platform_fs_rw_create(const cog_fs_writer *writer, void *payload);
void platform_fs_complete_read(cog_fs_request request, cog_fs_result result, cog_bytes data);
void platform_fs_complete_stat(cog_fs_request request, cog_fs_result result, cog_fs_entry info);
void platform_fs_complete_list(cog_fs_request request, cog_fs_result result, const cog_fs_entry *entries, uint32_t count);
void platform_fs_complete(cog_fs_request request, cog_fs_result result);

// The disk file systems' folders (architecture.md, Files: Disk roots), each system's own, from core_api->alloc, in UTF-8 with
// "/" between names and without a trailing slash: the folder the game's files ship in, and the OS's per-user data
// folder, which the apps' folders sit in. NULL when the system cannot tell, failing call with why.
char *cog_disk_files_folder(const char *call);
char *cog_disk_user_folder(const char *call);

// The disk file systems' system calls, each system's own, on full, a disk's folder joined with a path the game gave by
// "/". Each answers COG_FS_OK when done, COG_FS_NOT_FOUND when a name in full is missing, or COG_FS_ERROR, and gives
// the system's reason in reason unless done.

constexpr size_t cog_disk_reason_size = 256;

// The file's bytes into *bytes, from core_api->alloc and NULL when empty, and their count into *size. A folder fails.
cog_fs_result cog_disk_read_file(const char *full, void **bytes, size_t *size, char reason[cog_disk_reason_size]);

cog_fs_result cog_disk_stat_file(const char *full, cog_fs_entry *info, char reason[cog_disk_reason_size]);

// The folder's entries into *entries, from core_api->alloc, their names in the calling thread's arena, and their count into
// *count. A name gone while it is listed, or a link to nothing, is left out.
cog_fs_result cog_disk_list_folder(const char *full, cog_fs_entry **entries, uint32_t *count,
                                   char reason[cog_disk_reason_size]);

// Makes the file full, which must not exist, holding data flushed to the disk; not found when its folder is missing.
// Leaves no file when it fails.
cog_fs_result cog_disk_write_new_file(const char *full, cog_bytes data, char reason[cog_disk_reason_size]);

// Renames the file from to the name to, replacing a file there.
cog_fs_result cog_disk_rename_file(const char *from, const char *to, char reason[cog_disk_reason_size]);

// Removes the file full, or the folder full when it is empty.
cog_fs_result cog_disk_remove_file(const char *full, char reason[cog_disk_reason_size]);

// Makes the folder full where it can; the write that follows reports what could not be made.
void cog_disk_make_folder(const char *full);

// The process's id, which the hidden file a write goes to carries in its name.
unsigned long cog_disk_process_id(void);

// Why a disk's root, app name or path may not be name on this system, such as "may not contain ...", or NULL. Windows
// reads "\" as a separator and ":" as a drive or a stream, so either would lead out of a disk's folder.
const char *cog_disk_path_problem(const char *name);

// POSIX's: the folder under, such as "Library/Application Support", in the user's home, HOME or else the user
// database's, from core_api->alloc and without a trailing slash; NULL when neither gives a home, failing call.
char *cog_disk_home_folder(const char *call, const char *under);

// Whether every name of full past its first from bytes, those the game gave, matches the one on disk exactly. A name
// the system cannot look up, such as a missing one, leaves the operation to find out. Each system's own: Apple's and
// Windows' disks ignore case.
bool cog_disk_same_case(char *full, size_t from);

// Apple's: the folder an executable at path ships its files in, from core_api->alloc. A macOS bundle's Contents/Resources
// when path lies in its Contents/MacOS, else path's folder, as an iOS bundle has it.
char *cog_disk_files_folder_of(const char *executable);

#if defined(__ANDROID__)
// ---- Android's disks (architecture.md, Files: Disk roots)

// Gives the disks an app's files: the application context's asset manager, which outlives every disk, the APK's path and
// the internal data path, both copied, each NULL where it could not be read. An app's start gives them before main(), so
// every thread reads them unchanged. Until then, as in a plain executable, the disks are the executable's folder.
// base/android/disk.c's, as are the rest but the assets'.
struct AAssetManager;
void cog_android_set_app_files(struct AAssetManager *assets, const char *apk, const char *internal_data);

// Whether an app's files were given, so the read-only disk is the APK's assets.
bool cog_android_has_app_files(void);

// The asset manager and the APK's path given; NULL where none was.
struct AAssetManager *cog_android_asset_manager(void);
const char *cog_android_apk_path(void);

// The read-only disk over the APK's assets at root, a path under assets/ that platform_api->fs_create_disk has checked:
// base/android/assets.c's, as is the index below.
cog_fs cog_android_assets_create(const char *root);

// The folder index the assets' disk stats and lists from, made from an APK's zip directory: every file under assets/
// by its path there, with its exact size, and every folder above one. A path that is empty, absolute, holds ".." or
// an empty name, a folder's own entry, and a second entry for one path are left out.
typedef struct cog_android_asset_index cog_android_asset_index;

// The index of the zip whose size bytes are at zip, from core_api->alloc; NULL when they hold no zip directory, with why in
// reason.
cog_android_asset_index *cog_android_asset_index_make(const void *zip, size_t size,
                                                      char reason[cog_disk_reason_size]);
void cog_android_asset_index_free(cog_android_asset_index *index);

// What is at path, "" being assets/ itself, a folder: COG_FS_OK, or COG_FS_NOT_FOUND.
cog_fs_result cog_android_asset_index_stat(const cog_android_asset_index *index, const char *path, cog_fs_entry *info);

// The folder path's entries, sorted by name, into *entries, from core_api->alloc, their names inside the index, and their
// count into *count: COG_FS_OK, or COG_FS_NOT_FOUND where path is no folder.
cog_fs_result cog_android_asset_index_list(const cog_android_asset_index *index, const char *path,
                                           cog_fs_entry **entries, uint32_t *count);
#endif

#if defined(__wasm__)
// The web's disks, base/web/disk.c's. Given true, each operation started from then on is a background job's item, as
// the native disks' are, rather than handed to the browser at the call, until given false: a platform's cog_test_run
// sets it while it runs, so that loads take the steps they take natively.
void cog_web_disk_use_jobs(bool use);

// core's part of cog.js's: whether such an item may suspend the game through JSPI until the browser answers, and what
// sets it, false at first. A platform lets items wait in cog_test_run's body and its steps, so that what a step asks is
// answered in it, as natively, but not in the step a visibility change runs, nor under cog_run, which nothing can
// suspend.
COG_JS("may_items_wait") bool cog_web_may_items_wait(void);
COG_JS("let_items_wait") void cog_web_let_items_wait(bool may);

// The disks' operations handed to the browser and not yet answered, and the read-write disk's writes and removes among
// them.
uint32_t cog_web_disk_operations_in_browser(void);
uint32_t cog_web_disk_writes_in_browser(void);
#endif

#endif // COG_PLATFORM_BASE_H
