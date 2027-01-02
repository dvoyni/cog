// cog/plugin.h: the registry, where the apis live: an API constructor is given to it under an api's name, and the
// game and plugins get an api from it by name and version; where a plugin registers its lifetime, which the main loop
// runs; where plugins trigger hooks and subscribe to each other's; and where the folders of the files they carry are
// registered. Transcribed from docs/api.md, registry; a change here changes api.md in the same commit.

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

// A moment in a plugin's work at which it calls whoever subscribed to it by its name (see Hooks in architecture.md).
// {0} is none, whose trigger does nothing.
typedef struct cog_hook { uint64_t id; } cog_hook;

// payload is the subscriber's own, as it gave it. data is the triggering plugin's, a struct its header describes beside
// the hook's name, valid during the call; a subscriber may write an answer into it where that header says so.
typedef void (*cog_hook_fn)(void *payload, void *data);

// Has fn called each time the hook named name is triggered, on the thread that triggers it, after those that subscribed
// before. The plugin that triggers it may be registered later, or never, which nothing tells. Names are as apis' are,
// "cog." being cog's. Nothing unsubscribes. Called only on main()'s thread, before cog_run or cog_test_run: later it
// does nothing and sets the last error, as with a NULL name or fn. The name is copied.
COG_API void cog_hook_subscribe(const char *name, cog_hook_fn fn, void *payload);

// The hook named name, which the plugin that triggers it gets once and keeps. {0} once the loop has started where
// nobody subscribed, since nobody can any more: its owner may then leave out making what it would have given. Before
// that, called only on main()'s thread, it is never {0}; from then on any thread may call it. A NULL name gives {0} and
// sets the last error.
COG_API cog_hook cog_hook_get(const char *name);

// Calls every subscriber of hook in the order they subscribed, on this thread, and returns once all have. It takes no
// lock, and costs next to nothing where there are none.
COG_API void cog_hook_trigger(cog_hook hook, void *data);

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

// Registers every builtin in dependency order, and nothing more: the game's first call in main(), or it registers the
// builtins it wants one by one.
COG_API void cog_plugin_register_builtins(void);

// Registers what of cog's only a 3D game needs, after cog_plugin_register_builtins, or after the plugins of core, ecs
// and scene: skeletal animation, cog_mesh_anim_builtin_register, then the loader of materials' files,
// cog_material_loader_register, then that of glTF models, cog_gltf_loader_register, then shadows, cog_shadows_register.
// No more than those calls, and those later 3D work adds. A game with terrain calls cog_terrain_builtin_register too.
COG_API void cog_plugin_register_builtins_3d(void);

// Registers the tools for an agent of each of cog's modules the game registered, each as its cog_<module>_mcp_register
// does, leaving out those of a module it did not. Called before cog_run, after the composition and
// cog_mcp_builtin_register, without which the first tool ends the process with a fatal log.
COG_API void cog_plugin_register_builtin_mcp_tools(void);

#ifdef __cplusplus
}
#endif

#endif // COG_PUBLIC_PLUGIN_H
