// cog/plugins/fs.h: files' api: the file systems, their mounts, and the reads, stats, lists, writes and removes through
// them. Transcribed from docs/api.md, fs; a change here changes api.md in the same commit.

#ifndef COG_PUBLIC_FS_H
#define COG_PUBLIC_FS_H

#include "../core.h"

#ifdef __cplusplus
extern "C" {
#endif

// File systems
typedef struct cog_fs         { uint64_t id; } cog_fs;      // read-only
typedef struct cog_fs_rw      { uint64_t id; } cog_fs_rw;   // read-write
typedef struct cog_fs_request { uint64_t id; } cog_fs_request;

typedef enum cog_fs_result { COG_FS_OK, COG_FS_NOT_FOUND, COG_FS_ERROR } cog_fs_result;

typedef struct cog_fs_entry {
    const char *name;      // for list: the name inside the directory; for stat: NULL
    bool        is_directory;
    uint64_t    size;      // bytes; 0 for directories
} cog_fs_entry;

// Callbacks of a game-provided file system. Each operation is started by the engine and finished by the
// backend calling the matching complete_* function, at once or later, from any thread. The path it is given
// stays valid until then.
typedef struct cog_fs_reader {
    COG_THREADSAFE void (*read)(void *payload, cog_fs_request request, const char *path);
    COG_THREADSAFE void (*stat)(void *payload, cog_fs_request request, const char *path);
    COG_THREADSAFE void (*list)(void *payload, cog_fs_request request, const char *path);
    COG_THREADSAFE void (*release)(void *payload, cog_fs_request request);   // frees data handed over by a read; may be NULL
                   void (*destroy)(void *payload);                           // called once no request is pending; may be NULL
} cog_fs_reader;

typedef struct cog_fs_writer {
    cog_fs_reader reader;
    COG_THREADSAFE void (*write)(void *payload, cog_fs_request request, const char *path, cog_bytes data);   // data valid until completed
    COG_THREADSAFE void (*remove)(void *payload, cog_fs_request request, const char *path);
} cog_fs_writer;

// Files
typedef struct cog_file { uint64_t id; } cog_file;

typedef enum cog_file_state { COG_FILE_PENDING, COG_FILE_READY, COG_FILE_NOT_FOUND, COG_FILE_FAILED } cog_file_state;

// resource_read's callback: see resource_read.
typedef COG_THREADSAFE void (*cog_resource_read_fn)(void *payload, cog_resource res, cog_file_state state, cog_bytes data);

typedef struct cog_fs_api {
    // File systems: a game-provided one's backend completes each operation.
    COG_THREADSAFE void (*complete_read)(cog_fs_request request, cog_fs_result result, cog_bytes data);   // data valid until released
    COG_THREADSAFE void (*complete_stat)(cog_fs_request request, cog_fs_result result, cog_fs_entry info);
    COG_THREADSAFE void (*complete_list)(cog_fs_request request, cog_fs_result result,
        const cog_fs_entry *entries, uint32_t count);   // copied by the engine
    COG_THREADSAFE void (*complete)(cog_fs_request request, cog_fs_result result);   // write and remove

    // Read-only file systems. Destroying one unmounts it; it is freed once no request is pending.
    COG_THREADSAFE cog_fs (*create_disk)(const char *root);   // native: a folder; web: HTTP from a base URL, fetching each read; cannot list
    COG_THREADSAFE cog_fs (*create_memory)(cog_bytes pack);   // a pack file in memory; must stay valid until destroyed; 0 if malformed
    // A pack file, found through the file space on the first operation, past every pack file system, when its table is read.
    // Natively, a pack on a disk of cog's is never in memory whole: each read takes its file from the disk, a copy held until
    // closed, and fails once the pack is changed, replaced or removed. On the web, and in a game's own file system, the pack
    // is held in memory until destroyed. To hold one in memory everywhere, read it with read and give create_memory its bytes,
    // and close that read once the file system is destroyed.
    COG_THREADSAFE cog_fs (*create_pack)(const char *path);
    COG_THREADSAFE cog_fs (*create)(const cog_fs_reader *reader, void *payload);   // the struct is copied
    COG_THREADSAFE void (*destroy)(cog_fs fs);

    // Read-write file systems
    // root is relative to the app's user data folder; NULL app_name means "cog-engine". Web: an IndexedDB database named after the app.
    COG_THREADSAFE cog_fs_rw (*rw_create_disk)(const char *app_name, const char *root);
    // A disk root that is absolute or contains .., or an app name that is empty or contains / or .., makes its create return 0,
    // with the reason in core_api->get_last_error; on Windows, so does either holding \ or :, a separator and a drive there.
    COG_THREADSAFE cog_fs_rw (*rw_create)(const cog_fs_writer *writer, void *payload);   // the struct is copied
    COG_THREADSAFE void (*rw_destroy)(cog_fs_rw fs);

    // Mounting. A file system is mounted at most once; mounting it again moves it.
    // Higher priority is asked first; with equal priority, the later mount is asked first.
    COG_THREADSAFE void (*mount_read_only)(cog_fs fs, const char *mount_path, int32_t priority);
    COG_THREADSAFE cog_fs (*get_default)(void);   // the read-only disk cog mounts at the root at start, priority 0; unmount it for another layout
    COG_THREADSAFE void (*mount_read_write)(cog_fs_rw fs, const char *mount_path, int32_t priority);   // also readable
    COG_THREADSAFE void (*unmount)(cog_fs fs);
    COG_THREADSAFE void (*rw_unmount)(cog_fs_rw fs);

    // One file space made of all mounts. Paths include mount paths, e.g. "saves/slot1.bin". Below every mount lie the
    // res files of the folders cog_plugin_register_files was given, where one in two folders fails its read and stat.
    COG_THREADSAFE cog_file (*read)(const char *path);   // first mount that has the file
    COG_THREADSAFE cog_file (*stat)(const char *path);   // first mount that has the path
    COG_THREADSAFE cog_file (*list)(const char *path);   // merged from all matching mounts
    COG_THREADSAFE cog_file (*write)(const char *path, cog_bytes data);   // data is copied; first matching read-write mount
    COG_THREADSAFE cog_file (*remove)(const char *path);   // first matching read-write mount
    // A path that is absolute or contains .. makes any of them return 0, with the reason in core_api->get_last_error.
    // Paths are UTF-8. On Windows, a disk file system fails a path holding \ or :, logging why.

    COG_THREADSAFE cog_file_state (*poll)(cog_file file);   // file 0 reads COG_FILE_FAILED

    // Inside a loader: reads a file through the file space for res's id. fn runs as a background job item, as the loader
    // does, and gets the bytes, valid until fn and all the reads, waits and pieces begun in it have ended, or the NOT_FOUND
    // or FAILED state, and does the rest; the reads it starts and the ids it gets count for the id too. Unloading the id
    // while the read is pending closes it, and fn is not called. Outside res's id's loader, its callbacks and its pieces,
    // or with a path that is absolute or contains .., it does nothing and sets the last error. A loader waits for other
    // resources with core_api->resources_wait.
    COG_THREADSAFE void (*resource_read)(cog_resource res, const char *path, cog_resource_read_fn fn, void *payload);

    // Results, valid once READY, until closed
    COG_THREADSAFE cog_bytes (*get_data)(cog_file file);   // after a read
    COG_THREADSAFE cog_fs_entry (*get_info)(cog_file file);   // after a stat
    COG_THREADSAFE const cog_fs_entry *(*get_entries)(cog_file file, uint32_t *count);   // after a list

    COG_THREADSAFE void (*close)(cog_file file);   // releases the results, or abandons a pending operation

    // Path validation: why path, not NULL, names no file or mount, absolute or holding "..", or NULL where it may.
    COG_THREADSAFE const char *(*get_path_problem)(const char *path);
    COG_THREADSAFE bool (*check_path)(const char *call, const char *path);   // fails call with the reason, or for NULL, where not
} cog_fs_api;

#define COG_FS_API         "cog.fs"
#define COG_FS_API_VERSION COG_VERSION_NUM(1, 0, 0)

static inline const cog_fs_api *cog_fs_api_get(void);   // the registered files at this header's version, or NULL

static inline const cog_fs_api *cog_fs_api_get(void) {
    return (const cog_fs_api *)cog_api_get(COG_FS_API, COG_FS_API_VERSION);
}

#ifdef __cplusplus
}
#endif

#endif // COG_PUBLIC_FS_H
