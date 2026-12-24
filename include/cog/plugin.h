// cog/plugin.h: the registry, where the apis live: an API constructor is given to it under an api's name, and the
// game and plugins get an api from it by name and version; where a plugin registers its lifetime, which the main loop
// runs; where the folders of the files they carry are registered; and where loaders are, by pattern. Transcribed from
// docs/api.md, registry; a change here changes api.md in the same commit.

#ifndef COG_PUBLIC_PLUGIN_H
#define COG_PUBLIC_PLUGIN_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Exports a function from cog's dynamic library, which builds with COG_EXPORTS; nothing in a game.
#if defined(COG_EXPORTS) && defined(_WIN32)
#define COG_API __declspec(dllexport)
#elif defined(COG_EXPORTS)
#define COG_API __attribute__((visibility("default")))
#else
#define COG_API
#endif

#define COG_THREADSAFE   // see core, Thread safety

// An api's version, and cog's: 1.2.3 is 1002003.
#define COG_VERSION_NUM(major, minor, patch) ((major) * 1000000 + (minor) * 1000 + (patch))

// Given the payload it was registered with and the api registered under the name, or NULL, with its version in
// *out_version, 0 for none, returns what takes its place: current to keep it, a struct of its own calling into current
// to wrap it, one ignoring it to replace it, or NULL to drop it, setting *out_version to the version of what it
// returns.
typedef void *(*cog_api_constructor)(void *payload, const void *current, uint32_t *out_version);

// Runs constructor at once with payload and the api registered under name, and registers what it returns in its place.
// Overriding is never an error. Called only on main()'s thread, before cog_run or cog_test_run; the name is copied.
COG_API void cog_api_register(const char *name, cog_api_constructor constructor, void *payload);

// The api registered under name when its major is version's and its minor at least version's, the patch ignored;
// otherwise NULL, a miss, which logs nothing. Valid until the process ends, through later overrides too.
COG_API COG_THREADSAFE const void *cog_api_get(const char *name, uint32_t version);

// A plugin's own, never an api's: every lifetime registered runs, whoever implements its plugin's apis by then. Each is
// given the payload it was registered with, on the main thread; a NULL field is not called.
typedef struct cog_plugin_lifetime {
    void (*init)(void *payload);       // as the loop starts, before the first window
    void (*frame)(void *payload);      // once each frame, after the work queued to the main thread; not while suspended
    // Once each frame in which no update is running, after the render and before the next updates start, so it may read
    // and change what an update may; while minimised too, not while suspended. An update longer than a frame is waited
    // out: the frames it spans have none. updates: how many the game has run, each one counted.
    void (*between_updates)(void *payload, uint64_t updates);
    void (*suspend)(void *payload);    // after the suspend's last update and its writes
    void (*resume)(void *payload);     // as the app comes back, before that frame's work
    void (*shutdown)(void *payload);   // after the last update and its writes; never on iOS, whose loop never ends
} cog_plugin_lifetime;

// Registers a plugin's lifetime, which is copied. init, frame, between_updates and resume run in the order registered,
// suspend and shutdown in reverse. Called only on main()'s thread, before cog_run or cog_test_run.
COG_API void cog_plugin_register_lifetime(const cog_plugin_lifetime *lifetime, void *payload);

typedef enum cog_plugin_phase {
    COG_PLUGIN_INIT, COG_PLUGIN_FRAME, COG_PLUGIN_BETWEEN_UPDATES, COG_PLUGIN_SUSPEND, COG_PLUGIN_RESUME,
    COG_PLUGIN_SHUTDOWN
} cog_plugin_phase;

// Runs phase of every lifetime registered. A platform's loop calls this, on the main thread; a game does not.
// updates: how many the game has run, which COG_PLUGIN_BETWEEN_UPDATES alone reads.
COG_API void cog_plugin_run_phase(cog_plugin_phase phase, uint64_t updates);

// Registers a folder of the files a plugin or the game carries, by a plain path relative to the current folder at the
// call, "files", the same in every language. It holds all/, <os>/ and <os>-<cpu>/, named as cog's zips are, such as
// linux-x86_64/, each with lib/ for libraries and res/ for other files. A target takes the three that match it as one.
// res/ is read through fs_api below everything mounted, a file the game ships winning; the same file in two folders, or
// in two of one's three, fails its read and its stat, logged naming both. Called before any plugin that opens a library
// as it registers. A NULL, empty or absolute path does nothing and sets the last error; a folder that is not there
// breaks nothing, so a bundled game, whose files cogtool has put with its own, runs without it. The web looks in none.
// Called only on main()'s thread, before cog_run or cog_test_run; the path is copied.
COG_API void cog_plugin_register_files(const char *folder);

// The full path of the index-th folder registered, without a trailing slash, or NULL past the last; on the web, which
// has no current folder, the path given. Valid until the process ends. For what implements cog.fs and cog.platform,
// which look the folders up at each read and load; a game does not need it.
COG_API COG_THREADSAFE const char *cog_plugin_get_files(uint32_t index);

// Loaders: the types they take are core's, here so that the registry names them.
typedef struct cog_bytes { const void *ptr; size_t size; } cog_bytes;   // a view of memory owned elsewhere

typedef struct cog_resource { uint64_t id; } cog_resource;   // a handle a resource of any type is created into

// A loader creates the id's resource into res, and a container's resources into its sub-ids' handles,
// core_api->resource_id("<id>#<label>"). It runs as a background job item and returns nothing: the id is done once the
// loader and every read it started (fs_api->resource_read) have returned, and ready once everything it created is.
// file: the bytes of the file at path id, valid during the call, when the loader was registered with read_file; otherwise empty.
// reload: the id is being recreated (device loss) into the same handles, so do not write game state; its gets,
// loads and unloads then change no reference counts.
// Ids it gets or loads are its dependencies, held until it is unloaded or unloads them; it never waits for them.
// Its own sub-ids are not: they load, unload and fail with its id, so getting one only gives its handle. A dependency
// that would close a cycle, its own id included, fails its id, and the cycle is logged.
typedef COG_THREADSAFE void (*cog_resource_loader_fn)(void *payload, cog_resource res, const char *id, cog_bytes file,
                                                      bool reload);

// Registers the loader for ids matching pattern: a path where * matches any characters, including '/'
// (e.g. "*.png", "levels/*.json", "ui/logo.png"). The most specific match wins: the most literal characters.
// Replaces a previous loader for the same pattern, built-in ones included; NULL fn removes it.
// An id no pattern matches fails, and is logged.
// Built-in, each reading its file: "*.png", "*.jpg" and "*.webp" make textures (sRGB, full mip chain), "*.ktx2" too
// (sRGB, the file's mips), "*.opus", "*.ogg", "*.mp3" and "*.wav" sounds, "*.wgsl" shaders, "*.ttf" and "*.otf" SDF fonts, "*.bin"
// buffers of every usage, and "*" CPU data; gfx's plugin registers gfx's, so a composition without gfx has none of them.
// read_file: the engine reads the file at path id first; false for generated resources. A file not found or failed,
// or an id that is no valid path, fails the id without calling the loader.
// Called from any thread, before cog_run or after; the pattern is copied.
COG_API COG_THREADSAFE void cog_plugin_register_loader(const char *pattern, bool read_file, cog_resource_loader_fn fn, void *payload);

// Registers every builtin in dependency order, and nothing more: the game's first call in main(), or it registers the
// builtins it wants one by one.
COG_API void cog_plugin_register_builtins(void);

// Registers the tools for an agent of each of cog's modules the game registered, each as its cog_<module>_mcp_register
// does, leaving out those of a module it did not. Called before cog_run, after the composition and
// cog_mcp_builtin_register, without which the first tool ends the process with a fatal log.
COG_API void cog_plugin_register_builtin_mcp_tools(void);

#ifdef __cplusplus
}
#endif

#endif // COG_PUBLIC_PLUGIN_H
