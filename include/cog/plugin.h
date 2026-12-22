// cog/plugin.h: the registry, where the apis live: an API constructor is given to it under an api's name, and the
// game and plugins get an api from it by name and version; and where loaders are registered by pattern. Transcribed
// from docs/api.md, registry; a change here changes api.md in the same commit.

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

// Loaders: the types they take are core's, here so that the registry names them.
typedef struct cog_bytes { const void *ptr; size_t size; } cog_bytes;   // a view of memory owned elsewhere

typedef struct cog_resource { uint64_t id; } cog_resource;   // a handle a resource of any type is created into

// A loader creates the id's resource into res, and a container's resources into its sub-ids' handles,
// core_api->resource_id("<id>#<label>"). It runs as a background job item and returns nothing: the id is done once the
// loader and every read it started (platform_api->resource_read) have returned, and ready once everything it created is.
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
// Built-in, each reading its file: "*.png" and "*.jpg" make textures (sRGB, full mip chain), "*.ogg", "*.mp3" and
// "*.wav" sounds, "*.wgsl" shaders, "*.ttf" and "*.otf" SDF fonts, "*.bin" buffers of every usage, and "*" CPU data;
// gfx's plugin registers gfx's, so a composition without gfx has none of them.
// read_file: the engine reads the file at path id first; false for generated resources. A file not found or failed,
// or an id that is no valid path, fails the id without calling the loader.
// Called from any thread, before cog_run or after; the pattern is copied.
COG_API COG_THREADSAFE void cog_plugin_register_loader(const char *pattern, bool read_file, cog_resource_loader_fn fn, void *payload);

// Registers every builtin in dependency order, and nothing more: the game's first call in main(), or it registers the
// builtins it wants one by one.
COG_API void cog_plugin_register_builtins(void);

#ifdef __cplusplus
}
#endif

#endif // COG_PUBLIC_PLUGIN_H
