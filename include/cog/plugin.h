// cog/plugin.h: the registry, where the apis live: a plugin constructor is given to it under an api's name, and the
// game and plugins get an api from it by name and version. Transcribed from docs/api.md, registry; a change here
// changes api.md in the same commit.

#ifndef COG_PUBLIC_PLUGIN_H
#define COG_PUBLIC_PLUGIN_H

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

// Given the api registered under the name, or NULL, with its version in *out_version, 0 for none, returns what takes
// its place: current to keep it, a struct of its own calling into current to wrap it, one ignoring it to replace it,
// or NULL to drop it, setting *out_version to the version of what it returns.
typedef void *(*cog_plugin_constructor)(const void *current, uint32_t *out_version);

// Runs constructor at once with the api registered under name, and registers what it returns in its place.
// Overriding is never an error. Called only on main()'s thread, before cog_run or cog_test_run; the name is copied.
COG_API void cog_plugin_register(const char *name, cog_plugin_constructor constructor);

// The api registered under name when its major is version's and its minor at least version's, the patch ignored;
// otherwise NULL, a miss, which logs nothing. Valid until the process ends, through later overrides too.
COG_API COG_THREADSAFE const void *cog_plugin_get(const char *name, uint32_t version);

// Registers every builtin in dependency order, and nothing more: the game's first call in main(), or it registers the
// builtins it wants one by one.
COG_API void cog_plugin_register_builtins(void);

#ifdef __cplusplus
}
#endif

#endif // COG_PUBLIC_PLUGIN_H
