# Cog architecture

Cog is a C game engine for standalone games on desktop, mobile and web.

## Modules

The full API of every module is in [api.md](api.md). Each module but math is a plugin publishing an api, and platform's publishes five (see Plugins).

There is no separate asset module: each module creates its resources straight from encoded files in memory. Images and sounds are read by the decoders the game registers (see Decoders): WebP, PNG, JPEG and KTX2 for gfx's textures and sprites, Ogg Opus, Ogg Vorbis, MP3 and WAV for audio's sounds. gfx reads TTF and OTF fonts itself, and takes raw data for everything else. Apart from shader includes, no module reads files: the engine reads files for the loaders registered by pattern (see Resources).

- **core**: basic types, handles, memory, jobs, sync primitives, time, logging, resources, and the metrics of a game that turns profiling on (see Profiling)
- **math**: vectors, quaternions, matrices, rectangles, boxes, rays, colors; header-only, in `cog/math.h`, which `cog.h` includes and which can be included alone; no dependencies, and no plugin
- **platform**: window, main loop, input, the machine's info and libraries loaded at run time, and, each an api of its own, file systems and asynchronous file access, the language, links and text input; our own code for each OS, no window library
- **gfx**: handle-based GPU abstraction over `webgpu.h`; textures, from image files among others; atlases, and fonts with text layout
- **audio**: sounds, voices, buses and 3D sound
- **ecs**: worlds of entities and their components, stored in archetype tables of fixed-size chunks, walked by queries a chunk at a time, changed in batches through command buffers; its components' fields, described so that files and tools can read them; prefabs, sets of entities kept outside any world and copied into one (see Prefabs, in ECS); and saves, a world's entities written as JSON and read back (see A world's save, in ECS). It knows nothing of drawing, of scenes or of scene's components
- **scene**: draws a world: its own components (transform, node, visibility, mesh, material, camera, light, sprite, text, sound emitter, animation), what it derives from them (world transforms, bounds, sprite and text data), the tree of nodes, and all rendering on top of gfx: cameras, lights, meshes, materials, sorting, instancing; 2D is sprites, flipbooks and text from atlases and fonts, and simple meshes, as entities. Game logic lives outside scene, in the game's own components and queries over the same world; scene updates what it derives and draws. There is no separate render module and no immediate-mode drawing, except debug shapes
- **mesh_anim**: moves characters by their joints: skeletons, skins and motions as resources, what a character plays, faded, mixed and on parts of its body, a joint's place asked, things hung on joints, and joints a game turns (see Skeletal animation); and changes meshes' shapes by their morph targets, weighed by the game and by motions (see Morph targets). It is called by scene's hooks, and scene knows nothing of it. A game that needs none leaves it out
- **terrain**: a large landscape: heights and holes in square pieces, seamless side by side, simpler with distance, painted with blended grounds, changed in play and asked where the ground is (see Terrain). It draws through scene's hooks, and scene and gfx know nothing of it. A game registers it by a call of its own, so one without it, a 3D one included, carries none
- **ui**: lays out and runs a game's interface on scene's tree: an element is an entity carrying `cog_ui_element` beside its `cog_node`, laid out each update by Go's rules, with what scene draws derived from it; the pointer and touch, scroll areas, focus driven by a gamepad and the keyboard, and text fields with an IME's composition drawn in place. It calls scene, gfx, platform and text input directly, and none of them knows of it
- **tween**: timed overrides on a game's own model, tweens, holds, sequences and markers on timelines the game steps, named by string paths and read back with the model's value handed in; it never sees the model, depends on core alone and names no other module
- **storefront**: what a game tells the store it is sold on and asks of it: achievements, stats, the player's name and the store page; `standalone` for a game on no store, and Steam's plugin, which also puts Steam's language, overlay and keyboard in platform's place. Games alone call it
- **network**: what a game says to servers: HTTPS requests, polled as file reads are, and WebSockets, whole messages both ways, over each system's own client, with no TLS library in cog. Games alone call it
- **localization**: a game's strings in the player's language: the string tables it loads, the language it chose, a translation by its string key, and values, numbers and plural forms put in as that language wants them. It depends on core alone, and games alone call it: scene and ui take finished strings
- **mcp**: lets an agent, a person's AI assistant or a script, attach to a running game, look at it and play it, over the Model Context Protocol on localhost; it offers no tool of its own and names no other module, each of which offers its own. It is in a game only where the game registers it (see MCP)

Three sets of plain functions are no modules, with no api and nothing to register as a plugin: the decoders, in `src/decoder/` (see Decoders), JSON's, in `src/json/` (see JSON), and the loader of glTF models, in `src/gltf/` (see Models).

## Plugins

Each module but math is a plugin: an ordinary function the game calls in `main()`, with typed parameters of its own where it needs any. In it the plugin registers each api it implements, one or more, a versioned struct of functions, which the game and other plugins get from the registry by name and version, and which a later plugin can wrap or replace; and, where it needs them, a lifetime of its own, and subscriptions to other plugins' hooks. The words are [CONTEXT.md](../CONTEXT.md)'s: api, plugin, API constructor, lifetime, hook, carried file, registry, builtin, composition. Decided in the map [cog: plugins, each module's API a versioned struct of functions got from a plugin storage, wrappable by later plugins](https://github.com/dvoyni/cog/issues/1806); the Go engine's `kernel/plugin.go` at `6986f91c` is its prior art, without its sockets or config. Plugins of several apis, lifetimes and carried files were decided in the map [cog: storefront, what a game tells the store it is sold on and asks of it, Steam's plugin the first](https://github.com/dvoyni/cog/issues/1895).

### The registry

- **One registry, cog's own,** in core's code, for the whole process. It is empty when the process starts, and nothing creates or destroys it: `cog_run` still takes no parameters.
- **`cog_api_register(name, constructor, payload)`** runs the API constructor at once, `void *(*cog_api_constructor)(void *payload, const void *current, uint32_t *out_version)`. It is given the payload it was registered with and the api registered under the name, or NULL, with that api's version in `*out_version`, 0 for none, and returns what takes its place: `current` to keep it, a struct of its own calling into `current` to wrap it, one ignoring it to replace it, or NULL to drop it, setting `*out_version` to the version of what it returns. Overriding an api is never an error. The name is copied; a NULL name or constructor does nothing and sets the last error.
- **An api is only functions, and only a plugin has a lifetime** (see A plugin's lifetime). An api has no start, no stop and no frame, so wrapping one chains none. Its functions take no `self`, as the free functions before them took none, so a wrapper keeps what it wraps in statics of its own, one instance per process.
- **`cog_api_get(name, version)`** returns the registered api when its major is the version's and its minor at least the version's, the patch ignored; otherwise it returns NULL, which is a miss, not an error, and logs nothing. Whoever got an api keeps that pointer through later overrides.
- **Its entries are made on demand,** the apis', the lifetimes', the hooks' and the folders': the first register of each allocates them with the system's `malloc` and later ones grow them with its `realloc`, with no limit on their number. cog's allocator is itself in an api the registry holds, so the registry cannot use it. core's table of loaders is the system's `malloc`'s too, since a game may wrap core's allocation after the builtins have registered their loaders. Nothing frees the entries: they last the process, reachable through a static. A get before any register returns NULL and makes nothing.
- **Threads:** `cog_api_register`, `cog_plugin_register_lifetime`, `cog_hook_subscribe` and `cog_plugin_register_files` are called only on the thread running `main()`, before `cog_run` or `cog_test_run`. The apis' entries then never change, so `cog_api_get` works from any thread at any time with no lock, and what it returns stays valid until the process ends. Growth before then cannot race a get, and the apis are not stored in the entries, so it moves nothing a getter holds. A folder's entry is read under a lock, since a read started in `main()` may run on a worker while `main()` registers the next folder.

### A plugin's lifetime

- **`cog_plugin_register_lifetime(lifetime, payload)`** gives the registry a `cog_plugin_lifetime`: `init`, `frame`, `between_updates`, `suspend`, `resume` and `shutdown`, each given the payload. The struct is copied, and a NULL field is not called; a NULL lifetime does nothing and sets the last error.
- **It is the plugin's, never an api's.** Every lifetime registered is run, whether or not another plugin has since taken its apis' places, and the registry looks at neither. So registering two plugins with lifetimes for one api, such as builtin audio and then headless, runs both, which is the game's mistake and gets no special case: a composition registers one or the other.
- **`init`** runs as the loop starts, after `main()`'s setup and before the first window. A plugin that must act earlier, as Steam's does, acts in its register function.
- **`frame`** runs once each frame, right after the work queued to the main thread (see Main loop), while minimised too, but not while suspended. It is not an update, which in cog is the fixed step on a worker, and it can run beside one, so it may not read what an update writes.
- **`between_updates`** runs once each frame in which no update is running, after the render and before the next updates start, so it may read and change whatever an update may, and what it reads is what the picture on the screen shows. It is given how many updates the game has run, each one counted, those run back to back to catch up among them, so what it reads can be told from another moment's. It comes while minimised, on headless, in single-thread mode, in each `platform_api->test_step` and while the loop is paused, but not while suspended. An update longer than a frame is waited out: the frames it spans have none.
- **`suspend`** runs once the suspend's last update has ended and its writes are done, and **`resume`** as the app comes back, before that frame's work.
- **`shutdown`** runs after the last update and its writes. It never runs on iOS, where the loop never ends, nor where the system or a fatal error ends the process.
- **All on the main thread,** `init`, `frame`, `between_updates` and `resume` in the order registered, `suspend` and `shutdown` in reverse. None returns anything: a plugin that cannot start logs it and does less.
- **`cog_test_run` runs them the same,** `init` before the body, a `frame` and a `between_updates` a step, `shutdown` after the body.
- **The main loop runs them,** through `cog_plugin_run_phase(phase, updates)`, `COG_PLUGIN_INIT`, `COG_PLUGIN_FRAME`, `COG_PLUGIN_BETWEEN_UPDATES`, `COG_PLUGIN_SUSPEND`, `COG_PLUGIN_RESUME` or `COG_PLUGIN_SHUTDOWN`, called in the one loop file builtin and headless platform share; `updates` is how many have run, which `between_updates` is given. It is public so that a game's own platform runs them too; a game does not call it.
- **Which builtins have one:** audio, builtin and headless, for the mix's start, stop, suspend and resume and for what the web's and headless's do each frame; gfx's builtin, whose `shutdown` waits for the GPU; and network, builtin's for what a suspend and a quit do to what is in flight (see Quitting and suspending, in Network), and headless's, whose `frame` fails what was sent. scene has one, whose `between_updates` and `shutdown` let go of what other modules put on its meshes. MCP, which is no part of `cog_plugin_register_builtins`, has one too, its `frame` serving its connections and its `between_updates` running its tools, and so has the tool that lists audio's voices, to keep those that ended (see MCP). core, platform, ecs, mesh_anim, terrain, ui, tween, localization and storefront's standalone have none. Scene's `debug_update` stays in its api, since it is each update's, not each frame's.

### Hooks

A plugin often has a moment at which others could do their part, as scene has once a view has chosen what it shows. A hook is that moment, by a name: the plugin triggers it, and whoever subscribed is called, neither knowing the other. Any plugin may trigger one and any may subscribe, a game's own too. Decided in [skeletal: poses worked out on the GPU or on the CPU](https://github.com/dvoyni/cog/issues/2286).

```c
static void place_followers(void *payload, void *data) {
    const cog_scene_update_data *update = data;
    ...
}
cog_hook_subscribe(COG_SCENE_UPDATE_HOOK, place_followers, NULL);   // in main(), or in a plugin's register function
```

- **`cog_hook_subscribe(name, fn, payload)`** is called on `main()`'s thread, before `cog_run` or `cog_test_run`, as every registration is, and later does nothing and sets the last error. Nothing unsubscribes. So the list never changes while the game runs, and a trigger takes no lock.
- **`cog_hook_get(name)`** gives the plugin whose moment it is a `cog_hook`, which it gets once and keeps, and **`cog_hook_trigger(hook, data)`** calls every subscriber in the order they subscribed, on the thread that triggers, and returns once all have.
- **`payload` is the subscriber's own,** given as it subscribed. **`data` is the triggering plugin's,** a struct its header describes beside the hook's name, into which a subscriber may write an answer.
- **Names** are as apis' are, `cog.` being cog's: `cog.scene.update`. Each has a `#define` in its plugin's header.
- **The order of the two does not matter:** a subscriber may come before the plugin that triggers. A hook nobody triggers says nothing.
- **One nobody subscribed to costs next to nothing:** once the loop runs `cog_hook_get` gives `{0}` for it, since nobody can subscribe any more, a trigger of which does nothing, and its owner need not make ready what it would have given.
- **cog's hooks** are scene's three (see scene's hooks, in Scene). A plugin's lifetime is a mechanism of its own until [core: a plugin's lifetime made of hooks, one mechanism and not two](https://github.com/dvoyni/cog/issues/2299).

### Files a plugin carries

A plugin or the game may need files beside its code: a store's library, a licence notice, data. Each keeps them in a folder, which the game registers while it is developed and hands to `cogtool bundle` when it ships.

- **`cog_plugin_register_files(folder)`** takes a plain relative path, `cog_plugin_register_files("files")`, the same from every language: no mark, macro or build setting. The game calls it for its own folder and for that of a plugin from another repository, which cannot know where it sits in the game's project; a plugin that knows its own may call it itself. It comes before any plugin that opens a library as it registers, as Steam's does.
- **The path is joined with the current folder at the call,** so a game under development is started from its project's root. An absolute or empty path, or NULL, does nothing and sets the last error. A folder that is not there breaks nothing, so a bundled game runs without it. The web has no current folder, so there a folder is registered and never looked in.
- **The layout** is one folder for every system, one for a system, and one for a system and CPU, named as cog's zips are, each holding `lib/`, for libraries, and `res/`, for any other file:

  ```
  files/
    all/res/licenses/font.txt
    linux/res/...
    linux-x86_64/lib/libsteam_api.so
    windows-x86_64/lib/steam_api64.dll
    macos-aarch64/lib/libsteam_api.dylib
  ```

  A target takes the three that match it, `all/`, `<os>/` and `<os>-<cpu>/`, as one, and reads no other. There is no `bin/`, since nothing in the Go engine or its games had one: `cogtool` refuses it.
- **A file named by its path under `res/` or `lib/` is one file.** The same one in two registered folders, or in two of a folder's three, is an error naming both, never a choice of one.
- **`res`** is read as any other file, through `cog.fs`, below everything the game mounts (see Files). **`lib`** is loaded by name through platform's `library_load` (see Libraries loaded at run time). What `cogtool` does with each is in Shipping.
- **`cog_plugin_get_files(index)`** gives each registered folder's full path in the order registered, NULL past the last. The plugins that implement `cog.fs` and `cog.platform` look the folders up by it at each read and load, so a folder registered after them is seen, and a game's own in their place can do the same; a game does not need it.

### Composition

- **The game composes first,** at the top of `main()`, before any other call of cog's: `cog_plugin_register_builtins()` registers every builtin but MCP's in dependency order, gfx's default font after gfx, and the loader of prefabs' files after ecs, and is nothing more than those calls; or the game registers the builtins it wants one by one, each by its register function, `cog_<module>_builtin_register()` (`cog_scene_builtin_register()`), and storefront's `cog_storefront_standalone_register()`, with `cog_gfx_default_font_register()` where it wants the default font (see Fonts, in Graphics) and `cog_prefab_loader_register()` where it has prefabs' files (see A prefab's file, in ECS). No builtin composition has MCP: a game that wants agents adds `cog_mcp_builtin_register(port, name, instructions)`, then the tools, in the builds it wants them in (see MCP), and one that wants profiling adds `cog_core_metrics_register()` before those, right after the builtins (see Profiling). Its own plugins follow, wrapping or replacing what is there. The order of registration is the order plugins of one api wrap each other in, and that of their lifetimes.

  ```c
  int main(void) {
      cog_plugin_register_builtins();
      cog_decoder_register_builtins();
      cog_plugin_register_files("files");
      cog_storefront_steam_register(480);
      ...
      cog_run();
  }
  ```

- **Decoders are no plugins,** so `cog_plugin_register_builtins` adds none: a game registers them with calls of their own, in any order among its plugins' (see Decoders).
- **The 3D call:** `cog_plugin_register_builtins_3d()`, after `cog_plugin_register_builtins`, registers what of cog's a 3D game alone needs, `cog_mesh_anim_builtin_register()`, then `cog_material_loader_register()` and then `cog_gltf_loader_register()`, which makes skeletons through mesh_anim's api, and is nothing more than those calls. Terrain is not in it: a game that needs one calls `cog_terrain_builtin_register()` too. What later 3D work adds that costs a game something is added to it, so a game that makes it gets that with no change. A 2D game leaves it out, and carries no reader of models or of materials' files and no skeletal animation. It comes after core, ecs and scene are registered, since a loader is core's and mesh_anim's components are ecs's, and a game that registers its plugins one by one calls it, or any of the three, the same way.

  ```c
  cog_plugin_register_builtins();
  cog_plugin_register_builtins_3d();
  cog_decoder_register_builtins();
  ```

- **A loader is no plugin either:** it registers with core and implements no api, takes no other's place and has no lifetime. cog's that no plugin's register function brings have a call of their own, `cog_prefab_loader_register`, `cog_material_loader_register` and `cog_gltf_loader_register`.
- **A file no loader is registered for says so:** core logs an error, `hero.glb: no loader is registered for *.glb, so it was loaded as plain data`, for a file of any type, where an id that fell to the built-in `*` loader is asked for as a resource other than CPU data. For `*.glb`, `*.gltf` and `*.material.json` it ends with the call to add, `call cog_plugin_register_builtins_3d`, and for `*.terrain.json` with `call cog_terrain_builtin_register`.
- **A plugin is a function named with a verb,** `cog_<module>_<implementation>_register`. The registry has no config: a plugin that needs some takes it as its function's parameters, as Steam's takes the app id.
- **An API constructor looks only at what it is given,** and a register function calls no other api, but for one that must act before `main()` goes on, such as Steam's, which is registered after what it calls, MCP's, which copies its name and instructions, gfx's, audio's and localization's, which register their loaders with core, scene's, mesh_anim's and ui's, which register their components with ecs, or terrain's, which does both (both below). A plugin gets the apis its functions call when they first run, and keeps them, so, but for those, the order of registration matters only among plugins of the same api. cog's own sources do so file by file: each reaches core as `core_api`, which `src/core/api.h` gets from the registry at the file's first call and keeps, ending the process with a line on the console where no core is registered, platform as `platform_api`, which `src/platform/api.h` gets the same way, ending the process with a fatal log where no platform is registered, platform's other four as `fs_api`, `locale_api`, `browser_api` and `text_input_api`, which the same header gets the same way, gfx as `gfx_api`, which `src/gfx/api.h` gets the same way, ending the process with a fatal log where no gfx is registered, audio as `audio_api`, which `src/audio/api.h` gets the same way, ending the process with a fatal log where no audio is registered, ecs as `ecs_api`, which `src/ecs/api.h` gets the same way, ending the process with a fatal log where no ecs is registered, scene as `scene_api`, which `src/scene/api.h` gets the same way, ending the process with a fatal log where no scene is registered, mesh_anim as `mesh_anim_api`, which `src/mesh_anim/api.h` gets the same way, ending the process with a fatal log where no mesh_anim is registered, but that the loader of models, which does without it, asks the registry itself, terrain as `terrain_api`, which `src/terrain/api.h` gets the same way, ending the process with a fatal log where no terrain is registered, ui as `ui_api`, which `src/ui/api.h` gets the same way, ending the process with a fatal log where no ui is registered, tween as `tween_api`, which `src/tween/api.h` gets the same way, ending the process with a fatal log where no tween is registered, and mcp as `mcp_api`, which `src/mcp/api.h` gets the same way, for the modules' tools alone, ending the process with a fatal log where no MCP is registered. A module's own files call its functions directly. core's log, which runs before platform is registered too, gets platform at each line instead, and writes to the console alone where there is none.
- **Loaders are core's, so core comes before what registers them.** gfx, audio and localization, headless gfx and audio among them, each register the loaders of their own file types with `core_api->loader_register` in their register functions (see Resources), `cog_prefab_loader_register` that of prefabs' files, and `cog_gltf_loader_register` those of models, so each is called after core is registered: before it, the process ends at once, the console saying that core is missing. The file that registers them gets core then, and keeps it. So a core put in the builtin's place is registered before those, in a composition that registers its plugins one by one, and so is a plugin wrapping core that is to see their registrations, each of which it hands on. A builtin's loader gets its own api from the registry when it first runs, so a gfx a game replaced is the one whose creates it calls, and a module left out registers no loader.
- **Components are ecs's, so ecs comes before scene, and scene before ui.** scene and ui each register and describe their components in their register functions (see Described components, in ECS), so that each has its id from then on, before any world, and a loader always finds them. Registered in another order, the process ends at once with a fatal log naming what is missing. A game registers its own components after its plugins: one that took a name of scene's or ui's before they are registered ends the process so too. mesh_anim and terrain register their own the same way, after ecs and scene. The files that register them, each its module's `components.c`, get ecs, and ui's scene, then, and keep them, as ecs's keeps core; the rest of each module gets its own at its first call, so an ecs or a scene a game wraps after the builtins is the one it goes through.
- **A missing api is the plugin's call:** one it cannot work without, it stops on with a fatal log naming its own api and the missing one; one it can do without, it checks for NULL and does less. Each builtin's section of api.md lists both. The builtins require: core, platform and fs; platform, whose plugin implements fs, locale, browser and text_input too, core; gfx, core, platform and fs; audio, core and platform; ecs, core; scene, core, ecs, gfx, platform and audio; mesh_anim, core, platform, ecs and scene; terrain, core, platform, gfx, ecs and scene; ui, core, ecs, scene, gfx, platform and text_input; tween, core; storefront's standalone, core; network, core and platform, whose activity gives Android's Java VM, and headless network core alone; localization, core alone; mcp, core alone. A module's tools for an agent require `cog.mcp` and their module.
- **`cog_run` and `cog_test_run` run the registered platform's loop:** each, in `src/platform/run.c`, gets core and platform from the registry and calls platform's `run`, or `test_run` with its own arguments, appended to platform's api in 1.1.0. So the loop is whichever platform the game composed, a headless one or its own, and a game's plugin wrapping platform sees each arrive and passes it on, as with any other field. Builtin platform's `run` and `test_run` are each system's, in its `run.c` or `run.m`.
- **`cog_run` and `cog_test_run` require core and platform,** and stop at once where either is missing, the console saying why: without core, `src/core/api.h`'s reach writes the line, and without platform, a fatal log names it. The check is the composition's, in `run.c`, not an implementation's. Without gfx they run with no window and nothing rendered: a window the game asks for never opens, but for headless platform's virtual one, and a windowed `cog_test_run` runs offscreen, with no target; without audio there is no audio device; without scene the default render draws nothing and there are no debug shapes.
- **Modules reach each other only through the registry,** and `cog_run` and `cog_test_run` reach the modules through it too. `cog_plugin_register_builtins` sits in an object file of its own, and so does `cog_plugin_register_builtins_3d`. So a module a static or web game leaves out of its composition is never linked into it, which `zig build check-plugins` checks; the dynamic library carries every module whatever a game registers.
- **An implementation takes another's place under the api's one name:** a server calls `cog_platform_headless_register()` where a game calls `cog_platform_builtin_register()`, and nothing that calls the api changes. platform, gfx, audio and network have a headless implementation beside their builtin (see Headless), and storefront has Steam's beside standalone (see Storefront). A plugin that wraps, as Steam's does the language, the browser and text input, is registered over what it wraps; one that replaces a plugin with a lifetime is registered in its place, never after it.

### Apis and their names

- **Names are strings.** `cog.` is reserved for cog's: `"cog.core"`, `"cog.platform"`, `"cog.gfx"`, `"cog.audio"`, `"cog.ecs"`, `"cog.scene"`, `"cog.mesh_anim"`, `"cog.terrain"`, `"cog.ui"`, `"cog.tween"`, `"cog.storefront"`, `"cog.network"`, `"cog.localization"` and `"cog.mcp"`, and platform's `"cog.fs"`, `"cog.locale"`, `"cog.browser"` and `"cog.text_input"`, each by a `#define`, `COG_SCENE_API` and the rest. A game names its own apis freely.
- **Each api** is a struct, `cog_scene_api`, with its version, `COG_SCENE_API_VERSION`, and a typed getter in its header, `static inline const cog_scene_api *cog_scene_api_get(void)`, which calls `cog_api_get` with both and returns NULL on a miss. A game writes its own apis the same way.
- **A field** is named for what the function does, with neither `cog_` nor its module's own prefix: gfx's `texture_create`, ecs's `entity_write`, core's `alloc`. A field whose name would be a C or C++ keyword takes another: tween's float tween is `f32`. Files' api drops both `fs_` and `file_`, `fs_api->mount_read_only` and `fs_api->read`. The docs and the code name a function by the pointer that holds its api, `gfx_api->texture_create`, and so do its log lines, `tween_api->timeline_step: ...`.
- **A game calls through the struct it got,** `scene_api->sprite_component(world)`; there are no flat names and no forwarders. A game keeps the pointers where it likes; the examples get them into file statics right after the composition, and the tests' harness fills `<module>_api` for them. A language binding brings its own glue from the headers: cgo cannot call a C function pointer, so a Go program writes a `static inline` trampoline for each function it calls, as `bench/`'s do.
- **Headers:** `include/cog/` holds what every plugin is built on and what is no api: `core.h`, `plugin.h` for the registry, `decoder.h` for the decoders, `json.h` for the JSON reader and writer, `gltf.h` for the loader of models, `math.h` and `test.h`. `include/cog/plugins/` holds a header for every api but core's: `platform.h`, `fs.h`, `locale.h`, `browser.h`, `text_input.h`, `gfx.h`, `audio.h`, `ecs.h`, `scene.h`, `mesh_anim.h`, `terrain.h`, `ui.h`, `tween.h`, `storefront.h`, `network.h`, `localization.h` and `mcp.h`. Each api's header, core's included, declares at its end the register functions of the plugins that are its module's, and of its tools for an agent where it has any, platform's in `platform.h`, ecs's the functions of prefabs' files, and scene's that of materials' files. Every header includes only the headers of the apis whose types it names, by paths relative to itself, `"../math.h"` from `plugins/gfx.h`, and a game includes one alone as `"cog/plugins/gfx.h"`. `plugin.h` includes no other of cog's headers and holds `COG_API`, `COG_THREADSAFE` and `COG_VERSION_NUM`, and names no type of core's; `core.h` includes it, and so every header but `math.h`. `cog.h` includes them all.

### Versions

- **Packed by `COG_VERSION_NUM(major, minor, patch)`,** in `cog/plugin.h`, `major * 1000000 + minor * 1000 + patch`, so 1.2.3 reads `1002003` in a log or a debugger.
- **Each api's version is its own,** apart from cog's release number, starting at 1.0.0 when the module becomes an api. A function appended at the struct's end bumps the minor. Removing one, reordering, or changing a signature or a type the functions take bumps the major. A fix bumps the patch or nothing. Within a major a struct only grows at its end.
- **It moves at most once per release of cog:** a change is counted from the version the api has at the last release's tag, `git show v0.2.0:include/cog/plugins/ecs.h`, not from the one before it on `main`. So the first function appended since takes 1.0.0 to 1.1.0 and those after it stay in 1.1.0, and a break, before or after them, makes it 2.0.0 for all of them. Versions between releases never reach a game.
- **A wrapper** reports no higher than its own header's version, since it cannot pass on fields it does not know, and no higher than `current`'s, unless it fills the newer functions itself. When `current`'s major is not its own it does not wrap: it returns `current` with `*out_version` as given, or replaces it whole.
- **One version per name:** the registry serves one major of an api at a time. A game built against another major rebuilds, or a plugin of its own serves the old one under another name.

### Outside every api

- **The plain exports** are the registry's calls, `cog_api_register`, `cog_api_get`, `cog_plugin_register_lifetime`, `cog_plugin_run_phase`, `cog_hook_subscribe`, `cog_hook_get`, `cog_hook_trigger`, `cog_plugin_register_files`, `cog_plugin_get_files`, `cog_plugin_register_builtins`, `cog_plugin_register_builtins_3d` and `cog_plugin_register_builtin_mcp_tools`; each plugin's register function, `cog_<module>_<implementation>_register`; each module's that registers its tools for an agent, `cog_<module>_mcp_register`; `cog_core_metrics_register`, which turns profiling on (see Profiling); gfx's of its default font, `cog_gfx_default_font_register`; the decoders' calls, `cog_decoder_*` (see Decoders), which gfx and audio call directly, as they do the registry's; the JSON reader's and writer's, `cog_json_*` (see JSON); ecs's of prefabs' files, `cog_prefab_loader_register` and `cog_prefab_serialize`, of one component, `cog_component_read_json` and `cog_component_write_json`, and of a world's save, `cog_world_write_json` and `cog_world_read_json`, which only their callers carry (see A prefab's file and A world's save, in ECS); the loader of models', `cog_gltf_loader_register` (see Models); and `cog_run` and `cog_test_run`, which call the registered platform's `run` and `test_run`. `COG_API` marks only these. Everything else a game calls is in an api.
- **Types, handles, enums, constants and macros** stay in their api's header, outside its struct, under their `cog_` names.
- **Math is no plugin:** its header, `cog/math.h`, is inline C, still includable alone.
- **Tiny hot readers stay inline:** a function that only reads a public struct's fields and runs in tight loops is `static inline` in its api's header, outside the struct, since behind a pointer it would lose its inlining and has nothing worth wrapping. Such are `cog_chunk_column` and the rest of ecs's readers of a chunk, a record and a table, its change stamps, `cog_entity_equal`, a handle table's get, gfx's readers of a sprite's placement, an atlas's texture and filter, a font face's raster parameters and a text layout's glyphs, and UTF-8 stepping. A reader of a resource's object reads what the object begins with, a struct the api's header publishes, from the object `core_api->resource_object` gives for the plugin's resource type, which its api gives by one rare call, `gfx_api->resource_type`, kept by the caller: per entity only core's `resource_object` crosses the registry, as it did inside gfx. A field set once is published with an atomic store after it, so it reads with no lock, as a sprite's placement does. A handle table's get, `cog_handle_get`, takes the table's mutex itself with an atomic compare-and-swap on its published word, reaching core's `mutex_lock` and `mutex_unlock` only while another thread holds it, and `handle_fail_stale` only for a stale handle, so a read crosses the registry only when it waits or fails. An inline function translates to Zig, but for the three among them that use the compiler's atomics (see What Zig cannot call).
- **Callbacks stay callbacks:** update and render, loaders, the log's output, easings and the like are a function and a `payload` handed to an api's function, never plugins.
- **core is an api like the rest,** so a wrapper of core sees every module's allocations, logs and jobs. Its atomics and mutex are functions in it. Allocation is replaced by wrapping its `alloc`, `realloc` and `free`; core's own code, the arenas and the vendored libraries allocate through the registry's core api, and composing first keeps the wrapper ahead of any allocation. Its `log` formats nothing itself but calls the registry's current `vlog`, so a wrapper of `vlog` alone sees every line; `core_api->on_log` stays the output's callback.

### No privileged reaches

- **What one builtin uses of another is in that api's public struct,** so a game's plugin does what a builtin does: a renderer in scene's place gets from gfx what scene gets. A reach no game should make moves into the one plugin that uses it. An api has no private part. A module publishes more than one only where a plugin from elsewhere takes the place of a part: what a store does for a game is `cog.storefront`, and its language, browser and keyboard take the places of platform's. Files left platform's api in the same major version, so that games adapt once.
- **No per-entity, per-glyph or per-character call crosses the registry** but core's `resource_object` and audio's `voice_set_position`, per moved emitter: such a reader is `static inline` over a published layout, or a call per chunk or batch. Per-frame and rarer calls go through the pointer: a call through an api's pointer costs about 0.2 ns more than a direct one, and cog is built without LTO, so no inlining was lost across modules ([the measurement](https://github.com/dvoyni/cog/issues/1812)). `resource_object` gives the object an inline reader reads, and scene's own meshes and materials: on `bench-sprites` about four a sprite a frame, 41 000 at 10 000 sprites, which cost about 8 µs at 0.2 ns each, within the update's noise; a text entity crosses with gfx's `text_hold_layout`, `text_layout_drop` and `font_get_atlas` only as its text changes ([the re-run](https://github.com/dvoyni/cog/issues/1836)).
- **What goes public:**
  - core: the end of a frame's metrics, `core_api->metrics_end_frame` (see Profiling), error reporting (`fail_at_call`, `fail_later`, `fail_engine`), handle tables, their layout published, and resource types, each a `cog_resource_type` a plugin defines statically, with no call registering it: put, get, object, ready, failed, destroy, embed, and device loss's lost, keep and reload;
  - ecs: its chunk, record and table layout with inline readers and stamps, removals, and applying a command buffer at once;
  - gfx: what a renderer needs, its resource types, the pass's targets, device loss since a count and its list as a callback registration, a texture's readiness and a target's size, whether rendering is under way, shader reflection, with the fields of uniforms and the flags a source tests, a shader's variants, a mesh's buffer parts, embedding WGSL, and a text's whole layout held and dropped, `gfx_api->resource_type`, `pass_targets`, `lost_since`, `made_add` and `made_remove`, `texture_ready`, `target_size`, `rendering`, `shader_reflection` and `wgsl_find_binding`, `shader_create_variant`, `buffer_create_part`, `embed_wgsl`, and `text_hold_layout`, `text_layout_drop`, `text_layouts_made` and `text_layout_pending`;
  - platform: the main thread's queue, the loop's time and frame count, the clock, the window's reported size, the size check, recording an event, the system log's output, the check that a call runs in a test's body and whether that test asked for no sound card, `platform_api->loop_queue`, `loop_time`, `loop_frames`, `clock`, `window_reported_size`, `size_ok`, `event_record`, `log_write`, `test_body_ok` and `is_test_without_audio`; fs's path validation, `fs_api->get_path_problem` and `check_path`; an event recorded is a function and its `payload`, called in order with the system's events, as gfx's lost event is, its callback gfx's own;
  - scene: its world, tree, tree settle, a camera's viewport and its measure of detail, a material's description and its bindings, and an entity drawn several times, `scene_api->get_world`, `get_tree`, `tree_settle`, `camera_viewport`, `camera_get_detail`, `material_desc`, `material_get_binding` and `drawing_add`, the tree an opaque `cog_scene_tree` that a plugin settles before it reads the `cog_node` links.
- **What `cog_run` calls is in the apis,** marked "`cog_run` calls this; a game does not": core's `metrics_end_frame`, gfx's device and window open, the surface's drop, the wait before a frame, acquire, present, the offscreen target's open, acquire and present, whether the device is made and the adapter's strings, which `platform_api->get_platform_info` gives, and the device's loss, which `platform_api->test_lose_device` asks for, and scene's default render and debug update. What starts, stops and runs each frame inside a plugin is in its lifetime instead, so the loop names audio nowhere. platform's loop reaches them through the registry alone, each where the game composed it, so its frame hooks name no function of gfx's. The registry runs the lifetimes alone, when the loop asks.

## Main loop

The engine owns the main loop. The game sets two callbacks: update, called at a fixed rate, and render, called once per display frame.

- The game writes a normal `main()`: it composes its plugins (see Plugins), sets its callbacks with platform's `on_update` and `on_render`, then calls `cog_run()`, which takes no parameters.
- Every call also works in `main()` after the composition and before `cog_run`, while nothing else runs yet, so a game sets up its scenes, resources and window there.
- As the loop starts, before the first frame, every plugin's `init` runs, and once it has ended, every plugin's `shutdown` (see A plugin's lifetime). On desktop the window is hidden as soon as the last update has ended, before anything is waited for (see Quitting, in Window events and lifecycle). On the web `init` runs inside `cog_run`, before it returns.
- `cog_run` hands control to the engine, and the game must not do anything after it except return from `main()`. On desktop it returns after `platform_api->quit` or when the user closes the window. On web it returns at once, and the browser drives frames from then on. On iOS it never returns.
- On Android there is no `main()` entry point, so the engine's Android entry calls the game's `main()`, on a thread of its own (see Entry points under Build).
- The game can replace either callback at any time, for example when switching from a menu to gameplay. Setting update to NULL stops updates. Setting render to NULL restores the default, which renders every scene with the forward pipeline, `scene_api->render_forward`, in the order they were created.
- `platform_api->set_update_rate(rate, max_lag)` sets how many updates run per second, 60 by default. Each update is one fixed step of 1/rate seconds, so the update callback takes no `dt`: the game chose its step and knows it, and its logic is deterministic.
- The rate is independent of the display: at 30 on a 60 Hz display, render runs twice per update; at 120, two updates run per render, and render draws only the latest state. A game that wants one update per display frame sets its rate from `platform_api->get_display_refresh_rate`; with no interpolation, a rate the display's doesn't divide shows uneven motion.
- **Vsync** is on by default: a frame that presented is followed at once by the next, which first waits for the display, by the FIFO present on Windows and Linux; on macOS it is followed at the display link's next tick. `gfx_api->set_vsync(false)`, from any thread at any time, takes it off at the next frame the window draws, which configures the surface to present in Immediate mode, else Mailbox, else FIFO as before, whichever it offers first; `gfx_api->is_vsync_on` tells what holds, so a settings menu shows vsync still on where there is no other way.
  - **With it off,** the next frame follows at once one that presented, whether or not an update has run since, as a render callback may animate by a clock of its own. Updates keep their rate. While an update still runs nothing is rendered, as ever, and the loop sleeps until it ends. Nothing limits the frames, so the GPU is kept fully busy, with the heat and the fans that brings: cog has no frame-rate limit.
  - **On the web, on phones and on headless gfx** it does nothing, silently, and vsync reads on: there the browser and the system's ticks pace the frames.
- Updates fall due at multiples of the step. When the game falls behind, because an update took longer than its step or a frame came late, the updates due run back to back to catch up. Lag beyond `max_lag`, 0.25 s by default, is dropped, so an overloaded game slows down rather than spiralling.

Update callbacks run as a job on a worker thread. Render callbacks run on the main thread, never at the same time as an update (see Threading). Each frame, the main thread:

1. Waits until the window's surface can take a frame, which with vsync on is the wait for the display, `gfx_api->wait_for_surface`: not while the window is minimised or an update still runs. Then applies pending window changes, creating the window if needed, processes platform events and records input for this frame's updates.
2. Applies all the GPU work other threads queued, such as uploads and updates, in order, so the render that follows sees every create and change made before it, but for what background work made, whose uploads take the background budget first (see Jobs), and none where it is spent. Then runs every plugin's `frame`, and, within what is left of the background budget, runs background job items in single-thread mode.
3. If no update is running and updates are due, which none are while the loop is paused but a step's, starts the update job, which runs each due update in turn on a worker, and waits for it, applying the work it queues as step 2 does, while it runs and once it has ended. In single-thread mode the job runs inline here.
4. Acquires the window's surface texture, the one step 1 waited for unless the window or vsync has changed since, calls the render callback with it, then submits and presents. If the surface cannot be acquired, for example while minimised, rendering is skipped for this frame, unless the frame was asked for (see Readback, in Graphics). Rendered or skipped, the frame is over, and its metrics end with it, `core_api->metrics_end_frame` (see Profiling). Then, still with no update running, runs every plugin's `between_updates`.

- **An update's input** is what the system had told by the time its frame read events, after the wait for the display and right before the update, never what was read before that wait. So as a frame is presented its input is as old as its updates and its render took, and no older. On NVIDIA's Vulkan under X11 at 60 Hz, with an update and a render of 1 ms each, that is 2.1 ms, where it was 16.7 while the wait came between the update and its render, and the frames a second are the same, light, heavy and with vsync off ([the measurement](https://github.com/dvoyni/cog/issues/2114)). It is not the age at which the player sees it: the frames the driver queues and the display's own delay come after.
- **Where the display's ticks pace the frames,** on macOS with vsync on, on phones and on the web, the wait comes before the frame, so an update is drawn in the tick that ran it rather than in the next. Where a driver waits in the present rather than in the acquire, as Mesa's software Vulkan does under Wayland, the present's wait is the one before the next frame's events.
- **The work an update queues** may run while the rest of that update still does, on the main thread, which waits for it, so it touches nothing the update does without a lock. Work that queues itself again as it is applied, there or in step 2, as a text's does while its font loads, leaves that, and all queued after it, for the update's end, so that the main thread does not go round it meanwhile and the order holds. A test's steps, and the last update before a suspend, apply all of it only once the update has ended.
- **An update longer than its frame** is waited for 0.1 s at most, so that the window's events and the queued work go on. Past that, until it ends, frames run steps 1 and 2 alone, and the previous image stays on screen; to profiling they are part of the frame that draws the update. Its input ages with it. The first frame after its end draws it, into the texture held since the wait, and starts no other update, so a slow game is still drawn. That frame reads events too, which are the next update's.
- **A frame with no update due** draws the state as it is, and the input it read goes to the next update, joined by what later frames read before it. **A frame the window shows nothing of,** as while minimised, waits for no display, and its updates' input is read as it begins.
- **The update does not run beside the submit and the present.** Starting it before them was measured and left out ([the measurement](https://github.com/dvoyni/cog/issues/2101)): it gains 1 to 3 % of a heavy frame, and the update would take its input before the next wait.
- **A drawn frame's time** is its update's plus its render's plus the present's, never the longer of them, and the wait for the display is what they leave of the display's time. Profiling tells each apart, `cog.update`, `cog.render`, `cog.present` and `cog.wait`. So an update of 12 ms and a render of 6 ms do not reach 60 Hz, and starting the update beside the wait would not help them: they never wait.

Render:

- The render callback receives the window's surface texture as its target. Render draws the latest state as it is; there is no interpolation between updates.
- Render reads game state directly. Since it never runs during an update, there is no frame data to copy and no handoff between threads.
- gfx draw calls are valid only inside the render callback, and go straight into WebGPU's command encoder.
- The default callback renders every scene with the forward pipeline, in the order they were created. A game that sets its own calls the pipeline it wants for each scene it wants, in its own order, and draws what it needs before or after, such as UI or post-processing.

Pausing and stepping, decided in [input sent to a game being played, and its time stopped and stepped](https://github.com/dvoyni/cog/issues/1928), for an agent and for a game alike:

- **`platform_api->loop_pause`** stops the updates, and nothing else: the window, its drawing, loading, the plugins' `frame` and `between_updates` and so MCP go on, and sound is held (see Audio). Called while an update runs, it holds once that update ends: what was due after it in the same job does not run. Called while a step runs, it does nothing, so the step ends as asked. **`platform_api->loop_resume`** goes on, dropping what is left of a step, and no update is owed for the time paused.
- **`platform_api->loop_step(updates)`** runs that many updates and leaves the loop paused, one a frame drawn rather than all at once, since loading takes real time. On a loop that runs it pauses first, and while a step runs its updates are added to those left.
- **`platform_api->is_loop_paused`** tells whether the loop is paused, while a step runs too, and **`platform_api->loop_get_steps_left`** how many updates of a step are still to run; **`platform_api->has_update_callback`** tells whether there is an update to run at all, for what waits for one. A pause and a resume each log a line.
- **`platform_api->loop_time` stands still while paused,** and each stepped update moves it by exactly one update's length, whatever the frame took, so what is recorded step by step plays at the right speed. scene's clocks and ui read it, so an animation and a glide go on from where they were, after a pause and after a suspend. A tween's timeline moves only as the game steps it. So nothing jumps at a resume.
- **`platform_api->clock` goes on,** as `core_api->get_time` does, and what is the machine's and not the game's goes by it: a held key's repeats, a rumble's end.
- **A game that reads the wall clock itself is not stopped by a pause,** and what it moves by it runs too fast in a recording made step by step. A game that is to be paused moves by its updates, or by `platform_api->loop_time`.
- With no update callback a step has nothing to run, so it is over at once.
- **The window's and the app's events are still delivered while paused,** at the update's rate, as where the game has no update callback, with no update run and none counted, so the close button works. Input alone waits for the next update.
- **A suspend while paused** calls `platform_api->on_app_suspend` and waits for the writes, but runs no update callback: `platform_api->loop_time` and the count of updates do not move, and the loop is still paused after the resume.
- **A key cannot step or resume a paused loop,** since the game reads keys from an update's input and no update runs. A key can pause it. A game steps or resumes from what still runs: the render callback, by a condition of its own, a window event's callback, such as the focus gained, a plugin's `frame` or `between_updates`, or another thread; and an agent does by its tools.

## Window

- There is at most one window, and no functions to create or destroy it.
- The engine starts with no window. The first call to any window setter, such as `platform_api->set_window_size` or `platform_api->set_window_fullscreen`, makes the window appear.
- Until a size is set, the window opens at 1280×720 pixels, the size `cog_test_desc` gives an offscreen test by default.
- Sizes are in pixels, the minimum size included: on a 2× display, a 1280×720 window is 640×360 points. The minimum size bounds the window's content, so a smaller size, set before or after it, is raised to it, and a window smaller than a new minimum grows to it. A size set in fullscreen is applied once the window leaves it.
- Setters can be called from any thread. They only record the change; the main thread applies pending changes at the start of the next frame, creating the window first if there is none. If the same property is set several times before then, the last value wins.
- Getters return the window's state as of the start of the current update's job: a change made during an update shows from the first update that starts after the next frame applies it. Updates the loop runs back to back to catch up share one job, and read one state.
- If the game never calls a window setter, the engine runs windowless: updates still run at their rate, and nothing is rendered.
- When the user closes the window, the main loop exits, as if `platform_api->quit` were called, unless the game handles closing itself (see Window events and lifecycle).
- The window's title is empty until the game sets one; on web it is the page's own until then.
- The GPU device and the window's surface are created together with the window. If either cannot be created, the engine logs the error and exits (see Errors).
- On mobile the window is the app's full-screen surface, so size, minimum size and resizable are ignored; orientation can be locked to landscape or portrait. On desktop and web, orientation is ignored. On web the window is a canvas on the page.
- On web the canvas's pixels are its box, the content box the page lays out, times the device pixel ratio, rounded, measured as each frame begins, and the canvas's own width and height are kept at them, so a change of the page's layout, as the viewport's, or of the ratio is a resize. The window's size sizes the box to that many pixels at the ratio then, in CSS pixels, its padding and border outside it, so the canvas opens at a box of 1280×720 pixels where the game sets no size; a page whose stylesheet sizes the canvas with `!important` keeps its own box. The scale is the device pixel ratio, the safe area the whole canvas, and the minimum size and resizability are ignored. Focus is the page's, as its window's `focus` and `blur` events tell, each heard at once, so a blur between two frames still releases what is held.
- The safe area is the part of the window not covered by notches, rounded corners or system bars. Games keep UI and controls inside it. On desktop it is the whole window.
- On Android the safe area is the window less the deeper of the display cutout's and the visible system bars' insets at each edge, in window pixels, gesture zones and the on-screen keyboard left out, as the insets listener `CogActivity` sets on each activity's decor view tells them: from API 30 through `WindowInsets.getInsets`; at API 29, which lacks it, from the cutout's safe insets and the system window insets, the keyboard kept out of the bottom one by the stable inset. The insets come with the window's sizes they are for: its metrics as Android applies them, and the decor view's size at each layout that follows new insets or changes that size, since a window kept off the cutout or the bars, as one that is not edge to edge, is smaller than its metrics, and fullscreen hides the bars without a resize. Android tells a turn's insets before its size, so insets told for another size wait for the window's size to be theirs, and a turn gives one resize and one safe area in the same update; API 29's come with no size and fit any. Without `CogActivity` the safe area stays the whole window.
- The on-screen keyboard's area, `text_input_api->get_keyboard_area`, is text input's (see Input): the part of the window the keyboard covers, in window pixels, beside the safe area, which never counts it. It is empty where there is no on-screen keyboard, while it is hidden, and where the system does not tell it, so always on macOS and Linux; like the window's other getters, it reads as of the start of the update. On Android it is the strip at the window's bottom that the bottom inset of `WindowInsets.getInsets(WindowInsets.Type.ime())` covers, from the insets listener `CogActivity` sets, told and applied with the safe area's insets, and at API 29, which lacks it, the bottom system window inset less the stable one. On iOS it is `keyboardFrameEndUserInfoKey` from the keyboard's frame notifications, turned from the screen's coordinates to the view's and cut to the view, since the two differ in Split View and Stage Manager, and empty at its hide notification. On Windows it is the touch keyboard's, the occluded rectangle of the window's `InputPane`, got through `IInputPaneInterop` from `combase.dll` loaded at run time and read each frame, from the screen's DIPs into the client area's pixels at the window's scale; WinRT needs COM, so the main thread is made a single-threaded apartment while the window is open, unless the game initialised COM there first; where Windows gives the window no input pane, as on a server, the area stays empty. On web it is `navigator.virtualKeyboard`'s `boundingRect`, Chromium's alone, which it tells only where the page has the keyboard overlay its content, else the height the visual viewport loses below the layout viewport's, measured with the canvas as each frame begins.
- On web, fullscreen and cursor lock take effect at the next click or key press, since browsers allow them only then. A request waiting is made inside the next input event that gives the page user activation, as Emscripten's HTML5 API defers them: a trusted key down but Escape's, a mouse button down, a touch's end or another pointer's up, never an event a script dispatched; asking again before then replaces it, and asking off forgets it. Leaving fullscreen and letting the lock go need none, and happen at the next frame. Fullscreen is the canvas's own, so its box is the screen while it lasts, a resize. `platform_api->is_window_fullscreen` and `platform_api->is_cursor_locked` follow the browser, read as each frame begins, so the user's Escape, or the browser's refusal, reads false, and the game can ask again; a refusal is logged with the browser's reason.
- On macOS, fullscreen is the system's own, a Space of its own, entered and left with an animation: `platform_api->is_window_fullscreen` reads true once the animation in ends and false once the animation out ends, and a change asked meanwhile waits for its end. macOS takes no window into fullscreen while another application is active, so there fullscreen is entered once the window becomes key.
- On macOS the display link's ticks pace the frames while the window is open and vsync on, AppKit handed its events between them. With vsync off no tick is waited for: each frame hands AppKit the events waiting as it begins, and one that presented nothing, as while the window is covered or an update still runs, waits as a windowless one does. The window server gives a window's pictures back only as it composites them, so a light frame still waits for one, and there draws not far above the display's rate: 60 Hz gave 70 to 110 frames a second.
- On Linux the window is Wayland's or X11's, chosen as it first opens (see Platform code), through `libwayland-client.so.0` or `libX11.so.6` loaded at run time, so a game links no Wayland or X11 library, and a windowless run opens an X display only as it starts, to read the primary monitor (see Display). Where neither can be used, the first window setter's frame logs both reasons and exits with code 1.
- On Wayland the window is an xdg-shell toplevel on the compositor `WAYLAND_DISPLAY` names, whose first configure is acknowledged before the surface's first present, and whose pings are answered. Its `app_id` is the executable's file name, which a bundle's `.desktop` entry is named after. The surface is wgpu-native's Wayland surface, presenting in FIFO mode unless vsync is off (see Main loop): the Vulkan driver's WSI paces it through `fifo-v1`, so a hidden window's present does not block, and cog makes no fifo object of its own, since a surface takes only one. Where the window is Wayland's as the last resort, the WSI paces it by frame callbacks.
- On Wayland the compositor decorates the window where it offers `xdg-decoration`, asked for server-side decorations; otherwise a libdecor frame does, which takes the toplevel's role, so every xdg-shell call goes through it, its configures are acknowledged at once and `libdecor_dispatch` reads each frame's events; otherwise, where the window is Wayland's as the last resort, it has none. Decorations lie outside the window's size, and fullscreen has none. The window's size is its logical size, the content's in the compositor's units, times the scale. Fullscreen reads true while the configures hold the `fullscreen` state. The size set is the floating size, kept unless a configure asks for another, and given back as fullscreen ends whatever size the configure suggests. The minimum size goes to the compositor in its logical units, and a window that is not resizable sends its size as both its minimum and its maximum; fullscreen sends neither, since a compositor may refuse fullscreen to a window of fixed size. The configures read in one frame report the window once, so they give one resize at most, as mutter's fullscreen, sent first at the old size, does.
- On X11 the window is on the display `DISPLAY` names. The title is `_NET_WM_NAME` in UTF-8, and `WM_NAME`; `WM_CLASS` is the executable's file name, which a bundle's `.desktop` entry is named after; the window manager's `_NET_WM_PING` is answered. The minimum size and resizability are `WM_NORMAL_HINTS`: a window that isn't resizable has its size as both minimum and maximum, but while fullscreen is asked, so the window manager can size it to the screen. Fullscreen is `_NET_WM_STATE_FULLSCREEN`, asked of the window manager, which applies it: `platform_api->is_window_fullscreen` reads true while the window's `_NET_WM_STATE` holds it, so on a bare X server, with no window manager, the window never goes fullscreen. The surface presents in FIFO mode, which paces the frames, unless vsync is off (see Main loop); a frame that presents nothing, as while minimised, or whose `present_window` returns false, as headless gfx's, sleeps until the next frame has work, as a windowless one does.
- On Windows, the process is made per-monitor v2 DPI aware before the window exists, the scale is the window's DPI over 96, and a change of DPI applies the size Windows suggests for it as a resize. The window class takes the executable's own icon, resource 1, which the `.rc` that `cogtool bundle windows` writes gives it. While the window shows, its FIFO presents pace the frames, unless vsync is off (see Main loop); a frame that presents nothing, as while minimised, or whose `present_window` returns false, waits as a windowless one does.
- On Windows, fullscreen is borderless over the monitor holding the window, as SDL's is, with no change of the display's mode: `platform_api->is_window_fullscreen` reads true from the next update, and leaving gives back the windowed style and frame. The minimum size answers `WM_GETMINMAXINFO`, turned from the client area's size to the frame's at the window's DPI, so the user's resizes and `SetWindowPos` stop at it too; a window that is not resizable has no sizing border and no maximise box. The changes applied at one frame report the window once, so they give one resize at most.
- On Android the window is the activity's, so the first window setter asks nothing of Android but the orientation and fullscreen asked: from that frame on, the window's surface follows the activity's native window. The first native window makes the GPU device with a Vulkan surface on it, in RGBA8_SRGB; Android takes the native window back as the activity stops and gives a new one as it returns, and each new one gets a new surface on the same device. Android frees a native window once `onNativeWindowDestroyed` returns, so that callback waits on the UI thread until cog's thread has dropped the surface, for at most 2 s. With a native window, the choreographer paces the frames, `AChoreographer_postFrameCallback64` posted on the looper of cog's thread (see Entry points), so they come at the display's rate; with none, frames render nothing and run as updates fall due, as windowless ones do. The window's size is the native window's in pixels, read each frame: a change, as at a turn the manifest handles in place, is a resize, and the surface is configured again at it. While there is no native window the size stays the last one's, so the game sees at most a resize as the activity returns.
- On Android, orientation and fullscreen are set on the UI thread (see Platform code), the last of each asked, and made again on each activity Android makes again, before it shows. The orientation is `setRequestedOrientation`'s user landscape, user portrait or full user for any, each within the player's rotation lock; one never asked leaves the manifest's. Fullscreen hides the status and navigation bars, which a swipe shows for a moment: through the window's `WindowInsetsController` from API 30, and at API 29 through the decor view's immersive-sticky flags, set again as the window regains focus, since Android clears them; leaving it shows the bars. `platform_api->is_window_fullscreen` reads it as asked, from the next update while the activity has a native window. The scale is the configuration's density over 160.
- On iOS the window is a `UIWindow` over the whole of the scene UIKit connects, whose root view controller's view hosts the `CAMetalLayer` at the screen's native scale, so its size is the screen's in pixels, and size, minimum size and resizability ask nothing more. While windowless, a timer in UIKit's run loop runs each frame as updates fall due, as the other systems sleep between them; once the window is open, a `CADisplayLink` on the main run loop paces the frames, asking for the screen's maximum rate, as SDL asks, which ProMotion iPhones cap at 60 Hz unless the bundle's `Info.plist` sets `CADisableMinimumFrameDurationOnPhone`.
- On iOS the scale is the view's, from its points to the layer's pixels, such as 3, and the safe area what the view's `safeAreaInsets` leave of the window, each inset turned to whole pixels: below the island or the notch and above the home indicator in portrait, both sides left out in landscape. The view reports the window as it is shown, and again at each layout and each change of its insets, so a turn gives one resize and the new safe area in the same update, and the surface takes the new size in that update's frame.
- On iOS the orientation limits the view controller's `supportedInterfaceOrientations` within those the bundle's `Info.plist` lists, as `UIApplication` gives them: landscape to both landscape sides, portrait to portrait, and any to every one the bundle lists. UIKit throws where the two share none, so then the window keeps the bundle's and an error names both. A lock set before the window opens applies as it opens. Where the bundle lists the lock's orientations alone, the scene launches in one of them; where it lists others too, the window is laid out in the lock at once, so it reads turned from the first update, but UIKit may turn the scene a moment later, as iOS 27 does where iOS 15 launches it turned, and only then do the safe area and the display follow, the size kept, so the game sees no resize. So a game locked from the start bundles with its lock's orientations, as `cogtool bundle ios --orientation` writes them. A lock changed later asks UIKit to turn the scene: through `setNeedsUpdateOfSupportedInterfaceOrientations` and a geometry request from iOS 16, whose refusal is logged. iOS 15's `attemptRotationToDeviceOrientation` turns it only to the device's orientation, which is unknown until the device moves and may be one the lock leaves out, so there the view moves to a new root view controller, which UIKit lays out at once in an orientation it supports. Either way the turn is one resize, with the new safe area and display in the same update.
- Window icon and position come later.

Cursor:

- The cursor setters change the cursor over the window. They do not create the window: set before it opens, they apply as it opens, like the window's setters at the start of the next frame.
- The shape is one of a few standard system cursors: the arrow, text, hand, crosshair, not allowed and wait, the horizontal and vertical resizes, the two diagonal resizes and move. Custom image cursors come later. A hidden cursor keeps its shape for when it shows again.
- `platform_api->get_cursor` gives the shape last set, at once rather than from the update's snapshot, so code that sets its own for a while, as UI over a hovered element, gives the game's back after.
- A locked cursor is hidden and held in place, and mouse delta keeps reporting movement: what mouse-look needs. The user or the OS can release the lock, for example with Esc on web or when focus is lost, so the game checks `platform_api->is_cursor_locked` and locks again when it wants.
- A lock is held only while the window has focus. One asked without focus waits for it; losing focus lets the lock go and forgets it, so `platform_api->is_cursor_locked` reads false from the next update until the game locks again.
- On macOS, the content view's cursor rect shows the cursor: the shape's `NSCursor`, or an invisible one while hidden or locked, so hiding covers the window only. The four resize cursors are macOS 15's `frameResizeCursorFromPosition:inDirections:` where it exists; on macOS 13 and 14 they, and move and wait everywhere, come from HIServices' cursor files as SDL loads them, else the arrow. A lock warps the cursor to the content's centre and detaches it from the mouse with `CGAssociateMouseAndMouseCursorPosition(false)`, as SDL's relative mode does.
- On Windows, the window procedure sets the cursor at `WM_SETCURSOR` over the client area only, leaving the frame's resize cursors to Windows: the shape's `IDC_` cursor, `IDC_SIZENWSE`, `IDC_SIZENESW` and `IDC_SIZEALL` for the diagonal resizes and move, or none while hidden or locked. A lock clips the cursor with `ClipCursor` to the one pixel at the client area's centre, clipped again after each move and resize. Windows drops a clip as focus goes, so a focus loss lets the lock go, and cog releases only a clip still its own, never one the application now in front set.
- On X11, the window's own cursor shows the cursor: the cursor theme's, through `libXcursor.so.1` loaded at run time, by CSS name (`default`, `text`, `pointer`, `crosshair`, `ew-resize`, `ns-resize`, `nwse-resize`, `nesw-resize`, `move`, `not-allowed`, `wait`), else the core cursor font's, or a blank one while hidden or locked, since XFixes' hide covers the whole screen on X.org. A lock is a pointer grab confining the pointer to the window, with the blank cursor, as the Go engine's host held it: a grab the server refuses is asked again each frame, and unmapping the window, which ends the grab, holds none until the window is back.
- On Wayland, the cursor is set on the pointer over the window's surface, at each enter with its serial and again with the last enter's serial as the setters change it: through `cursor-shape-v1` where the compositor offers it, by the shapes' names in it; else the cursor theme's image, through `libwayland-cursor.so.0` loaded at run time, by its CSS name, else its older X11 one, at `XCURSOR_SIZE` times the window's scale, rounded up, since a cursor surface's buffer scale is an integer; and `set_cursor` with no surface while hidden or locked. Over a libdecor frame's decorations the cursor is libdecor's. A lock is pointer-constraints' persistent lock of the pointer over the whole surface, whose `locked` and `unlocked` events give `platform_api->is_cursor_locked`; the compositor may activate it again after an `unlocked`. Without pointer-constraints, the lock reads false.
- On web, the shape is the canvas's CSS cursor, set as the canvas opens: `default`, `text`, `pointer`, `crosshair`, `ew-resize`, `ns-resize`, `nwse-resize`, `nesw-resize`, `move`, `not-allowed` and `wait`, and `none` while hidden, so hiding covers the canvas only. A lock is the pointer lock on the canvas, which the browser hides and holds, asked at the next input that gives user activation (see Window above).

Display:

- The display getters describe the display the window is on, or the main display when there is no window: its size in pixels, and its refresh rate.
- Like the window's getters, they read the state as of the start of the current update's job, so a move of the window to another display, or a change of the display's mode, shows from the first update after the frame that saw it. Before the first update, as in `main()` before `cog_run`, they give 0, so a game sets its rate from the refresh rate in an update. Frames follow the display the window is on.
- On macOS the size is the screen's frame times its backing scale, and the rate its `maximumFramesPerSecond`; the display link moves to the window's display when the window changes screens or the screens' parameters change.
- On Windows the size is the monitor's current mode, `EnumDisplaySettingsW`'s, in pixels whether or not the process is DPI aware yet, and the rate its `dmDisplayFrequency`, 0 where Windows gives the hardware's default. It is read again when the window moves to another monitor or a `WM_DISPLAYCHANGE` comes. Without a window, the primary monitor is read once, as `cog_run` starts.
- On X11 the monitors are RandR's, through `libXrandr.so.2` loaded at run time, each an active CRTC: the display is the one holding the window's centre, or with no window the primary output's, else the first, read as `cog_run` starts. Its size is the CRTC's, and its rate its mode's dot clock over the mode's total pixels, as `xrandr` computes it, 0 for a mode that gives none, as Xvfb's. The monitors are read again at RandR's events, and the display reported again as the window moves. Without RandR the display is the X screen, at a rate of 0.
- On Android the display is the activity's default display: its real size in pixels in its current rotation, `Display.getRealSize`'s, and its refresh rate, `getRefreshRate`'s, read through JNI on the UI thread as each activity is made and at each configuration change, so a turn swaps the size, and from API 30 as the refresh rate changes, through the UI thread's choreographer, since the rate read as the app starts may be its launch animation's. A windowless `cog_run` reports it too; an offscreen test, as one run through `adb shell`, reads none.
- On iOS the display is the scene's screen: its size its `nativeBounds`, turned to the scene's current orientation, and its rate its `maximumFramesPerSecond`. They are read as `cog_run` starts, windowless too, as the window is reported, and as the scene turns, so a turn swaps the size.
- On web the display is the screen the page is on: its size is the screen's in CSS pixels times the device pixel ratio, rounded. Browsers tell no refresh rate, so the rate is measured from the animation frames' timestamps, one over the median interval of the last 32, which a slow frame or a hidden tab's gap barely moves, 0 until two frames have come. Both are read as each frame of `cog_run` begins, windowless too, and of a windowed test.
- Choosing a display for the window and listing displays come later.

## Window events and lifecycle

Something that happens is an event, delivered to a callback an api's `on_*` setter sets, `platform_api->on_window_close` and the rest. Something that is, is state, read with a getter from the update snapshot.

- Events are recorded on the main thread and delivered on the update's thread at the start of the next update, before the update callback, in the order they happened. Event callbacks are therefore never called concurrently with each other or with the update.
- With no update callback, events are still delivered on the update's thread when an update would have run, so closing still quits while updates are stopped.
- Each `on_*` setter replaces the previous callback; NULL removes it. An event goes to the callback set when it is delivered, so one removed after the event happened drops it. An event with no callback is dropped, except close, whose default is to quit.
- Input comes to no callback: it is read from the snapshot and the update's ordered events (see Input).

Window events:

- **Close:** the user asked to close the window, for example with the close button or Back on Android. With no callback, the main loop exits. With one set via `platform_api->on_window_close`, the engine only calls it, and the game calls `platform_api->quit` when ready, for example after asking "save before quitting?". On web, closing the tab cannot be intercepted, so `platform_api->on_window_close` is never called.
- **Resize:** `platform_api->on_window_resize` gets the new size in pixels whenever it changes, a change of display scale included, for example to rebuild render targets. Opening the window is no resize.
- **Focus:** `platform_api->on_window_focus` gets whether focus was gained or lost, so a game can pause or mute itself.

Window state:

- `platform_api->has_window_focus`.
- `platform_api->is_window_minimized`. Nothing is rendered while minimised, the render callback not called, but for a frame `gfx_api->read_frame` asked for (see Readback, in Graphics). Updates keep running at their rate.
- `platform_api->get_window_scale` gives the display's scale factor, such as 2 on high-DPI displays, so UI can be drawn at a readable size. Window sizes and input positions are always in pixels.
- On Wayland, a toplevel's close is the close event, a configure's size the window's, focus follows its `activated` state, and minimised is its `suspended` state, which xdg-shell 6 adds; where the compositor does not offer it, the window never reads minimised. The scale is the compositor's fractional scale, the surface shown at its logical size through a viewport, where it offers fractional-scale and the viewporter; else the surface's preferred buffer scale, which `wl_surface` 6 tells; else the largest integer scale of the outputs the surface is on. A change of scale keeps the logical size, so it gives a resize.
- On X11, focus follows `FocusIn` and `FocusOut`, but those of a grab, of a child window and of the pointer, as SDL ignores them; minimised is `_NET_WM_STATE_HIDDEN`, which only a window manager sets, so on a bare X server a window never reads minimised; and the scale is `Xft.dpi` over 96 from the root window's `RESOURCE_MANAGER`, else `GDK_SCALE`, else 1, read again whenever the root's resources change.

App lifecycle:

- **Suspend:** on mobile when the app goes to the background, and on web when the tab is hidden. Desktop apps are never suspended. Before suspending, the engine runs one last update that calls `platform_api->on_app_suspend` before the update callback, so the game can save, and waits for it and for pending file writes, as far as the platform allows; in single-thread mode the wait runs the pending background work itself. While the loop is paused no update callback runs there, only `platform_api->on_app_suspend` (see Pausing and stepping, in Main loop). Then every plugin's `suspend` runs, in which network waits for the requests that have a `linger` (see Network), updates and rendering stop, and events wait for the resume. A suspend while suspended, or a resume while running, is ignored. On web the tab's `visibilitychange` suspends and resumes the app: animation frames stop once the tab is hidden, so the last update runs inside the visibility change itself, and the browser finishes the writes it was handed on its own. On Android the activity's `onStop` suspends the app and the `onStart` after it resumes it, but for the `onStop` of an activity Android has made the next one before, as a launch that clears the task does, which comes after the next one's `onStart` and suspends nothing: `onStop` waits for the last update, the writes in flight and the plugins' `suspend`, as long as cog's loop runs, for at most 4 seconds in all, under the five Android waits for its UI thread, and from then on cog's thread sleeps on its looper until something wakes it. A trip to the recent apps only pauses the activity, and suspends nothing. Focus follows the alive activity's `onWindowFocusChanged`, so pulling down the notifications loses it, releasing what is held. On iOS the scene delegate's `sceneDidEnterBackground` suspends the app, and the first frame after `sceneWillEnterForeground` resumes it, so the time the scene takes to show again, a second or more in the Simulator, counts as time away rather than as updates owed. Metal refuses GPU work in the background, so the display link pauses, or while windowless the timer stops, before that handler returns, and no frame, upload or present runs until the scene is back. The last update runs inside the handler itself, since iOS may suspend the app once it returns, which waits for it, for the writes in flight and for the plugins' `suspend` inside a background task, within the time iOS grants. Focus follows the scene's being active: resigning active, as for a call's banner, Control Center or the app switcher, loses it, releasing what is held, and becoming active gains it; frames go on while the scene is inactive.
- **Resume:** every plugin's `resume` runs as the app comes back, and `platform_api->on_app_resume` is called at the start of the first update after resume, before the events that waited, or, where the loop is paused, as the first events are delivered. The time spent suspended is not caught up: updates carry on from where they stopped, and the scene clocks do not count it.
- **Low memory:** `platform_api->on_app_low_memory` is called when the OS warns that memory is low, so the game can free caches. On macOS, the system's memory-pressure warning sends it. On Windows, a `LowMemoryResourceNotification`, asked as each frame begins, sends it once as memory turns low, not again while it stays low. On Android, the activity's `onLowMemory` sends it, and from API 34, which never calls that, `onTrimMemory` at `TRIM_MEMORY_BACKGROUND` and above (see Platform code). On iOS, the app delegate's `applicationDidReceiveMemoryWarning:` sends it.
- **Losing the window's surface** while suspended is handled by the engine; the game sees nothing.
- **Losing the GPU device** loses every GPU resource. Managed resources are reloaded automatically; unmanaged ones are the game's (see Resources).
- **Quitting:** after `platform_api->quit`, the running update finishes and the file writes in flight complete before `cog_run` returns or `platform_api->test_step` returns false, so a save started just before is never cut short. On desktop the loop hides the window once that update has ended, before any wait, so the player sees the game close at once. Every plugin's `shutdown` runs after the writes, in reverse of the order registered: audio's stops the sound, then network's waits for the requests that have a `linger`, and at most 1 second for what WebSockets were sent (see Network). Natively builtin gfx's waits there for the GPU to finish the work it was submitted, the last frames included, before `cog_run` and `cog_test_run` return, so the process exits with the driver's threads idle: lavapipe's crashed at exit while it still ran a frame's shaders. A device lost, or never made, is not waited for, so quitting after a loss still returns. On web, whose frames cannot wait, the browser finishes the writes it was handed on its own once the game has quit, and a test's step waits for them through the browser's frames. Where apps cannot quit themselves, such as on iOS, `platform_api->quit` does nothing, and no close request comes, so the loop runs as long as the app does and `platform_api->test_step` never returns false.
- **The end on Android:** Back is a close request, finished as handled, so the activity never finishes by itself. When `main()` returns, cog finishes the activity alive, or the next one Android makes where none lives, and its `onDestroy` ends the process, since Android keeps a finished activity's process and `main()` runs once in it: the next launch runs `main()` again, in a new process. A finish the game did not ask for, as a task removed from the recent apps, quits the loop at its `onDestroy`, waits for `main()` to return, for at most 4 seconds, and ends the process too. An activity Android destroys to make again ends nothing, nor does one it finishes once it has made the next one, as a launch that clears the task does. The process ends with `_Exit`, its output flushed, since Mali's driver crashes at a normal exit.

## Input

Input is polled from a snapshot taken when each update starts, so values do not change during an update.

- **Down** is the state when the update started.
- **Pressed** and **released** mean it went down, or up, at least once since the previous update. A tap between two updates shows as pressed and released but not down, so it is never lost.
- Mouse movement, wheel and typed text add up over everything since the previous update.
- The snapshot is meant for the update and the high-priority jobs it waits for, not for background jobs.
- When the window loses focus, everything still down counts as released, so nothing stays stuck.
- Beside the snapshot, `platform_api->get_input_events(uint32_t *count)` gives the update's input events in the order they happened: the pointer's presses, releases, moves and cancels, each with its button or finger and its position; the wheel's turns, each with its notches, its `precise` flag, and the position and modifiers of its moment; key presses, repeats and releases and typed text, with the modifiers in force; and the composition as it changes (see Text input). So two clicks within one update are two, a press is placed where it happened, and a commit and the composition after it keep their order. A focus loss releases what is held as cancelled, and a cancelled touch is a cancel. Each event marks whether it is the mouse's and names its finger: the first finger, while it drives the mouse, is listed once as both, so a game that follows the mouse reads the `mouse` events alone and still knows a finger lifted. Turning touch driving the mouse off while a finger holds the left button lists the mouse's cancel, naming no finger, and the finger goes on as one alone. A move that leaves the position where it was, as under the cursor lock, is not listed. The modifiers in force at an event are the Shift, Ctrl, Alt and Super keys cog reads down as it happens, either side's, so a modifier's own press carries it and its release does not; a key held as focus is lost is listed as cancelled. A key's press comes before the text it types on every system. The list is valid until the next update, as the snapshot is. The snapshot's calls stay as they are, for games that poll.

Injected input:

- The calls a test injects input with, `platform_api->test_key_down` and the rest for keys, text, a composition, the mouse, the wheel, touch and gamepads, work under `cog_run` too, on the main thread while the loop runs, in the render callback or a plugin's lifetime, as `platform_api->test_lose_device` does; from an update, a worker or before the loop starts they fail. An agent plays through them. An injected gamepad takes a slot without one, and its buttons, axes and disconnection are an injected one's alone: a real pad's slot fails, since each system's backend knows its pads by their slots and would never read again one taken from it. The window's and the app's, resize, focus, close and the rest, stay a test's alone.
- **There is one input for all.** What is injected and what the player does mix, in the order they come, and the game does not tell them apart. Losing focus releases everything held, the injected too, which also frees a modifier key whose release another window took.
- **While the loop is paused** input is kept for the next update that runs, a step's or the first after the resume.

Keyboard:

- Keys are physical positions, named after the US layout: `COG_KEY_W` is the key above `S` on any layout, so WASD works on AZERTY too. `COG_KEY_INTL_BACKSLASH` is the key ISO keyboards add between left Shift and Z.
- A key the system repeats while it is held is not pressed again: `platform_api->is_key_pressed` is the physical press only, and `platform_api->is_key_repeated` tells a field that repeats Backspace or the arrows. Typed text repeats as the system repeats it.
- `platform_api->key_get_label` gives what the key shows in the current layout, for UI such as "Press Z to jump": what the layout types on a letter, digit or punctuation key with no modifier, upper-cased as on its cap. On AZERTY, `COG_KEY_Q` gives `A`. Keys that type nothing or a space, such as F1, Enter and Space, give their US name on every layout, `F1`, `Enter` and `Space`, from one table every system shares, as every key does where the layout is unknown. A change of layout shows from the next update.
- On X11 a key event's keycode is the key's evdev code plus 8, read through a table of evdev codes Wayland's keys share; a code with no `cog_key` is dropped. XKB's detectable autorepeat is set as the window opens, so a held key comes as one press and then its repeats; where the server refuses it, a release followed by a press of the same key at the same time is the server's repeat, and the release is dropped. The labels come from the server's keymap, taken through xkbcommon-x11 on the connection libX11-xcb gives, both loaded at run time beside xkbcommon: each key's keysym at its first level in the group in force, as text, upper-cased. They are read again after a frame whose events told of a new keyboard, keymap or group. Without those libraries, or the server's XKB, keys show their US labels, and that is logged once.
- On Wayland the keys come from the seat's `wl_keyboard`, each by its evdev code through the same table. The compositor's keymap is compiled by xkbcommon, its modifiers and group kept in xkbcommon's state as each `modifiers` event tells them, and the labels are read from it as on X11, again at each new keymap and each change of group; without xkbcommon, or with a keymap that is not XKB's, keys show their US labels, logged once, and no text is typed. The keyboard's `leave` releases every key still down. Wayland leaves repeating to clients, and the seat is bound below `wl_keyboard` 10, so the compositor sends no repeats: a key the keymap marks as repeating repeats at `repeat_info`'s delay and rate, measured on the loop's clock, staying pressed once and reading repeated, its text typed again at each repeat, until it goes up, another repeating key goes down or the keyboard leaves; a key that does not repeat, such as Shift, leaves the repeat going.
- On the web, keys come from the page's `keydown` and `keyup` events, heard on its window wherever its focus is, by their `KeyboardEvent.code`, the key's place, through a table of the UI Events codes, as SDL's and sokol_app's Emscripten backends map them, with Firefox's older `OSLeft` and `OSRight` beside `MetaLeft` and `MetaRight`; a code with no `cog_key` is ignored, and a `keydown` the browser marks as a repeat is the system's repeat, never a press, even of a key whose press the page never heard. The labels come from the browser's keyboard layout map, `navigator.keyboard`'s, as Chromium has it, read as `cog_run` or a windowed test starts, again as the page gains focus and at its `layoutchange` where the browser fires one: each key's entry, upper-cased unless that spells it in more letters, as `ß`. Where the browser has no map, refuses it, as a frame its permissions policy keeps from it, or gives it empty, as headless Chromium does, keys show their US labels.
- On Android, keys come from the activity's input queue, which cog's thread attaches to its looper and reads at each frame's step 1 and as input waits: each event goes to the IME first, then is read and finished, as handled for what cog reports and unhandled for the rest, so the volume, media and power keys stay the phone's. A key is placed by its scan code, its evdev code, through the table Linux's keys use, else by its key code at its US place, as for a key with no scan code, such as adb's `input keyevent` sends; a key neither names is not reported. Back is finished as handled, so the activity never finishes by itself, and is no key: it is a close request (see Window events and lifecycle). A key event with a repeat count above 0 is the system's repeat. The labels come from the `KeyCharacterMap` of the last full keyboard a key went down on, the virtual keyboard's before any, read through JNI on cog's thread: each place's key code from `InputDevice.getKeyCodeForKeyLocation` from API 33, its US key code below, and what the map types on it with no modifier, a dead key its accent, upper-cased by `Character.toUpperCase`. They are read as cog's thread first reads the queue, again after a configuration change, as a keyboard comes or goes, and as a key goes down on another full keyboard or on one whose map changed. NativeActivity's queue keeps a hardware keyboard's keys from `CogActivity`'s field, so while text input is on, a key going down or repeating types its character in its keyboard's map with the modifiers in force, unless Ctrl or Meta is held: a dead key types nothing until the next character, then the two combined through `getDeadChar`, or each where they do not combine.
- On iOS, keys come from UIKit's presses to the first responder: the window's view while text input is off, which adopts no `UIKeyInput`, so no keyboard shows, and the hidden text field while it is on. Each `UIKey`'s `keyCode` is a HID usage of the keyboard page, which places the key as SDL's scancodes, those same usages, do; Non-US #, ISO keyboards' key left of Return, reads as Backslash, the key US keyboards have there, and a usage cog has no key for is not reported. UIKit repeats no key, so `platform_api->is_key_repeated` stays false on iOS, though the text system types a held key's text again. iOS tells no hardware layout, so a key's label is the `charactersIgnoringModifiers` it gave as it last went down with no modifier held but Caps Lock, upper-cased as macOS's labels are, from the next update; a key not yet pressed so has its US label.

Text input:

- Text input is an api of its own, `cog.text_input`, which platform's plugin implements, so that a store's plugin wraps it to show its own keyboard beside the field: it sees each request and passes it on, and the text still comes through platform (see Steam). ui calls it for its fields.
- Typed text is separate from keys: `text_input_api->get_text_input` gives the UTF-8 text typed since the previous update, and `text_input_api->get_text_composition` the composition as it stands when the update starts. Control keys such as Enter and Backspace are read as keys.
- Text input is off by default, since an active IME would swallow game keys. `text_input_api->set_text_input(kind)` turns it on while a text field is edited, and shows the on-screen keyboard where there is one; `COG_TEXT_INPUT_OFF` turns it off. The kinds, `COG_TEXT_INPUT_TEXT`, `COG_TEXT_INPUT_NUMBER`, `COG_TEXT_INPUT_DECIMAL`, `COG_TEXT_INPUT_EMAIL`, `COG_TEXT_INPUT_URL` and `COG_TEXT_INPUT_PASSWORD`, each have a value on every system that has kinds, choosing the on-screen keyboard and what the IME offers, and read as text where a system has none. A change of kind while text input is on restarts it where the system needs that. The kind it already has asks again for the on-screen keyboard, which comes back where the player closed it, and changes nothing else: the composition stays, and a keyboard still shown stays as it is. Called from any thread, it takes effect at the next frame.
- The composition is the text an IME is composing and has not committed, whole each time: its UTF-8 text and a caret or a selected range in it, in bytes, equal for a caret, and `""` for none. It has no clauses; its struct leaves room for them later. Each change of it joins the ordered events, and the game draws it in place with `gfx_api->text_set_composition` (see Fonts). The systems' offsets, all but `text-input-v3`'s in UTF-16 units or characters, are turned to UTF-8 bytes and clamped, since input methods send offsets out of range and inside surrogate pairs.
- `text_input_api->set_text_input_area(cog_rect area, float caret_x)` places the IME's candidates beside the field: in window pixels, the field's line and the caret's distance in from its left edge, as SDL takes them. Windows uses both; the other systems take the caret alone, the line's height at `caret_x`. It is recorded as the window's setters are, and sent on at the next frame only where it changed. No candidate list is exposed: each system places its own.
- Keys the IME takes are withheld, from `platform_api->is_key_pressed` and from the ordered events alike, as winit withholds them, so every reader of keys is right without a rule of its own: the Enter that commits a composition submits nothing, and the Backspace that shortens one deletes nothing. Windows, macOS and the web know as the key is handled; IBus holds each key until it answers. On Android and iOS, the edits a keyboard sends as Backspaces stay Backspaces, read while composing too, since they edit committed text.
- Turning text input off commits a composition rather than dropping it, so a Korean player leaving a field keeps the last syllable: its text comes as typed text, in that update or a later one.
- The text around the caret is not answered: no system is told the text before or after it, which costs reconversion, some of a conversion's accuracy and the phones' autocorrection, which cog turns off anyway, and a deletion around the caret that an input method asks for is ignored. The one exception is macOS's replacement range, from the accent picker a held key opens, which is applied as one Backspace before the new text, as SDL applies it.
- No composition comes from IBus with its `embed-preedit-text` setting off, nor on X11 with neither IBus nor Fcitx 5, where Compose types: there the system draws its own composition, `text_input_api->get_text_composition` stays `""`, and committed text still arrives. cog adds no XIM.
- The text comes from IMM32 on Windows, an `NSTextInputClient` on macOS, IBus over D-Bus then `text-input-v3` then the locale's Compose on Linux, `CogActivity`'s field on Android, with a hardware keyboard's keys typed from their `KeyCharacterMap`, a hidden `UITextField` on iOS, and a hidden input element on web.
- On Windows, the window has the thread's default IME context while text input is on, and none while it is off, so no IME takes a game's keys. Text typed with no IME, a dead key's and AltGr's included, comes through `WM_CHAR`. The window procedure handles `WM_IME_STARTCOMPOSITION`, `WM_IME_COMPOSITION` and `WM_IME_ENDCOMPOSITION` itself and clears `ISC_SHOWUICOMPOSITIONWINDOW` from `WM_IME_SETCONTEXT`'s `lParam`, keeping `WM_IME_STARTCOMPOSITION` from `DefWindowProcW` as SDL does, so IMM32 draws no composition window. `ImmGetCompositionStringW` reads each `WM_IME_COMPOSITION`'s result, `GCS_RESULTSTR`, first, typed and never passed on to come back as `WM_CHAR`, then its composition, `GCS_COMPSTR`, whose range is the clause being converted, the characters `GCS_COMPATTR` marks as a target, else its caret `GCS_CURSORPOS`, as SDL and winit read them; a message carrying both, as Google Japanese Input and ATOK send, and the Hangul IME's composition after `WM_IME_ENDCOMPOSITION`, are read so too. A key going down that the IME takes comes as `VK_PROCESSKEY`, and is withheld. The candidate area goes to `ImmSetCandidateWindow` with `CFS_EXCLUDE`, the caret its point and the line the area not to cover, in client pixels, which are window pixels. Turning text input off commits the composition with `ImmNotifyIME`'s `CPS_COMPLETE`. `IMR_RECONVERTSTRING` and `IMR_DOCUMENTFEED`, which ask for the text around the caret, are refused through `DefWindowProcW`. The kind sets the window's input scope, which the touch keyboard and the IME follow, through `SetInputScope` from `msctf.dll`, loaded at run time; where it is missing the scope stays the default.
- On macOS, the content view is an `NSTextInputClient`, the window's first responder while text input is on; off, the window is its own, so no key reaches the text input system. While on, each key going down without ⌘ goes to the view through `interpretKeyEvents:` and waits, as SDL's pending key: `insertText:` reads it before the text it types, a key that typed nothing is read once `interpretKeyEvents:` returns, and one that marks or unmarks text, or comes while text is marked, is withheld, so one the input method took to compose is, and the Enter that commits a composition. `setMarkedText:selectedRange:replacementRange:` gives the composition, its selection counted from its start, and `insertText:replacementRange:` commits; `doCommandBySelector:`, the text system's Return, Backspace and the rest, types nothing, since those are read as keys. `validAttributesForMarkedText` returns none, so no clauses come. `firstRectForCharacterRange:actualRange:` answers the caret's rectangle, from window pixels to the screen's points, whatever range it is asked for, and `invalidateCharacterCoordinates` tells the system as the area moves while a composition is marked, since one starting asks anew. `attributedSubstringForProposedRange:` returns nil, so a replacement range names text cog never gave, and is applied as one Backspace. Turning text input off commits the marked text the client holds. macOS has no on-screen keyboard and no kinds.
- Linux's first choice, IBus, which Fcitx 5 serves too, is reached over D-Bus through `libdbus-1.so.3` loaded at run time, as SDL loads it. Each time text input turns on, IBus is looked up again as its clients find it: its portal, `org.freedesktop.portal.IBus`, on the session bus, then `IBUS_ADDRESS`, then the address file IBus writes under `$XDG_CONFIG_HOME/ibus/bus/`, named after the machine's D-Bus id and `WAYLAND_DISPLAY`, else `DISPLAY`. An input context is made on the first that answers, with the focus and preedit capabilities, `IBUS_CAP_FOCUS` and `IBUS_CAP_PREEDIT_TEXT`, and it follows the window's focus. `UpdatePreeditText` gives the composition, its range the first `IBUS_ATTR_TYPE_BACKGROUND` attribute's of its attribute list, as SDL reads it, else its caret `cursor_pos`, both in characters, and `HidePreeditText`, or a preedit not visible, ends it; IBus sends it only while its `embed-preedit-text` setting is on, as it is by default, and draws its own otherwise. The kind goes to the `ContentType` property. The candidate area's caret, a pixel wide and the area's height, goes to `SetCursorLocation`, in the root window's pixels, on X11, sent again as the window moves, and to `SetCursorLocationRelative`, in the window's, on Wayland, as IBus's GTK client chooses; each as the input context is made and as it changes. While text input is on, each key going down and up goes to its `ProcessKeyEvent` with its keysym, its evdev code and its core modifiers, and is held, with what the keys type, in typing order, until IBus answers: a key it passes over is read as a key and types its own character, a key going down it takes is withheld, a key going up is read whatever it answers, so no key stays down, `CommitText` commits its text, and `ForwardKeyEvent` reports the key it names, typing its keysym's character as it goes down. The main thread never waits on the bus: the connection authenticates, and every call is answered, as later frames read it. A key unanswered for 0.2 s of the loop's time lets every held key through, and IBus counts as gone until text input next turns on, Compose typing meanwhile; a lookup finding nothing, an error answered to a key and a lost connection do the same at once. Turning text input off has IBus commit or clear the preedit by the mode its engine gave it, as at a focus out: where the window has the focus, it is sent `FocusOut`, keys typed until it answers are held behind it, and what IBus commits is read before the held keys go through, the composition ends and the connection closes, an answer awaited for 0.2 s being given up on. With no session bus, or nothing answering for IBus, Compose types, and nothing is logged.
- Linux's last resort, the locale's Compose, is xkbcommon's: while text input is on, each key going down, and each of a held key's repeats, feeds its keysym, with the modifiers and group in force, to a Compose state built from the locale's table as the first key is typed. The locale comes from `LC_ALL`, `LC_CTYPE`, then `LANG`, and the user's `~/.XCompose` counts as xkbcommon reads it. A finished sequence commits its result, a key outside any sequence its own character, and a cancelled one nothing; turning text input off, or a focus loss, drops a sequence in progress. Where the locale has no Compose table, keys type their own characters, and that is logged once. On X11 the modifiers and group come from XKB's state events, applied to the keymap the labels are read from, so without xkbcommon-x11 or the server's XKB no text is typed.
- Linux's second choice, on Wayland where IBus counts as gone, is `text-input-v3`, bound at version 1: the seat's text input is enabled while text input is on, the keyboard is in the window and the text input has entered it, and disabled otherwise. Each `done` applies what came before it, in the protocol's order: what its input method commits is typed, then `preedit_string` gives the composition, its begin and end already UTF-8 bytes, a caret where they are equal and none where both are -1, and a `done` with no preedit ends it. Nothing is deleted around the cursor, since cog tells the input method no text around it. The kind goes to `set_content_type`, and the candidate area's caret to `set_cursor_rectangle`, in surface-local units, the window's pixels over its scale, each followed by a `commit`, as they change and again after each `enable`, which resets them. The compositor gives the keys its input method takes to it and tells cog nothing of them; keys it passes over still come through `wl_keyboard`, and Compose types them. Turning text input off types out the preedit cog holds before it disables the text input, as any disable does, and as the text input's leave does, ending the composition. While IBus is still looked up, or answers, `text-input-v3` stays disabled.
- On Android, text input on empties, enables and focuses `CogActivity`'s hidden 1×1 field, with the kind's `InputType`, and shows the on-screen keyboard over it; asked again with the kind it has, it shows the keyboard again, which the player may have closed; a change of kind while on calls `restartInput`, since the input connection reads its type as it is made. Off commits a composition with `finishComposingText`, hides the keyboard and disables the field, so a hardware key cannot bring the keyboard back. An activity Android makes again follows text input as it stands, showing the keyboard again once its window has focus. The field's watcher diffs its committed text, its text without the IME's composing span, against what C was last told, at each change of its text and at the end of each batch of the IME's edits, since committing a composition as it stands changes no text, and a native hands C the code points deleted and the UTF-8 inserted: each deletion is a Backspace pressed and released, and the insertion typed text, at the next update. The same native tells the composing span's text as the composition, and the field's selection inside it as its caret or range. So a keyboard marking committed text as composing again, to correct a word, deletes it as Backspaces and shows it as the composition. The keyboard's action key reads as Enter, and its Del in the empty field, which edits nothing, still as one Backspace, whether it comes as the key or as the delete before the cursor AOSP's keyboard sends there. The candidates sit in the keyboard; for an IME that asks by `requestCursorUpdates`, as a hardware keyboard's floating one does, the field's input connection sends the candidate area's caret as its `CursorAnchorInfo`, so the field never moves and the system scrolls the window to nothing, leaving the game to keep its field clear of the keyboard. A hardware keyboard's keys never reach the field, since NativeActivity's input queue takes them, so what they type comes through the key path. Without `CogActivity`, nothing shows.
- On iOS, text input on makes a hidden `UITextField` inside the window's view the first responder, as SDL keeps one and in the shape of `CogActivity`'s field, since Apple offers only a few keyboards and languages to a view that adopts `UIKeyInput` alone: the on-screen keyboard shows where no hardware keyboard is attached, and asked on again, it shows a keyboard the user hid. Each kind, on turning on included, empties it and sets its `keyboardType` and `secureTextEntry`, its autocorrection, spell checking and autocapitalization off; a change of kind while on has the field resign and become the first responder again, as UIKit reads the traits then. Off makes the window's view the first responder again, hiding the keyboard, and the marked text the field holds is committed, not dropped. Where the view moves to a new view controller, as a lock does on iOS 15, which takes the first responder from it, the field text input asks for is made the first responder again. At each change of its text while it has no marked text, the field is diffed against what C was last told, as Android's is: each deletion is a Backspace pressed and released, and the insertion typed text, but a newline reads as Enter, at the next update; a Backspace with nothing in the field to delete still reads as one Backspace. Its marked text and selected range, read at the same change, are the composition; on a phone the candidates sit in the keyboard. A hardware key's presses come to the field, which reads them, then hands them on up the responder chain to UIKit's text system, which types into it after the key is read: so a newline while Return or the keypad's Enter is down, or a deletion while Backspace is, is that key's, already read, and reads as nothing more, its repeats included.
- On the web, text input on focuses a hidden input element of `cog.js`'s, made at its first use, transparent, out of the tab order and at 16 px so phones do not zoom in on it, which brings up the on-screen keyboard on phones. The kind sets its `inputmode` and `type`, a password's type `password` and the rest's `text`, whose selection can be read, and a change of kind while on focuses it again, so a phone's keyboard follows. It stands over the canvas at the candidate area's caret, so the candidates follow it where the browser places them by it. Each `input` event outside a composition types the text it inserts. Inside one, each `input` gives the composition: the element's text, and its `selectionStart` and `selectionEnd` as the caret or range, which `compositionupdate` does not have yet. A composition's text is typed as its `compositionend` commits it, and the input is emptied after each, so an IME composes against no text of its own and its offsets count from 0. A `keydown` whose `isComposing` is true is withheld; other keys typed there are still read as keys, Enter and Backspace among them. Off blurs it, which commits an open composition at its `compositionend`, typed as any commit is, and gives focus back to the canvas, made focusable for it where the page did not.

Mouse:

- Position in window pixels, origin at the top left. Delta and wheel are totals since the previous update.
- The wheel is in notches, +Y away from the user and +X to the right, whatever natural scrolling says. A precise device, such as a trackpad, gives fractions of a notch.
- Each turn of the wheel in the ordered events is `precise` where it comes from such a device, so a scroll area glides by notches and applies precise points at once. Each system sets the flag where it knows: macOS by its precise scrolling deltas, Wayland by the axis source, the web by a delta in pixels; elsewhere a fraction of a notch counts as precise.
- Cursor visibility, lock and shape are window settings; see Window.
- On macOS, the event pump reads AppKit's mouse events before AppKit handles them. A move inside the content, and any drag, gives the position: the content view's points, flipped and times the backing scale. Each event's `deltaX` and `deltaY` add up into the delta, which goes on while the lock holds the cursor still and the position stays. A button counts going down inside the content, never on the title bar, and going up anywhere; `buttonNumber` 0 to 4 are left, right, middle, back and forward. A scroll inside the content gives `scrollingDeltaY` and `scrollingDeltaX` in notches, a line each, or ten of a precise device's points each, as SDL counts them, turned back to the device's own direction where `isDirectionInvertedFromDevice` says natural scrolling inverted them.
- On Windows, the window procedure reads the mouse's messages. `WM_MOUSEMOVE` gives the position in client-area pixels, and its change from the last position adds up into the delta; the first move after the window opens or the lock goes places the mouse with none. While the lock holds the cursor, the position stays and the delta comes from raw input's `WM_INPUT`, registered for the window only while the lock is held: the device's own counts, unaccelerated and not stopped by the screen's edge, or for a device that places the pointer, as a remote desktop's does, its change of position in pixels. The left, right and middle buttons' messages and the X buttons', `XBUTTON1` as back and `XBUTTON2` as forward, give the five buttons; a button going down captures the mouse with `SetCapture`, so its release outside the window still arrives, and the capture is let go once none is down. `WM_MOUSEWHEEL` and `WM_MOUSEHWHEEL` give their deltas over `WHEEL_DELTA`, 120, so a precise touchpad's fractions add up: a positive vertical delta is away from the user and a positive horizontal one to the right.
- On X11, the mouse is XInput 2's, through `libXi.so.6` loaded at run time: its motion and buttons are selected on the window, which stops the core events of the same kinds. Motion gives the position in window pixels, and its change from the last position adds up into the delta; the first move after the window opens or the lock goes places the mouse with none. While the lock holds the cursor, the position stays and the delta is XI2's raw motion, selected on the root only then: the device's own counts, unaccelerated and not stopped at the window's edge; the server sends the client holding the lock's grab each raw event twice, so one with the time, device and counts of the one before is dropped, as SDL drops it. Buttons 1, 2 and 3 are left, middle and right, and 8 and 9 back and forward. Buttons 4 and 5 are a notch each on Y, 4 away from the user, and 6 and 7 a notch each on X, 7 to the right; a device with scroll valuators, as a touchpad, scrolls by a valuator's change over its increment, counted from its first value and from its first after the pointer enters the window, and the buttons the server emulates from them, marked `XIPointerEmulated`, are dropped, so no notch counts twice, as is the valuators' motion it emulates from a wheel's buttons. Without libXi or the server's XI2, the window reads no mouse, and that is logged.
- On Wayland, the mouse is the seat's `wl_pointer`, its events counting from its enter into the window's surface to its leave, not over a libdecor frame's decorations. Its surface-local positions times the window's scale give the position in pixels, and their change adds up into the delta; the enter, and the first motion after the lock goes, place the mouse with none. While the lock holds the cursor, pointer motion is dropped and the delta is relative-pointer's unaccelerated motion: the device's own counts, not stopped at the window's edge. `BTN_LEFT`, `BTN_RIGHT`, `BTN_MIDDLE`, `BTN_SIDE` and `BTN_EXTRA` are left, right, middle, back and forward, and a leave releases the buttons still down, whose releases the compositor sends to no one. The wheel's axes add up until the `frame` that closes them, each giving its `axis_value120` over 120, else its `axis_discrete` steps, else its continuous value over 10, as SDL counts them: the vertical axis is positive toward the user, so it is turned for cog's +Y, and the horizontal one is already +X to the right; an axis whose relative direction is inverted, as natural scrolling inverts it, is turned back to the device's own direction.
- On the web, the mouse comes from the canvas's pointer events, heard from the window's opening on: a pointer whose `pointerType` is `touch` is a finger, and any other, a pen's included, is the mouse. The position is the event's offset from the canvas's content box, in CSS pixels, times the device pixel ratio, and the events' `movementX` and `movementY` times the ratio add up into the delta, which goes on while the pointer lock holds the pointer on the canvas and the position stays. `PointerEvent.button` 0 to 4 are left, middle, right, back and forward: `pointerdown` brings the first going down and `pointerup` the last going up, and a button between them comes as a `pointermove` whose `buttons` say whether it went down or up. A press captures the pointer to the canvas, so its release still arrives outside it. The canvas stops its `contextmenu` event, so the right button and a long touch open no menu, and the default of the mouse events of every button but the left, so the middle button starts no autoscroll and back and forward do not leave the page. Its `wheel` events, their default stopped so the page does not scroll, give their deltas in notches by their delta mode, as SDL's Emscripten backend counts them: 100 pixels, 3 lines or an 80th of a page each; a positive `deltaY` is toward the user, so it is turned for cog's +Y, and a positive `deltaX` is already +X to the right.

Touch:

- `platform_api->get_touches` lists every finger that is down, plus fingers lifted since the previous update, once more with released set. Pressed marks a finger that went down since the previous update, so a tap between two updates is listed once with both set.
- cog gives each finger its own id, the same while it is down and never reused, whatever id the system gave it, so a finger lifted and another put down with the system's same id are two touches.
- By default the first finger, one that goes down while no other is down, also drives the mouse, moving it and holding the left button until it lifts, so mouse-only games work on touch screens. Fingers that go down beside it leave the mouse alone. `platform_api->set_touch_drives_mouse(false)` turns this off, letting go of the left button if a finger holds it.
- A focus loss lifts every finger, as it releases keys.
- On iOS, the view hosting the `CAMetalLayer` takes several fingers at once: each `UITouch` its `touchesBegan`, `touchesMoved`, `touchesEnded` and `touchesCancelled` hear is a finger by its object, from its beginning until it ends or is cancelled, as when a system gesture takes it, at its location in the view's points times the view's scale.
- On Android, each pointer of the input queue's motion events is a finger by its pointer id, which Android gives again once a pointer is up, from its down until its up, at its position, already in window pixels. A cancel lifts every finger, as does the queue going away, and a gesture's first down lifts any whose up never came, each listed as a cancel. Hovers, scrolls and the batched history are dropped, and motions of other than pointers are left to the gamepads.
- On the web, each touch pointer on the canvas is a finger by its `pointerId`, from `pointerdown` until `pointerup` or `pointercancel` lifts it, at a position counted as the mouse's. The browser's own mouse events for a touch are read for nothing, and the canvas's `touch-action` is `none`, so it takes no panning or zooming.

Gamepads:

- Four slots. A newly connected gamepad takes the lowest free slot, and its disconnection frees it. A slot of 4 or more reads false, 0 or `""` and sets the last error.
- One standard layout. Face buttons are named by position (south, east, west, north), since their labels differ between brands. `platform_api->gamepad_get_family` tells whose labels to show.
- Sticks go from -1 to 1, positive Y down; triggers from 0 to 1. Values are raw; the game applies its own dead zone.
- `platform_api->gamepad_rumble` drives the two motors, low and high frequency, for a duration. From any thread, it is queued to the main thread and handed to the pad in the slot at the next frame. Strengths are clamped to 0 to 1 and a negative duration reads as 0; a pad without motors, or a slot without a pad, ignores it.
- Connecting and disconnecting are events, delivered to `platform_api->on_gamepad_connect` at the next update, in order, with the slot and whether it connected. `platform_api->is_gamepad_connected` is the state, read from the snapshot like the buttons and axes. A disconnected pad's buttons count as released, and its axes and name read 0 and `""`.
- Each system's backend hands its pads to shared code in `src/platform/builtin/base/input.c` on the main thread: a connection with the device's name and its rumble, a disconnection, and button and axis changes. platform's test gamepad calls act as a backend would (see Testing).
- Each system reads gamepads through its own API. On Windows that is XInput, plus DirectInput for pads XInput does not take; on Linux, evdev, with plugging noticed through inotify. DirectInput's and evdev's pads are mapped to the standard layout through SDL_GameControllerDB, embedded and updated with cog's releases, and their code follows GLFW's. XInput's report is the standard layout itself, so its pads map directly, read on the main thread each frame from `xinput1_4.dll`, loaded at run time: the sticks from -32768..32767 to -1..1 with Y turned over, the triggers from 0..255 to 0..1, and the Guide button from `XInputGetStateEx`, ordinal 100, as SDL reads it. Polling an empty XInput index is slow, so the empty ones are polled only as the engine starts and after `WM_DEVICECHANGE`, heard on a hidden top-level window of the gamepad code's own, so pads work with no game window; a message-only window hears no broadcasts. A pad is named from its XInput subtype, as GLFW names it. Its rumble is `XInputSetState`, the left motor the low-frequency one and the right the high; XInput has no duration, so both are set back to 0 once it has passed in the engine's time, and as the pad is disconnected. DirectInput's pads come from DirectInput 8 in `dinput8.dll`, loaded at run time: the game controllers attached are enumerated as the engine starts and after each `WM_DEVICECHANGE` on the same hidden window, which is also their cooperative level's window, non-exclusive and in the background. A device XInput takes is skipped, as GLFW skips it: a raw input device with the same vendor and product has `IG_` in its name. A device's GUID is built from the vendor and product in DirectInput's product GUID and from its product name, which also names the pad, and a device no line maps is not opened. Its axes, each set to the range -32768..32767, are numbered by their place in `DIJOYSTATE`, then its sliders, buttons and POV hats in the order it gives them, as GLFW and SDL number them, and each POV angle reads as the eighth of a turn it falls in, as in GLFW. Each frame reads every pad with `Poll` and `GetDeviceState`; after `DIERR_INPUTLOST` it is acquired again and read once more, and a device still failing disconnects alone, as one detached does. DirectInput drives no plain motors, so its pads have no rumble. On Linux they are the `/dev/input/event*` nodes with keys and absolute axes, found without udev, opened without blocking, read-write where allowed so that they can rumble, and read each frame on the main thread; plugging is heard through inotify on `/dev/input`, a node that cannot be opened when it appears, as before udev grants access to it, is tried again at its next attribute change, and a read failing with `ENODEV` disconnects that pad alone. Their buttons are numbered as SDL numbers them by key code and their absolute axes in code order, with `ABS_HAT0X` to `ABS_HAT3Y` as hats, each axis scaled from its range to -1 to 1, and rumble is an `FF_RUMBLE` effect, strong for the low-frequency motor and weak for the high, the duration its length. macOS and iOS use the GameController framework, which maps Xbox, PlayStation, Switch Pro and MFi pads itself, in shared code under `apple/`: it takes the controllers with an extended gamepad profile, named by their `vendorName`, maps A, B, X and Y to south, east, west and north and Options, Menu and Home to back, start and guide, and records each element's change as its handler hears it, with the value it changed to, so a press shorter than a frame is not lost. The handlers run on the main queue, which the main thread's run loop serves as it reads the window's events, so on macOS pads are read once the window is open. On iOS UIKit's run loop serves it from `cog_run`'s start, windowless or not, and the pads are followed for the app's life. iOS tells of no pad that comes or goes while the app is in the background, so as its scene comes back, at `UISceneWillEnterForegroundNotification`, the pads the framework no longer lists are disconnected and those it lists connected, each with its event at the first update after the resume. Rumble plays on the controller's haptics, the left handle's for the low-frequency motor and the right's for the high, as SDL does. Android uses NativeActivity's input events, from the queue the touches and keys are read from, mapped by Android's key layouts: an input device whose sources include the gamepad's or the joystick's is a pad. The NDK tells no device changes, and a listener is an interface JNI cannot implement, so the main thread lists the input devices through JNI at each frame's step 1, `InputDevice.getDeviceIds()`, which Android answers from a list it keeps current in the process, describing only a device it has not listed before; a pad is named by its `InputDevice`'s name. Its buttons are key events: `BUTTON_A`, `BUTTON_B`, `BUTTON_X` and `BUTTON_Y` are south, east, west and north, then `BUTTON_L1` and `BUTTON_R1` the shoulders, `BUTTON_THUMBL` and `BUTTON_THUMBR` the stick clicks, `BUTTON_SELECT`, `BUTTON_START` and `BUTTON_MODE` back, start and guide, and the `DPAD_` keys the d-pad, with a pad's `BACK`, `MENU` and `DPAD_CENTER` read as back, start and south, as SDL reads them; another gamepad button, such as `BUTTON_L2` beside its trigger's axis, is dropped, and a pad's other keys are keys. Its joystick motions give the sticks, `AXIS_X` and `AXIS_Y`, then `AXIS_Z` and `AXIS_RZ`, from -1 to 1 and +Y down as Android gives them, each trigger the greater of `AXIS_LTRIGGER` and `AXIS_BRAKE`, or `AXIS_RTRIGGER` and `AXIS_GAS`, from 0 to 1, and its hat, `AXIS_HAT_X` and `AXIS_HAT_Y`, presses and releases the d-pad. A pad's events are finished as handled, so B never becomes Back. Its rumble plays a one-shot `VibrationEffect` for the duration on its vibrators, through JNI on the main thread: from API 31 the first two of its `VibratorManager`'s, low-frequency on the first and high on the second, as SDL drives them, and on a single vibrator, as every pad has before API 31, the stronger strength; a strength rounding to no amplitude, or no duration, cancels what plays, and a pad without a vibrator has no motors. It needs the manifest's `VIBRATE` permission, as `platform_api->vibrate` does: without it, Android's refusal is logged once. `cog_run` reads the pads; `cog_test_run` reads none. On web it is the Gamepad API with the browser's `standard` mapping; a pad the browser does not map is read in its raw order: its button i as `cog_gamepad_button` i, its axis i as `cog_gamepad_axis` i. The page's `gamepadconnected` and `gamepaddisconnected` events connect and disconnect pads at the next frame, beside those the page shows already as the engine starts, and each frame reads the connected pads from `navigator.getGamepads()` on the main thread; browsers show a pad only once it has been used on the page. A standard pad's buttons 0 to 3 are south, east, west and north, then the shoulders, back, start, the stick clicks, the d-pad and the guide; its axes 0 to 3 are the sticks, +Y down as in cog, and the values of its buttons 6 and 7 the triggers. A pad is named by its `id`, and its rumble is a `dual-rumble` effect on its `vibrationActuator`, strong for the low-frequency motor and weak for the high, the duration its length; a pad without one has no motors.
- A pad's family is whose button art its player most likely expects: Xbox's, PlayStation's, Switch's, or Steam's, the Steam Deck's own controls and the Steam Controllers; unknown where cog cannot tell, and for a slot without a pad. It is a best guess for art alone, and the fallback art is the game's. Shared code in `src/platform/builtin/gamepad_family.c` places a pad by its USB vendor, Microsoft's, Sony's, Nintendo's or Valve's, else by words in its name, such as "DualSense". So another maker's pad, such as Hori's for PlayStation, may read as unknown. On Windows the vendor comes from XInput's undocumented `XInputGetCapabilitiesEx`, ordinal 108, as SDL calls it, or from DirectInput's product GUID, and a pad read through XInput that nothing else places is Xbox's; on Linux from evdev; on Android from `InputDevice`'s `getVendorId`. macOS and iOS tell none, so the controller's `productCategory`, such as "Switch Pro Controller", is read as a name before its `vendorName`. On the web the vendor is read from the pad's `id` where the browser writes it there, Chrome's `Vendor: 054c Product: 09cc`, Firefox's `054c-09cc-` and Safari's `54c-9cc-`, else the `id` is read as a name.
- Steam Input shows a game a virtual pad of its own, `28de:11ff`, in place of the player's. On Windows and Linux its family is the real pad's, from the file that the `SteamVirtualGamepadInfo` variable names, as SDL reads it, by Steam's slot, which `XInputGetCapabilitiesEx` gives on Windows and the pad's name ends in on Linux. Valve does not document the file. Where it is missing or names no pad in that slot, the family is Steam's with the variable `SteamDeck` at 1, else Xbox's, and that variable counts nowhere else, so a real Xbox pad on a Steam Deck is Xbox's. Steam can put another pad behind a virtual one that stays connected, so the file is read again every 3 seconds of the engine's time while such a pad is connected, and a new family is read from the next update, with no event.
- SDL_GameControllerDB is in the Windows and Linux libraries alone, its lines read as SDL reads them. A device's line is found by the GUID SDL builds from its bus, vendor, product, version and name, among the lines for `platform:Windows` or `platform:Linux`: the line whose `crc:` field is the name's CRC, else the first without one, and failing both the same ignoring the version; the `xinput` line maps an XInput device no other line does. A line whose `hint:` is on SDL's button labels is read with them off, so of two lines differing in it the positional one is taken, and `a`, `b`, `x` and `y` are south, east, west and north. `misc1`, the paddles and the touchpad are dropped; comments, other platforms' lines and malformed ones are skipped. The inputs a backend gives, numbered as SDL numbers them on that system, are applied as GLFW's `glfwGetGamepadState` applies them, `bN`, `aN` and `hN.M`, with `+`, `-` and `~`, and `+` and `-` outputs, sticks keeping the system's direction, +Y down, and triggers read from 0 to 1. Where GLFW reads a `-` half into an axis from its far end and ignores `~` into a button, they read as SDL reads them: from rest, and reversed. A device no line maps gets no slot.

## Platform info and device

- `platform_api->get_platform_info` returns one struct describing the platform: OS name and version, device vendor and model, CPU name and cores, GPU vendor and name, and total and available RAM. Anything the platform does not tell is empty or 0; web in particular tells little. GPU fields are filled once the window, and with it the GPU device, exists, or the offscreen target's device in a test; they come from gfx's adapter. Available RAM is as of the call.
- The system's answers are read once, at the first call, and kept, so the strings any call gives stay valid and unchanged, whatever thread calls next.
- **The language** is an api of its own, `cog.locale`, which platform's plugin implements with the system's and a store's plugin takes the place of with the one the player picked in the store. `locale_api->get_language` gives a tag such as `"pt-BR"` for the user's first preferred language: the system's name for it with any encoding dropped and `_` made `-`, and `""` for none, as for `C` or `POSIX`. It works from any thread and in `main()` before `cog_run`; the string is read once and stays valid and unchanged until the process ends.
- **Links** are an api of their own too, `cog.browser`, which platform's plugin implements with the system's browser and a store's plugin takes the place of with its overlay's. `browser_api->open_url(url, flags)` takes flags 0, or `COG_BROWSER_EXTERNAL` to have the system's browser where a store's would open; platform's opens the system's either way.
- Neither is also in platform's api: a game calling an old one would pass the store by, unnoticed.
- Platform's `browser_api->open_url` opens a URL in the system browser; on web, in a new tab, at once where a click or key press came within half a second before, as in the update that hears of it, else at the next one, since browsers allow it only then. From any thread, it is queued to the main thread and opened at the next frame. A NULL or empty URL, or one without a scheme of two or more characters such as `https:`, does nothing and sets the last error, since Windows would run a bare path as a program and a single letter is a drive. So does a flag that is none of `COG_BROWSER_*`.
- Keep-awake is on by default, so the screen does not dim or sleep while the game runs, even when it is played only with a gamepad. `platform_api->set_keep_awake(false)` returns to the OS's normal behaviour, from the next frame, and `true` takes it again. It is taken as the engine starts and goes when it stops.
- `platform_api->vibrate(strength, seconds)` drives phone haptics. Where strength cannot be controlled, only the duration is used; where there is no vibration, it does nothing. Patterns are made by calling it in sequence. A strength outside 0 to 1 or negative seconds sets the last error.
- **macOS:** the OS version, model, CPU name, logical cores and total RAM come from sysctl (`kern.osproductversion`, `hw.model`, `machdep.cpu.brand_string`, `hw.logicalcpu`, `hw.memsize`), available RAM is the free and inactive pages, and the language the first of CoreFoundation's preferred languages. The GPU vendor is Apple's, since wgpu-native's Metal adapter names none and cog's Macs are arm64. `NSWorkspace` opens URLs. Keep-awake is IOKit's `PreventUserIdleDisplaySleep` assertion, as SDL holds it. A Mac does not vibrate.
- **iOS:** the vendor, the CPU's name, the logical cores, the total RAM, the language and the GPU's vendor are read as on macOS, the CPU's name empty where iOS gives none. The version is `NSProcessInfo`'s, such as `27.2`, since in the Simulator sysctl gives the Mac's, and the model is the identifier `hw.machine` gives, such as `iPhone18,3`, or in the Simulator the one its environment names, `SIMULATOR_MODEL_IDENTIFIER`; the Simulator's CPU, cores and RAM are the Mac's. Available RAM is what the app may still use before iOS ends it, `os_proc_available_memory`, which is 0 in the Simulator, since it sets no limit. `UIApplication`'s `openURL:options:completionHandler:` opens URLs on the main thread, and a URL no app opens is logged. Keep-awake is the application's idle timer disabled. `platform_api->vibrate` plays one continuous Core Haptics event at the strength's intensity for the duration, on an engine made at the first vibration, playing haptics alone so that it leaves the audio session to audio, its hardware stopped while idle, and started before each vibration, which starts it again after the system stops or resets it, as it does when the app is suspended; without haptics, as in the Simulator, it does nothing. A plain executable, as `xcrun simctl spawn` runs, has no `UIApplication`: a URL is logged and opens nothing, and keep-awake does nothing.
- **Windows:** the OS version is `RtlGetVersion`'s major, minor and build, such as `10.0.26100`, since `GetVersionExW` lies to programs without a manifest. The device's vendor and model are the registry's BIOS values, `SystemManufacturer` and `SystemProductName`, and the CPU's name its `ProcessorNameString`, on x86_64 and arm64 alike, with the spaces at either end dropped. The cores are the logical ones across processor groups, `GetActiveProcessorCount(ALL_PROCESSOR_GROUPS)`, total and available RAM come from `GlobalMemoryStatusEx`, and the language is the first of the user's preferred UI languages. `ShellExecuteW` opens URLs on the main thread, with COM initialised there around it, as Microsoft asks. Keep-awake is the main thread's execution state, `SetThreadExecutionState(ES_CONTINUOUS | ES_DISPLAY_REQUIRED)` from the first frame, window or not, and `ES_CONTINUOUS` alone once let go. A PC does not vibrate.
- **Linux:** on X11 and Wayland alike, the OS version is `uname`'s release, since distributions share no version. The device's vendor and model come from DMI, `sys_vendor` and `product_name`, or the device tree's model where DMI names none, as on arm64; the CPU's name is `/proc/cpuinfo`'s model name, empty where arm64 gives none; the cores are those online; total and available RAM are `/proc/meminfo`'s `MemTotal` and `MemAvailable`; and the language is the first of `LC_ALL`, `LC_MESSAGES` and `LANG` that is set. `xdg-open` opens URLs, started by a child that exits at once, so the game waits for nothing and is left no zombie, as SDL starts it. Keep-awake is the session's `org.freedesktop.ScreenSaver` inhibited over D-Bus wherever the session answers, through `libdbus-1.so.3` loaded at run time, over a connection of its own: taking it waits for the bus's answer to `Hello` alone, and letting it go reads the cookie `Inhibit` answered, hands it back with `UnInhibit` and closes the connection, which ends an inhibition not answered yet; beside it, while the window is open, X11's screensaver reset every 30 seconds, as SDL resets it, and an idle inhibitor (`idle-inhibit-unstable-v1`) on the Wayland window's surface where the compositor offers it. Only D-Bus keeps a game awake over XWayland under GNOME. With no session bus, or no screensaver on it, keep-awake does nothing more, logging nothing. Linux does not vibrate.
- **Android:** the OS version is `ro.build.version.release`, and the device's vendor and model `ro.product.manufacturer` and `ro.product.model`. The CPU's name is `/proc/cpuinfo`'s model name, which x86_64's kernels give, or else the SoC's maker and model, `ro.soc.manufacturer` and `ro.soc.model`, which the system names from API 31, as on arm64. The cores are all the system has, `_SC_NPROCESSORS_CONF`, since phones take cores offline and back as their load changes. Total and available RAM are `/proc/meminfo`'s, read as on Linux, and the language is `persist.sys.locale`, the first of the user's languages, or the build's `ro.product.locale` where the user never chose one. System properties and `/proc` serve all of it, so a plain executable run through `adb shell` gets it too. `browser_api->open_url` starts an `ACTION_VIEW` intent from the activity alive, through JNI on the main thread, which stays attached to the Java VM; no app taking the URL is logged, and with no `CogActivity` alive, as in a plain executable or where the manifest names the framework's NativeActivity, that is logged and nothing opens. Keep-awake is the activity's window flag `AWINDOW_FLAG_KEEP_SCREEN_ON`, set and cleared through `ANativeActivity_setWindowFlags`, which needs no JNI, and set again on each activity Android makes. `platform_api->vibrate` plays a one-shot `VibrationEffect` for the whole duration through JNI, its amplitude the strength's, from 1 to 255, where the vibrator controls amplitude, a strength rounding to 0 there vibrating nothing, and the vibrator's default amplitude elsewhere. It needs the manifest's `VIBRATE` permission: without it, Android's refusal is logged once and nothing vibrates. With no `CogActivity` alive, nothing vibrates. Each call goes through `CogActivity`'s calls into the activity alive (see Platform code), so the activity lives through it.
- **Web:** the OS and its version are the user agent's, which some browsers freeze, as Chrome gives `Windows NT 10.0` for every Windows since 10. The cores are `navigator.hardwareConcurrency`, the total RAM `navigator.deviceMemory`'s gigabytes where the browser offers it, which browsers round and cap, and the language `navigator.language`; the device, the CPU and the available RAM stay unknown, and the GPU fields come from the canvas's adapter. `window.open` opens a URL in a new page, given no opener, once. An update hears of an input after its event, where Safari opens nothing, though `navigator.userActivation` still reads active: it opens a page only inside the event, or from a timer of at most a second that the event set. So each such event, and a mouse button's release, sets a few timers, the last at 700 ms, and the first to find a URL waiting, the user activation still active, opens it. One asked for later, or with no input before it, as from a gamepad's button, opens inside the next input event that gives the page user activation, as fullscreen and the cursor lock are made (see Window). Asked again before it opens, the last URL asked opens, and a browser opening none, as a popup blocker does, is logged with why. Keep-awake is a screen wake lock, held while the page is visible: the browser releases it as the page hides, and it is taken again as the page shows; a browser without one, or refusing it, does nothing more, logging nothing. `navigator.vibrate` vibrates for the duration, as in Chrome on Android, since strength cannot be controlled there; where the browser has none, nothing happens.

## Files

Files are an api of their own, `cog.fs`, which platform's plugin implements. Its calls drop the prefixes they had in platform's: `fs_api->create`, `create_disk` and `mount_read_only` make and mount file systems, a writable one's with `rw_` where the two differ, `fs_api->rw_create_disk`; `fs_api->read`, `stat`, `list`, `write` and `remove` start an operation on a path, and `fs_api->poll`, `get_data`, `get_info`, `get_entries` and `close` take the `cog_file` it gives. Files are read whole.

Games reach files through file systems mounted at paths. There are two interfaces:

- **Read-only:** read, stat, list, release and destroy (a `cog_fs_reader`).
- **Read-write:** everything a read-only file system has, plus write and remove (a `cog_fs_writer`).

Each kind has its own handle type, `cog_fs` and `cog_fs_rw`, so the compiler rejects a read-only file system wherever a writable one is needed. Create, destroy and unmount come in two versions; the read-write one has `rw_` before its name.

Each kind is either built in or provided by the game:

| | Read-only | Read-write |
|---|---|---|
| Disk, native | A folder | A folder |
| Disk, web | HTTP from a base URL | IndexedDB |
| Memory | A pack file the game already has in memory, such as downloaded assets (see Pack files) | — |
| Pack | A pack file read through the file space on its first operation, then held in memory, such as the assets a web game ships | — |
| Game-provided | A `cog_fs_reader` struct of callbacks plus a payload, for example encrypted packs | A `cog_fs_writer` struct, for example a cloud save service or a synced folder |

Disk roots:

- The root passed to a read-only disk file system is relative to where the game's files ship. An empty root means that place itself.
- A read-write disk file system takes an app name and a root: `fs_api->rw_create_disk(app_name, root)`. The root is relative to the app's user data folder, a folder named after the app inside the OS's per-user data folder. NULL as the app name means `cog-engine`. The engine creates folders as needed on the first write.
- A disk root that is absolute or contains `..`, or an app name that is empty or contains `/` or `..`, makes the create return 0 and set the last error, so a file system never reaches outside its folder. Windows reads `\` as a separator and `:` as a drive or a stream, so there a root or an app name holding either does the same, and a disk fails a path holding either, logging why, without looking it up.
- A native disk file system runs each operation as a background job item, so no call blocks; in single-thread mode it runs in a frame's background work, within the budget. A missing file answers not found; any other error of the system fails, logged with the path and the system's reason. A write goes to a hidden file beside its target, renamed over it once written, so a save is never left half written.
- The app name must not change after release, or players lose their saves. Since several games can share a user account on desktop or an origin on web, every shipped game should pass its own. cog, for its part, does not move a target's user data folder once a game has shipped on it.

| Target | Read-only disk root is relative to | User data folder |
|---|---|---|
| Windows | The executable's folder | `%LOCALAPPDATA%\<app>` |
| Linux | The executable's folder | `$XDG_DATA_HOME/<app>`, or `~/.local/share/<app>` |
| macOS | The app bundle's `Resources` folder, or the executable's folder when not bundled | `~/Library/Application Support/<app>` |
| iOS | The app bundle | `Library/Application Support/<app>` in the app's sandbox |
| Android | The APK's assets, or the executable's folder in a plain executable | `<app>` in the app's internal storage, the activity's internal data path, or in the executable's folder in a plain executable |
| Web | The page's URL | An IndexedDB database named after the app |

Mounting:

- `fs_api->mount_read_only(fs, mount_path, priority)` makes a file system's files visible under `mount_path`. An empty mount path means the root.
- `fs_api->mount_read_write(fs, mount_path, priority)` does the same for a writable file system, which then also receives writes under that path. A read-write mount is always readable too.
- Mount paths keep file systems apart: saves mounted at `saves/` can never shadow an asset, because asset paths do not start with `saves/`.
- `fs_api->unmount` removes a mount, for example to drop a downloaded pack and free its memory.
- At start, cog mounts a read-only disk file system at the root, with priority 0, rooted where the game's files ship, so a game reads its files with no setup. It is there from the first call, in `main()` before `cog_run` too: the first call that reads, writes or mounts makes it, so the game's composition can still come first and every mount the game makes comes after it. `fs_api->get_default` gives it, so a game that wants another layout unmounts it.
- The plugin that implements `cog.fs` also mounts the registered folders' `res` (see Files a plugin carries), by itself: read-only, at the root and below every other mount, whatever its priority, with no public call and no handle. The folders are looked up at each read, so one registered after the builtins is seen. All of them read, stat and list as one tree, and a file the game ships wins over theirs. The same file in two of them fails a read or a stat that reaches it, logged naming both; a list gives its name once. In a bundled game they hold nothing, since `cogtool` has put those files with the game's own.

Priority:

- A path is matched against every mount whose mount path is a prefix of it. Matching mounts are asked from highest priority down; with equal priority, the later mount is asked first.
- An explicit priority means order does not depend on when things are mounted. For example: base assets 0, patch 10, downloadable content 20, mods 100. Content mounted late, such as a pack downloaded during play, still slots in below mods.

Reading and writing through the mounts:

- `fs_api->read` and `fs_api->stat` ask the matching mounts in order; the first one that does not answer "not found" decides the result.
- If every mount answers "not found", the file's state is `COG_FILE_NOT_FOUND`, separate from `COG_FILE_FAILED` for real errors.
- `fs_api->list` merges the directory from every matching mount. When several have the same name, the highest one wins, matching what a read would return. Mount paths themselves show up as directories in their parent. The entries come sorted by name.
- A list is ready when any matching mount lists the directory, or a mount path lies beneath it; not found when every one answers "not found"; and failed otherwise. A mount that fails is left out while another lists the directory, so a pack still lists over the web's disk, whose list always fails.
- `fs_api->write` and `fs_api->remove` go to the highest-priority read-write mount that matches the path. With none, they fail.
- A write's data is copied at the call. Closing a pending write or remove abandons its result, not the change: its file system still completes it, and suspending waits for it (see Window events and lifecycle).
- On web, the read-only disk file system fetches each read, and a 404 means not found. Stat sends a `HEAD` request, so its size is the response's `Content-Length`, which is wrong where the server compresses. It cannot list, since HTTP cannot: its list fails with no log of its own, so a list is logged as failed only where no other mount lists the directory. Listing, exact sizes and mounts layered without a request per lookup come from packs.
- On Android, an app's read-only disk file system reads the APK's assets through an `AAssetManager` taken from the application context, so it outlives every activity, and it serves any thread. A read hands over the asset's buffer with no copy, keeping the asset open until the read is released. The NDK lists files only, never folders, so stats and lists come from a folder index of the APK's zip directory, read once, on the first operation, and its sizes are exact. A plain executable, as a test run through `adb shell` is, has no APK and no internal storage, so both disk file systems are rooted at its folder, as on macOS when not bundled.
- On iOS, the app bundle holds the executable at its top, so the read-only disk is rooted at the bundle, and the user data folder is `Library/Application Support/<app>` in the home iOS gives the app, its sandbox, where `Library/Application Support` is made with the app's folder on the first write. A plain executable spawned in the Simulator through `xcrun simctl spawn` takes its own folder as the bundle, as on macOS when not bundled, and the simulated device's data folder, which the Simulator gives it as its home, holds its user data folder, never the Mac user's own.
- On web, the read-write disk file system keeps each file as one record of an IndexedDB database named after the app, keyed by its path under the root, so it lists and its sizes are exact. Its directories are its keys' path prefixes, so one exists while a file lies beneath it, and as on a folder, a write beneath a file or where a directory is fails. IndexedDB stores bytes as they are, has room for saves and is in every target browser, where `localStorage` holds a few megabytes of strings and the origin-private file system writes synchronously only in workers.

Pack files:

- A pack is a plain archive: a table of contents, then the files' bytes one after another, uncompressed. All numbers are 32-bit unsigned, little-endian:
  - the number of files;
  - for each file: its path's length in bytes, the path in UTF-8 without a terminator, then its data's offset from the start of the pack and its size;
  - the data of every file, one after another.
- Paths are relative and use forward slashes, as everywhere; directories exist only as path prefixes. 32-bit offsets limit a pack to 4 GB; larger content is split into several packs.
- Reads hand out pointers into the pack, with no copy.
- `fs_api->create_memory(pack)` reads the table of contents at the call. A pack that is truncated, whose data runs past its end, or with a path that is empty, absolute, contains `..`, has an empty component, appears twice or is a file and a directory both, is refused: the call returns 0, with the reason logged and in `core_api->get_last_error`.
- `cogtool pack <folder> <out.pack>` writes a pack (see Build). It takes every file under the folder, recursively, with paths relative to it and forward slashes, and skips every name that starts with a dot, folders' too. Paths are sorted by their UTF-8 bytes and no timestamps are written, so the same folder gives the same bytes on every host. Each file's data starts on a 16-byte boundary, padded with zeros, so data a game casts to floats or structs stays aligned; the offsets say where it is, so the format allows it. A name the reader would refuse, such as one containing `..`, an unreadable folder or file, or content past 4 GB fails with a one-line message and exit code 1, and leaves no partial pack: the pack is written beside its path and moved there once whole. `cogtool list <pack>` prints a pack's paths in its order, each with a tab and its size, and refuses one whose table is cut off, whose data runs past its end, or with a path that is empty, absolute, contains `..` or has an empty component. Wrong arguments exit with 2.
- **Resource sets** give one build its own version of a file, under the name the game always asks for. The version lies beside the original with the set's name before its extension, `some_sound.@web.wav` beside `some_sound.wav`, and `cogtool pack --resource-set web <folder> <out.pack>` packs it as `some_sound.wav` in the original's place. One with no original beside it is packed under its plain name too, so a set can hold a file no other build has: `hero.png.@web.traits` is packed as `hero.png.traits` for `web` alone.
  - One set is asked for at most, by a name that is not empty and holds no dot, slash or `@`, else `cogtool` exits with 1. A file with no version in it is packed as it is, and the versions of every other set are left out, with an original or without, as all are without the flag.
  - The extension is the original's whatever the bytes are, since cog tells an image's and a sound's format by its bytes: the web's MP3 of `some_sound.wav` is `some_sound.@web.wav`.
  - A file whose name holds `.@` and is not `<name>.@<set>.<extension>` fails, naming it, whichever set is asked for: `hero.@web.png.traits` does, whose set is not right before its extension, and so does a version of a version, `hero.@web.@hd.png`. Only a file's own name is read so, never a folder's.
  - A version whose plain name is that of a folder with files in the pack fails, naming it and one of them, since cog refuses a pack where a path is both.
  - `cogtool` prints how many files it replaced and how many it added, those with no original, 0 of either included, so a mistyped name is seen: `resource set web: 2 files replaced, 1 added`. The pack holds plain names, sorted by the names they are packed under, so the same folder and set give the same bytes on every host, and cog's library knows nothing of sets.
  - `cogtool pack` neither shrinks nor encodes: making a set's files is the game's own step, before it.
  - A build that packs for a game asks for the set too: `cog.addGame` by its `resource_set` (see A game in Zig), and cog's own examples for the web, whose set is `web`.
  - A game that reads the loose folder itself, not a pack or a bundle made from it, always reads the originals. A pack made with a set runs on a desktop too, where its files can be checked.
- **`cogtool write-traits [--dry-run] <folder>`** writes the traits that a folder of models lacks (see Images, in Models). It reads every `.gltf` and `.glb` under the folder, by the loader's own reading of a file's structure, and for each image that one names by path and uses as data, a normal map, a metallic-roughness or an occlusion texture, it writes `{"linear": true}` beside it where it has no traits. Traits that are there it never changes, and says so where they lack `linear`. An image used as colour and as data both is named and left alone. It prints each file it wrote, and with `--dry-run` prints them and writes nothing.
  - Paths are read as if the folder were the game's root, so an image that a model names outside it is warned about and gets no traits, as one that is not there does.
  - Every model is read before anything is written. A damaged one is named with its problem, and the others go on; `cogtool` then exits with 1.
- **`cogtool cut-landscape <name>.landscape.json <folder>`** cuts one large land, its heights, its splat maps and its colour picture, into terrains whose edges are the same to the bit, and writes each one's file and a prefab that places them all (see For artists, in Terrain). It has no flags. A file that is wrong, or a size that does not fit, fails with a one-line message and exit code 1 before anything is written, and wrong arguments exit with 2. It reads PNGs with `stb_image`, 16-bit grey for heights among them, and writes them with `stb_image_write`.
- `fs_api->create_pack(path)` makes a pack file system that reads its pack through the file space on its first operation. Operations under its mount wait until the pack has loaded, and from then on it answers as a memory pack does. Its own read skips every pack file system, itself included, so a pack mounted at the root can read its file from the mounts beneath it, and two packs never wait on each other's load; a pack held inside another is read by the game and given to `fs_api->create_memory`. A pack that fails to load fails every operation on it, no mount beneath it asked, and the reason is logged once. The pack stays in memory until the file system is destroyed.

One file space:

- Once mounted, file systems lose their identity: the game sees a single tree of paths and never addresses a file system directly. File system handles are used only to mount, unmount and destroy.
- File systems that wrap each other also go through the tree. A game-provided cloud-save file system, for example, keeps its local copy by mounting a disk file system at a private path such as `.cloud-cache/` and reading and writing there.

Rules:

- Every operation is asynchronous and returns a `cog_file` the caller polls. A backend may complete at once, inside its callback, or later from any thread; the path it was given stays valid until it completes. Suspending and quitting wait for its writes and removes, so it completes them through its own work, such as a background job or a thread of its own, never by waiting for a later update or frame.
- Data a backend hands over on a read stays valid until the engine releases it, which happens when the game closes the file. A memory pack can hand out pointers into the pack without copying.
- Destroying a file system unmounts it at once, but its backend is destroyed only after its pending requests complete.
- Paths are UTF-8, use forward slashes, are relative, are case-sensitive, and may not contain `..`. On Windows, a disk file system reaches them through the wide-character calls, with `\\?\` before them, so a path past `MAX_PATH` works too, and lists names in UTF-8. On disks that ignore case, as macOS's and Windows' do by default, the disk file system checks each name's exact case and answers not found on a mismatch, so a game that runs on one system finds its files on all.

## Libraries loaded at run time

A plugin loads a library it needs, such as a store's, by its plain file name.

- **`platform_api->library_load(name)`** gives the library as a `void *`, or NULL. The name is a file's, such as `"libsteam_api.so"`: an empty one, or one holding a separator, does nothing and sets the last error. **`platform_api->library_get_symbol(library, name)`** gives the address of what the library exports under the name, or NULL, logging nothing, since only its caller knows whether it can do without. Both work from any thread, and in `main()` before `cog_run`. There is no unload.
- **Where it looks,** in order: first where `cogtool bundle` puts libraries, the executable's folder on Windows and Linux, `Contents/Frameworks` in a Mac app or the executable's folder when not bundled, and among the APK's libraries on Android, or the executable's folder in a plain executable; then the registered folders' `lib` (see Files a plugin carries). Each is tried by its full path, but for an APK's, which its loader finds by name, so no library of the system's or of the current folder is taken for it.
- **A failure** gives NULL and logs one line, at `COG_LOG_INFO`, naming every path tried with the system's reason: whether it matters is the caller's to say, as Steam's plugin warns once and goes on. The same library in two registered folders is an error naming both, and gives NULL.
- **On the web and iOS** it always fails so, saying that libraries are linked statically there: the game's build links such a library, and the plugin calls its functions directly. cog and `cogtool` take no part.

## Jobs

A job is work split into items and spread across threads, and for background jobs across frames too. The engine does not know what an item is: the game's item function computes, reads files, decodes, generates data or creates resources as it likes.

- `core_api->job_run(fn, payload, count, priority)` calls `fn` once per index from 0 to `count - 1`. The game maps each index to its own data, ids, paths or generators.
- An item returns true when it is finished, or false to be called again later. This lets an item wait for something asynchronous, such as a file read, without blocking a thread: it starts the read, returns false, and finishes on a later call once the data is ready. Compute items simply return true.
- There are two priorities:
  - **High:** for splitting work inside the current update, such as physics over many bodies. The caller usually waits for it right away.
  - **Background:** for work over many frames, such as loading a level. The caller polls it.
- With worker threads, high-priority items always run before background items, so the update job never waits behind a long load. A thread waiting in `core_api->job_wait` runs the job's own items, whatever their priority, and of other jobs only high-priority items meanwhile, so a wait on a background job finishes even when every worker waits too.
- In single-thread mode, high-priority items run inline when waited on; any left when the update callback returns run right after it. Background items run on the main thread each frame until the background budget is used. The budget is a soft limit: an item that has started is not interrupted, so one large item can exceed it.
- One global budget, set with `core_api->set_background_budget` and 4 ms by default, covers all background jobs, so running several at once never adds up to more main-thread time. With 0, no background item runs on the main thread, so in single-thread mode background jobs never progress. A negative budget does nothing and sets the last error.
- **The uploads of what background work made share that budget,** natively too, since a queue handed to the GPU is the main thread's work: meshes, textures and the images decoded for them, and glyphs. Each frame they go first, in the order made, until the budget is used, at least one a frame, and the background items after them; what those make is uploaded while the frame's updates run or once they have ended, where any of the budget is left, else from the next frame on. 0 stops both. So a level that arrives never takes a frame for itself. What the game creates or updates from its update or its render is there that same frame, as before, whatever the budget, but a write into something still waiting to be uploaded comes after that, in order. An atlas's sprite waits for its own writes and its atlas's texture alone, not for the other sprites'. One destroyed while it waits is never uploaded, and a device loss leaves what waits to be uploaded to the new device. gfx takes what it spends from the budget by `core_api->spend_background_time`, public as any reach between modules is, and tells background work by `core_api->job_is_in_background`. Decided in [gltf: a large file loaded without a hitch, on the web above all](https://github.com/dvoyni/cog/issues/2136).
- **On the web the budget pays for what the browser does with an image too,** once cog's calls have returned, since the page's next frame waits for it: as its decode starts, 0.5 ms a megabyte of its pixels, which Chromium takes on the page's thread to hand it over once decoded, and as it is copied into its texture, 0.65 ms a megabyte, which its GPU process takes, where that is longer than the call. Without it 48 images made at once held a frame for 40 ms, their calls being a fraction of that; with it those of 1024² drop no frame, and one of 2048², which Chromium hands over in one step of 8 ms, holds one for up to 25. They are ready later, in 0.85 s where they took 0.4, unless the game raises the budget. Both are Chromium's on one desktop, a measure and no promise. Under `cog_test_run`, whose clock stands still, neither is paid.
- Cancelling a job starts no new items. Items already started still finish, including one that returned false: it is called again until it returns true, so it can close what it holds, such as a pending file read.
- The game must never wait on a job whose items can return false. In the single-threaded web build, a file read can only complete after control returns to the browser, so waiting would hang forever. Such jobs are polled with `core_api->job_get_progress` and `core_api->job_is_done`. A wait that finds an item's false return before the job is done logs it, and in single-thread mode, or under `cog_test_run`, returns with the job unfinished instead of hanging; where workers finish the job first, the wait logs nothing.
- **Under `cog_test_run`,** with worker threads or without, background items run inside the step on the main thread, as in single-thread mode, one round a step: workers take none, and the steps' clock stands still, so the budget never cuts a round short, though with a budget of 0 none runs, as there. So a load takes the same steps every run. Updates still run on a worker, and high-priority items spread over the workers. `cog_run` is untouched: a server loads on its workers, with no promise of the frame a load finishes in.
- A job's handle answers `core_api->job_is_done` and `core_api->job_get_progress` until the game releases it with `core_api->job_release`, and goes stale then, as an unmanaged resource's does when destroyed (see Resources): a call given it does nothing, returns its zero value and logs the stale use. A finished job is retired at once; a running one is detached, as `pthread_detach` detaches a thread: its items, those returning false too, run to the end, and its memory goes when it finishes. A job never released keeps answering done with its count, at the cost of its slot in the jobs' handle table, so a game that releases its jobs keeps the table at the size of its jobs alive at once. Releasing job 0 does nothing; releasing a job twice is a stale use.
- The engine makes no progress callbacks, so game code is never called from several threads at once except inside its own items.
- Resources created by items follow the rules in Resources below: managed ones belong to their id, unmanaged ones are destroyed explicitly. Loading managed resources by id already runs as background job items, through loaders.

## Threading

- **Main thread:** handles window events and input, owns the GPU device, uploads resources and runs the render callback. It never waits on game work: while an update runs, it skips rendering.
- **Worker threads:** one per remaining CPU core, running jobs, named `cog worker 1` and on where desktop profilers look (see Desktop profilers). Update is one of these jobs.
- **Update job:** runs the update callback and game logic. It can split work into high-priority jobs and wait for them; while it waits, its thread runs high-priority items itself.
- **Thread arenas:** each thread has an arena for temporary memory, `core_api->get_thread_arena()`, which the engine resets after each unit of work to where it stood before it: after each update, those run back to back to catch up included, after the events delivered before an update, and after each call of a job's item, with worker threads or without. So an update does not find what an event callback allocated there, and work run nested, such as the items a wait runs, leaves the outer work's memory intact.
- **Update and render:** never run at the same time, so render reads game state directly, with no frame data or handoff between threads. Update and render therefore do not overlap on the CPU, and the main thread waits for the update between reading its input and drawing it (see Main loop). Render may use high-priority jobs for CPU work such as culling; only gfx calls are bound to the main thread.
- **Background jobs:** may run during render, so they must not change state that render reads. They produce resources, which are handles, and changes to a world, recorded into command buffers and submitted (see ECS).
- **Worlds:** a world's calls are not thread-safe and nothing guards them (Threads, in ECS). Update and render never overlap, so each may call a world in turn; job items walk ranges of a query's chunks, each writing its own rows, and record structural changes into a command buffer each.
- **Timelines:** a timeline's calls are not thread-safe either (Threads and allocation, in Tween). Its reads may run on several job items at once while nothing writes it, as a view drawing many units splits them.
- **Main-thread-only work:** GPU, window and platform calls happen only on the main thread. Update code reaches them through command queues, and reads input from a snapshot taken at the start of its update. Render code calls gfx directly, since it runs on the main thread.
- **The registry:** plugins are registered only on the thread running `main()`, before `cog_run`; apis are got from any thread at any time (see Plugins).
- **Thread-safe public API:** functions marked `COG_THREADSAFE` in the public headers, an api's fields among them, may be called from any thread at once. The rest, such as arena and random-generator functions, must not be used on the same object by two threads at once. A function whose effect belongs on the main thread records it in a queue and returns at once; it never blocks the caller. Creating a resource, for example, fills the handle it is given, copies the data and queues the GPU or audio upload. The handle is usable immediately and draws or plays nothing until the upload is applied.
- **Sync primitives:** the public API offers atomics and a mutex for game data shared between job items. Internally the engine also uses threads and a wait-and-wake primitive to park idle workers. In single-thread mode the mutex does nothing.
- **Locks on the main thread:** the main thread only holds locks for very short sections. In a threaded web build the browser's main thread cannot block, so a lock taken there spins.
- **Single-thread mode:** the same API on one thread. The update job runs inline before rendering, and other jobs run inline on the thread that waits for them. Used wherever threads are unavailable.

### Threads on web

The web build starts single-threaded, since it runs on any page. A threaded build is added later, when a game needs the extra cores.

The points below were checked against the specs, and in Chrome and Firefox, by the [web research](https://github.com/dvoyni/cog/issues/1428); Safari was not run.

- The main thread maps directly onto the browser's main thread, where DOM input, gamepads and the canvas's WebGPU context live. No `OffscreenCanvas` is needed: a worker could draw to the canvas only through one.
- WebAudio is controlled only from the main thread, but the browser renders audio on a thread of its own, where `AudioWorklet` code runs too.
- The browser's main thread cannot block, which the design already respects: `Atomics.wait` throws there.
- Workers are Web Workers sharing WASM memory. Sharing it with a worker needs `SharedArrayBuffer`, which browsers enable only on cross-origin isolated pages: COOP `same-origin` with COEP `require-corp` or `credentialless`, and Safari has no `credentialless`. Some hosts cannot set these headers, such as GitHub Pages; Netlify and Cloudflare Pages can, and itch.io offers them as an option.
- A module with shared memory still loads and runs on a page without the headers; only posting its memory to a worker fails. A threaded build therefore fails when it starts its workers, not when it loads, and `crossOriginIsolated` tells beforehand which kind of page it is on. Whether such pages get a second, single-threaded build, or the threaded build falls back to single-thread mode, is for the threaded build to decide.

## Decoders

A decoder reads one format of image or sound. A game registers those it needs, by calls of their own beside its plugins', and gfx, audio and the game itself read files through whichever are registered, `cog_decoder_*`, in `cog/decoder.h`. Decided in the map [cog: smaller image and sound formats, on the web above all](https://github.com/dvoyni/cog/issues/1901).

### Registering them

- **All of cog's, or one by one:** `cog_decoder_register_builtins()` registers every decoder cog has, and is nothing more than those calls; or a game names its own, and a static or web game then links no other:

  ```c
  cog_decoder_register_webp();
  cog_decoder_register_opus();
  ```

  There is one for each format, `cog_decoder_register_png`, `_jpeg`, `_webp`, `_ktx2`, `_opus`, `_vorbis`, `_mp3` and `_wav`. Registering one again does nothing.
- **They are no plugins:** they implement no api and have no lifetime, and `cog_plugin_register_builtins` adds none. A game that registers none loads no image and no sound: each fails, its error naming the call to add. Fonts need no decoder, though the default one has a register call of its own (see Fonts, in Graphics).
- **When:** on `main()`'s thread, before `cog_run` or `cog_test_run`, before or after the plugins. From then on the list never changes, so it is read with no lock.
- **A game's own** is a struct of functions and their `payload`, given to `cog_decoder_register_image` or `cog_decoder_register_sound`, which copy it. A format cog refused, such as AVIF or FLAC, comes in that way, in every build whose code can read it, and gfx and audio take it as they take cog's.
- **Each links alone:** every builtin decoder is a file with a symbol of its own that only its register call names, and `cog_decoder_register_builtins` sits in an object file of its own, so nothing always linked, no table of them all, brings one in. `zig build check-plugins` checks it. The dynamic library carries every decoder whatever a game registers.

### Reading through them

- **A decoder is asked, never told:** it looks at the file's bytes and gives one of four answers. No id or extension is looked at, so `ui/logo.png` may hold a WebP, and a build may ship another format under the same name (see Pack files).

  | Answer | What it means | What follows |
  |---|---|---|
  | `COG_DECODER_NOT_MINE` | The bytes are another format's | The next decoder is asked |
  | `COG_DECODER_BROKEN` | Its format, but it cannot be read; the reason is given | The search ends and the read fails with that reason |
  | `COG_DECODER_WORKING` | Its format, not read yet | The same call is made again later, usually the next frame, and goes straight to this decoder |
  | `COG_DECODER_DONE` | Read | The search ends |

- **The order:** the game's own first, in the order it registered them, then cog's. So a game's PNG decoder takes the place of cog's. Each of cog's takes only its own format's first bytes, so their order among themselves changes nothing.
- **A file none takes fails.** Where cog knows the format by its bytes, the reason names the call, such as `no registered decoder takes a WebP: call cog_decoder_register_webp`; of a WebM or an MP4 it says that cog's take Opus in an Ogg file; otherwise it says that no registered decoder takes the file.
- **A game reads files itself** with the same calls gfx and audio use, from any thread, and a plugin in gfx's or audio's place does too. `cog_decoder_read_image` reads a whole image, `cog_decoder_read_sound` a whole sound, and `cog_decoder_open_sound` opens a sound to read on in pieces, rewind and close. A read sets no last error and logs nothing: its answer and its reason are the caller's.
- **How much an image takes once decoded,** and its size, format and number of mips, gfx asks before it decodes one, to keep within its limit of memory and to find the image of an array that does not match the others (see Resources, in Graphics), by a call of `src/decoder/memory.h`, which is not public: each of cog's image decoders reads its own format's header, natively and on the web by the same code, decoding nothing and trusting nothing it reads, and only those registered are asked, so none links another's.
- **An image** comes as its size, a format and its bytes: RGBA8 with straight alpha, rows from the top, or for a KTX2 the file's blocks in their compressed format, with every mip the file holds. The format is never an sRGB one: whoever uses the image says whether it is colour.
- **A sound** has 1 or 2 channels, its rate, its exact number of frames, and samples as interleaved 32-bit floats. **One of more than 2 channels fails in every build,** whichever decoder read it: cog mixes none down. Opus is always 48 kHz, whatever its original's rate was, so its frames are counted at 48 kHz, and a loop that was a whole number of frames at 44.1 kHz may not be one. The gain its header tells is applied, once, in every build: cog takes it out of the copy it hands a browser and applies it itself, since Safari ignores it where Chrome and Firefox do not. The gains in its tags, `R128_TRACK_GAIN` and the like, are not. One whose header maps its channels by a family other than 0, which encoders give mono and stereo, fails, saying so. One cut from a longer sound has its own frames alone, counted from where its first page starts; a Vorbis so cut tells too many, and ends after those it has.
- **A stream** gives its rate, channels and exact length as it opens, and then its next frames, as many as it has up to those asked for: fewer is not the end, which is a read that is done and gives none. One still working gives none yet. After a rewind it gives the same frames again.

### On the web

**A web build carries no decoder of cog's.** The same calls register the browser's, so one `main()` serves every build. A game whose builds ship different formats may register each build's own alone, as the release game does, Opus on the web and Vorbis elsewhere, so that its native programs carry no libopus; the pack of one build then does not play in the other.

- **Each is a look at the first bytes, and the browser.** `createImageBitmap` decodes PNG, JPEG and WebP, `decodeAudioData` a whole sound, and WebCodecs' `AudioDecoder` a streamed one, all off the main thread, from a copy of the file. Every browser cog runs in has all three, so there is no version to ask for. KTX2 is not decoded at all, and a streamed WAV is read by cog straight from the file.
- **cog reads a sound's header itself,** for its rate, its channels and its exact length, as natively, and to split a streamed file into packets. All eight register calls add 17 KB to `game.wasm`, 7.9 in gzip, and Opus's alone 5 KB, 2.2 in gzip, where the three sound decoders it had took 56 in gzip. Their JavaScript, 4.4 KB minified and 1.7 in gzip, is in every game's `cog.js`.
- **What the browser decoded stays the browser's.** gfx copies an image to the GPU and audio plays a sound with no copy in the game's memory, which never shrinks. `cog_decoder_take_pixels` and `cog_decoder_take_samples` bring them there where a game or an image transform asks. Natively they are there from the read on, and the two calls do nothing. Samples so taken are at 48 kHz, since the browser decoded the sound at the mix's rate.
- **A JPEG's EXIF orientation is applied by the browser,** which has no option to leave it out, while the native decoder ignores it, so a photo tagged so is turned on the web alone: art is saved without one.
- **A file the browser refuses fails,** with the browser's reason. Nothing of cog's stands behind it.
- **Until the browser has answered a read is still working.** Under `cog_test_run` it waits in place, through JSPI, in a background job's item and in `audio_api->test_render`, so a load takes the steps it takes natively.

### The formats

Every format is in every build, decoded natively too, so one set of files may serve them all. **WebP is preferred for images and Opus for sounds:** the smallest files, and free on the web.

| Image format | On the web | Natively, KB | |
|---|---|---|---|
| **WebP**, lossy and lossless | the browser's | libwebp: 136 / 197 / 206 | **preferred** |
| PNG | the browser's | `stb_image`: 25 / 25 / 27 | exact data |
| JPEG | the browser's | `stb_image`: 21 / 24 / 25 | no alpha |
| BC1, BC4, BC5 and BC7 in KTX2 | no decoder | no decoder: 2 / 2 / 3 | where the GPU has BC: desktops |
| ASTC 4×4, 6×6 and 8×8 in KTX2 | no decoder | no decoder: 2 / 2 / 3 | where the GPU has ASTC: phones, and Macs of Apple silicon |

| Sound format | On the web | Natively, KB | Loops exactly | |
|---|---|---|---|---|
| **Ogg Opus** | the browser's | libopus: 146 / 167 / 175 | yes, but decoded whole in Chrome 144, which drops its first 312 frames, where Chrome 160 drops none | **preferred** |
| Ogg Vorbis | the browser's | `stb_vorbis`: 42 / 45 / 50 | yes, but decoded whole in Safari, which drops its first 128 frames | |
| MP3 | the browser's | miniaudio's: 38 / 39 / 41 | with a LAME tag, in a frame with no checksum; without one the file does not tell its padding, which is played | Layer III alone on the web, and at a bitrate its frames tell |
| WAV | the browser's; none for a stream | miniaudio's: 23 / 26 / 27 | yes natively, and streamed on the web; whole there, not tested | large files; whole on the web in the plain kind, RIFF of up to 32 bits: Chromium refuses Wave64, AIFF and 64-bit floats, and misreads RIFX |

Sizes are what registering the decoder alone adds to one program over headless platform, `check-plugins`' own, in ReleaseFast and stripped, its sections added up, on macOS arm64, Linux x86_64 and Windows x86_64, in kilobytes of 1000 bytes. The browsers were measured by the [research](https://github.com/dvoyni/cog/issues/1931).

- **What they took off the web's games,** in ReleaseSmall, in bytes, by `gzip -9` in brackets, before the decoders were a game's to register and after. The minimal example registers every decoder, the release game Opus's and WAV's alone; its folder is its `game.wasm`, `cog.js` and `data.pack`, whose music went from 272 KB of Vorbis to 201 of Opus, each file compressed on its own:

  | | Before | After |
  |---|---|---|
  | The minimal example's `game.wasm` | 916 845 (339 155) | 820 122 (297 696) |
  | The release game's `game.wasm` | 979 368 (363 383) | 875 947 (319 262) |
  | `cog.js`, every game's | 170 679 (45 638) | 179 911 (48 481) |
  | The release game's whole folder | 1 482 483 (695 892) | 1 317 351 (589 055) |

- **What each saved** on a real game's files: its 714 images, 14.0 MB, nearly all PNG, came to 7.0 as PNG of 256 colours, 11.0 as lossless WebP and 2.8 to 4.3 as lossy WebP at quality 75, by how its alpha was compressed. Its 50 minutes of music, 61.8 MB of Vorbis at about 164 kbit/s, came to 27.2 as Opus at 72 kbit/s: a sound's size is its bitrate, whatever the format.
- **Compressed textures save the GPU's memory and the loading, not the download:** a 2048×2048 image takes 16.8 MB as RGBA8, 4.2 as BC7 or ASTC 4×4, 1.9 as 6×6 and 1.0 as 8×8, and is ready in about 1 ms in Chrome where a PNG or a WebP takes 50. The same images were 12.8 MB as BC7 and 13.4, 7.3 and 4.3 as ASTC, compressed by brotli, and are several times larger from a host that compresses nothing.
- **Refused:** AVIF, no smaller than WebP on those images with a decoder over twice its size; JPEG XL, whose decoder is larger still and which not every browser has; AAC, never exact in Firefox and with no small free decoder; FLAC, whose files are large; Opus in WebM or MP4; ETC2, BC2, BC3 and the HDR formats. A game may register a decoder of its own for an image or a sound.
- **Who encodes:** the game's own step, before `cogtool`, which encodes nothing but its icons and the splat maps and colour pictures that `cut-landscape` cuts, as PNGs. Resource sets ship each build's own files under the names the code asks for.
- **A PNG that is data, to its exact bytes:** `cog_decoder_read_exact_png` reads an 8-bit PNG, RGB or RGBA, into 4 bytes a pixel on every system, also where its fourth channel is 0, where a browser's decoder may have multiplied the others by it. It is for numbers kept in a picture, such as a splat map's weights; pictures are read through the registered decoders as before, on the web by the browser's own. A channel the file lacks reads 0. A palette, grey, 16-bit or interlaced PNG is refused, and a damaged one fails with what is wrong, nothing being read outside its bytes. It needs no decoder registered, and a static or web game that does not call it carries none of it. cog reads the file's parts itself, by one code on every system, checks each part's checksum, and undoes the rows' filters; the compressed bytes between are unpacked natively by `stb_image` and on the web by the browser's `DecompressionStream`, so no library is added. The call adds 3.2 KB to `game.wasm`, 1.6 in gzip, and its JavaScript, 0.5 KB minified and 0.15 in gzip, is in every game's `cog.js`; natively it adds 9 KB on Linux x86_64, measured as the decoders above. Decided in [terrain: painting it, how many materials, how they are kept and how they blend](https://github.com/dvoyni/cog/issues/2340).

## JSON

A game keeps its levels and its data in JSON, and a server answers in it, and cog's own modules read files in it. `cog_json_*`, in `cog/json.h`, reads it and writes it: plain exports, as the decoders are, no api and no plugin, with nothing to register. Decided in [json: one reader for glTF, prefabs, localization and MCP, vendored or cog's own, and where it lives](https://github.com/dvoyni/cog/issues/2131).

```c
float speed = 0;
cog_json_string name;
cog_json in = cog_json_open(file);
cog_json_begin_object(&in);
while (cog_json_take_field(&in, &name)) {
    if (cog_json_is_equal(name, "speed")) speed = cog_json_read_float(&in);
    else cog_json_skip(&in);
}
if (!cog_json_close(&in)) core_api->log(COG_LOG_ERROR, "%s: %s", path, in.problem);
```

- **A file is walked once, in its own order.** The caller begins an object or an array, takes its fields or items one after another until there is no other, and reads or skips each value where it stands, once. No tree of the file is made: a value that comes before the caller can use it is the caller's to keep.
- **Nothing is kept and nothing allocated.** The bytes stay the caller's, and outlive the reading and every `cog_json_string` it gave, which points into them. The reading itself, `cog_json`, is a plain value with nothing to free. A copy of it made where a value is due keeps that value's place, so a caller that wants fields in an order of its own copies it at each, skips the value, and reads on from the copies later.
- **Strings are given as they stand,** their escapes not read: `caf\u00e9` is the nine bytes the file has. `cog_json_is_equal` compares one with a text, its escapes read, with no copy made, so a field's name is found however it is written; `cog_json_copy_string` copies one with its escapes read, terminated, in at most its size and one byte more. A caller that uses the bytes themselves gets the escapes too.
- **What is read:** RFC 8259's JSON and no more, in UTF-8, so every editor and tool reads the same files. Comments, a comma after the last item, anything but spaces after the value, a byte order mark, text that is not UTF-8, and more than 64 objects and arrays inside one another, `COG_JSON_MAX_DEPTH`, are refused. What is skipped is checked as what is read is.
- **A value is what was asked for, or a problem.** A number is read as a `float`, as the nearest `double`, or as a whole number exact to 64 bits, signed or not. Text for a number, a whole number its type does not hold, one written with a fraction or an exponent where a whole one is asked for, and a number past a `float`'s or a `double`'s range are problems, and none is made to fit. `cog_json_get_type` tells the kind of the value due, for one that may be of several. A name given twice in an object comes twice. A `\u0000` and half a surrogate pair, which RFC 8259 lets through, are taken as they stand, and are a problem only when the string is copied, since no terminated UTF-8 holds them.
- **A wrong file is told once, at the end.** The first thing wrong stops the reading: every read after it gives zero, every loop ends, and `cog_json_close` returns false with the message in `problem`, its line, counted only then, and what was expected: `line 12: expected , or }`. So nothing is checked before, and what was read until then is dropped with the file. `cog_json_close` is the check itself: without it, text after the value goes unseen. `cog_json_fail` adds a problem of the caller's, which stops the reading and reads alike: `line 40: no component named "turet"`. A warning, which stops nothing, takes its line from `cog_json_get_line`. The reader logs nothing and sets no last error.
- **A caller's own mistake is a problem too,** in its message: a value neither read nor skipped, one read twice, a loop left before its end, a field taken in an array.
- **The writer adds one value after another** to a text that grows, `cog_json_writer`, which begins zeroed. Each call takes a field's name, or NULL in an array and for the outermost value, and puts the commas itself. A value that does not fit where it is written is left out and sets the last error, so what is ended is JSON the reader takes, but for what `cog_json_write_json` copies unchecked. The text is terminated, of core's memory, and the caller's to free.
- **A number is written in as few digits as read back the same:** up to 9 for a `float`, 17 for a `double`. A `float`'s first ten are found once, exactly, in whole numbers, and rounded to 6, 7, 8 or 9, the fewest that the reader's own arithmetic makes the same `float` of; a `double` is formatted with 15, 16 or 17 and read back. The text is the one `printf`'s `%g` gives with so many digits, and the point is a point whatever locale the game set. NaN and the infinities are written `null`. A quote, a backslash, a new line and a tab are written `\"`, `\\`, `\n` and `\t`, any other control character as `\u001f` is, and a byte that is not UTF-8 as `\ufffd`, so a text cut inside a character is still JSON.
- **Threads:** any thread reads or writes, each a reading or a writer of its own.
- **What it costs:** gfx's and audio's readers of a file's traits call the reader (see A file's traits, in Resources), as localization's loader, the loader of models and MCP do, so a game with any of them carries it; one with none, which calls none of it, carries none, which `zig build check-plugins` checks. The reader takes a web game 8.2 KB more, 3.3 in gzip, in ReleaseSmall, for a loop that reads each kind of value. The writer takes 4.3 KB, 1.8 in gzip, measured by building the `minimal` example, its plugins listed without the loader of prefabs' files, with a call of each kind but a `double`'s and without, and 2.1 KB more, 0.9 in gzip, with a `double`'s, which brings the exact read. Neither calls `strtod` of libc's, which alone takes 5.4 KB in gzip there.
- **A `double` is exact,** as `strtod` gives it, so that one saved with 17 digits comes back the same: `cog_json_read_double` reads the digits into a whole number of up to 3680 bits, on the stack, with no table of powers, and rounds once. A `float`'s way is quicker, 21 ns against 231 for 17 digits on one machine, and may be one off. It is in an object file of its own, `src/json/double.c`, so only its callers carry it: 1.6 KB more in a web game with gfx, 0.9 in gzip, in ReleaseSmall.
- **What uses it:** a file's traits, a prefab's file, a glTF model and localization's string files are read by it, MCP's messages read and written, `cogtool write-traits` reads models and traits by it, and `cog_prefab_serialize` writes a prefab's file by it, as `cog_world_write_json` a world's save and `cog_component_write_json` one component, into JSON the caller is writing; no module has a parser or a writer of its own. MCP takes fields by name in any order, by copies of the reading that keep where each value stands.

## Graphics (gfx)

gfx is a simplified layer over WebGPU, public so games can do custom rendering; scene is built on it. It is the only module that uses `webgpu.h`.

Resources:

- Five GPU handle types: buffer, texture, sampler, shader and pipeline. There are no bind group, layout or command buffer objects. Atlases, sprites and fonts are built on textures, and readbacks are polled results.
- Every create function takes the handle it creates into first: an id's, or one from `core_api->new_resource_id` for an unmanaged resource (see Resources).
- Creating, updating and destroying resources is thread-safe and queued: the handle is usable at once, and the work is applied on the main thread before the next render. Inside the render callback, it applies at once.
- The GPU device is made with the window, or with a test's offscreen target, so GPU resources created before the window opens wait for it: they read PENDING until the window, and with it the device, exists, and are uploaded then, in the order they were created. An id holding one stays PENDING until then, so a game that waits for its ids to be ready before opening its window waits forever. In a windowless run they never become ready. On web the device arrives some frames after the window opens, or a test's offscreen run starts, since `cog.js` asks the browser for it and delivers its answers from `wgpuInstanceProcessEvents`, which gfx calls once per frame before rendering: until then frames render nothing, as when the window's texture cannot be acquired, while updates run and GPU resources wait as they wait for the window. An offscreen test's `cog_test_run` waits for it, frame by frame, before the body, so a body starts with the device made, as natively.
- On web the browser answers the error scopes that buffers, textures and samplers are made and written in some frames later, from `wgpuInstanceProcessEvents`, where wgpu-native answers at once: an object the device refuses reads READY until then and FAILED once it has answered, its reason logged with its handle as natively, and a write it refuses is logged then. What the formats, descs and updates are checked for at the call or the upload, a compression the device lacks among them, fails at once as natively. Writes hand the browser a view of wasm memory, which it copies once, and what a buffer is made with is written so too, where natively it goes through the buffer's mapping: many made mapped had Chromium hold a frame for 80 to 100 ms once a level was up. A buffer's mapped range lives outside wasm memory, so `cog.js` copies it into memory cog allocates, written back as it is unmapped where it was writable, and the copy is freed then.
- WebGPU applies all buffer and texture updates of a frame before that frame's draws. Updating one buffer several times during a render therefore leaves only the last contents for every draw. Per-draw data belongs in `data` bindings.
- Destroying a resource still used by the GPU is safe: it is freed once the GPU is done with it.
- A buffer takes any mix of usages, or all of them, and is always a copy source and destination too, for its updates and readback. A device without indirect execution, a downlevel flag of wgpu's that the iOS Simulator's Metal lacks, fails a buffer of INDIRECT usage, its reason logged with its handle; one of every usage, as a `*.bin` file's, it makes with every other usage, logging nothing, and indirect draws and dispatches refuse it as one without INDIRECT. wgpu-native's headers give no downlevel flags, so each device, the one made after a loss included, is asked as it is made, by making an INDIRECT buffer inside an error scope; a buffer of every usage is made with INDIRECT, or without it, as its device answered. The web's device has indirect execution, as every browser's WebGPU does. A buffer created without data is zero-filled by WebGPU, with no upload. WebGPU writes buffers 4 bytes at a time: the initial data is padded, and an update whose offset or size is no multiple of 4, or that ends past the buffer, is refused at the call. Updates are queued like creates, after them; one to a buffer whose id still loads, or reloads after a device loss, is held until its loader's create and applied after its data, in order, in the step that makes it READY, so no frame finds it ready without them. A buffer destroyed before its upload never reaches the GPU, and one destroyed in the render callback, after draws that used it, is released once that frame's commands are submitted.
- A render target created with size `{0, 0}` follows the screen size, scaled by `screen_scale`, each side rounded and at least 1: the size the window last reported, or a test's offscreen target's. The engine recreates it when the window is resized, before the next render, at the new size and cleared, and its handle stays the same; a resize to the size it has recreates nothing. It is made once there is a window or an offscreen target, and reads PENDING and size `{0, 0}` until then. A cube, mips or data cannot follow the screen, so such a desc is refused at the call. This is gfx's shared code, reading the platform's window state, so every system's window reuses it. Its old texture is unmade as an atlas's growth unmakes one, dropping the cached bind groups that hold it, so a draw binding it by its handle after the resize samples the new one.
- The device asks for WebGPU's default limits, as a browser's device has them, each held to what the adapter has. Asked for none, wgpu-native would give an adapter short of any default its downlevel limits instead, as the iOS Simulator's, with 15 inter-stage shader variables of 16, would get 4 storage buffers a stage of its 31.
- The compressed texture formats are BC1, BC4, BC5 and BC7, which desktops have, and ASTC 4×4, 6×6 and 8×8, which phones have; a Mac of Apple silicon has both, and every browser with WebGPU has one or the other. BC1, BC7 and the three of ASTC have an sRGB form beside the linear one, for colour, without which it would show too bright; BC4, one channel, and BC5, two, are linear alone. `gfx_api->is_format_supported` tells which the device has. The device requests each of the two compressions the adapter has; a compressed texture whose compression the device lacks fails once uploaded, logged with its id and the format's name.
- cog looks for no other file in the place of one the GPU cannot take: a game that ships both asks once there is a device, RGBA8 reading unsupported until then, and mounts the pack that fits:

  ```c
  if (!gfx_api->is_format_supported(COG_GFX_FORMAT_RGBA8)) return;   // no device yet: ask again next frame
  const char *pack = gfx_api->is_format_supported(COG_GFX_FORMAT_BC7) ? "images.bc.pack" : "images.astc.pack";
  fs_api->mount_read_only(fs_api->create_pack(pack), "", 1);
  ```
- A texture is 2D, a 2D array, a cube, whose six faces are layers in WebGPU's order, +X, −X, +Y, −Y, +Z, −Z, or 3D, whose `layers` are its depth. It has mips, up to a full chain; 4 samples make it multisampled, which only a 2D render target of one mip can be; and it can be a render target and a storage texture, which compute writes. A desc WebGPU forbids is refused at the call, naming the field at fault: a compressed render target, storage or multisampled texture, a storage texture in an sRGB or depth format, a 3D texture in a compressed or depth format, a cube of other than six layers. A compressed texture's top mip is a whole number of its format's blocks, 4, 6 or 8 pixels a side, as WebGPU and wgpu-native ask, so 2048 is no size for ASTC 6×6; a smaller mip may end inside a block, which is stored whole. The game's own step pads an image, and cog never does, since its size would then no longer be the image's.
- A texture's `data` fills mip 0 of every layer. An update writes a region of one mip of one array layer, cube face or 3D slice, compressed in whole blocks; WebGPU writes a DEPTH16 texture a whole mip at a time, and never writes DEPTH32F, DEPTH24_STENCIL8 or multisampled ones, whose contents only passes give. Updates are queued like creates, after them, so an update to a texture still uploading lands after its data; one to a texture whose id still loads, or reloads after a device loss, is held until its loader's create and applied after its data, in order, in the step that makes it READY, so no frame finds it ready without them.
- A texture from an image file, `gfx_api->texture_create_image`, is created at once, its file copied, and decoded by the registered decoders (see Decoders) in a background job item under the background budget: until then it reads PENDING with size `{0, 0}` and draws nothing. It is RGBA8_SRGB, or RGBA8 where its desc's `linear` says it is data and not colour, such as a normal map, at the image's size, with a full chain of mips generated from its pixels, or mip 0 alone with `no_mips`. An image got by path takes both from its traits, `linear` and `mips` (see A file's traits, in Resources). Greyscale, palette and 16-bit PNGs decode to 8-bit RGBA, grey in R, G and B, and alpha opaque where the file has none. A file that does not decode fails the texture later, logged with its id. Its updates are held until it has decoded, and applied after its pixels and mips, in order, in the step that makes it READY.
- **A texture array from several files:** `gfx_api->texture_create_image_array` makes a layer for each, in their order, of 1 to 256, one file giving an array of one layer, so that a shader's `texture_2d_array` always binds. It is as `texture_create_image` is: the files copied, a handle at once, from any thread, into an id or a handle of the game's own, `linear` and `no_mips` holding for all the images of a call. `gfx_api->texture_get_layers` tells how many a texture has. Decided in [terrain: what gfx gains, a texture array made from several image files](https://github.com/dvoyni/cog/issues/2347).
  - **Images that do not match fail the whole texture:** one size, one format and one number of mips, and nothing is resized or converted. PNG, JPEG and WebP mix, since all become RGBA8; a KTX2 goes only with its like. For the formats cog reads it is found from the files' headers, before anything is decoded, and for one of a game's own decoder as it decodes. The error names the texture by its id and the image by its number, from 0: `its image 3 is 512x512, not 1024x1024 as image 0`.
  - **Each image is decoded as a background piece of its own,** within the limit of memory below, uploaded and freed as it comes, its layer's mips made then. The texture is PENDING until every layer is in, and what uses it is not drawn; updates are held meanwhile. One image that does not decode fails it, named in the same way. After a lost device a managed one loads again through its loader.
  - **On the web it weighs 2.1 KB, 0.7 in gzip,** with `gfx_api->texture_get_layers`, in ReleaseSmall, in every game with gfx, one that never calls it too, measured by building the `minimal` example before and after.
  - One KTX2 that holds a whole array is refused as before, and no image file goes into one layer of a texture that is there, where `gfx_api->texture_update` takes pixels.
- **A cubemap from six files:** `gfx_api->texture_create_cubemap` takes them in the order gfx's cubes have, +X, -X, +Y, -Y, +Z, -Z, each square, and is in all else what an array of images is, by the same code. One that is not square fails the whole as one that does not match does: `its image 3 is 512x256, not square as a cube's faces are`. On the web it weighs 0.1 KB in gzip, measured as the array was.
- **Images decode within a limit of memory,** 128 MB unless a game sets another with `gfx_api->set_image_decode_memory(bytes)`, for every texture and sprite made from an image file. It counts the pixels, or a KTX2's blocks, from the start of an image's decode until they are uploaded, by the size in the file's header, a PNG's, a JPEG's, a WebP's or a KTX2's; one whose header tells none, as in a format of a game's own decoder, counts as 4 MB, 1024² pixels, and each by what it took once it has decoded. Without it a level's images would all stand decoded at once, on the web 55 of 1024² at a time; and with it, though the budget is raised for a loading screen, they load no slower. At least one always decodes, however large, and with 0 one at a time; the rest wait in order, a small one behind a large, and the next starts as soon as there is room, not a frame later. One that fails gives its room back, as does one destroyed, which is not decoded where it had not begun. It may be changed at any moment: what is decoding goes on, and the next follow the new limit. The upload shares the background budget (see Jobs). Decided in [gltf: a large file loaded without a hitch, on the web above all](https://github.com/dvoyni/cog/issues/2136).
- A KTX2 file is a texture too, its blocks uploaded as they are, with the mips the file holds: one there gives one, since WebGPU cannot draw into these formats and cog generates none. The desc's `linear` says sRGB or linear, as for a PNG, and what the file says of it is ignored, so an id means the same whichever format a build ships; BC4 and BC5 are linear always. The desc's `no_mips` is not read. It is one 2D image in a format above, of no layers, faces or depth, its top mip whole blocks, with no zstd or zlib inside, which a server's compression does better; anything else fails the texture, with the reason. BC1 goes up with its 1 bit of alpha, WebGPU's only form of it, so a file marked as BC1 without alpha draws transparent where its encoder used a block's fourth colour as black. The rows are taken from the top, whatever orientation the file's metadata names.
- On web, the browser decodes a PNG, a JPEG or a WebP with `createImageBitmap`, asked for its pixels as stored, with no premultiplied alpha and no colour space applied, as the native decoders give them, but for a 16-bit PNG's channels, which the browser rounds to 8 bits where `stb_image` keeps their high byte, so they may read one higher. **Safari does not give them as stored,** in no release by December 2026, a PNG's included: it premultiplies, so fully transparent pixels turn black and the colours of nearly transparent ones are rounded, and art filtered linearly may get dark edges there. Alpha and opaque pixels are exact. The background job item waits for its answer, running again each frame until it has come, or in place under `cog_test_run` (see Testing). What the browser decoded reaches wasm memory only for an image transform (see Atlases), copied back through a 2D canvas, alpha exact and the colours of nearly transparent pixels rounded, since the canvas keeps them premultiplied. For all else `cog.js` copies it into the texture with `copyExternalImageToTexture`, which `webgpu.h` has no call for, and into a sprite's place, its border and wrap padding copied on the GPU from the image's own edges. A copy into a texture renders into it, so an image texture, and an atlas images can go into, is rendered into as well as sampled on web.
- **A lossy image may differ by a few levels between builds,** a JPEG's and a lossy WebP's decoders each rounding their own way. Exact data, such as a lookup table or an id map, is a PNG or a lossless WebP, encoded with `cwebp -exact`, which keeps the colours under full transparency, and has no alpha where Safari must read it exactly.
- Generating a texture's mips renders each mip below mip 0, of each layer, from the one above, averaging in linear space: an sRGB format decodes as it is read and encodes as it is written. A texture of more than one mip is therefore rendered into as well as sampled. Compressed, integer, depth, multisampled and 3D textures have no mips generated: the call does nothing and sets the last error. Generating is queued as an update is, in order with the updates, so like them it lands before the frame's draws.
- The render callback's target is a texture resource like any other, which only cog destroys: its state reads READY and its size the screen's.
- A sampler has one filter for magnification and minification, a mip filter, one address mode for u, v and w, an optional comparison, which only WGSL's `sampler_comparison` binds, and anisotropy. WebGPU allows anisotropy only with every filter linear, so a sampler asking for it with a nearest filter or mip filter is refused at its create.

Shaders and pipelines:

- Shaders are WGSL only, the one language both browsers and `wgpu-native` accept.
- One shader is one WGSL module with any number of entry points. A pipeline picks its entry points and fixed state: vertex layout, primitive, culling, blending, depth and target formats.
- Several pipelines from one shader give one geometry several passes. A shadow pass usually reuses the color pass's vertex entry point with no fragment stage, which writes depth only.
- Blending is one of a few presets, not the full WebGPU blend state. Faces wound counter-clockwise are in front, as in WebGPU, or clockwise ones where a pipeline's `front_clockwise` says so, which is what culling and a shader's `front_facing` go by.
- A pipeline's desc is checked at its create, which returns 0 and logs why for what WebGPU would refuse: no vertex or compute entry point, a vertex stride not a multiple of 4, a vertex buffer both per instance and per draw, an attribute past its stride, a location used twice, a depth bias on lines or points, blending into an integer format, or samples other than 1 or 4. A compute pipeline keeps only its shader and compute entry point. A depth-only one, with no fragment entry point, has no fragment stage; given colour targets, so it can draw in a pass that has them, it gets an empty fragment stage of gfx's own that writes none of them, which WebGPU allows of a target whose write mask is 0.
- Shader sources go through a preprocessor first: `#include`, `#define` flags, `#const` values and `#if` conditions over the flags. Directives can be written `//#`, so a file stays valid WGSL in an editor. Each file is included once, so shared files never declare things twice, and every line keeps its number, so errors point into the right file.
- The same file gives several variants through defines passed at creation, such as `SKINNED` or `MAX_LIGHTS=16u`. Each variant is its own shader, created into its own handle, such as a sub-id's when one loader makes several, or made of a shader that is there by `gfx_api->shader_create_variant`, with more defines beside those it was created with, as scene makes a material's (see Materials, in Scene). A value is WGSL text, passed through as written, so `16` and `16u` differ. A define with an empty name or value, or a newline, fails the create at the call.
- Includes are read through the file system, which is asynchronous, so a shader is created at once but becomes ready later; it compiles on the main thread once there is a device, so one created before the window opens waits for it. It can be used at once: pipelines made from it draw nothing until it is ready. If preprocessing, reflecting or compiling fails, the error is logged once, on one line, with the file and line it points to, the device's compile errors mapped back from the preprocessed module's lines, and the shader fails (see Errors). On web the browser's error names no line, so the line comes from the module's compilation info, which only the web asks for, since `wgpu-native` panics on it. A managed shader's own source is named by its id; an unmanaged one's lines read `line N`. A managed shader's id is ready only once the shader is, as for every object a loader creates (see Resources).
- Shader modules, bind group layouts, pipeline layouts and pipelines are made synchronously on every system, since `wgpu-native` panics on WebGPU's asynchronous pipeline calls, each inside error scopes whose answer decides whether the shader or pipeline is ready or failed. Natively the device answers as the scopes are popped; on web `cog.js` delivers the answer from `wgpuInstanceProcessEvents` at a later frame, so a shader or pipeline reads PENDING a few frames longer there. A pipeline the device refuses logs its message on one line. What draws and generations make inside error scopes as they go, bind groups, a strip's pipeline for an index format, generated mips and an atlas's grown texture, is refused at once natively, failing the draw or the call; on web the frame goes on, and a refusal is logged once the device answers.
- **A shader tells which flags its source tests:** its reflection lists each name that an `#if` tests or that a `#const` gives a default to, in the shader or in anything it includes, each once, and whether it takes a value. A name in a comment, or in code no preprocessor line reads, does not count. Decided in [scene: a material's file, and variants for every shader](https://github.com/dvoyni/cog/issues/2348).
- A shader keeps its reflection, and the source with its includes only where it tests a flag, a few KB, so that variants can be made of it, after a lost device too; any other's is freed once it has compiled. A reload compiles it again from its loader.
- Includes starting with `cog:` name embedded WGSL sources, such as the scene's shader declarations; they need no file system. A plugin embeds its own through `gfx_api->embed_wgsl` when its functions first run, as scene does at its first call that may need them, `scene_api->create`, `scene_api->mesh_get` or a material's create or get, since nothing before `main()` reaches the registry: a game's shader including `cog:wgsl/*` is created after one of those. terrain embeds its own at `terrain_api->create`, `terrain_api->get`, as a terrain's file loads, whoever asks for it, or a scene's update.
- A game using gfx directly knows its own `@group` and `@binding` numbers and passes them as slots. Finding bindings by name is internal: scene uses it to resolve material bindings once a shader is ready.
- gfx reflects a shader itself, parsing the preprocessed WGSL in C at the level of declarations. For every module-scope resource it reads its group, binding, name, kind and type: a uniform or storage buffer, read or read-write; a texture's sample type and dimension; a storage texture's format and access; a sampler, comparing or not. For each entry point it reads its stage and name, and a vertex entry point's `@location` inputs. Of a uniform it gives the fields too, each with its name, its type, where it lies and, for an array of fixed length, its count and step, those of a struct that came by an `#include` among them, so that a value can be set by its name; a matrix or a struct within a struct is given as one that cannot be set, and a uniform that is no struct as one field of its own name. An array's length, an `@align` or a `@size` is read where it is integers and the module's `const`s, a `#const`'s among them, under `+ - * /`; a uniform with any other gives its fields as ones that cannot be set. Validating stays the device's. Declarations don't show how a texture is sampled, so an `f32` texture is laid out filterable, unless it is multisampled, and a plain sampler filtering; the device requests `float32-filterable` where the adapter has it, so 32-bit float textures can be bound. A texture of a dimension cog's textures never have, such as `texture_1d` or `texture_cube_array`, or a storage texture of a format outside WGSL's own, fails the shader. Each shader's bind group layouts are built explicitly from every binding it declares, used or not, and shared by every pipeline made from it; a group declared identically by several shaders gets one layout, so their bind groups are interchangeable. A writable storage binding is visible to the fragment and compute stages, and every other binding to every stage. Groups 0 and 2 come from cog's own `cog:wgsl/*` declarations, so every scene pipeline shares them, and group 3 from `cog:wgsl/sprite`'s and `cog:wgsl/text`'s, so every sprite and text pipeline shares it.
- On D3D12 an instance's number and a vertex's count from the draw's first only where a vertex entry point itself reads `instance_index` or `vertex_index`: D3D12 counts them from 0, and wgpu's translator adds the first at each such read, but not in a function given the entry point's whole input struct. So a function takes the number as an argument of its own, as `make_vertex_world` of `lit` and `unlit` does.

Bindings:

- A binding is one of a buffer range, a texture, a sampler, or `data`: a few bytes of uniform data that gfx copies into the frame's uniform memory, so small per-draw values need no buffer of their own. `data` must match the WGSL struct layout, including its padding.
- `gfx_api->set_binding` sets one slot; `gfx_api->set_group` sets a whole group from an array indexed by `@binding`. Both write into the current binding state, from which gfx builds and caches WebGPU bind groups. A bind setting more than one of buffer, texture, sampler and `data`, or `data` larger than WebGPU's largest uniform binding, 64 KiB, does nothing and sets the last error; `gfx_api->set_group` then sets none of its array. A bind setting nothing, every handle 0, is ignored silently, and a stale handle is logged.
- `data` is copied as it is set, so each draw reads the bytes set before it, however many draws a frame makes. The frame's uniform memory is blocks of 64 KiB uniform buffers, each `data` at a multiple of WebGPU's 256-byte offset alignment, written to the GPU as the frame is submitted. A block a frame wrote is not written again until the GPU has finished that frame, as sokol_gfx's per-frame uniform blocks, and the memory grows by a block whenever a frame needs more than the blocks free.
- A draw builds the bind groups its pipeline's shader declares from the bindings set. A binding not ready yet makes the draw draw nothing, silently (see Resources); one missing, or of another kind than the shader declares, makes it draw nothing, and is logged naming the binding.
- One WebGPU validation error loses the whole frame, so a draw checks its bindings before it encodes anything, and draws nothing, sets the last error and logs the binding with its group and number when one would be refused: a buffer lacking the usage its declaration needs, `UNIFORM` or `STORAGE`; a range whose offset is not a multiple of 256, that runs past its buffer, that is larger than 64 KiB for a uniform binding, or whose size is not a multiple of 4 for a storage one; a texture of another dimension than declared (2D, 2D array, cube or 3D, by its type), multisampled or not where the declaration says otherwise, or of a format of another sample type; a storage declaration given a texture not created with `storage`, of another texel format, or of more than one mip; a texture the pass renders into; or a sampler comparing where the shader declares a plain one, or the other way round.
- Bind groups are cached by layout and the objects bound, so a draw binding what an earlier one bound reuses its bind group. A shader's first 8 uniform buffers, by group then binding, WebGPU's limit, take dynamic offsets, so draws differing only in `data`, or in a buffer range's offset, share one. A cached bind group goes once an object in it is destroyed or its GPU object replaced under its handle: a grown atlas, a resized screen target, a new device.
- Bindings stay set until replaced or the pass ends, across pipeline changes. This suggests grouping by how often data changes. Scene does it this way: group 0 for scene and per-pass data such as the camera, group 1 for material data, group 2 for the render pipeline's own data in a pass, and group 3 for per-batch data, the atlas a sprite or text draws from, and a text's icons' atlas. Group 3 is the last under WebGPU's default limit of four. Drawing the same geometry for another camera then only changes group 0, and sprites of another atlas only group 3.

Passes and drawing:

- Drawing happens only in the render callback, on the main thread, and goes straight into WebGPU's command encoder: there is no recording and replaying.
- A pass names its render targets: up to four color attachments and one depth attachment, all of one size and one sample count, each a render-target texture or the render callback's target, with a mip level and a layer, which is an array layer, a cube face in WebGPU's order or a 3D slice, an optional MSAA resolve texture, and clear or keep: colour clears to its clear colour and depth to `clear.x`. A four-sample attachment has one mip and one layer, so its mip and layer pick where in its resolve texture, a plain one of its format, it lands as the pass ends.
- A pass is checked as it begins, before anything is encoded, since one WebGPU validation error would lose the whole frame's commands. It is refused and logged for a texture without `render_target`, a colour attachment in a depth format or the reverse, a mip or layer out of range, attachments of different sizes or samples, colour attachments taking more than WebGPU's 32 bytes a sample, a depth clear outside 0 to 1, two attachments writing one mip and layer, or a resolve from a texture not multisampled, from a 32-bit float or integer format, which none resolves, into a 3D texture, or of another format or size. A refused pass draws nothing until it ends, and so, silently, does one with no attachment or with a texture not ready yet; the frame's other passes still draw. Ending a pass when none is begun fails.
- The viewport and the scissor take pixels from the target's top left, +Y down, and must lie inside it; the scissor's edges are rounded to whole pixels. Each pass starts with both the whole target.
- One pass is begun at a time: beginning another before `gfx_api->pass_end` fails, and a pass the render callback leaves begun is ended when it returns.
- A pipeline set in a pass is checked against the pass's targets, its colour formats, depth format and samples, before anything is encoded, since one WebGPU validation error would lose the whole frame's commands: one that does not match is refused and logged, the pipeline set before stays, and the frame's other draws still show. One set outside a pass is checked by each draw in the next.
- The window is the `target` texture the render callback receives. Pipelines that draw to it use `gfx_api->get_screen_format`.
- The window's target is always an sRGB format, so shaders write linear colour, blending happens in linear space and the hardware encodes. Natively it is the surface's first sRGB format, BGRA8_SRGB before RGBA8_SRGB: BGRA8_SRGB on Windows, Linux, macOS and iOS, RGBA8_SRGB on Android. Where a surface offers no sRGB format, a plain one is drawn through an sRGB view. On web the canvas takes the browser's preferred plain format, with its sRGB variant as a view format, and the target is the sRGB view. If none of these works, the engine cannot start (see Errors). Games do not choose the screen format; HDR, on the Roadmap, brings RGBA16F.
- Colours given as `cog_color` are sRGB-encoded, as colour pickers and CSS give them, with linear alpha; cog makes them linear wherever they reach a shader or a clear. Light and ambient colours are linear `cog_vec3`, since they are intensities.
- Blending in linear light is right for light, and the only way cog itself blends. It costs a little for each pixel blended, since the GPU decodes what is there and encodes it again, which adds up only where blended layers cover the screen a hundred times over, as large glows and smoke may. A game with that many can blend the sRGB numbers as they stand instead, as many engines do, with a picture that differs, so its tints are chosen for it:
  - its atlas is made with `linear`, a prebaked one, or in the format RGBA8, one cog packs, so its texels reach the shader as the numbers in the file;
  - its sprites' material has a shader of the game's own, which multiplies the texel by the tint's numbers as they stand, `unpack4x8unorm(sprite.color)`, not by `cog_sprite_color`, which makes them linear;
  - its camera draws into a render target of the format RGBA8, not RGBA8_SRGB;
  - its last pass, in the render callback, samples that target and makes the numbers linear for the window's, which encodes them back.

  What it gives up there is what is made for linear light: lights, and cog's own shaders, those of sprites and text among them, whose colours come out too dark in such a target, as does a camera's `clear_color` but for black and white. `bench/engines/effects/cog-fast/` is a whole game drawn so.
- The window is opaque everywhere. Natively the surface's alpha mode is opaque where it offers that; Android's Vulkan surfaces offer only the alpha mode the window inherits, and NativeActivity's window is opaque. The canvas's alpha mode is opaque, so the page never shows through, and alpha drawn to the screen is ignored.
- The screen is configured as a copy source, so it can be read back. Its bytes come in its format, in BGRA order on most platforms.
- A texture can be a render target in one pass and be sampled in a later one, but not both in the same pass: a draw binding a texture its pass renders into does nothing and is logged.
- Compute dispatches run in the render callback outside passes, in order with them, so a frame can run compute and then a pass that uses its output. A compute pipeline is a pipeline with a compute entry point. Each dispatch is a compute pass of its own in the frame's commands, using the pipeline and bindings set outside passes. WebGPU synchronises between passes and dispatches itself, so there are no barriers.
- An indexed draw reads the index buffer set, 16-bit or 32-bit. WebGPU needs a strip pipeline's index format for an indexed draw, and the pipeline's desc has none, so gfx makes the strip pipeline again for the index format bound the first time it is drawn indexed with it, and keeps it with the pipeline. Instancing is a draw's first instance and instance count, with per-instance vertex layouts and WGSL's `instance_index`, which counts from the first instance. A per-draw vertex layout gives every vertex and instance its buffer's first element: WebGPU's stride of 0, which cog's desc has for a slot unused.
- Storage buffers are read-only or read-write as the WGSL declares them; vertex and fragment shaders only read them. Textures created with `storage` can be written by compute.
- Indirect draws and dispatches take their arguments from a buffer, usually written by compute, for GPU culling or particles. The buffer has the `INDIRECT` usage, and the arguments lie at an offset that is a multiple of 4, laid out as WebGPU lays them out. Their first instance stays 0, since the device does not request `indirect-first-instance`.
- Every draw and dispatch is checked before it encodes anything, as bindings are, since one WebGPU validation error would lose the frame. A draw outside a pass or with a compute pipeline; a dispatch inside a pass, with a render pipeline, or of more than 65535 workgroups along a dimension; an indexed draw with no index buffer set, one without the `INDEX` usage, or reading past its end; a draw reading past its vertex buffers, or its per-instance ones past theirs, or a per-draw one that holds less than its one element, as WebGPU counts what a buffer holds from its stride and its last attribute's end; and an indirect buffer without the `INDIRECT` usage, an offset not a multiple of 4 or arguments past its end: each does nothing, sets the last error and logs why, and the frame's other draws still show. The counts an indirect buffer holds are read only by the GPU, so they are not checked.

Readback:

- `gfx_api->read_texture` copies a region of a texture back to the CPU, for screenshots (the render callback's target can be read too) or picking (one pixel of an object-id target under the cursor). `gfx_api->read_buffer` copies a buffer range, for compute results.
- It is called in the render callback, outside passes, and copies the texture as drawn so far in this frame, so a read between two passes shows the first's pixels and not the second's.
- A texture read is a region of one mip of one array layer, cube face or 3D slice, or the whole mip, in any uncompressed colour format or DEPTH32F, as stored: the screen in its format, BGRA order on most platforms. A compressed, DEPTH16, DEPTH24_STENCIL8 or multisampled texture is refused at the call, as is a region outside its mip; a multisampled texture is read through its resolve texture. WebGPU copies a depth texture a whole mip at a time, so a depth region is cut from its mip's copy. A buffer read is a range whose offset and size are multiples of 4, as WebGPU copies buffers, inside the buffer.
- The data comes with its rows tightly packed, though WebGPU copies rows at 256-byte strides: they are packed once the copy is mapped.
- The result is asynchronous: the game polls it from any thread, usually a frame or two later, reads the data, and closes it. Closing a pending readback abandons it: its staging buffer is freed once its copy completes. One pending when the device is lost reads FAILED (see Resources, Device loss). On web the copy is mapped once the browser answers, which `cog.js` delivers from `wgpuInstanceProcessEvents` at a later frame's acquire.
- **`gfx_api->read_frame`** reads the window's next finished frame, whole, whatever render callback the game has: from anywhere on the main thread, where `gfx_api->read_texture` works in the render callback alone, so a game's screenshot button is one call. It lands as other readbacks do, its pixels those `gfx_api->read_texture` would give of the target as the frame ends, in the screen's format, and `gfx_api->readback_get_size` gives its size, since the window may have changed its own by then. The size is known as soon as the frame is drawn, some frames before the pixels land, so it tells when that was. Asked for inside the render callback, it is the frame being drawn. An update runs on a worker, where the call gives 0, logged, so it queues it with `platform_api->loop_queue`. It reads PENDING until a frame is drawn, however long none is. The window's own texture is copied, as `gfx_api->read_texture` copies it, on every system, so no frame is drawn twice and one nobody asked for costs nothing. It works natively, on the web and offscreen in a test; a lost device fails it, as any other, one asked for and not yet drawn too.
- **A frame asked for while the window is covered or minimised** is drawn offscreen, at the window's size and in the screen's format, that one frame alone, as v1 drew one it captured: a window behind an agent's terminal can be read, where macOS gives no picture to draw into. The render callback runs for it as for any other, and the window's surface is left as it is. Otherwise a minimised window renders nothing, as ever. While minimised the loop asks gfx for its target with `gfx_api->acquire_unseen`, which gives one only where a frame was asked for, and touches no surface; where the window is not minimised but the system gives no picture, `gfx_api->acquire_window` gives the same target itself. Both land the readbacks finished by then, one of the window's last frame too, since no frame may follow to do it. A Mac's loop comes round while its window is wholly covered, at the display's rate, and does not slow with time, so its frames are read there too: seen on macOS 26 with a program started from a shell. A bundled app's App Nap, a sleeping display and a locked screen have not been tried.
- Occlusion queries may come later with the same polled model.

Atlases:

- An atlas packs many images into one texture, so everything drawn from it shares one binding and batches. It has one filter, linear or nearest for pixel art, since a shader cannot choose a sampler per sprite; a game mixing both uses two atlases. It has one format, chosen at creation and never compressed, since images are written into it at run time. One-channel R8 suits SDF fonts and masks; RGBA8_SRGB suits sprites. An image packed ahead by the game's own tool, compressed or not, is drawn as sprites through a prebaked atlas, whose pixels are that one image and whose sprites are rectangles of it.
- It grows by pages: the layers of one 2D texture array, whose handle never changes. The texture is part of the atlas, not a resource of its own: it goes when the atlas does, and the game never destroys it. WebGPU guarantees 8192-pixel textures and 256 layers, which bounds the page size and the page count. An image goes on the first page with room for it, and a page is added only when none has; since WebGPU cannot grow a texture, gfx makes an array of more layers, copies the old pages in and swaps it in under the same handle, and the old one goes once the GPU is done with it. An image larger than a page is refused, and so is one that fits on none of 256 full pages.
- A sprite is one image in an atlas, together with how it is meant to be drawn: its pivot, its 9-slice borders, whether it wraps and its scale, all set when it is inserted. Trimming transparent borders is not done. Scene draws sprites; the atlas only stores them.
- **A sprite's scale** lets a build ship an image at fewer pixels, or more, and draw it as the original from the same game code: the web ships `hero.png` at 64 by 64 with a scale of 2, where the desktop's is 128 by 128. It is the desc's `scale`, 0 meaning 1, and one below 0 or not finite fails the insert. The sprite's design size, the size it draws at where none is given, is its image's own pixels × the scale, each side rounded to a whole pixel, at least 1; one above 65535 a side fails the sprite, logged, and an insert of raw pixels returns 0. It is so however the sprite is made: from raw pixels, an image, a transformed one or a region of a prebaked atlas. A side of 101 halved to 51 draws at 102, which is accepted: art where a pixel shows is made with even sides.
- All that counts in a sprite's pixels counts in its design pixels: the size it draws at where none is given, a flipbook's frames, its 9-slice borders, a wrapped sprite's tile, an icon's shape, and what ui measures, keeps the ratio of and fits. So a 9-slice's numbers are the same for the image and for its smaller version. An atlas and its page still hold the image's own pixels. A plain texture has no scale, since it is drawn by UV.
- `gfx_api->sprite_get_info` gives both sizes: `size`, the image's own pixels, for whoever writes them, as `gfx_api->sprite_update` takes them, and `design_size`, for whoever lays out or draws. Both are 0 until the image has decoded.
- **A sprite's traits:** the scale, the pivot, the 9-slice and the wrap flag may lie in the traits of its image's file, `{"scale": 2, "pivot": [0, -0.5], "nine_slice": [6, 6, 6, 6], "wrap": true}` (see A file's traits, in Resources), so a build that ships a smaller image says so in a file beside it, and the code stays as it is. cog has no loader of sprites, since only a game knows its atlases: the game's calls `gfx_api->sprite_read_traits`, which fills the desc it then inserts with. gfx reads no scale from an image file itself, such as its resolution in dots an inch, which art carries by chance.
- Sprites are inserted from raw pixels in the atlas format, or from an image file decoded in the background by the registered decoders. A KTX2 has no pixels to insert or transform, so it fails the sprite, saying so. An insert returns the sprite at once; its upload follows. An image goes into an atlas of 8-bit channels, R8, RG8, RGBA8 or BGRA8, sRGB or not, its channels kept in order: a greyscale image's grey goes into R, and an RGB image keeps its red and green in RG8. Its sprite is placed once it has decoded, and until then has size 0 and reads pending; a file that does not decode, or an image larger than a page, fails it, logged naming the atlas.
- An image goes into an atlas through an image transform too, a function of the game's from the decoded image's pixels, RGBA8 with straight alpha, to the sprite's, `gfx_api->atlas_insert_image_transformed`: it decides the sprite's size and writes the atlas's own format, so any uncompressed atlas takes one, and trims, palette swaps, masks and distance fields all go the same way. It runs in the background job item that decodes the image, in one piece, so on web, which runs background jobs on the main thread, a large image's takes longer than their budget. gfx frees what it returns, which comes from `core_api->alloc`; NULL, or a size larger than a page, fails the sprite, logged naming the atlas. The sprite is then as any image's, its updates of the size the transform gave. After a device loss a managed sprite's loader inserts it again, and the transform with it, into its place; one that gives another size then fails it. The transform's payload is the game's, not copied: it stays valid until the sprite reads READY or FAILED. Destroying the sprite or its atlas, or unloading its id, before then waits for no transform that is running, so a payload whose sprite may go while it is PENDING stays valid for good.
- `gfx_api->image_make_sdf` is a transform ready to pass, for an R8 atlas alone, any other failing the sprite: the image's SDF, from which a game's own shader draws halos, outlines and shadows around its art. Its payload is the spread, a `const float *`, how far the field reaches in the image's pixels; one not above 0 fails the sprite. The edge is that of the image's alpha, inside from half up, so a faint haze makes none; a game wanting another cutoff calls it from a transform of its own on a changed copy of the pixels. It is made by the glyphs' distance transform (see Fonts), which takes a picture at twice the field's size, so the field is always half the image's size: each side is half the image's, rounded up, plus the spread, rounded up to whole pixels, which leaves the spread's room past every side of the image, so a halo is not cut where the art touches it. An image that needs a finer field is a larger image.
- A field is a sprite of its own, under an id of its own or a sub-id of its art's, in an atlas filtered linearly, and has a scale of its own: twice its art's, since a pixel of the field covers 2 by 2 of the image's. Inserted with it, the field lines up with its art, both at their default size, for a whole spread and an image of even sides, and both pivots at their centres, the default, need nothing more. Any other pivot of the art's is scaled for the field by art size / (art size + 2 × spread), both in design pixels. An odd side of the image leaves half a field's pixel spare past its right or its bottom, so there the field's centre lies half an image pixel right of the art's, or below it.
- The spread given to `gfx_api->image_make_sdf` is in the image's own pixels, so it is the one in design pixels / the art's scale: 5 for a reach of 10 around art at half size.
- A field's value is 128 on the edge, 0 the spread or more outside it and 255 the spread or more inside it. A sprite shader turns it into a distance, above 0 inside the art and below 0 outside it, with `spread` the one it was made with, in image pixels, or the same reach in design pixels for a distance in those:

  ```wgsl
  let distance = (cog_sprite_sample(instance, uv).r * 255.0 / 128.0 - 1.0) * spread;
  ```

  Scene has no halo shader; the `sprites` example has one.
- An update rewrites a sprite's pixels, at its image's own size, whatever its design size. One given before the sprite is placed, while its image decodes or its atlas's id loads, is held and applied in order once it is, its size checked then. Destroying a sprite frees its space for later inserts once its writes have landed, so none lands on a later sprite; freed neighbours merge, so a page emptied takes a page-sized sprite again.
- A sprite is a resource like any other. Inserted into an id's handle it is managed: it belongs to that id and goes when the id is unloaded. Inserted into a handle from `core_api->new_resource_id`, it is unmanaged, and the game destroys it. Its atlas may belong to another id; a sprite sheet's frames are sub-ids of the sheet.
- Filtering never bleeds: each sprite gets a border copied from its own edge pixels, corners included. Every write of a sprite's pixels, an insert's, a decoded image's or an update's, fills its border the same way.
- Mipmaps never bleed: with N levels, sprites start on multiples of 2^(N-1) pixels and get at least 2^(N-1) pixels of padding, all of it filled, so even the smallest level keeps neighbours apart. A padding of 0 is one pixel without mips and 2^(N-1) with them; a larger one is kept. An atlas has at most a full chain of its pages' mips, and none in R32U, whose mips are not generated. Mips are regenerated for changed pages once per frame, as the frame's draws are submitted, not per insert.
- Wrapping cannot use the sampler's repeat inside an atlas. A sprite inserted with the wrap flag repeats at its design size to fill the size it is drawn at. It gets its padding filled from its opposite edges, so filtering across the seam is right, and the shader wraps the UV inside the sprite's region, keeping the unwrapped derivatives so mip selection stays right. The built-in sprite shader does this per instance, so tiled sprites still batch.
- A 9-slice sprite keeps its corners at their design size when stretched; its edges stretch along one axis and its center both ways. Drawn smaller than its two borders together, it shrinks them alike, so they meet with no middle. It is still one quad: the sprite shader maps each pixel to its slice.
- A sprite both 9-slice and wrapped keeps its corners and repeats its edges and center at their design size between them instead of stretching them, as a tiled frame. Its padding covers only the whole sprite's seams, so with linear filtering the seams inside its middle read the neighbouring slice, and so they do with any filter where a border of a shrunk image ends inside one of its pixels.
- `cog:wgsl/sprite` gives custom sprite shaders the built-in one's functions: `cog_sprite_sample(instance, uv)` samples a sprite's atlas at a point of its quad, sliced and wrapped, choosing the mip from the unwrapped point, and clipped by the entity's `cog_clip` (Scene, Clips). It reads the atlas itself from group 3, `cog_atlas` and `cog_atlas_sampler`, which `cog:wgsl/sprite` declares and scene binds for each batch, and is called in uniform control flow, before any discard, since it takes derivatives. It and `cog_sprite_position` show a flipbook's current frame while the entity plays one; a shader reading the sprite's UV itself, through `cog_sprite_uv` or `cog_sprite_pixel`, first takes `cog_sprite_frame`'s sprite (Scene, Flipbooks). `cog_sprite_pixel(sprite, uv)` gives the point of the sprite in its design pixels, `cog_sprite_design_size(sprite)` of them, and `cog_sprite_uv(sprite, uv)` that point on its page: each finds the design size in the sprite, so neither takes a size from the shader. A sprite `cog_sprite_is_sliced(sprite)` is false for, neither 9-sliced nor wrapped, needs neither: its point is `uv` across its place on its page, which `cog_sprite_sample` takes for it.
- **A prebaked atlas** is one image, a sheet packed ahead by the game's own tool, as its one page: `gfx_api->atlas_create_image` makes it of any file `gfx_api->texture_create_image` takes, decoded in the background, with its filter, whether it is linear and its mips. The texture is part of the atlas, as any atlas's is. Its sprites are rectangles of the image in the image's own whole pixels, added with `gfx_api->atlas_add_region`, at any time and from any thread, before the image has decoded or after; nothing is copied. Until it has decoded, a sprite has size 0, and it reads pending until the image is uploaded. A rectangle that leaves the image fails its sprite, and an image that fails fails the atlas and every sprite of it, each logged. The pivot, the 9-slice, the wrap flag, the scale, flipbooks, icons, `cog:wgsl/sprite` and ui work as with any sprite, and the atlas's sprites batch.
- A prebaked atlas's pixels never change: the inserts and `gfx_api->sprite_update` are refused, as is a region of an atlas cog packs, and destroying a sprite only forgets its rectangle. So what cog fills in around the sprites it packs is the packing tool's to bake in: a border copied from each sprite's own edge pixels, or for a wrapped one from its opposite edges, of 1 pixel for linear filtering, and for N mips each sprite on multiples of 2^(N-1) pixels with at least 2^(N-1) of border. cog generates the desc's `mips`, counted as any texture's, 0 or 1 meaning none; more than the image's full chain fails the atlas. One made of a KTX2 has the mips its file holds, and the desc's are not read, so one desc serves a PNG and a KTX2 of the same sheet, and the tool pads for the mips it writes.
- cog has no format for the list of rectangles, and no tool that packs a sheet: the game's loader reads its own list, and a build's smaller sheet ships beside its own, with each sprite's scale in it. Several sheets are several atlases, and an image larger than the device's largest texture fails.
- Fonts use the same path: a font keeps its glyphs as sprites in its own atlas, rasterized when first needed. That atlas and its glyphs are part of the font, not resources of their own.
- Device loss: an atlas keeps no CPU copy of its pixels, which would double its memory. It keeps its layout instead. After a loss the atlas's texture is made again, empty, on the same handle, and each managed sprite's id is requested again: its insert finds the kept sprite and refills its pixels, taking no new place, and an insert whose size differs fails it, logged once. Until its pixels are written again such a sprite reads PENDING, as a font's glyph does until its font has rasterized it again, and its updates are held and applied after them. Entities using the sprites never notice. Unmanaged sprites stay READY in their places, drawing transparent black, and are the game's to refill, with `gfx_api->sprite_update` from `gfx_api->on_lost`. A prebaked atlas's texture is made again empty too, and its id requested again and its image decoded again into it; its sprites, unmanaged ones too, keep their handles and rectangles, and read PENDING until the image is uploaded. An unmanaged prebaked atlas waits for the game to create it again into its handle, with `gfx_api->atlas_create_image`, which keeps its sprites, filter, colour space and mips. An image of another size than it had, or of another format or number of mips, as a KTX2 may be, fails the atlas, and a managed sprite's reload with another rectangle fails the sprite. Fonts refill their glyphs themselves.

Fonts:

- A font is a TTF or OTF file, kept in memory, and an atlas of its own for its glyphs. Glyphs are rasterized in the background the first time a text needs them, and kept; `gfx_api->font_preload` rasterizes a text's glyphs ahead, to avoid pop-in.
- Fonts are read and rasterized by `stb_truetype`, on web too, inside `game.wasm`, where glyphs are rasterized on the main thread and preloading matters most. It reads TrueType and CFF outlines, so TTF and OTF files, but not CFF2 fonts, the axes of a variable font, of which it draws the default instance, hinting or embedded bitmaps. Glyphs are kept by glyph index, not by character, so shaping, if it comes (see Roadmap), would replace the character map and kerning without touching the atlas. One font's `stb_truetype` state serves layout and rasterizing on any number of threads at once, and a malformed glyph failing one of `stb_truetype`'s own checks is logged rather than stopping the game.
- **Cut a font down to the characters the game shows** before it ships: that is the game's own step, and cog takes no compressed font format, since WOFF2 is brotli and little more and its decoder would add 87 KB in gzip to the web's game. Five fonts of a real game, four of them Chinese, Japanese and Korean, went from 33.5 MB to 7.1 cut to each language's standard set, and to 2.1 cut to the characters of the game's own texts. Letters and their kerning lay out and draw as with the whole font. With HarfBuzz's `hb-subset`, or fontTools' `pyftsubset`, which takes the same options with the font first:

  ```sh
  hb-subset --text-file=characters.txt --layout-features=kern --no-hinting --drop-tables+=GSUB,vhea,vmtx --output-file=cut.ttf whole.ttf
  ```

  - **Keep** the outlines, the character map and the `kern` feature. `hb-subset` leaves out the old `kern` table, so a font that kerns by that alone, with no GPOS, is cut with `pyftsubset`.
  - **What cog never reads can go:** hinting, `GSUB` and the vertical tables. No font needs U+00A0 for cog's sake: its space stands in for it, below.
  - **Text players type,** names and chat, needs a wider set, such as the language's standard one, or its characters show as the missing glyph. So does text a server sends.
  - Where builds show different languages, each ships its own cut through a resource set.
- A font is ready once its file is read, so its metrics and layout need no device and work in a windowless run. A glyph's sprite is placed in the atlas the first time a text asks for it, and is ready once a background job item has rasterized it and it is uploaded. The font keeps what it reads of a glyph as it is first asked for, its advance, its box, its sprite and its place in the atlas, with the glyph index of each character and the kerning of the pairs last asked for, so laying out a text again reads no font file and, for the font's own characters, takes no lock. A text's whole layout holds each glyph's place, which a glyph keeps for good, so scene builds its glyph mesh with no lookup for a letter, only for an icon and for a letter not uploaded yet as it was laid out.
- Each font chooses how its glyphs are rendered, and one size it rasterizes them at, its raster size: an em, in pixels.
  - SDF (the default) stores distance fields in an R8 atlas: drawn at any size it stays sharp, and outlines cost nothing extra. The field is built from a coverage raster at twice the raster size through a distance transform, which is right for every outline. It holds distances only up to its spread, which the font sets from the widest outline it allows, 1/8 em unless it asks for more; a wider outline is clamped.
  - Bitmap stores antialiased coverage in an R8 atlas: the sharpest small text, exact when drawn at its raster size and softer when scaled. A game wanting crisp text at two sizes creates two fonts from the same file.
  - Pixel stores hard-edged glyphs with nearest filtering, for pixel fonts: crisp at whole multiples of its raster size, which is then the font's design size. Glyphs are rasterized with the pen and baseline on whole pixels and their coverage thresholded at half, and layout keeps pens and baselines on whole design pixels.
- One raster size per font means atlas memory depends only on which glyphs are used, never on how many sizes are drawn, so glyphs are never evicted.
- Font atlases have no mips. The text shader widens each glyph's edge by its screen-space derivatives, so SDF text drawn small stays smooth; small still text that must be crisp uses a bitmap font at its size.
- Fallback fonts give the glyphs a font lacks, such as CJK or symbols, and chain. A glyph comes from the first font of the chain that has it, and a character none has is the font's own missing glyph. Fallback glyphs are rasterized into the atlas of the font in use, at its raster size and in its rendering, and kept by fallback font and glyph index, so a text's glyphs always come from one atlas, and its icons from one more (Markup, below); layout uses the fallback's metrics.
  - **U+00A0, the no-break space, is drawn as a font's own space** where the font lacks it: each font of the chain that has U+0020 gives that before the next is asked, with no missing glyph drawn or logged. A font that has U+00A0 gives its own. A font run's fonts follow the same rule, and so does the marker `\_`, which is the same character.
  - A font's fallback is kept by handle, so an id's font, still loading or unloaded, can be one, giving glyphs while it is loaded; a font made into a handle from `core_api->new_resource_id` and destroyed leaves every chain, its own fallback taking its place. A fallback closing a cycle, a font as its own included, is refused.
- A font's metrics are in ems, from its `hhea` table: its ascent above the baseline and its descent below it, both positive, and its line height from baseline to baseline.
- Layout and measuring use only the font's metrics, never the glyph pixels, so they are synchronous and exact at once, on any thread. Text is UTF-8, laid out left to right with the font's kerning, wrapped at word boundaries and at line breaks, and aligned left, center or right. Text that runs right to left and scripts that need shaping, such as Arabic and Indic, are not supported; Localization, Scripts, names those that are.
  - Kerning is the `kern` table's or GPOS's pair adjustments, through `stb_truetype`, between two characters drawn from the same font, the text's, a fallback or a run's.
  - A line breaks at every `'\n'`, and, with `max_width` set, before a word that would end past it. A word is what lies between two places a line may break: at a space, or beside a Chinese or Japanese character. One that does not fit on a line of its own is broken between characters rather than left sticking out, and only a character wider than `max_width` overflows it. The least width a text wraps to with no word broken is its widest word, so words break inside only where a box is forced narrower. Spaces are U+0020 alone: control characters place nothing, and no line breaks at a no-break space, U+00A0 or U+202F.
  - Beside a Chinese or Japanese character a line breaks with no space, a Latin word or number next to it kept whole, so `造成1点伤害。` breaks anywhere but before its `。`. It breaks neither before a character that may not start a line, such as closing punctuation, a small kana or `ー`, nor after one that may not end it, such as an opening bracket or quote. These are short lists, under 1 KB with their code on the web, which break Chinese and Japanese sentences where Unicode's line breaking (UAX #14) does, whose tables alone would take more than ten times that; a text with no such character breaks at spaces alone, after no hyphen. Korean breaks at its spaces, not between syllables as UAX #14 has it, so its words stay whole. A wrapping Chinese or Japanese label's widest word is a character or two, so where its room is short layout may shrink it to a column that narrow, which a minimum width prevents.
- A character, to layout, carets and editing, is a code point with the combining marks after it, Unicode's Mn category, from a small table, kept on it. Words break between characters, and the caret calls, a text field's Backspace, Delete and length limit, and the mask go by them. The rule lives in gfx alone. Full grapheme clusters, such as emoji sequences, are not kept whole.
  - A line's width runs to the end of its last character other than a space, so trailing spaces, such as those a wrap leaves at a line's end, widen nothing, though they keep their places for carets. `letter_spacing` adds to every character's advance, the last's included.
  - Each line's box is the font's line height times `line_height`, its ascent, descent and line gap centred in it, so baselines are `line_height` font line heights apart and the block is its lines' boxes high. It is `max_width` wide when it wraps, else as wide as its widest line. Lines align within that width, and `pivot` places the block around the origin as for sprites: from its centre, in block sizes, +Y up.
  - A pixel font keeps everything on whole design pixels: its kerning, letter spacing and line height, and each line's place in the block and the block's around the origin, as well as its pens and baselines.
- `cog_gfx_text` is laid-out text as a resource: a font, a UTF-8 string, an em size in the units it is drawn in, a pivot, and the layout settings above. `gfx_api->text_create`, `gfx_api->text_update` and `gfx_api->text_destroy` are thread-safe and queued like other gfx resources, and its layout is synchronous, as above; `gfx_api->text_get_state` gives it as ready once every glyph it needs, fallback glyphs included, is, and with `markup` its icons' sprites and its runs' fonts too. It is laid out on the main thread, as other gfx resources are made there, and once its font's id has loaded when it still loads, which is no error. A font that fails or goes fails it, logged; but a text in an id's handle or a sub-id's, as a loader makes it, does not fail, since it would fail its id with all else that holds, a dialog's prefab for one label's font. It logs the font once and reads ready, drawing nothing and measuring 0, so nothing waits for it, and an update lays it out again if the font is there by then. An update keeps it ready and its layout before kept, until the new layout's glyphs are all there, so what shows it never shows part of a text. Scene draws it through the `cog_text` component (Text, in Scene), and any number of entities may show one.
- `gfx_api->text_update` takes a NULL string, which keeps the text's own, as a NULL style keeps its style, so a string and a style change apart.
- `gfx_api->text_get_info` measures a text, as a sprite's size is the sprite's: its font; its style and its UTF-8 `string`, as last asked for; its `size` at that style, `max_width` wide when it wraps; its `unwrapped_size`, the exact string's, broken only at `'\n'`, the same whatever `max_width` the style holds; its `word_width`, its widest word, the least it wraps to with no word broken; its first `baseline`, down from its top; and a `revision` that moves at each change of its string or style, and, with `markup`, of what its markers name. All are in the text's own units, those of its em size and `max_width`, so a height is lines × line height × size. It answers at once, on any thread, from the string and style last asked for, not from the layout being drawn, since measuring reads only the font's metrics, and gfx keeps the answer until one of those changes, so a still screen measures nothing. While the font loads its measures are 0, as a sprite's size is while its image decodes. Its `string` is the text's own copy, valid until the text's string changes or the text is destroyed, so a game reads it on no thread while another changes the text's string. A string is measured by making a text of it: fonts have no measuring call.
- The caret calls answer on the text itself, in its units, once it is READY; before that the caret sits at the text's origin. `gfx_api->text_get_caret` gives the caret's rectangle at a byte offset, its x at the pen and the line's full height; `gfx_api->text_get_offset_at` the caret place nearest a point; and `gfx_api->text_get_line` the first and last offsets of the line holding an offset, and its index. An offset inside a character stands for the character's start, and one past the end for the end. A line's last place is before its line break, before the last of the spaces a wrap leaves at its end, after its last character where it breaks with no space, or at the text's end, and a point past a line's end gives it. A line broken inside a word or beside a Chinese or Japanese character has no space to stand before, so its last offset is the one the next line starts at, and a caret at that offset stands at the next line's start. A field moves the caret up and down by the place nearest a point one line height away, and draws a selection from carets at line ends.
- The style's `mask`, a code point, 0 for none, hides a password: gfx lays out and draws one mask glyph for each character, a line break as one too, and never looks up the real characters' glyphs, so no password reaches the log. The caret calls map between places on screen and byte offsets in the real string, and `gfx_api->text_get_info`'s `string` is the real one. A mask wins over `markup`: no marker is read, so `\i{food}` shows as eight mask glyphs.
- `gfx_api->text_set_composition(text, byte_offset, utf8)` shows an IME's composition in place (Text input, in Input): the text is laid out with it inserted at the offset, while `gfx_api->text_get_info`'s `string` stays the committed text, so the game's string is never half typed. The caret calls work on the text as shown. An offset inside a character stands for its start, and one past the end for the end. NULL, or an empty composition, clears it, and the text's updates keep it.
- Markup: a text whose style sets `markup`, false by default, has its string read for markers, which show icons among its letters and give runs of them another font, laid out, wrapped, measured and drawn as one text. Every other text shows its string as it is, backslashes and braces included, and pays nothing for any of this.
  - What a string with markup may hold, in which only the backslash is special:

    | Written | Shows |
    |---|---|
    | `\i{food}` | the icon registered as `food` |
    | `\l{ja}` | nothing itself: the letters after it come from the font registered as `ja`, until another `\l{…}`, `\l{}` or the text's end |
    | `\l{}` | nothing itself: the letters after it come from the text's own font again |
    | `\_` | a space no line breaks at, laid out as U+00A0 is, as in `5\_gold` |
    | `\\` | one backslash |

  - **Names.** `gfx_api->icon_register(name, sprite)` names a picture and `gfx_api->font_register(name, font)` a font, each in one list for every font and text, the two apart, so one name may be both. Sprite 0 or font 0 removes a name. A name is anything but empty or holding a `}`, which fails the call, such as `gamepad/ps/south`, and the brace ends it whatever follows, as in `\i{food}を`.
  - **An icon is a sprite,** so icons share an atlas. `gfx_api->sprite_get("images/food.png")` gives one only where a loader of the game's puts that file in an atlas, since the built-in `*.png` loader makes a texture (Built-in loaders, in Resources).
  - **What cannot be shown shows as written,** character by character, the rest of the text laid out as ever, with one error logged for each string and reason, however often it is laid out: a backslash followed by anything else, as in `\i:food`, or by nothing; a marker with no closing brace; a name not registered; an icon whose sprite failed or was destroyed, or lies in another atlas than the text's icons; a run whose font failed or was destroyed, which then changes no font. So an escape cog adds later changes no string that worked.
  - **Words the game did not write,** such as a player's name, have each backslash doubled by the game before it puts them in a string with markup, and then hold no marker; cog has no call for it. A text field's text leaves `markup` off, which neither gfx nor ui checks: with it, the field steps through its markers a character at a time, and reads those a player types.
  - **An icon's size** is no one's to give: it is as tall as the line height of the text's own font, inside a run of another font too and whatever the style's `line_height`, and as wide as the shape of its sprite's design size makes it. Its box is its line's at a `line_height` of 1, centred where the letters' ascent and descent are, so it makes no line taller and moves no baseline, and icons on neighbouring lines touch at 1 and overlap below it. A picture that is to look smaller, higher or lower has transparent space in its file. In a pixel font its place and size are on whole design pixels.
  - **In a line** an icon counts as a Latin letter: `5\i{food}` is never parted, `\i{food} Food` may break at the space, `\i{food}を` may break before `を`, and a word too wide for a line of its own breaks beside an icon as between any characters. Its width counts in every measure as a letter's does. Only the style's `letter_spacing` is added beside it, and nothing kerns with it.
  - **A font run** changes its letters' font alone: the lines' height and baselines stay the text's own font's. A character the run's font lacks is looked for in that font's fallbacks, then in the text's font and its fallbacks, and where none has it the text's font's missing glyph shows. A run's glyphs go into the text's font's atlas, in its rendering and at its raster size, as a fallback's do.
  - **A text's icons come from one atlas,** that of the first it shows, beside its font's.
  - **While something loads,** the text is measured at once all the same: an icon whose sprite has no size yet as a square, and a run whose font is loading in the text's own font. It shows only once all it needs is there, never half drawn, and an updated one keeps its layout before until then.
  - **A text follows what it names,** with no call from the game: where a name it holds is registered, registered again or removed, a sprite gets its size, a run's font loads, or either fails or is destroyed, the text is measured and laid out again, its `revision` moving, so ui lays out around it. A text made before its icon is registered mends itself so. What it draws stays until the new layout is whole. A square icon arriving moves nothing. One measured on another thread meanwhile gives its old measures or its new ones, whole. A text that names nothing of what changed is left alone.
  - **To the caret calls** an icon, `\_` and `\\` are each one character: a caret stands before or after one, never inside it, and an offset inside one stands for its start. Offsets count in the string as the game wrote it, so `5\i{food}` has its carets at 0, 1 and 9. A `\l{…}` has no width and no place of its own: it belongs to the character after it, whose caret is at the marker's start, and one at the string's end has only the text's end, which an offset inside it stands for. A marker shown as written is its characters, one by one.
  - `gfx_api->text_get_info`'s `string` is the game's own, markers included. A composition is inserted into it as it is, and read with it. `gfx_api->font_layout_text` takes the style, so it reads markers too; `gfx_api->font_preload` and debug text take none and read none.
- `gfx_api->font_layout_text` gives each glyph's sprite, place and byte offset, for code that draws glyphs its own way; carets and selections come from the text's caret calls above. An icon is given as its own sprite, whose info names its atlas, not the font's, so such code looks at it where the style sets `markup`.
- The built-in loader for `*.ttf` and `*.otf` creates SDF fonts, unless the file's traits say otherwise: `{"rendering": "pixel", "raster_size": 16}` (see A file's traits, in Resources). A game wanting the same of a whole folder registers its own loader for a more specific pattern, such as `fonts/pixel/*.ttf`.
- `cog:fonts/default` is JetBrains Mono, an SDF font rasterized at 32 pixels per em from a Latin-1 subset of about 16 KB, so debug text works with nothing loaded. It is registered by a call of its own, as a decoder is: `cog_gfx_default_font_register()`, over builtin gfx or headless, on `main()`'s thread before `cog_run`, before or after the plugins. `cog_plugin_register_builtins` makes the call, and a game that registers its plugins one by one makes it where it wants the font.
  - Without the call the id fails as it is first asked for, by the game, or by scene for debug text, logged once with the call to add, and debug text draws nothing; a text given the font is as with any font that failed. A game that never asks for it logs nothing. The call after that does nothing and sets the last error, since the id has failed for good.
  - The file sits beside that function in an object file of its own, `src/gfx/builtin/base/default_font.c`, so a static or web game without the call links none of it, 9.5 KB off a web game in brotli, which `zig build check-plugins` checks. The dynamic library carries it whatever a game registers.
  - It is under the SIL Open Font License, so a shipped game that links it, or carries the dynamic library, carries its copyright and license text beside cog's own notice. A game without it owes it nothing, though `NOTICES.txt`, one for each zip whatever a game registers, still holds it.
- Device loss: a font keeps its file, so it re-rasterizes its glyphs itself, in the background, fallback glyphs included, each into its kept place, under the same sprite: its layout gives the same sprites as before.
- Later: inline colors, sizes and styles in a text's markup, MSDF for sharper corners at large sizes, color emoji in an RGBA atlas, which a game registers as icons until then, and BMFont and image fonts.

## Audio

Three concepts:

- **Sound:** audio data, a resource created into a handle like any other. Sounds are created from an encoded file, read by the registered decoders (see Decoders): Ogg Opus, Ogg Vorbis, MP3 or WAV, or a format of the game's own decoder. Ogg Opus is the preferred one.
- **Voice:** one instance of a sound, playing or kept to play. Playing a sound five times gives five voices. Most voices are fire-and-forget: a voice of `audio_api->sound_play` starts at once and ends by itself unless it loops, and its handle then goes stale, so later calls on it do nothing. A voice of `audio_api->voice_create` is the game's own, made once and played whenever the game likes, as a gun plays its shot: silent until `audio_api->voice_play`, it stays when its sound ends, until `audio_api->voice_destroy`.
- **Bus:** a mixing group with its own volume and pause, such as music, effects or UI. Buses form a tree under the master bus, so "music at 50%" or "pause all effects in the pause menu" is one call. Voices and buses are runtime objects, not resources, so they take no resource id.

Decoded or streamed:

- A sound is either decoded once into memory, for short effects that play often and many at once, or kept compressed and decoded while playing, for music and long ambience. The game chooses with the `streaming` of `audio_api->sound_create`'s desc, always or never, and a sound got by path with `stream` in its traits (see A file's traits, in Resources). Where neither says, a sound longer than 10 seconds, `COG_SOUND_STREAM_SECONDS`, is streamed, its decoder waited for where it is still working on the length, and the rest are decoded, which are then at most about 4 MB each: a sound's length says what it costs decoded, where its file's size says little.
- Decoded sounds start instantly and cost no CPU to play. Streamed sounds use about a tenth of the memory, and each playing one costs a little CPU: a three-minute track is about 3 MB compressed against 35 MB or more decoded, and about 69 MB on web, where decoding gives 32-bit floats.
- Streamed sounds stream from memory, not from disk: the compressed file stays in memory with the sound.
- A sound's format is told by its bytes, whatever its id's extension: Opus from Vorbis by the Ogg file's first page. One no registered decoder takes fails, logged with its id and the call to add. So does one of more than 2 channels. A decoded sound reads `READY` once it is all decoded, a streamed one once its header is read, and its duration is known from then on: the file's own, its frames over its rate, on web too, where cog reads them from the header and the browser resamples a decoded sound to the mix's rate.
- Natively, each voice of a streamed sound decodes its own place, ahead of the mix, into a ring of about half a second that a background job item refills whenever less than half of it is left, so nothing decodes on the output's thread. A looping voice's decode goes back to the start right after the last frame, so its seam has no gap. A voice whose ring has run dry, as when its decoder answers that it is still working, renders silence, holding its place, until it is refilled, and one whose first frames have not come starts when they do. A stream whose decoder fails midway is silent for the rest of its frames, logged once. Without a device, as in tests, the thread rendering the mix decodes each voice's frames as it needs them, so what it renders never depends on how fast a job ran.

Playing:

- Every audio function can be called from any thread. Calls are queued and applied by the audio backend; nothing waits.
- A voice plays one sound at a time. `audio_api->voice_play` starts it from its sound's start, a created voice and one of `audio_api->sound_play` alike, and played again while it plays it cuts what it still played; sounds that should overlap are several voices, or `audio_api->sound_play`'s. A play starts at the voice's volume, the last it was set to, and keeps its pitch, pan, position and pause, set while it played or while it was silent. Each play is a run of the voice: a stop ends the run, and a run that ends, stopped or played to its end, frees a voice of `audio_api->sound_play` and leaves a created voice ready to play again. `audio_api->voice_is_playing` is true from a play, as it is called, until its run ends, paused or not, so a created voice reads false before its first play and after each end. Played before its sound is ready, a created voice starts once it is, as `audio_api->sound_play`'s does, and on web the autoplay rule holds for it alike. `audio_api->voice_destroy` ends any voice at once, its handle stale as it is called.
- A destroyed sound or bus ends its voices, created ones too, playing or not, their handles going stale; destroying such a voice after does nothing and logs nothing.
- Natively, the mix is miniaudio's engine, rendered on its output's own thread, which applies the queued calls before each render. Each voice and each bus is a node of its graph, a voice's mixed into its bus's and a bus's into its parent's, the master's into the engine's endpoint. The engine runs at 48 kHz, which miniaudio converts for an output at another rate, and apart from its output, so the output can close and another open with every voice kept where it was. The output opens once the first voice is played or created, so a game that plays nothing opens none. Native single-thread mode, whose locks do nothing, opens no output: its voices play nothing.
- On web, the mix is WebAudio's, on one `AudioContext`, opened once the first voice is played or created, and driven from the main thread, which applies the queued calls each frame, in audio's `frame`. The calls' bookkeeping is native's; what they change is handed to WebAudio's nodes: the master bus is a gain node into the context's output, each other bus a gain node into its parent's, and each voice of a decoded sound a buffer source into a gain node into its bus's, its pitch the source's playback rate. Fades are linear ramps of the gains. A buffer source cannot pause, so a paused voice's source stops, and a new one starts from where it stopped once the voice goes on. A voice whose source has ended, played to its end or stopped once its fade has passed, ends its run at the next frame. A buffer source cannot start twice, so each run of a voice, decoded or streamed, makes its nodes anew, and a created voice has none between its runs.
- On web, each voice of a streamed sound is an `AudioWorkletNode` in its source's place, into its gain node and on through its side gains, as a decoded voice's source. Each frame the main thread asks the voice's stream for its next frames, resamples those that have come to the context's rate at the voice's pitch, as natively, and posts them through the node's port, since the single-threaded build has no shared memory, keeping about half a second queued. The browser decodes them (below), so they are asked for ahead of when they are needed. A pitch changed while frames are queued applies to them at once: the worklet plays them at the new pitch over the one they were resampled at. A paused voice is fed nothing and its worklet holds what it has, and a voice ends once its worklet has played its sound's last frame, or its stop's fade has passed. Offline, for tests, each render's worklet is given exactly the frames it plays, the render waiting for the browser to decode them, so the rendered mix never depends on the browser's pace.
- Volume changes and stops take a fade time, so the game needs no per-frame ramping, and starting or stopping never clicks. Fades are linear in amplitude, on every platform.
- Pitch scales the rate: 2 is an octave up, playing the sound in half the time. Natively each voice resamples its own sound, by linear interpolation, at its pitch and its sound's rate over the mix's, so at pitch 1 a sound at the mix's rate plays back sample for sample.
- A paused voice renders silence and holds its place and its fade; it is still playing, and goes on from the same sample when unpaused. A stop ends at once a voice's run that renders nothing, paused, itself or by a bus above it, still waiting for its sound or for its stream's first frames, or played since the last render, and while a stop fades, volume changes are ignored. A stop's fade whose stream runs dry ends there, on web once its time has passed. A voice of `audio_api->sound_play` that has ended, by itself or stopped, and a created voice destroyed, are stale: calls on them do nothing and log nothing.
- A voice's level is its own volume times the volume of every bus up to the master. A bus's volume fades as a voice's does, linear in amplitude, and goes on fading with nothing playing under it.
- Pausing a bus pauses every voice and bus under it, each holding its place and its fade, without changing their own pauses: a voice paused on its own stays paused when its bus is unpaused, and the others go on from the same sample.
- Bus 0 is the master: a bus created under 0 nests under it, and setting the volume or pause of 0 sets the master's. The master cannot be destroyed, so destroying 0 does nothing. Destroying a bus stops its voices at once, their handles going stale, and moves its child buses to its parent, each keeping its volume, fade and pause.
- A destroyed bus is stale: calls on it do nothing and are logged, and `audio_api->sound_play` on it and `audio_api->bus_create` under it return 0 and set the last error.
- A value out of range, such as a negative volume, fade or distance, a minimum distance above the maximum, a pitch not above 0, a pan outside −1 to 1 or a position that is not finite, makes the call do nothing and sets the last error, and makes `audio_api->sound_play` return 0.
- Spatial voices are positioned in 3D relative to the listener, usually set from the camera, or kept in place by a scene's listener entity (see Threads and sound, in Scene). Volume falls off between the voice's minimum and maximum distance, and the voice is panned by direction.
- cog computes a spatial voice's gain and pan itself, from the listener and the voice, with the same code on every platform, so a sound plays alike natively and on web. The backends receive only volume and pan: natively, miniaudio's spatializer is off and cog applies its own gain per channel; on web, a voice is its source, a gain node, a channel splitter with a gain per side and a merger, then its bus.
- Falloff is inverse and clamped, as OpenAL's and miniaudio's default: gain = min / d, with the distance d clamped to the voice's minimum and maximum. The voice is at full volume up to the minimum and holds the maximum's level beyond it, −40 dB at the defaults of 1 and 100, so a far voice is quiet but not silent; a game that wants silence beyond a range stops the voice.
- Direction: the listener faces −Z with +Y up, as a camera does. A spatial voice's pan is the sideways part of its direction in the listener's frame, so a voice on the listener's right pans right, and one ahead, behind, above or below stays centred. The gain and pan follow the listener and the voice's position from the next render on; moving either never changes the pitch.
- Pan: a mono sound pans with equal power, −3 dB per side at the centre. A stereo sound balances: the far side fades and the near side stays. A spatial voice mixes a stereo sound to mono, the average of its sides, before panning it by direction, and ignores its own pan. There is no doppler, since WebAudio has none.
- On web, decoded sounds are decoded by the browser's `decodeAudioData`, off the main thread, from a copy of the file, since it cannot decode a view of wasm memory, into 32-bit floats at the mix's rate, which the browser keeps as one `AudioBuffer` that every voice of the sound plays, rather than wasm memory, which never shrinks. cog reads the file's header first, for its rate, channels and exact length, so one of more than 2 channels fails before it is handed over. The sound reads `PENDING` until the browser has decoded it. A file the browser refuses fails, logged with its id and the reason. cog works round no browser's bug here, so what a browser adds or drops at a sound's ends is heard where it loops (see The formats, in Decoders): a loop that must be exact is Opus.
- **On web, a streamed sound is decoded by the browser's `AudioDecoder`,** WebCodecs', one for each voice, and no sound decoder is in `game.wasm`. cog splits the file into packets, hands them over ahead of the mix, and cuts both ends itself by the file's own header, whatever the browser cuts, but for an Opus's first frames, which every browser drops as its header says, so the frames and their number are the whole decode's and a loop has no gap. A WAV needs no decoder: its samples are read from the file. Like `AudioWorklet`, it needs a secure context.
  - **A streamed voice starts a little late there,** when its first frames come from the browser, and from its start: nothing is decoded ahead as the sound loads. Measured on a Mac with the release game's Opus, it was heard 16 to 32 ms after its play in Chrome and in Firefox, but for the first stream in Firefox, which starts a process for it: 80 to 130 ms, and 0.2 to 0.3 s with an Ogg Vorbis. In Safari its first frames had come after 16 to 20 ms, and 48 once, the first time. A sound that must be heard at once is not streamed. A voice played before the page's first click has its frames waiting by then, and starts with the click.
  - **A loop's round starts with a decoder made anew,** a frame later, which the half second queued hides. So a loop shorter than a frame or two runs dry: one that short is not streamed.
  - A long frame starves no voice, with half a second queued. One that runs dry is silent and holds its place, as natively.
- The mix starts, stops, suspends and resumes in audio's lifetime, never by a call in its api (see A plugin's lifetime). It starts with no output where `cog_test_run`'s desc asks for `no_audio`, which it reads from `platform_api->is_test_without_audio`.
- Audio pauses by itself while the app is suspended and resumes with it: as the app suspends, its output closes and the mix holds each voice where it was; at the resume the default output, as it is then, opens, and each voice goes on from the same sample. Pauses the game set, on voices or buses, stay as they were. On web, a hidden tab suspends the app, and its `AudioContext` is suspended with it and resumed as the tab shows, so nothing plays while frames are stopped. On focus loss the game decides, through `platform_api->on_window_focus`.
- **While the loop is paused** the sound is held, as at a suspend but with the output left as it is: every voice holds its place and its fade, so a short sound does not end between two steps, and goes on from there at the resume. The pauses the game set stay as they were, and the calls made meanwhile wait, as at a suspend: a voice played while held starts, and one stopped ends, once the loop goes on or steps.
  - **While a step runs, sound plays,** since audio asks platform's `is_loop_paused` and `loop_get_steps_left`, and after a step's last update, for the output's next buffer, or on web the next frame, since audio sees by `loop_time` that an update ran: so stepping one update at a time is heard too. How much plays is not exact to the sample.
  - **Neither end clicks:** the whole mix fades to silence over 5 ms before it holds, the voices moving on through the fade, and fades in over 5 ms from there, natively and on web alike. On web the fade is a gain node's, between the master bus and the context's output, and the `AudioContext` is suspended once it ends, which holds every node; the browser stops it a few milliseconds late, in silence. There the fade out begins two of the browser's buffers ahead, 20 ms at least, and the fade in is a source's ramp rather than a gain's, since the browser's audio thread may be a buffer past the time the page reads, and a gain's ramp that reaches it late jumps. Headless holds with no fade, since its voices move by `loop_time`.
- **What plays can be read:** `audio_api->get_voices` gives the voices there are, created ones too, and `audio_api->voice_get_info` what one plays: its sound, its bus, its place in the sound in seconds, its own volume, and whether it is playing, loops and is paused, by itself or by a bus above it. audio keeps no list of voices that ended.
  - **It is what the mix last left,** which each render, or on web and headless each frame, shows under the lock the calls are queued under, held for a few stores a voice and allocating nothing: a change shows once the mix has taken it, so natively up to one of the output's buffers later, and while the loop is paused once it goes on or steps. Whether a voice plays shows at its play, as `audio_api->voice_is_playing`: one played while the loop is paused plays, at place 0. A voice whose sound or bus is destroyed is gone at once.
  - **On web** a decoded voice's place is `cog.js`'s, by the `AudioContext`'s time, and a streamed one's what its worklet last told, up to 0.1 s before, and so through a pause of the loop, which stops the worklet.
  - **`audio_api->has_output`** tells whether there is a device to play them, which headless, a test with `no_audio` and native single-thread mode have not. The output opens with the first voice, so until then it is true, not yet known; on web it is false only in a page without WebAudio.
- When the system's audio output changes, for example when headphones are unplugged, playback moves to the new default output. The system tells cog, Core Audio on macOS, and the main thread closes the output and opens the default anew, the voices going on from where they were. That part is shared: each system adds only its notices. A notice that comes while the output is closing is ignored, since the default opens after it, or at the resume.
- On Android miniaudio plays through AAudio alone, present since API 26 and loaded at run time; OpenSL ES is left out. AAudio tells of a route change by disconnecting the output's stream, through its error callback: cog's callback takes the place of miniaudio's, which would reopen the stream by itself, so the mix moves as on any system's notice. AAudio tells nothing while no stream is open, so an output appearing where there was none is taken up at the next resume.
- On iOS the audio session's category is Ambient: the game's sound mixes with other apps' audio and follows the silent switch. cog sets it as the mix starts, and miniaudio, whose own would be PlayAndRecord, leaves it. An interruption, such as a call, Siri or an alarm, stops the output as it begins, and its end is iOS's notice: the main thread closes the output and opens the default anew, which reactivates the session, the voices going on from where they were. An end that never comes is covered by the resume. A route change, such as headphones unplugged or a Bluetooth device gone, needs no notice: the output follows the route by itself, and nothing is logged.
- With no audio output at all, a warning is logged once and the game runs silent: sounds still load, voices play nothing, and sound starts if an output appears later. Natively, miniaudio's null backend stands in for the output, pulling the mix at the pace of real time, so voices still advance and end. The warning comes again only once an output has opened and gone.
- On web, browsers allow audio only after the first click or key press. Under that autoplay rule the `AudioContext` opens suspended, and `cog.js` resumes it inside the next input event that gives the page user activation, as it makes fullscreen's request (see Window). Until then its time stands still, so voices started before begin at that input, from their start, with their fades intact. A page without WebAudio is one with no audio output: one warning, sounds still loading, and voices playing nothing.

Later: effects on buses (low-pass, reverb, echo), starting voices at an exact time, loop points inside a sound, and creating sounds from raw samples.

## ECS

The ECS holds a game's state and what it shows: a world of entities, each carrying components, the game's own beside scene's. The game reads and writes them by walking queries, each a few calls into cog whatever the number of entities, so a binding in C#, Go or Rust pays little for crossing the library's border. There are no systems: the game's update walks the queries it needs, in the order it chooses. Prior art is the Go engine's ecs at `6986f91c`, `plugins/ecs/docs/design.md`, whose lock per component cog, without systems, does not need.

Worlds and entities:

- A world holds entities and their components, and nothing else: scene is an object over a world (see Scene). A game may have several, such as the game's world and the UI's; each is separate, and an entity id stored in another world's component is only an id, never followed.
- `ecs_api->world_create` makes one and `ecs_api->world_destroy` frees everything it holds; its queries and command buffers go stale. The world knows nothing of a scene over it: the game destroys that scene first (see Scene). `ecs_api->get_worlds` lists those there are, in the order made, for what is told of no world, as an agent's tool.
- An entity is an id: a 32-bit index plus a 32-bit generation, like pool ids. A destroyed entity's id is stale, so calls with it do nothing, and an index reused later carries a new generation. Generations come from one counter for the whole process, so an id never matches an entity of another world. `ecs_api->entity_is_alive` tells; an id a command buffer reserved reads false until a drain applies its creation.
- An entity id held in a component may be dead: nothing clears it. Whoever reads it checks it.

Components:

- A component is a fixed-size value. The game registers its own with `ecs_api->component_register`, by a name, unique, for logs, tools, files and saves, and a size, 0 for a tag, which holds no data. What its fields are, ecs knows only where the game describes them (see Described components, below). No alignment is given: storage starts every component's array 64 bytes aligned, enough for any ordinary C type and SIMD up to AVX-512.
- Components are registered once per process, so any world may hold any of them. Ids are dense from 1 in registration order, and ecs reserves none by name. No module's components have fixed ids: scene and ui register theirs, those `cog.h` leaves out among them, such as the merged row of the mirror (Scene, Instancing), as their plugins are registered, before any world or scene is made; a function for each public one, such as `scene_api->node_component()`, gives its id from then on. A game registers its own after its plugins, so they come after cog's, and the ids are the same on every run that registers the same plugins and components in the same order. Registering is not thread-safe: it is done from `main()` before `cog_run`, or from the update outside a walk.
- A component's bytes are moved with `memcpy` and cog never follows them, but for the strings an entity owns, which a description names, so a component may hold pointers into the game's memory, but none into itself.
- `ecs_api->component_info` gives any component's name and size. Scene's built-in components are public structs in `cog.h` at fixed sizes and offsets, which a binding mirrors (see Scene).
- Data that varies in size lives in resources, such as meshes, animations and texts, or in the game's own memory, named by an id in a component. There is no store for it in the world, but for an entity's own strings (Described components, below).

Storage:

- A world keeps archetype tables: every entity with exactly one set of components sits in one table, with an array per component. Adding or removing a component moves the entity's row to another table, at a drain, a `memcpy` per component.
- A table's rows are split into chunks, each a block of 16 KiB allocated whole and never reallocated. A chunk holds a small header, then the entity ids as a column of their own, then each component's column at a 64-byte-aligned offset; tags have no column. Its capacity is what fits, so a row must fit in one chunk, which caps a component's size at the block less the header and the ids' column, and refuses a creation whose components together do not fit.
- A table's capacity and column offsets are the same in each of its chunks, so a binding knows a component's offset and stride once per table, and a walk needs a chunk's address and its row count.
- Rows `0..count-1` of a chunk are all live, with no holes. An entity leaving a table is replaced by its last row, so a table promises no order, and its order changes only at a drain or a scene update.
- An emptied chunk goes to its world's pool, and a new one comes from it, so a table empties and refills without allocating. An empty table keeps only its component list and the tables it leads to by adding or removing one component. `ecs_api->world_shrink` frees the pooled chunks and the empty tables, moving nothing live.
- A table is found by its sorted component ids, through a hash and the cache of where adding or removing a component leads, so there is no limit on components per entity or per process. A paged index maps an entity's index to its generation, table, chunk and row: one load and a compare.
- The storage is published in `cog/plugins/ecs.h` for a plugin over a world, as scene and ui are, which reads entities one by one where a call through the api per entity would cost too much (see Plugins, No privileged reaches): a world's head, which `ecs_api->world_head` gives, its pending stamps landed, and which stays where it is until the world is destroyed; its index of records, each an entity's table, chunk and row; a table's layout, its components, each column's offset and component's size, and its capacity; and a chunk's head, its row count and versions. `static inline` readers in the header read them with no call of ecs, `cog_world_record`, `cog_record_value`, `cog_table_column` and the rest; ecs alone writes them, but for components' values and the stamps below. A record and a table's chunks are as the world's last call left them, so a plugin reads them between its own calls.

Queries:

- A query is made once and kept: `ecs_api->query_create` takes terms, each a component and its flags. With none the entity must have the component; `COG_TERM_OPTIONAL` lets it lack it; `COG_TERM_WITHOUT` excludes it; `COG_TERM_READONLY` leaves it unstamped; `COG_TERM_CHANGED` and `COG_TERM_REMOVED` observe (see Changes). A term of a component not registered refuses the query, which is then 0. A kept query holds the tables it matches, and a table made at a drain is matched against its world's queries then, so a walk never searches. `ecs_api->query_destroy` frees one; destroying its world frees them all.
- `ecs_api->query_chunks` hands out every matching chunk that holds rows, in one call: an array of `cog_chunk`, each its block, its row count and its table's offsets, the entity ids' first and then each term's, `COG_NO_COLUMN` for a component the table lacks and for an excluded one. A tag's column has size 0, at offset 0, so an optional tag still tells whether the table has it. A term's stride is its component's size. The chunks come in no promised order. A walk is one call per query whatever the number of chunks or entities, and splitting it across job items is handing each a range of the array.
- Every pointer a query gives can be written: cog never sees the writes, only that a chunk was handed out.
- The array and everything it points to stay valid until the world's next drain or scene update, the query's next `ecs_api->query_chunks`, which reuses the array, or the query's or world's destruction. A walk has no end call, so a pointer used past that is the game's bug, not caught. A game never keeps one across frames.
- `ecs_api->entity_read` and `ecs_api->entity_write` give one entity's component, for code that works on a few, such as a player or a camera: a pointer into its chunk, valid as a query's, or NULL for a stale entity or one without it. `ecs_api->entity_write` stamps as a term would.

Changes:

- Each chunk keeps a version per component. `ecs_api->query_chunks` stamps the chunks it hands out, in each term without `COG_TERM_READONLY`, and `ecs_api->entity_write` its entity's: one store per chunk and component, as Unity's Entities stamps a chunk handed out for writing, with no copy kept and nothing compared. Forgetting `READONLY` is never wrong, only slower; writing through a `READONLY` term is the game's bug, and its change is missed.
- The stamps land at the world's next call of any kind, but for taking, recording, discarding and submitting a command buffer, which other threads do, rather than as the chunks are handed out, so every write made while the game held a chunk is seen by observers reading after. A chunk whose `unchanged` byte the game set in its `cog_chunk` is not stamped.
- Change is known per chunk: an observer learns that a chunk's component may have changed, and handles all its rows. A value written back unchanged counts.
- Observers are queries. A query with a `COG_TERM_CHANGED` term hands out only the chunks where such a term's version is newer than at its previous call; its first call hands out all. Each reads at its own pace, so there is no shared window and no reset for the game to place, and a query never sees its own stamps as changes.
- A drain or a scene update stamps every component of a chunk whose rows it changed: rows arriving, by creation or by gaining or losing a component, leaving, or its last row moved in. An addition therefore reads as a change. A set in place, by a buffer's set or set_or_add, moves no row, so it stamps the column it writes alone, as a term does.
- A query with a `COG_TERM_REMOVED` term yields only rows removed: entities that lost that component at a drain or a scene update, by being destroyed too, and matched its other terms just before. Each such query copies the departing rows, their ids and its terms' last values, into a buffer of its own laid out as its terms are, an entity's own string `NULL` among them (see Described components), which `ecs_api->query_chunks` hands out as ordinary chunks and then empties, so its rows wait at its pace across drains. With several `REMOVED` terms, a row losing any of their components counts. A buffer's rows that lacked an optional term come in chunks of their own, where that term is `COG_NO_COLUMN`. A removal query's terms but its excluded ones must fit one chunk's row together, or it is refused. Any number of queries may watch one component. A removal query never walked grows without bound; that is the game's bug. A removed row has no version, so `CHANGED` does not apply to a removal query.
- A plugin stamps what it writes through records itself: it takes a version of its own with `ecs_api->world_take_version` and stamps a chunk's column with `cog_chunk_stamp` or `cog_record_stamp`, which never lower it and land at once, so every query walked before sees the change and none walked after. The node calls and the tree's settle stamp `cog_node` so in each chunk whose links they change, so a `CHANGED` query on it, and the scene update, see a reparent (see Scene, The tree), and so do the scene update's derivations.
- The stamp is always paid, a store per chunk per term; a removal buffer only where a removal query exists.

Command buffers:

- Every structural change goes through a command buffer: creating entities with their components and first values, destroying entities, adding a component with its value, removing one, setting a component's value, and setting it or adding it where it is missing, for threads that may not touch the world. There is no direct structural call: a change wanted at once is submitted and drained on the spot, or, by a plugin whose calls act at once, as scene's and ui's do, recorded into a buffer of its own and applied with `ecs_api->command_buffer_apply`, as a drain would apply it alone, leaving the world's queue as it is and the buffer taken.
- Every command takes arrays, one entity being a count of 1, so a thousand sprites spawn in one call. A creation hands back each entity's real id at once, from an allocator safe across threads, so the id can go into the game's data or another component's value at once; the entity is alive only once drained.
- `ecs_api->world_get_command_buffer` takes a buffer from the world's pool. A buffer is recorded by one thread at a time, so each thread, or each job item, takes its own. `ecs_api->command_buffer_discard` returns one unapplied, and the ids it reserved come free under a new generation.
- `ecs_api->world_submit` queues a buffer, from any thread. `ecs_api->world_drain_buffers` applies every queued buffer, in submission order, each in its recording order, and returns them to the pool; cog never applies one by itself. The game drains where nothing walks the world or renders: its update, or `main()` before `cog_run`. For a deterministic frame the update submits its job items' buffers itself, in item order, before it drains; buffers that background threads submit land in the order they came.
- A command on an entity no longer alive is dropped, and the drain returns how many were, counting each entity of a command's array.
- Each command touches only what it names. Adding a component an entity has does nothing, its value kept, and removing one it lacks does nothing; setting changes values in place, moving nothing, and does nothing to an entity without the component; setting or adding sets the value where the entity has the component and adds it, moving the row, where it lacks it. None of these counts as dropped. An addition whose row would be more than a chunk holds beside its id is left undone, and the drain fails.
- `ecs_api->command_buffer_add_components` adds several components with their values to many entities at once, and moves each entity's row once, whole tables at a time where they can go so, where a command for each component would move it for each. The outcome is what those commands would give: an entity keeps its own value of a component it has, one no longer alive is dropped and counted, and an addition whose row would be more than a chunk holds is left undone, and the drain fails. It is left undone whole, where a command for each component would add those that still fit. A component given twice, one not registered, or components whose row alone is more than a chunk holds refuse the command.
- A drain first lands pending stamps, then applies the buffers: rows move between tables, chunks come and go from the pool, the chunks whose rows changed are stamped, and the removal queries copy the departing rows before their memory is reused.

Threads:

- The world is not thread-safe, and cog guards nothing: no world call may run beside another on the same world, nor beside a walk or a render that reads it. The update's high-priority job items each read and write the chunk ranges the update hands them; a background job changes the world only through command buffers it submits.
- Taking, discarding and submitting a command buffer, and draining, share one mutex per world, so a loader's thread submits while the update records. Draining while a walk holds chunk pointers, or while render reads the world, is the game's bug.

### Described components

A component is bytes to ecs, until its fields are described. A described one can be written to a file or a save and read back, shown to an agent, and copied with a prefab so that its entity fields name the copy's own entities. Decided in [ecs: a component's fields described, so an agent's tools can read and write a world and a game can save one](https://github.com/dvoyni/cog/issues/1995). The words are [CONTEXT.md](../CONTEXT.md)'s: described component, inspected field, kept string, spawn time.

```c
typedef enum turret_aim { TURRET_NEAREST, TURRET_WEAKEST } turret_aim;

typedef struct turret {
    turret_aim aim;
    float      range;
    cog_vec2   muzzles[2];
    cog_entity barrel;     // of the same prefab
    cog_prefab bullet;
    float      heat;       // worked out each update
} turret;

static const cog_field turret_fields[] = {
    COG_FIELD_ENUM(turret, aim, "nearest", "weakest"),
    COG_FIELD_FLOAT(turret, range),
    COG_FIELD_VEC2(turret, muzzles),   // an array: its count comes from the struct
    COG_FIELD_ENTITY(turret, barrel),
    COG_FIELD_PREFAB(turret, bullet),
};
static const cog_field turret_inspected[] = {COG_FIELD_FLOAT(turret, heat)};
static const turret turret_default = {.range = 4};

turret_component = ecs_api->component_register("game.turret", sizeof(turret));
ecs_api->component_describe(turret_component, &(cog_component_desc){
    .fields = turret_fields, .field_count = 5,
    .inspected = turret_inspected, .inspected_count = 1,
    .default_value = &turret_default});
```

- **A table of rows, plain data,** given once with `ecs_api->component_describe`: each row a field's name, its offset, the size of one item, how many there are and its kind. The offset is the compiler's, so padding and the rows' order do not matter. ecs keeps the pointers and copies nothing, so the tables, their names and the default value last until the process ends, as `static const` ones do. `ecs_api->component_get_desc` gives a component's description back to whoever holds its id, and `ecs_api->component_find` the id of a name, as a file has it.
- **C and C++ have a macro for each kind,** `COG_FIELD_*`, which fills the row from the struct and refuses a field of another C type as it compiles, where the compiler can tell: C's takes any struct but those the other macros take for a resource's handle, and MSVC's C any type for an enum, which it tells from no other. `zig build check-headers` builds a row that each check refuses, in C and in C++. In C a table with an enum's or bits' names stands at file scope. Zig makes the table from the struct (see The binding, in A game in Zig), and a binding for another language makes its own, or its game fills the array by hand.
- **What is declared is what is kept.** A field in no table is in no file and no save, and nothing is logged of it: a voice, a pointer of the game's own, a scratch value. A component never described is in none. A tag is described by an empty desc, `{0}`, so that files hold it.
- **An agent's tools read and write by it:** of a described component they show every field, and change those of its main table; of one not described they tell only that an entity has it (see A world, in MCP). So a game describes its components for its files, its saves and an agent at once.
- **Inspected fields** are a second, optional table of the same rows: what an agent's tools may read, and no file or save ever holds. They are for what is worked out again each update, as what scene and ui derive is, and for a game's scratch values. A component whose fields are all inspected is in no file. An entity field there is not pointed at a copy's own entities, so one the game fills belongs in the main table.
- **A default value** of the whole component may stand beside the tables, zeros where there is none. Whatever a file or an old save does not say takes it: a field left out, one not declared and an inspected one.
- **Every entity field a game fills is declared.** A copy needs it as much as a file does: one left out keeps the prefab's own id in every copy, which names nothing alive.
- **The parent:** one entity field of the process is marked as "this is my parent", by `COG_FIELD_PARENT`, from which ecs knows what is below an entity in a prefab. scene marks `cog_node.parent`; a game without scene may mark a field of its own. It stands in the main table, by itself, in no array and no nested struct.
- **The next sibling:** another entity field of the process is marked as "this comes after me below our parent", by `COG_FIELD_NEXT_SIBLING`, from which a world's save has children in their tree's order. scene marks `cog_node.next_sibling`. It stands in the inspected table, since scene links it and no file or save holds it, of the component that has the parent, by itself, in no array and no nested struct. A game without scene may leave it out: children are then written in the order they were made.
- **Refused,** `ecs_api->component_describe` returning false and the last error saying why: a component not registered, or described already; a row with no name, or that reaches outside the component, or outside the nested struct whose table it is in; two rows of one name, in one table or across both; a form without its label, its `make`, its `read` or its size; a second parent, or one that stands elsewhere than the main table by itself; and a second next sibling, or one that stands elsewhere than by itself in the inspected table of the parent's component.
- **Five names are taken,** `entity`, `name`, `prefab`, `part` and `of`, which a prefab's file uses beside components' names, so `ecs_api->component_register` refuses them.

The kinds, by what the field is in C and how it is written in a file. An array of any of them is a JSON array of that, `muzzles` above being `[[0, 1], [0, -1]]`:

| Macro | The field | In a file |
|---|---|---|
| `COG_FIELD_FLOAT`, `_DOUBLE` | `float`, `double` | a number; a `double` reads back exactly |
| `COG_FIELD_INT8` to `_INT64`, `COG_FIELD_UINT8` to `_UINT64` | the integer of that width | a whole number, exact |
| `COG_FIELD_BOOL` | `bool` | `true` or `false` |
| `COG_FIELD_VEC2`, `_VEC3`, `_VEC4`, `_QUAT`, `_MAT4`, `_RECT`, `_INSETS` | the math type of that name | an array of its numbers, in the struct's order: `[0, 1, 0]` |
| `COG_FIELD_COLOR` | `cog_color` | `"#ffcc00"`, or `"#ffcc00ff"` with its alpha |
| `COG_FIELD_ENUM` | an enum, or an integer of any width that holds one | its name; the names given are those of 0, 1 and so on, `NULL` where a value has none |
| `COG_FIELD_BITS` | an integer of bits, or an enum of them | a list of names, `["left", "top"]`; the names given are those of the lowest bit and on |
| `COG_FIELD_ENTITY`, `COG_FIELD_PARENT`, `COG_FIELD_NEXT_SIBLING` | `cog_entity` | the number the entity has in that file, or `null`; the next sibling is in none |
| `COG_FIELD_RESOURCE` | the handle of any resource but a prefab, whatever its type | its id's string, or `null` |
| `COG_FIELD_RESOURCE_FORM` | the same | written in place, as a text is (see A prefab's file), or its id's string, or `null`; a save writes an id where there is one |
| `COG_FIELD_PREFAB` | `cog_prefab` | its id's string, or `null` |
| `COG_FIELD_STRING_REF` | `const char *`, shared | a string, or `null` |
| `COG_FIELD_STRING_COPY` | `char *`, the entity's own | a string, or `null` |
| `COG_FIELD_SPAWN_TIME` | `float` | in a save, how many seconds ago it was (see A world's save); never written in a prefab's file, whose loader passes it over |
| `COG_FIELD_STRUCT` | a struct with a table of its own | an object of its fields |

- **A value or a bit with no name** is written as its number and read so, a bit as its own value among the names, `["disabled", 64]`: a game's own states in `cog_ui_element` are so. Names outlive a reordering, so a table names what it can.
- **A resource needs one kind,** since core turns any managed handle into its id and back, so ecs names no module's types. A handle that is no resource, as a `cog_voice` is, is not declared: nothing tells them apart. A prefab has a kind of its own, since a file loads the meshes it names and not the prefabs, and a load with those named has to find them.
- **cog's own components are described in C, always,** as scene, ui and mesh_anim are registered, for every language. What the game writes is in the main tables and what scene and ui derive in the second. Of `cog_node` the parent alone is in the main table, and its other links in the second, since scene makes them. Their defaults: a transform of scale 1 with no turn; visible, on layer 1; a white sprite, a white text and a white tint; an animation's two tracks at speed 1; each motion a character plays at a weight and a speed of 1, by mesh_anim's own table; and zeros elsewhere, a colour among them where 0 already means white. A sound emitter, its one field a voice, is not described, and an input's `allow` with its payload is declared nowhere, so what loads either gives them again. The components `cog.h` leaves out are not described either.
- **A module tells what it derived.** Some components a game sets are also given by a module: scene gives an entity that shows a sprite or a text its `cog_mesh` and `cog_material`, and ui gives an element its `cog_sprite` or `cog_text`, its `cog_clip`, its `cog_material` and a copy of the instance component that material names. Their tables cannot tell whose a value is, and one saved would be taken for the game's as it loads: ui would never remove it.
  - **A module, or a game, gives ecs a function,** `ecs_api->derived_check_register`, once, as its plugin is registered, which says whether it put a component on an entity itself. Several may answer for one component, as scene and ui both do for `cog_material`, and any one's yes is enough. ecs so names no component of theirs.
  - **scene claims** the mesh and the material it gave an entity that shows a sprite or a text, and not one of the game's own there. **ui claims** what its mark on the element says it gave, and **terrain** the material it gave an entity that shows one. Each answers by its last update, and scene of a text's mesh only until the scene is destroyed, which takes that mesh.
  - **What is claimed is in no save,** and `ecs_api->component_is_derived` asks it for anyone, such as an agent's tools, which show it and refuse to change it. `cog_prefab_serialize` asks nothing, since a prefab is in no world.
  - **What it costs:** a frame pays nothing, since the functions are called only as something asks.
- **What it costs:** cog's own tables take a web game 5.6 KB more, 1.8 in gzip, and the code that takes and checks them 2.8 and 1.3 (see Prefabs, What it costs). A frame pays nothing: where a component's entities, prefabs, spawn times and own strings are is listed once, as it is described, and its tables are read again only as a file is read or written.

Strings in a component, decided with the spawn time in [prefab: what copies share, and what each has of its own](https://github.com/dvoyni/cog/issues/2148):

- **A shared one,** `const char *`, `COG_FIELD_STRING_REF`: a literal, or what `core_api->string_keep` gives, which keeps one copy of each distinct string until the game exits, as resource ids are kept, and gives the same pointer for equal ones, from any thread. A copy has the same pointer, and nobody frees it. There is no count of who uses one, since ecs cannot see a write through a pointer into a component. What a file holds goes through it. `cog_ui_name` holds one.
- **An entity's own,** `char *`, `COG_FIELD_STRING_COPY`: every command given a component with one copies its characters as it copies the value, so a literal may be given, and `NULL` stays `NULL`. Each copy of a prefab has characters of its own. cog frees them when the entity is destroyed or loses the component, when a command sets it again, and when the world, the prefab or a discarded buffer that holds them goes. `ecs_api->string_set(&player->name, "Bob")` changes one. Writing the pointer itself loses the old characters, and ecs later frees what was written, so a literal, or a whole value read from another entity, is never written into a living one; a command takes both.
  - **Each belongs to one value.** Recording a command copies the characters into its buffer, so what was given is the caller's again as the call returns. The drain gives them to the entity's row with the value, with no second copy, and they move with the row from table to table. Those of a value no row takes are freed as the drain passes it: one for an entity no longer alive, one added where the component is already there, one set where it is not, and one whose row would not fit. A copy of a prefab whose root is given the component takes the given strings, and none of the prefab's.
  - **A removal query's row has `NULL` there,** whatever the entity had: the row may be read long after its characters were freed, or while they are still a living entity's. A game that needs the last one keeps it itself, or reads it before it records the removal.
  - **It is the field's in either table,** and in an array or a nested struct too. The component is described before any command names it, or the description is refused, since ecs would free strings it did not copy.
- **There is no kind for a `char` array,** and a component with no string of its own pays nothing for those that have one: a table knows whether any of its components has one, and looks no further where none has.

The spawn time:

- **A field of the kind `COG_FIELD_SPAWN_TIME`** is filled by ecs with the world's time as its component comes onto an entity, by a creation, an addition or a copy, as the drain applies it, whatever value was given. A later set by command keeps what it is given, and so does a component that is there already as its entity gains or loses another. No prefab's file holds it; a save holds how long ago it was, and a component that a save's reading recorded takes the world's time less that as the drain applies it (see A world's save). It stands in the main table, also in an array or a nested struct, and its component is described before a world's first entity with it, since a table of entities learns once whether it has any: one with none pays nothing.
- **A world has a time,** one number of seconds, `ecs_api->world_set_time` and `ecs_api->world_get_time`, 0 until set. scene sets it to its clock as it is made and at each `scene_api->update`, so an entity drained between two updates has the time of the last, which scene draws until the next; a game without scene sets it itself.

### Prefabs

A prefab is entities with their components' values, kept outside any world under one root, from which a game puts copies into a world: a turret, a bullet, a menu's row, or a whole level. It is a resource, `cog_prefab`, made in code, by a loader or from a file of its own. Decided in the map [cog: prefabs, a set of entities kept as a value and put into a world as often as a game asks](https://github.com/dvoyni/cog/issues/2116). The words are [CONTEXT.md](../CONTEXT.md)'s: prefab, copy, part.

```c
cog_command_buffer buffer = ecs_api->prefab_get_command_buffer();
cog_entity base = record_turret(buffer);                          // the function that puts a turret into a world
cog_prefab turret = ecs_api->prefab_create(core_api->new_resource_id(), buffer, base);   // base is its root
```

Making one:

- **It is recorded by the commands that make living entities,** into a buffer that belongs to no world, `ecs_api->prefab_get_command_buffer`, from `main()`, the update or a loader's thread. Every command works on it, so a function that records entities into a world's buffer works on a prefab's unchanged.
- **`ecs_api->prefab_create(res, buffer, root)` closes it,** once and for good, and takes the buffer, whether it succeeds or not. `res` is an id's handle in a loader, or one from `core_api->new_resource_id` for a prefab the game makes and destroys with `ecs_api->prefab_destroy`. A buffer not wanted is let go with `ecs_api->command_buffer_discard`. It is neither submitted to a world nor applied at once: both refuse it, as `ecs_api->prefab_create` refuses a world's.
- **An entity may have a name,** `ecs_api->command_buffer_set_entity_name(buffer, entity, name)`, copied. Names are the prefab's alone: copies in a world carry none, and on a world's buffer the call does nothing, so one function records for both. Names may repeat.
- **What is below an entity** ecs reads from the field marked as the parent, and so names no tree and no scene. A prefab of a single entity needs none.
- **It fails** where the root is not one of its entities, where an entity is neither the root nor below it, where parents go round, and where a described entity field names an entity that is not the prefab's: the log names the entity, and for a field the component too. A loader's id then fails. A field of a component not described cannot be checked.
- **It never changes** once made. Its entities are in no world, so a call that changes a world at once, such as `scene_api->node_set_parent_after`, does nothing on them, as on any entity that is not alive there. Their ids are unlike any living entity's and any other prefab's, and those given while recording stay good for asking. Loaded again it has new ones, so a game finds them by name again.
- **It is a game's own values and no more.** What scene and ui derive does not belong in one: nothing checks it, and it is worked out again for each copy. Of `cog_node` it holds the parent alone.

Two kinds of reference in a component:

- **An entity, `cog_entity`,** names one of the prefab's own entities or none, never another prefab's and never a living one. A target in the world is set on the copy, by an ordinary command. In a copy it names the copy's own entity, in nested structs and arrays too, in a game's components as in cog's.
- **A prefab, `cog_prefab`,** names another one whole, as a turret its bullet. The handle is had without loading anything, `core_api->resource_id("bullet.prefab.json")`, and holding it loads nothing. One prefab cannot point at a part of another: that part is a prefab of its own.

What a game asks of one:

- **An entity by its name,** `ecs_api->prefab_find(prefab, below, name)`, in the whole prefab, or below one of its entities, that one left out: the first in tree order, a parent before its children and siblings in the order recorded, or `{0}`.
- **A value,** `ecs_api->prefab_read(prefab, entity, component)`, with no copy made: a pointer valid while the prefab is there, `NULL` where the entity lacks the component. `{0}` stands for the root, which need have no name.
- **Its state,** `ecs_api->prefab_get_state`. It may be ready before its meshes are, which then show as they come.

Copies:

```c
cog_component given[] = {scene_api->node_component(), scene_api->transform_component()};
const void *values[] = {nodes, transforms};                       // one of each for every copy
cog_entity barrel = ecs_api->prefab_find(turret, (cog_entity){0}, "barrel");
bool made = ecs_api->command_buffer_instantiate_prefab(buffer, &(cog_prefab_copies){
    .prefab = turret, .count = 100,
    .components = given, .values = values, .component_count = 2,  // on each copy's root, over the prefab's own
    .roots = roots,                                               // 100 ids
    .parts = &barrel, .part_count = 1, .part_ids = barrels});     // each copy's barrel
```

- **One command makes any number,** `ecs_api->command_buffer_instantiate_prefab`, recorded by any thread into its own buffer, a world's or another prefab's, and gives the ids at once. A copy has every entity and every value of the prefab, siblings in the order they were recorded. It is alive once drained, as any creation is, and tied to the prefab no longer: it is made to differ by ordinary commands on its ids, in the same buffer or later.
- **Components given** go to each copy's root, one value for each copy. A given value replaces the root's whole component, and one the root lacks is added. So the root's parent and transform are two components among any others, and ecs names neither. To keep the prefab's scale, a game reads its transform with `ecs_api->prefab_read` and changes the position. With no parent given, the copy's root is a root of its world.
- **What comes back** is each copy's root, in `roots`, and the parts the game names in `parts`, in `part_ids`, copy by copy in the order asked. A game's own component finds its parts by its entity fields; naming them is for a prefab with no such component, as a model.
- **A part alone:** `from` names one of the prefab's entities, and then it and all below it are copied and nothing else. It is the copy's root, and takes what is given. A field naming an entity left out becomes none, and so does the id of a part outside what is copied. `{0}` is the whole prefab, so a game looks at what `ecs_api->prefab_find` gave before it copies from it.
- **One prefab inside another** is a copy recorded into the outer one's buffer, whose entities are then changed, added to and removed from by ordinary commands. The inner names come with it, and the outer one, once closed, needs the inner one no more. An entity destroyed there must be named by no field of another, or closing fails, as with any the outer one recorded.
- **The command holds the prefab** until it is applied, so one unloaded in between still makes its copies. A discarded buffer lets go of it and of the ids.
- **A prefab not loaded** makes nothing: the call gives no ids, logs nothing and returns false, and starts loading it as a get does, so a later call works. One that failed returns false too. So does a call that is wrong, as with a component not registered, a `from` that is not the prefab's or a root's row more than a chunk holds, and that one is logged. Once the prefab itself is made, copies work while its meshes are still loading.

Loading ahead:

```c
ecs_api->prefabs_load(&level, 1, true);   // true: and every prefab it names, and those they name
if (ecs_api->prefab_get_state(level, true) == COG_RESOURCE_READY) start_level();
ecs_api->prefabs_unload(&level, 1, true);
```

- **`ecs_api->prefab_get(id)`** loads one by its id, as any get does, and `core_api->resources_load` works on it as on any id. `ecs_api->prefabs_load` takes handles, which a component holds.
- **With `recursive`,** ecs reads what each prefab names in its described fields as it arrives, and loads those, each once, so prefabs that name each other, or themselves, are no trouble. The state so asked is pending while anything reached is, then ready, or failed where any failed. For a prefab made in code only what it names is loaded. So asked of one loaded without it, the state counts one named that is not loaded as failed, as core's states do.
- **An unload with it** lets go of exactly what that load reached; what something else holds stays. It may come at any moment: while the load is still arriving, after a prefab it reached has failed, or after the one given, made in code, was destroyed. While it is arriving, a worker may be loading one more at that moment: it lets go of that one itself, right after, so for that long its state may still read pending.
- **How it is followed:** a prefab keeps the prefabs it names, listed once as it is closed. A recursive load is a record of what it has reached, each held once in core, which a background job item of its own adds to as prefabs arrive, on a worker, or on the main thread each frame where there are none. It is no loader's work, so what is named becomes no dependency, which could not form a cycle. The item ends once all has arrived or failed. Between one prefab's arrival and the loading of those it names, `core_api->on_resource_progress` may say that all is loaded, so a game asks the state.
- **Both are called by the game and not by a loader,** where what they load would become the loading id's dependencies.

What copies share, and what is the game's:

- **A copy has the prefab's values, and so shares every resource:** meshes, materials, sprites, texts, animations and prefabs. cog makes nothing for a copy and calls nothing back, but for an entity's own strings and the spawn time (see Described components). A pointer in a game's component is copied as it is.
- **What must be a copy's own is the game's:** it makes the thing, sets it on the copy by an ordinary command, and destroys it.
- **A label** is a `cog_gfx_text`, shared by all copies, so one that differs in each gets a text the game makes, by `parts` and a set. A label ui wraps is wrapped to one width, so elements of different widths do not share one.
- **A sound emitter does not belong in a prefab:** all copies would move one voice. ecs cannot refuse it. The game plays a voice for each copy and adds the emitter.
- **An animation** plays from when the copy appears, whatever scene's clock says (see Time and animation, in Scene), and **an input** has its own string (see Text fields, in UI).
- **A prefab keeps none of its resources loaded.** A file's loader holds them, as its id's dependencies; the game holds those of a prefab made in code. Unloading a prefab leaves its copies in their worlds, and they stop drawing where their meshes went with its file.

What it costs:

- **The copying is small beside scene's first update after it.** `zig build bench-prefabs`, by hand, times both (`bench/prefabs/`). Its aims came from the research, on [copies](https://github.com/dvoyni/cog/issues/2144) and on [scene's update](https://github.com/dvoyni/cog/issues/2152), and none is a test. As built, in ms, the least of several runs, in a new world:

  | | Aim, native | Native | Aim, web | Web |
  |---|---|---|---|---|
  | 1000 copies of 50 entities, recorded and drained | about 0.5 | 0.42 | about 0.7 | 0.63 |
  | scene's first update after | about 5 | 4.1 | about 8 | 8.2 |
  | the update after that | | 0.02 | | 0.04 |
  | one copy of 5000, recorded and drained | | 0.05 | | 0.06 |
  | scene's first update after | | 0.4 | | 0.8 |

  That is on Linux on a Ryzen 9 7950X3D, the web in Chromium. A run while other builds kept the machine busy gave a fifth more at its least, and twice as much at its median. Where scene's memory is there already, its first update of the 1000 takes 7.8 ms on the web. By a creation an entity, before any of this, the same 1000 took 4.2 ms natively, and scene's first update after them 13.3, and 28.2 on the web.
- **A prefab's values are kept packed,** by set of components, so one of 10 small entities takes about 2 KB and not a chunk for each table.
- **On the web** there is no limit on what prefabs weigh, being core, and they are kept small. A game with scene and ui and no prefab's file, its plugins listed, has 45.8 KB more in `game.wasm` than before all of this, 14.4 in gzip; one with ecs and neither scene nor ui 31.6 and 10.0. Registering the loader of prefabs' files adds 18.4 and 6.9, and calling `cog_prefab_serialize` 9.7 and 4.0. Part by part, each measured as its change came in:

  | In a game with scene and ui | KB | In gzip |
  |---|---|---|
  | several components added at once, and scene's first update by them | 4.8 | 1.7 |
  | components described, ecs's part | 2.8 | 1.3 |
  | cog's own components' tables | 5.6 | 1.8 |
  | a prefab recorded, closed and asked | 9.2 | 2.6 |
  | copies, of a part and into another prefab too | 5.7 | 2.2 |
  | prefabs loaded ahead, with those they name | 5.3 | 1.4 |
  | strings, kept or the entity's own | 3.5 | 1.2 |
  | the spawn time | 1.8 | 0.4 |
  | a loader's wait | 1.3 | 0.2 |
  | an input's own string and the text ui makes of it | 3.6 | 1.3 |
  | the form of a text, which scene's and ui's tables point at, file or none | 2.8 | 0.6 |
  | closing for a file that lost some of its entities | 0.9 | 0.2 |
  | JSON written by one writer, and a component's items listed by one walk | -1.4 | -0.5 |

  | And with the loader of prefabs' files | KB | In gzip |
  |---|---|---|
  | entities and their components' values, an exact `double`'s reading among it | 10.1 | 4.3 |
  | another prefab copied in, its parts changed | 5.2 | 1.6 |
  | resources and strings | 1.3 | 0.5 |
  | what is wrong warned of and skipped | 2.0 | 0.9 |

  Those are kilobytes of 1000 bytes, in ReleaseSmall, by `gzip -9`, of the `minimal` example with its plugins listed. What is alike in two parts packs once, so the parts do not add up exactly in gzip.

### A prefab's file

A prefab may have a file of its own, `*.prefab.json`, written by hand, by an agent or by a tool. Decided in [prefab: a file of its own, in JSON, what it holds and how it is read](https://github.com/dvoyni/cog/issues/2149).

```json
[
  {"entity": 1, "name": "turret",
   "cog_transform": {"position": [0, 0, 0]},
   "game.turret": {"aim": "weakest", "range": 6, "barrel": 4, "bullet": "bullet.prefab.json"}},
  {"entity": 2, "prefab": "turret.glb", "cog_node": {"parent": 1}},
  {"entity": 3, "part": "barrel", "of": 2, "cog_material": {"id": "materials/gold"}},
  {"entity": 4, "part": "barrel_tip", "of": 2},
  {"entity": 7, "cog_node": {"parent": 1},
   "cog_text": {"text": {"font": "fonts/ui.ttf", "string": "Turret", "style": {"size": 0.3}}, "color": "#ffcc00"}}
]
```

- **Its loader is registered by a function of its own,** `cog_prefab_loader_register()`, which `cog_plugin_register_builtins` calls. A game that lists its plugins leaves it out, and carries neither it nor, by it, the JSON reader. It names no module's components: scene's and ui's are to it what a game's are.

The form:

- **A flat array of the entities,** each an object from its components' names to their values, as ecs holds them, children not nested in their parents. One prefab a file.
- **`entity`** is the entity's number in the file, a whole number from 1, unique, gaps allowed. Entity fields hold these numbers, or `null`, and may name one further on. **`name`,** optional, is its name for `ecs_api->prefab_find`.
- **The parent is a component's field like any other.** The root is the one entity with no parent. Siblings keep the array's order.
- **Values** are written as the table above says. A field left out has the component's default, and a tag is `{}`. A spawn time, which a save writes, is passed over with no warning. A resource named is loaded as the file's dependency; a prefab named by a field is not loaded. An array of fewer items than the field leaves the rest as they are. What is written twice, a component or a field, is read over what was there, so the last stands.
- **Every entity has its number,** and its components fit one row of a chunk, else the load fails, as it does for a file with no entity.
- **What it costs:** a file of 1000 entities, 179 KB, each with a name, a node, a transform and a sprite, takes about 2 ms natively, read whole by one job item. The loader with the reading of a component takes a web game that registers it 18.4 KB more, 6.9 in gzip, an exact `double`'s reading among it (see What it costs, in Prefabs); the rest of the JSON reader is there already where gfx is.

Another prefab inside:

- **`prefab`** makes the entity a copy of that one, from a model or a file, and the components beside it change the copy's root. The file's own root may be such a copy, which is how a game puts its components on a model.
- **`part` and `of`** give a number to an entity inside a copy, found by its name below the entity numbered `of`, that one left out, since the name alone lasts when a model is exported again. Components beside it change it, fields may name it, and other entities may be its children. `of` may itself be a part, for a name that repeats. Either may stand before the other in the array. One part has one number: two entries that find the same entity fail the load.
- **Only the fields written change,** so a model moved keeps its scale. A component the entity lacks is added, its other fields at their defaults, and `null` for a component removes it. A whole entity is not removed, only hidden. A `name` beside either renames the entity in this prefab; left out, it keeps the one it has.
- **The loader waits for it,** by `core_api->resources_wait` (see Resources), and only for the prefab itself, not for its meshes. Of two files that copy each other in, the one whose wait would close the cycle fails, as any cycle of dependencies does, and the other loads without it, warned of as any prefab inside that failed: which of the two fails depends on which was loaded first. Two that name each other by a field load.
- **The file is read again once they are there,** since an unload drops the wait with no call, so the loader keeps nothing for it. Each copy is a command of its own, and its place among its siblings is its entry's in the array.
- **What a component changed in part keeps** is the copy's: an entity field not written names the copy's own entity, and an own string is the outer prefab's.
- **What it costs:** a file of 1000 copies of a prefab of 5 entities, 85 KB, each given a parent and a component of its own, takes about 1.4 ms natively, 0.3 of it before the wait.

A resource in place:

- **A label keeps its words:** where a text's id would stand, its font, string and style are written, as in `cog_text` above, and the loader makes the text under the file's own id, `"turret.prefab.json#text/0"`, numbered as they come. All copies share it, and unloading the file takes it along. The string is taken as written: a translated game keeps its string key in a component of its own and sets the text.
- **ecs names nothing of gfx's for it.** The field's row, `COG_FIELD_RESOURCE_FORM`, points at a `cog_resource_form`: a label for the id, a table of what the resource is made from, and two functions, one that makes it and one that reads it back. One that cannot be made fails the load at its line, and one that fails later fails the prefab, as any sub-id does (see Resources), but for a text whose font fails, which draws nothing (see Fonts). scene and ui give one for their texts, and any plugin or game may give one for a resource of its own.

What is wrong in one: an older file still loads in a changed game, and a file that wraps a model loads after the model is exported anew.

| | What happens |
|---|---|
| a component not known, not described or with inspected fields alone; a field not known, but for a spawn time | warned of and skipped |
| a value of the wrong kind, a number out of its range or a vector of another count among them; a name an enum lacks | warned of; the field keeps its default, or in a copy the inner prefab's value, and what is beside it is read |
| such an item of an array, or of a list of bits; an array's items past the field's | warned of and skipped alone |
| a component whose value is no object | warned of; the entity has it at its default, or in a copy as the inner prefab has it |
| a field naming a number that is not there | warned of; the field is none |
| a part the prefab inside no longer has | warned of and skipped, with the parts and all else below it, and fields naming any of them are none |
| a parent that is not there | warned of; the entity is dropped with all below it, copies and parts among them, and fields naming any of them are none, wherever they stand |
| a prefab inside that failed to load | warned of; the entity has what the file gives it alone, and its parts are not there |
| two files that copy each other in | the one loaded second, whose wait would close the cycle, fails with the cycle logged; the other is warned of it as of any prefab inside that failed, and loads |
| a mesh or an image that is missing | it fails by itself, and the prefab loads |
| a label's font that is missing | the font fails by itself, an error names the label's text, which draws nothing, and the prefab loads |
| a label with no font written, or one that is no string; a resource in place where the field takes none | the load fails |
| no JSON, or no such array; a number used twice; no root, one dropped among them, or two; parents that go round; `part` without `of`, or beside `prefab`; an `of` that names no entity, or one that is no copy nor a part, or that goes round; two numbers for one part | the load fails |

- **A warning names the file and the line,** `level.prefab.json: line 6: game.turret has no field "rnage"`, and so does a failure where there is a line. They come in the file's order.
- **One cause is warned of once, where it stands.** A number that is not there is warned of at each field that names it, so 1000 entities naming one log 1000 lines. An entity dropped, a part the model lacks and a prefab inside that failed are warned of at their own entry alone: 1000 entities below one of them, or naming it, log nothing more.
- **What it costs:** a warning costs its line in the log, the file's lines being counted once for all of them: 1000 warnings add about 0.6 ms natively to the 2 ms of such a file.

A changed file:

- **A loaded prefab never changes under a running game.** `core_api->resource_reload` keeps it, as it keeps any resource still alive, and with it its entities' ids, so a device loss, which makes a model's meshes again, leaves them good.
- **To see an edited file, a game unloads the prefab and loads it again,** once nothing else holds it. New copies are of the new one, those there stay as they are, and parts are found by name again, their ids being new. Files watched and reloaded as they change stay in the Roadmap, for every resource at once.
- **Reloaded instead of unloaded first, a file changed to hold fewer resources in place fails its id,** since a reload must create again every sub-id the load created (see Resources): `core_api->resource_reload` is for a file that is as it was.

Writing one:

- **`cog_prefab_serialize(prefab)`** gives the file's JSON as a string, which the caller frees with `core_api->free` and puts where it likes. A tool, or an agent's script, records a prefab by the usual commands and writes it out so.
- **Every described component is written with every field of its main table,** by the names the loader takes, but the spawn times. Loaded again it is the same prefab: its entities, their order, names, values, references, strings and labels. What was a copy of another prefab comes out as ordinary entities, since a prefab does not know where they came from.
- **A resource** whose row has a form is written in place, even where it has an id, since that id may be of the file it came from; any other by its id. One with neither, as a mesh made in code, is written as `null`, with a warning naming the entity and the field. So is the font of a label where the game made that font in code, and such a file does not load, since a label in place needs its font: a prefab meant for a file has its fonts by their ids.
- **NaN and an infinity,** which JSON lacks, are written as 0 and as the largest number of the field's type, each with such a warning, so that the file still loads.
- **It is made to be read and compared:** a line for each entity, with its number and name, and one for each of its components, a long one going on in lines of about 100 characters. Entities are numbered from 1 in tree order, and the same prefab gives the same text each time.
- **It is a plain function,** carried by its callers alone. A world's save writes its entities by the same code, and a save of one entity with all below it is such a file (see A world's save).

- **What it costs:** 1000 entities, 260 KB, each with a name, a node, a transform and a sprite, take about 4 ms natively. A web game that calls it takes 9.7 KB more, 4.0 in gzip, in ReleaseSmall, 4.3 and 1.5 of it the JSON writer, measured by building the `minimal` example with a call and without.

One component read or written by itself:

- **`cog_component_read_json`** reads one component's value from a JSON object by itself, by the code that reads a prefab's file, and is there where that loader is left out. A loader of another format calls it, as glTF's does for what an artist wrote on a node. The caller gives the value as it stands, its default or a copy's, over which only the fields written go, and says what an entity field's value names in its file, but for `null`, which is none in any, and where a warning goes. What a field cannot take is warned of and skipped there as in a prefab's file.
- **In no loader,** it makes a resource written in place where the caller gives `keep_made` in its `cog_component_reading`: under a handle of its own, of `core_api->new_resource_id`, told to `keep_made` before the reading returns, the caller's to destroy. One that cannot be made is warned of and the field is none, and a resource named is held as by a get, all as in a world's save. The number that `cog_component_write_json` writes for a resource with no id is there a value of the wrong kind. Without `keep_made` it is as a loader needs it: with no id being loaded, a resource in place fails the reading.
- **`cog_component_write_json`** is its partner: one component's value written as one JSON object into JSON the caller is writing, the fields of its main table or, where asked, its inspected ones. The caller gives the value, as `ecs_api->entity_read` or `ecs_api->prefab_read` does, writes what an entity field names by a function of its own, but for `{0}`, which is `null`, and gives the time a spawn time's age counts to. It returns false, with nothing written, for a component not described or with no field in that table, but for a tag, which is `{}` in the main one. It is in an object file of its own, over the code that writes a prefab's entity, and carried by its callers alone.
- **It writes for one who looks, not for a file,** so it differs from a prefab's file and a save, and warns of nothing:
  - a resource whose row has a form is written in place even where it has an id, and by its id only where its form cannot tell;
  - a resource with no id is its number, as cog's log writes it, `"0x0000000100000005"`;
  - NaN and the infinities are `"NaN"`, `"Infinity"` and `"-Infinity"`;
  - a spawn time is its age, how many seconds ago it was.

  Read back over the component's default, what it wrote gives the same value, a resource in place made anew, but for the last three, which `cog_component_read_json` does not take.

### A world's save

A game writes its world, or some of its entities with all below them, as one JSON value beside data of its own, and reads it back into a world, its own components beside cog's. A player's save comes first of all, one that still loads once the game is updated; a level is a prefab's file already. Decided in [ecs: a world saved and loaded](https://github.com/dvoyni/cog/issues/2150). The word is [CONTEXT.md](../CONTEXT.md)'s: save.

```c
// {"version": 3, "score": 120, "world": [...]}
cog_json_writer out = {};
cog_json_writer_begin_object(&out, NULL);
cog_json_write_int64(&out, "version", 3);
cog_json_write_int64(&out, "score", score);
cog_world_write_json(&out, "world", world, &(cog_world_writing){.unsaved = unsaved_tag});
cog_json_writer_end_object(&out);
fs_api->close(fs_api->write("saves/quick.json", (cog_bytes){out.ptr, out.size}));   // the data is copied
core_api->free(out.ptr);

// and back, inside the loop that takes the file's fields; new_world is empty
if (cog_json_is_equal(name, "world")) loaded = cog_world_read_json(new_world, &in);

// after the loop
if (cog_json_close(&in) && loaded.state == COG_RESOURCE_READY) ecs_api->world_submit(new_world, loaded.buffer);
else ecs_api->command_buffer_discard(loaded.buffer);   // nothing for {0}
```

- **cog gives and takes text alone.** It writes no file, names none and keeps no list of saves: the text goes where the game puts it, most often into a file of its own with its score, its settings and the time played.
- **Two plain functions,** `cog_world_write_json` and `cog_world_read_json`, in `cog/plugins/ecs.h`, each in an object file of its own and carried by its callers alone. The first shares the code that writes a prefab's entity, and with an agent's tools the one that lays out the world's tree, `src/ecs/world_tree.c`; the second is the reader of a prefab's file, recording into a world's buffer instead of a prefab's.
- **Its form is a prefab's file's** (see above): a flat array of entities, each with a number of the file's own and its components by their names. It has any number of roots, where a prefab's file has exactly one. It is written with no spaces, as all that a `cog_json_writer` writes. There is no form in bytes: one comes only if a real game's save proves too slow or too big.
- **A save of one entity is a prefab's file:** one root, with all below it. Put into a file `*.prefab.json` by itself, it loads as one.

What is written:

- **The whole world, or the entities the game lists,** in `entities`, each with all below it: a room, or the player alone. `entities` left `NULL` is the whole world, those outside the tree too; a list of none writes `[]`. One listed twice, or below another listed, is written once, and a dead id is skipped.
- **Left out is an entity with the component the game names,** `unsaved`, most often a tag of its own, and all below it, in a list too, even where what has the tag is above the one listed. One tag on the HUD's root leaves out the HUD. A query is not taken instead, since it would miss the children a prefab made.
- **Every described component, with every field of its main table,** as `cog_prefab_serialize` writes them, NaN and an infinity too, but for what is said below of texts and spawn times. What is not described is not there, nor is what a module derived (see Described components).
- **A field naming an entity that is not written is `null`,** with no warning, whether that one is dead, left out or not listed. So a listed entity whose parent is not written becomes a root. Of entities whose parents go round, as a game without scene may leave them, one is written as a root, since such a save would not load.
- **The order is kept:** roots as listed, and children in their tree's order, after `scene_api->node_set_parent_after` too, which ecs knows by the mark on scene's next sibling (see Described components). With no list the roots come in the tree's order as well, then what stands in no tree, in the order it was made.
- **No names,** since entities in a world have none, and never `prefab`, `part` or `of`: a copy of a prefab or of a model is written whole, as it stands, since it keeps no link to its prefab. cog remembering the prefab of each copy, to write only what changed, was turned down.
- **The world as it stands:** commands not drained yet are not in a save. What scene and ui give and link is as their last updates left it: a node drained since has no place among its siblings yet and is written after those that have one. So a game saves once its drains, `ui_api->update` and `scene_api->update` are done. The call reads the world as a query does, so no other call on that world runs beside it.

Resources:

- **By their ids.** A load gets each as a get does: it is loaded where it is not there yet, held once however many entities name it, and there until the game unloads it. One that is missing fails by itself, logged, and the world loads. A prefab a component names is written by its id too, and not loaded by the reading, as in a prefab's file.
- **A text with an id is written by it,** where `cog_prefab_serialize` writes it in place, so that copies go on sharing it. One the game made is written in place, its font, string and style, and a load makes it as the game would, into a handle of `core_api->new_resource_id`, to be destroyed by the game, which finds it in its component. The cost: 100 entities sharing one such text have 100 after a load.
- **One with neither,** a mesh made in code, is `null`, with a warning naming the entity and the field.
- **So is a whole text whose font has no id:** what is written in place is written whole or not at all, as a resource of a game's own form is, since a text with no font could not be made again. The entity keeps the rest of its `cog_text`. The warning says the way out: give the font an id by a loader.
- **What a game makes in code gets an id by a loader of its own,** registered with no flags, so that it reads no file (see Loaders, in Resources):

  ```c
  static void make_title_font(void *payload, cog_resource res, const char *id, cog_bytes file, cog_bytes traits, bool reload) {
      gfx_api->font_create(res, title_font_bytes, &(cog_gfx_font_desc){.raster_size = 64});   // into the id's own handle
  }

  core_api->loader_register("gen/title_font", 0, make_title_font, NULL);   // as the game starts
  cog_gfx_font title_font = gfx_api->font_get("gen/title_font");           // wherever it needs it
  ```

  A save and a prefab's file then write the id, and a load makes the resource again. It holds for a mesh, a material or any other as well.
- **A model's mesh is named by its number in the file,** `hero.glb#mesh/3/0`, and so are its materials and the images inside it (see Models). A save made before the artist exported the model anew may therefore show another mesh in its place, and an old save keeps the model's old tree. See What is the game's, below, for a model that will change.

A spawn time, `COG_FIELD_SPAWN_TIME`:

- **It is written as an age,** how many seconds ago it was by the world's time, under the field's name, a game's own as scene's. The drain that applies a load sets it back by as much from the world's time then, whatever the clock says and whenever the buffer is drained, so an animation goes on from where it was.
- **In a prefab's file it means nothing.** The loader passes one over, with no warning, and each copy's time is its own. `cog_prefab_serialize` writes none.

Reading:

- **It records, and the world is untouched** until the game submits the buffer and drains it. It runs on any thread but in no loader, which makes a prefab instead: a text made in place would outlive the loader's id. A buffer the game discards instead takes nothing back: the resources stay loaded, and the texts made for it stay with nothing that names them.
- **What is read is put together aside first,** as a prefab's is while it is recorded, so that a refusal, or an entity dropped, never touches the game's world. The buffer then holds each table's rows whole, which a drain appends at once, a column at a time.
- **It adds new entities to whatever world it is given,** beside what is there. Every id is new, and every entity field names the entity that stands for the one it named. Siblings keep the array's order.
- **What comes back,** a `cog_world_recording`: the buffer; the roots' ids in the file's order, in the thread's arena, so for the rest of the update or of the job item; and the state. The game finds the rest by their components.
- **All or nothing:** the state is `COG_RESOURCE_FAILED`, with no buffer, where the text is no JSON, is cut off, is no array of entities, numbers two alike or has parents that go round, or for anything else that fails a prefab's file but its want of one root. A resource in place that cannot be made is not among them, as it is in a prefab's file: it is warned of, the field is none, and the rest loads, since a player's save must not be lost for a label. The last error names the line, and the caller's reading has the same problem, so its `cog_json_close` is false as well. A refusal destroys the texts it had made in place; a resource it had begun to load by its id stays loaded, as by a get. An empty array is no failure: it is a save of nothing.
- **What a changed game no longer fits is warned of and skipped,** as the table above has it for a prefab's file: a component or a field not known, a value of the wrong kind, a number that is not there. An entity whose parent is not there is dropped with all below it, and fields naming any of them are none. A warning begins with the call and the line, `cog_world_read_json: line 6: game.turret has no field "rnage"`, the line counted from the start of the game's file.
- **A file that copies in a prefab not loaded yet,** as a level written by hand may and a save never does, records nothing: the state is `COG_RESOURCE_PENDING`, each such prefab starts loading, as by `ecs_api->command_buffer_instantiate_prefab`, and the caller's reading goes on past the value. The same call works once they are there. One that failed to load is warned of, as in a prefab's file.

What is the game's:

- **Emptying the old world.** A load only adds. Most often the game makes a new world with a scene over it, loads into that, and destroys the old ones once the load is there, so that a damaged save leaves the player where they were. What the old world used stays loaded, so a quick load in the same level loads little.
- **Its sounds.** A voice is in no save, so the game plays its music and its sounds again and adds their emitters.
- **Anything done to what was loaded.** There is no hook called as a load goes on: a loader makes what the game makes in code, and a query after the load converts the rest.
- **What is declared nowhere:** an input's `allow` with its payload, and a pointer of the game's own.
- **A version number,** beside the world, where it wants one.
- **A component whose meaning changed.** Nothing renames a field or converts its unit. The component with the new meaning is registered under a new name, the old one stays registered and described, and after a load the game turns the old into the new:

  ```c
  // game.speed was in pixels a second; game.velocity, since version 3, is in units
  cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
  uint32_t count;
  cog_chunk *chunks = ecs_api->query_chunks(speed_query, &count);   // of game.speed alone
  for (uint32_t i = 0; i < count; i++) {
      const cog_entity *ids = cog_chunk_ids(&chunks[i]);
      const speed *speeds = cog_chunk_column(&chunks[i], 0);
      for (uint32_t row = 0; row < chunks[i].count; row++)
          ecs_api->command_buffer_add(buffer, &ids[row], 1, velocity_component,
                                      &(velocity){speeds[row].value / PIXELS_PER_UNIT});
      ecs_api->command_buffer_remove(buffer, ids, chunks[i].count, speed_component);
  }
  ecs_api->world_submit(world, buffer);
  ecs_api->world_drain_buffers(world);
  ```
- **A model that will change.** The game keeps it below an entity of its own, which has the game's components and is saved, and gives the model's root the tag. After a load it copies the current model in below each such entity:

  ```c
  cog_component given[] = {scene_api->node_component(), unsaved_tag};
  const void *values[] = {&(cog_node){.parent = hero}, NULL};   // a tag has no value
  ecs_api->command_buffer_instantiate_prefab(buffer, &(cog_prefab_copies){
      .prefab = hero_model, .count = 1, .components = given, .values = values, .component_count = 2});
  ```

  A field of the game's that named one of the model's parts is `null` after a load, so the game finds the part again as it did at first, by `parts`.

What it costs, by `zig build bench-prefabs`, by hand. A frame pays nothing, and a game that calls neither function carries neither.

- **The time,** in ms, the least of several runs, natively in ReleaseFast and on the web in ReleaseSmall:

  | | Text | Written | Read | Drained | Written, web | Read, web | Drained, web |
  |---|---|---|---|---|---|---|---|
  | 1000 entities | 0.24 MB | 1.0 | 1.2 | under 0.01 | 1.8 | 2.1 | under 0.01 |
  | 10 000 entities | 2.45 MB | 9.7 | 12 | 0.05 | 17 | 21 | 0.05 |

  That is on Linux on a Ryzen 9 7950X3D, the web in Chromium. The entities are units of ten, as a game has them: a root with a sprite and a component of the game's that names another unit, a prefab and a spawn time; seven parts with a sprite and one with none; and a label whose text the game made, so it is written in place and made again. Each has a place and a turn that are no round numbers. scene's first update after a load comes on top, as after any new entities (see Prefabs, What it costs).
- **What made it faster,** each measured by turns with what was before, for 10 000 entities:

  | | Natively | On the web |
  |---|---|---|
  | a `float`'s shortest digits found at once, not by formatting it and reading it back up to four times | 9.5 ms off the writing's 20 | 23 to 25 off 42 |
  | a component's name looked for first where an entity before had it, not among all that are registered | 2 ms off the reading's 14 | 2 to 3 off 24 |
  | the world and the entity not looked up again for each component that is asked whether a module derived it | 0.3 ms off the writing | too little to tell |

  A whole number of at most six digits is written with no search for its digits, and names are compared in place.
- **Each is one call,** so writing 10 000 entities takes longer than a frame at 60 a second. A load may be read in a job's item instead, and a drain is short. The writing reads the world, so it stays between updates: a game saves less at once by listing entities, or as a level ends.
- **On the web,** what each call adds to `game.wasm`, in KB:

  | | More | In gzip | In brotli |
  |---|---|---|---|
  | `cog_world_write_json`, in a game with every builtin | 12.2 | 5.1 | 4.5 |
  | `cog_world_read_json`, in the same | 4.1 | 1.3 | 1.2 |
  | both | 16.2 | 6.4 | 5.1 |
  | `cog_world_write_json`, without the loader of prefabs' files | 13.8 | 5.9 | 5.0 |
  | `cog_world_read_json`, the same | 22.0 | 8.4 | 7.1 |
  | both | 34.1 | 13.2 | 11.1 |

  The reading is the loader's own reader, so a game that registers that loader has most of it already. The writing brings the JSON writer, and is 4.4 KB more, 1.6 in gzip, where `cog_prefab_serialize` is called too. Finding a `float`'s digits at once is 1.2 KB of the writing, 0.6 in gzip. Those are kilobytes of 1000 bytes, in ReleaseSmall, by `gzip -9` and by brotli at quality 11, of the `minimal` example with a call and without.

## Scene

Scene draws a world. It is an object over one, made by `scene_api->create`: its components, which the game writes as it writes its own, say what should be seen, and its update derives what drawing needs from them. A game can have several scenes, such as the world and the UI, each over a world of its own and rendered by a render pipeline into a target.

Scenes and updates:

- `scene_api->create` takes its world, one scene per world, which scene finds in its own list of scenes. A scene holds its kept queries, a command buffer of its own, its tree and its GPU objects; its clock and time scale, its ambient light and its debug layers. `scene_api->destroy` frees them and leaves the world's entities as they are, derived components and `cog_node`'s links included.
- The world knows nothing of its scene: whoever calls `scene_api->create` calls `scene_api->destroy`, and destroys the scene before its world. A scene whose world is gone does nothing and logs on every call but `scene_api->destroy`, which still frees it; the default render skips it.
- `scene_api->update`, which the game calls when it chooses, typically at the end of its update, does the CPU work of a frame: it advances the clock, triggers the hook `cog.scene.update` (see scene's hooks, below), applies scene's own command buffer, deriving what sprites and texts need and removing what removed ones leave, computes world transforms, shown and bounds below what changed, computes lights' world positions and directions, and moves sound emitters and the listener. It is a structural point, as a drain is, but never drains the game's queue. A scene not updated draws what its last update left.
- Render pipelines only read: they upload, cull and draw. The scene's GPU uploads happen once per frame, at the frame's first draw.

Scene's components, public structs in `cog.h` at fixed sizes and offsets, which a binding mirrors, with no fixed ids: scene registers and describes them as its plugin is registered (see Described components, in ECS), and a function for each, such as `scene_api->transform_component()`, gives its id:

- Written by the game: `cog_transform`, the local position, rotation and scale; `cog_node`'s parent, through commands and the node functions; `cog_visibility`, whether the entity is visible and its layers; `cog_clip`, the rectangle its drawing is cut to; `cog_draw_order`, its place among blended entities; `cog_mesh` and `cog_material`, a handle each; `cog_tint`, a colour of the entity's own; `cog_local_bounds`, a box of its own in place of its mesh's; `cog_camera`; `cog_light`; `cog_sprite`; `cog_text`; `cog_sound_emitter`, a voice; and `cog_animation_state`, written through the animation calls (see Time and animation).
- Derived by `scene_api->update`, which the game reads but never writes: `cog_world_transform`, with whether the entity is shown; `cog_bounds`; `cog_sprite_data`; `cog_text_data`.
- An entity without `cog_visibility` is visible, on layer 1. The listener is no component: `scene_api->set_listener` names it.

The tree:

- A node is an entity carrying `cog_node`: its parent, its first and last child and its siblings. They are plain links, which the game writes only through the `scene_api->node_*` calls; these run on the game thread, are not thread-safe, as no world call is, and act at once on the entities as they stand. A node with no parent is a root; the scene over the world keeps its roots in order, with no root entity, and the links' state, made with the scene: nodes made before it are linked at its first settle. A node call on a world with no scene over it does nothing and logs. An entity without `cog_node` is outside the tree, and its world transform is its local transform.
- Command buffers know nothing of the tree, nor of any component: a buffer copies, moves and frees `cog_node`'s rows as any other's. A node joins the tree when a buffer creates an entity with `cog_node`, or adds it, its value's `parent` alone filled; and leaves it when a buffer destroys it or removes its `cog_node`. Overwriting an existing node's `cog_node`, by a buffer's set or set_or_add or through a pointer, is writing the links by hand: the game's error, not supported.
- The tree catches up at its **settle**, which runs before every node call, `scene_api->world_first_root` and `scene_api->world_last_root`, in the scene update, once it has given entities what it adds to them, and as a render pipeline gathers what it draws, since a paused game is drawn with no update after an agent's change, and does nothing where no node arrived or left. It first reads its own query of a `COG_TERM_REMOVED` term on `cog_node`, made with the scene: each node that left is spliced out of its siblings, and its children become roots, in order, keeping their local transforms. It then walks its own `COG_TERM_CHANGED` query on `cog_node`: a drain stamps every chunk rows arrive in, so the chunks it hands out are the only ones that can hold new nodes. A row there whose node is not linked, which one load tells (its previous sibling's next, or with none its parent's first child, or with no parent the tree's first root, is it), is new; the rest are skipped. The new nodes are linked last under the parent their values name, in the order of their ids' generations, which one counter for the process gives out as ids are reserved: recording order, a parent before its children, so A, B, C come out A, B, C whatever their component sets. An entity that existed before and is given `cog_node` by an addition keeps its old generation, so it goes ahead of the nodes created in the same drain; `scene_api->node_set_parent_after` reorders it.
- `scene_api->node_set_parent` moves a node under another, last, and `scene_api->node_set_parent_after` places it first, or after a given child; both keep its local transform, so it moves with its new parent. They rewrite links, not rows, so they need no command buffer. The forest is walked from `scene_api->world_first_root` or `scene_api->world_last_root` through children and siblings, both ways.
- A parent that is the node itself or below it, a parent or entity that is no node, or a sibling that is not the parent's child, makes a node call do nothing and log. At a settle, such a parent leaves the node a buffer gave a root, and logs.
- Destroying an entity destroys its row alone, and the settle makes its children roots. `scene_api->node_destroy_subtree` records into a buffer the destruction of a node's whole subtree, children first, as the tree stands at the call; the buffer still sees only ids. Removal queries see every entity destroyed either way.

Transforms and visibility:

- An entity's world transform combines its ancestors' local transforms with its own; one outside the tree has its local transform. An ancestor without `cog_transform` moves nothing, its visibility still counting.
- Each entity carrying `cog_transform` gets `cog_world_transform` at the update, and each of those whose mesh is ready gets `cog_bounds`; one that no longer qualifies loses them there. A mesh's bounds, or a flipbook's frames, changing outside the update, as a mesh becomes ready or a flipbook's frames are placed, make the next update derive every entity's bounds again.
- `scene_api->update` recomputes world transforms, shown and bounds only below what changed, top down: it walks the chunks whose `cog_transform`, `cog_node` or `cog_visibility` were stamped since its last update, derives each row alone, and goes on below only those whose world transform or shown came out changed, or, for a node without `cog_transform`, whose parent or visibility did, and skips the rest. So a child made under a node, destroyed or moved to another parent costs what is new, and not all that is below that node, whose `cog_node` it stamps, or below its siblings. It writes and stamps only the values that change, so an entity derived again as it was, such as one sharing a chunk with an entity that moved, uploads nothing. `scene_api->entity_world_transform` composes one entity's current world transform from its own and its ancestors' local transforms on the spot, writing nothing, at a cost of its depth, for code that needs one current value between updates.
- **A box of an entity's own:** `cog_local_bounds` holds one in the entity's own space, which takes the place of its mesh's in working out its `cog_bounds`, and so in culling by a camera, by a view with matrices of its own and by a `cog_clip`, in the order of drawing and in picking. It is for vertices a shader moves, such as a flag's, which would otherwise vanish early: the mesh's box does not know of them. Other entities with that mesh keep the mesh's, and those without the component, nearly all, pay nothing. An entity with one and no mesh has bounds by it too, and is among those a view shows, so that a plugin can have it drawn (see scene's hooks, below); by itself it draws nothing, and picking leaves it out. Adding, changing or removing it counts at the next `scene_api->update`. It is described, so prefabs and saves hold it. `mesh_anim` writes it on skinned meshes (see Boxes, in Skeletal animation) and on those with morph targets (see Boxes that grow, in Morph targets), and `terrain` on a terrain's entity. Decided in [skeletal: the bounds of a skinned mesh, for culling and for picking](https://github.com/dvoyni/cog/issues/2293).
- An entity outside the tree is derived from its own row alone, so a chunk of those is derived column by column, with no walk of a tree: the cheapest form for many moving entities, such as a crowd or bullets. Bounds whose mesh, `cog_local_bounds`, sprite or animation changed are derived by their chunks too, once an update: a chunk moved in it has them derived with its world transforms, and not again. Where such chunks are many, over 64, the update splits them, and those of changed sprites (see Sprites), into high-priority job items of 64 chunks and waits for them, and a frame's first draw splits its walk of the mirror's chunks, which finds what may draw, the same way. A small scene stays on one thread, since waking another would cost more than it saves.
- A new entity costs its first update as little as it can, whether a game made it by itself or as one of a thousand copies: all scene adds to it goes in one move of its row, by `ecs_api->command_buffer_add_components`, what draws a sprite or a text whole by then included; the new nodes, which mostly come in order, are merged by the runs they come in rather than sorted; and each finds its neighbours once, as it is linked. The move is made before the tree's settle, so the next update sees nothing of it. A mesh that gets ready later moves the row once more, for its `cog_bounds`, and an entity whose row has no room in a chunk for all scene adds gets none of it, each update failing, or for what draws a sprite or a text, the update that would add it. An update with nothing new pays nothing for it. Measured and decided in [scene: a new entity's first update made cheaper, moved once and sorted faster](https://github.com/dvoyni/cog/issues/2152).
- Shown is visible, with every ancestor visible: a hidden node hides those below it. Layers are each entity's own; a camera draws only entities whose layers share a bit with its own mask.
- Hiding is a write of `cog_visibility`, no row move, so it costs nothing.

Clips:

- `cog_clip`'s `rect` is a rectangle in the entity's own local space, and cuts that entity alone, not those below it. Its shader keeps a fragment only where the fragment's local position falls inside, so clipped entities still batch with others, and a panel turned in 3D clips right. An entity without `cog_clip` is not clipped.
- Scene culls an entity whose bounds lie wholly outside its clip.
- Scene's sprite and text shaders clip, and so does a custom sprite shader through `cog_sprite_sample`. A custom text or mesh shader clips by calling scene's clip helper in `cog:wgsl/scene`, `cog_clip(instance, position)`, with the fragment's position in the entity's local space; it discards the fragment, so the fragment stage calls it after anything that takes derivatives.

Picking:

- `scene_api->raycast` finds the nearest entity whose world bounds a ray enters, and `scene_api->raycast_all` finds every such entity, nearest first. Together with `scene_api->camera_get_ray`, this picks what is under the mouse or a touch.
- Only shown entities with a mesh are tested, so terrains are not, which have a ray of their own (see Asking it, in Terrain), and only those whose layers share a bit with the given mask, so a game can pick the world without the UI or the reverse.
- The test is against bounds, not triangles: meshes live on the GPU, and keeping their triangles on the CPU would double their memory. Triangle-precise picking may come later, for meshes that ask to keep a CPU copy.
- A hit is where the ray enters an entity's bounds. Bounds holding the ray's origin are never entered, so a camera inside a room's bounds still picks what is in the room, and bounds behind the origin are not hit. An entity whose mesh is not ready yet, such as one whose id still loads, has no bounds and is not hit.
- World bounds are the mesh's bounds, or the entity's own `cog_local_bounds`, under its world transform, as the last `scene_api->update` left them, so a raycast sees what the game moved once it has updated the scene.

Debug drawing:

- Debug shapes are the one immediate-mode exception: lines, wireframe boxes and spheres, and text, in world space or as an overlay at a target pixel. They live for a frame or a few seconds, come from code that owns no entities, such as physics, AI and raycasts, and never take part in batching or culling, so entities would be the wrong shape for them.
- The calls are thread-safe, so jobs running during update can draw too. Shapes are collected during an update and drawn by every render until the next update starts, which clears them: several renders between updates show the same shapes, and several updates per render show only the last one's. A shape given seconds stays that long, for one-off events such as a raycast.
- Shapes are depth-tested, and their hidden parts are drawn faint, so they read both in front of and behind geometry without a flag.
- Text uses `cog:fonts/default` at 16 pixels per em times the window's scale, whatever its distance. A game that registers its plugins one by one registers that font too, or its debug text draws nothing, logged once (see Fonts, in Graphics). Its block's top left lies at its target pixel: the one given for an overlay, which spans the whole target whatever the camera's viewport, as mouse positions do; and for world text, the one where its position appears, so it faces the camera and keeps its size near and far, depth-tested at that position. Its lines break at `'\n'`, and it is copied at the call, so a buffer freed right after it still draws.
- Only cameras whose layers share a bit with the scene's debug layers draw debug shapes, all by default, so a UI camera can leave world shapes out.
- They have their own embedded shader, `cog:shaders/debug`: colored lines, and glyphs from the default font's atlas. It is not a material shader and needs nothing from the pipeline, so `scene_api->draw_debug` works in any color pass.
- The forward pipeline draws them last in each color pass; a custom pipeline calls `scene_api->draw_debug` after a color pass's `scene_api->draw`, which draws them in a gfx pass of its own over what the pass's targets hold, so it is never called inside a gfx pass the game began.
- Debug drawing stays in release builds and costs nothing unused; a game that wants it gone wraps the calls.
- Later: rays, arrows, crosses and frustums, as wrappers around lines.

Meshes:

- A mesh is a resource: one interleaved vertex buffer, optional indices, and bounds. It draws a triangle list.
- Its layout is up to 16 vertex formats, one byte each, where the array index is the shader's `@location`. Any formats WebGPU supports can be mixed, and locations can be skipped. Offsets are implied: attributes follow each other in location order, each aligned to its size up to 4 bytes, and the stride is rounded up to 4.
- Location 0 is the position. Scene computes the bounds from it for culling and picking, in any format: floats, half floats and normalized values as the shader reads them, integers as their values, and components the format lacks as 0.
- Indices are always given as 32-bit; scene stores them as 16-bit when they all fit, and decides again at each update.
- An update keeps the layout and may change the counts. It makes new buffers, and the mesh draws, and its bounds give, what it had until they are uploaded, at the next frame or at once inside the render callback; updates land in the order they were made. A gfx vertex layout holds 8 attributes, so a shader reading more of a mesh's locations reads the rest through a second layout over the same buffer.
- Another module may make a mesh with a flag for its shader and data of its own, by `scene_api->mesh_create_with_extra` (see Morphing, below). Such a mesh takes no update.
- Separate vertex streams and custom offsets are not supported in scene; gfx still offers full vertex layouts.
- Per-entity data for instancing, such as world transforms, does not use vertex attributes, so a mesh always has all 16 locations.

Materials:

- A material is a resource: a shader, its render state (blend, culling, depth) and its bindings. Bindings are set by name with `cog_gfx_bind`, so a material can hold any uniform data, textures, samplers or storage buffers its shader declares. Setting a name again replaces its binding, and data is copied at the call. Names are resolved once the shader is ready; a name the shader does not declare is logged then. A plain sampler that nobody sets is `cog:samplers/linear_repeat`, whatever the shader.
- **Vars:** `scene_api->material_set_var` sets one value of a uniform by its name in the shader, a uniform of group 1 or a field of a uniform struct there, `roughness` and not `material.roughness`, and every entity with the material has it from the next frame drawn. `f32`, `i32`, `u32`, vectors of them and arrays of fixed length of any of these take plain floats, turned into whole numbers where the field is one; a list fills an array number by number, whatever the array's step. The rest of the struct stays as it was. What was never set is the default of cog's shader, or of a `CogLitMaterial` in a game's own, and else 0. An unknown name, one that two structs have, and a list too long are each logged and change nothing. It is held while the material or its shader loads, as every update to a resource is. A material's desc may list vars too, and textures and samplers, what it starts with, which anything set by a call goes over, even while its id loads: so a material's file gives its own. `scene_api->material_set_binding` stays for textures, samplers, buffers and whole structs. Decided in [scene: a material's file, and variants for every shader](https://github.com/dvoyni/cog/issues/2348).
- **Features:** a material's desc lists the flags of its shader that it turns on, fixed once it is made, `HIDE_REPEATS`, or with a value for a `#const`, `HEIGHT_BLEND=12`. One the shader never tests warns once, naming the material and the feature. A text that is neither a name nor a name and a value refuses the desc, and of two with one name the last counts.
- Its blend mode also decides draw order: opaque materials draw front to back, by the centre of each entity's world bounds along the view, with depth testing and no other key. Blended entities, sprites and texts among them, sort by `cog_draw_order`'s `order`, 0 for an entity without it, then back to front by that centre, then in tree order, depth first over the forest with its roots in order, and those outside the tree after every node, by entity index, so sprites at one z draw as the tree orders them. Under a camera facing −Z the depth is world z, the sum of local z's up the tree, so a higher z draws on top, and an isometric game sorts its tiles by writing z = −y as they move. `cog_draw_order` is not named a layer, which is cameras' and visibility's bitmask. A material that writes depth hides what is drawn after it at its own depth, so scene's sprite and text materials write none. A blended run starts a new instanced draw wherever that order changes mesh, material, atlas or mirroring, so the order always holds and entities batch as far as it allows.
- Built-in and user shaders follow the same contract. Group 0 belongs to scene: the scene data (camera, time, ambient light), the mirror of per-entity data (world transform, the entity's layers, animations and clip, sprite and text data, material instance data), joints' matrices and moved vertices in the place of the sprite and text data, the indices into it of the view's draws, and the lights. Group 1 belongs to the material. Group 2 belongs to the render pipeline. Group 3 belongs to scene again, set for each batch: the atlas a sprite or text draws from, `cog_atlas` and `cog_atlas_sampler`, which `cog:wgsl/sprite` and `cog:wgsl/text` declare, or what a plugin gives an entity as it is drawn (see scene's hooks, below), and for a text its icons' atlas and that one's sampler, `cog_icon_atlas` and `cog_icon_atlas_sampler`, which `cog:wgsl/text` alone declares. Vertex inputs are whatever the mesh layout declares. A shader declares group 0 with `#include cog:wgsl/scene`, and only declares the material instance data binding itself, with its own struct of its material's instance component's size; it finds an instance's data through `cog:wgsl/scene`'s helpers, which follow the draw's index into the mirror, reading its instance data as `instances[cog_slot(instance)]`.
- The built-in shaders are ordinary shader resources with reserved ids: `cog:shaders/unlit`, `cog:shaders/lit`, `cog:shaders/sprite` and `cog:shaders/text`. They read vertex attributes at fixed locations (position, normal, UV, tangent, color, joints, weights; the last two bend a mesh, see Skinning, below) and adapt to the ones a mesh has, by variants (see below). A location a shader does not read, or one in an integer format where it reads a float, is left out. WebGPU fills the components a format lacks with 0, and alpha with 1, so a 2-component position or a 3-component colour reads as the shader's vector. Unlit multiplies the material's colour, its texture and the vertex colour; a mesh without UV leaves the texture out, and one without colour draws as if white. An entity with a mesh and no material uses the `cog:materials/default` material, white and lit. Lit uses the metallic-roughness model, matching glTF: the BRDF of the glTF 2.0 specification under each visible light whose layers share a bit with the entity's, with KHR_lights_punctual's range falloff and spot cone, each light scaled by its colour times its intensity, plus the scene's ambient light times the base colour, plus the material's emission. The base colour is the material's times its texture, the vertex colour and the entity's tint; metallic and roughness are the material's times the B and G of their texture; the emission is `emissive` times `emissive_texture`; `occlusion_texture`'s R darkens the ambient light alone, by `occlusion_strength`; and a normal texture tilts the normal in tangent space, by `normal_scale`, its z worked out from x and y, so that a BC5 one works. A mesh without UV leaves the textures out, one without normals, UV or tangents leaves the normal texture out, and one without normals is shaded flat, each triangle by its own normal, as glTF has it. `cog:wgsl/lighting` holds lit's lighting functions, so a custom shader lights the same way. A simpler lit shader may be added later. The built-in shaders provide the passes of every built-in pipeline.
- **Variants, for every shader,** cog's and a game's alike: scene compiles a shader once for each set of flags that what it draws has. Decided in [scene: a material's file, and variants for every shader](https://github.com/dvoyni/cog/issues/2348), with [terrain: its shader, cog's own and a game's, with lights, shadows, fog and decals](https://github.com/dvoyni/cog/issues/2342).
  - **What counts is a flag the shader tests** in an `#if`, or a value it gives a default by a `#const`, itself or in what it includes; what it does not test changes nothing, so one that tests none is compiled once.

  | Flag | From |
  |---|---|
  | `HAS_NORMAL`, `HAS_UV`, `HAS_TANGENT`, `HAS_COLOR`, `HAS_JOINTS`, `HAS_WEIGHTS` | the mesh: it has that attribute, at its location above |
  | `HAS_MORPH_TARGETS`, or any that the module which made the mesh gave it | the mesh (see Morphing, below) |
  | `HAS_<NAME>`, as `HAS_BASE_COLOR_TEXTURE` | the material: a texture of group 1, `base_color_texture`, is set |
  | the material's features | the material |
  | `HAS_ALPHA_CUTOFF`, with the value in `ALPHA_CUTOFF_BITS`, a `u32` holding the float's bits | the material: its `alpha_cutoff` is not 0 |
  | the flags a plugin gives | what draws the entity (see scene's hooks, below) |

  - **Each is compiled as something is first drawn with it,** and kept, shared by all with the same set; until then the thing is not drawn. After a lost device they are made again as something is next drawn with them. They go with their shader: once it is loaded again, a material not drawn before gets variants of the new source, and one drawn already keeps what it has. There is no limit to how many: a feature with a number makes one for each number, so few are better.
  - **Bindings of group 1 stand outside every `#if`,** so all of a shader's variants bind alike. A texture not set whose `HAS_<NAME>` is tested is filled with white of its own shape, a layer or a cube, or for `lit` and `unlit` with that slot's default; one not tested, and missing, is an error, and the entity is not drawn.
  - **A shader tests all that a texture needs:** `lit` reads its normal texture where `HAS_NORMAL_TEXTURE`, `HAS_NORMAL`, `HAS_TANGENT` and `HAS_UV` are all there.
- **A texture a material does not set costs nothing:** the variants of `lit`, `unlit` and any shader that tests its flag leave it out. A texture first set on a material already drawn asks for another variant, for which on the web its meshes may be missing for a few frames; a material that is to have one later sets `cog:textures/white` or `cog:textures/black` from the start, which counts as set. Decided in [scene: what lit gains for glTF's materials, and what a mesh without them pays](https://github.com/dvoyni/cog/issues/2133), against sampling defaults always, which every mesh without them would pay for.
- **`material`, of `lit`,** is the struct `CogLitMaterial`, which `cog:wgsl/material` declares, so a shader of the game's own that includes it does not write it again: `base_color`, `emissive`, `metallic`, `roughness`, `normal_scale` and `occlusion_strength`, 48 bytes. The last two read 0 as 1, so code that fills the first four alone is right, and a map of no strength is not set at all.
- **An image that fails leaves its material drawn:** a texture of a `lit` or `unlit` material whose image is missing or does not decode is drawn as that slot's default, whoever made the material, the error logged as any image's is, so a wall without its picture still stands. So is one whose id was unloaded, which reads failed too, and one loaded again draws itself. One still loading is waited for, as before. A material on a shader of the game's own is not drawn, as with any resource that failed.
- **A cutoff:** `alpha_cutoff` in a material's desc, beside `blend`, 0 for none, discards the fragments whose alpha is below it, for `lit`, `unlit` and any shader that tests `HAS_ALPHA_CUTOFF`, in its depth pass too, in a variant of its own, since a `discard` costs a phone's GPU its early depth test. The value is compiled into the variant, so nothing is uploaded for it, and each value in use makes variants of its own; a desc never changes, and files mostly share one value, so they are few. One below 0 or not finite is refused. The alpha is the base colour's as it is drawn, the material's times its texture, the vertex colour and the tint. A custom shader compares its alpha with `bitcast<f32>(ALPHA_CUTOFF_BITS)`; one that does not test the flag draws whole, with one warning naming the material.
- **What metals reflect,** until a scene has an environment (see the Roadmap): three fixed colours, a sky, a horizon at 1 and a ground, by the reflected direction and blurred by roughness, times the ambient light and the base colour, taking the place of the flat ambient light in proportion to `metallic`. A flat colour all round has nothing for a metal to show. It is in `cog:wgsl/lighting`, for custom shaders too, and has no setting and no texture. In a scene whose ambient light is black, its default, a full metal is still near black.
- **An entity's own colour** is `cog_tint`, one `cog_color`, which `lit` and `unlit` multiply into the base colour, so a unit dims or flashes with no material of its own and stays in its batch. An entity without one is white. It is that entity's alone and not those below it, so a model of several parts is tinted part by part. It rides in the mirror's `CogEntity` row, which stays 80 bytes, as linear half floats. A tint darkens or colours and cannot brighten, since no channel of a `cog_color` passes 1. A custom shader reads it with `cog:wgsl/scene`'s `cog_tint_get(instance)`, white where there is none. Decided in [gltf: a model's materials on a shader of the game's own, and a copy's own colour](https://github.com/dvoyni/cog/issues/2195).
- **`CogSurface`,** what a shader hands `cog:wgsl/lighting`'s functions, has `occlusion` too, 1 for a surface that nothing darkens.
- **Samplers:** `cog:samplers/linear_mirror` and `cog:samplers/nearest_mirror` stand beside those that repeat and clamp.
- **Materials' files:** `scene_api->material_get("gold.material.json")` loads a material from JSON, for any shader. Decided in [scene: a material's file, and variants for every shader](https://github.com/dvoyni/cog/issues/2348).

  ```json
  {"shader": "shaders/brushed.wgsl",
   "features": ["SCRATCHES", "GRAIN=12"],
   "textures": {"base_color_texture": "textures/gold.webp"},
   "samplers": {"material_sampler": {"filter": "nearest", "address": "clamp"}},
   "vars": {"base_color": "#ffd700", "metallic": 1, "roughness": 0.3},
   "blend": "alpha", "cull": "none", "alpha_cutoff": 0.5}
  ```

  | Key | What it is | Left out |
  |---|---|---|
  | `shader` | a shader's id | `cog:shaders/lit` |
  | `features` | a list of flags, some with a value | none |
  | `textures` | images by the shader's names: an id for a `texture_2d`, a list of ids for a `texture_2d_array`, a list of six for a `texture_cube` | none set |
  | `samplers` | by the shader's names, an id, or `filter`, `"linear"` or `"nearest"`, `address`, `"repeat"`, `"clamp"` or `"mirror"`, and `anisotropy`, 1 to 16; `filter` is that of the mips too, and more than 1 needs it linear | linear, repeating, without anisotropy |
  | `vars` | values by the shader's names, as `material_set_var` takes them: a number, or a list of numbers, of vectors or of colours | the shader's defaults |
  | `blend` | `"none"`, `"alpha"`, `"premultiplied"`, `"add"` or `"multiply"` | `"none"` |
  | `cull` | `"none"`, `"back"` or `"front"` | `"none"` |
  | `depth_compare` | `"never"`, `"less"`, `"less_equal"`, `"equal"`, `"greater"`, `"greater_equal"`, `"not_equal"` or `"always"` | `"less"` |
  | `depth_write` | `true` or `false` | `true` |
  | `alpha_cutoff` | a number, 0 or more | 0, none |
  | `instance_component` | a component's registered name | none |

  - **Ids are whole,** not relative to the file, as in a prefab's file. `"#ffd700"`, or `"#ffd700ff"` for a vector of 4, is a colour for a vector of 3 or 4, made linear; numbers are taken as they are.
  - **Colour or data:** one image follows its own traits, since many materials may share it. A list is the material's own: linear for those of `lit`'s names that hold data, `normal_texture`, `metallic_roughness_texture` and `occlusion_texture`, and else colour, unless it is written `{"images": [...], "linear": true}`. The traits of a list's images are not read. Two files that list the same images hold them twice, and do better as one file.
  - **What the file makes is its own,** under its sub-ids, `gold.material.json#base_color_texture` for a list's texture and `#material_sampler` for a sampler described in place, so it loads, is unloaded and is made again after a lost device with the material. One image is shared, by its own id.
  - **An unknown key, var, feature, texture or sampler warns,** and a wrong value, a list too long, a texture of another shape than the shader's, a sampler's id that failed and a var that two structs have fail the file, each with its line. An image that is missing is told of with the file named: one of a list fails the file, as one that does not match the list does, and one by itself warns, and the material is drawn as with any image that failed (see above). A texture or a sampler of group 3, which a plugin gives, is none of the file's.
  - **The loader waits for the shader to compile** and reads its reflection, as a model's with a custom shader does, so such a material is PENDING until there is a device. Code may change it as any other, from the moment it has the handle: what it sets while the file loads goes over the file's, and the file loaded again changes nothing.
  - **Storage buffers are set from code alone,** and so are matrices.
  - **Its loader is registered by a call of its own,** `cog_material_loader_register()`, which `cog_plugin_register_builtins_3d` makes and `cog_plugin_register_builtins` does not, so a 2D game carries none of it.
- Passes are names. A pass named `color` uses the entry points `vs_color` and `fs_color`; a pass whose fragment entry point is missing draws depth only, as shadows need. A material without the pass's vertex entry point is skipped in that pass. Pipelines can invent their own passes, such as `outline`.

Instancing:

- Entities that share a mesh and a material are drawn as one instanced draw. A pass culls and sorts, then writes one index per instance; shaders find an entity's data through `instance_index`, that index and `cog:wgsl/scene`'s helpers. A view's draws keep their indices one draw's after another's in one range, bound once, each draw starting at its own by its first instance, so a draw takes no bind group of its own: on web each bind group made costs the browser's answers to its error scopes.
- A world transform with a negative determinant, by a negative scale of the entity's own or of one above it, mirrors its mesh and turns every triangle's winding around. Scene draws such entities apart from the others of their mesh and material, through a pipeline whose front faces are clockwise, so culling, lit's shading and a custom shader's `front_facing` are as for an unmirrored one; blended, they keep their place in the order. That pipeline is made only where a mirrored entity draws. Sprites and texts stay as they are: flipped, they batch with the others, their front faces counter-clockwise, so a material of a sprite's own that culls back faces does not show it flipped. A camera's transform that mirrors, or a pass's own view or projection, is not counted: it turns the faces it sees around.
- The mirror: each chunk that draws has a range of slots in storage buffers, one per column render reads: world transforms; a `CogEntity` row, the entity's layers, its animations, its clip's rectangle and its tint, which scene derives as one component and copies straight, as every column is copied; `cog_sprite_data` or else `cog_text_data`, which share one buffer, both 64 bytes; and each material's instance component. What a view shows of skinned meshes and of meshes with morph targets takes joints' matrices and moved vertices in the place sprites and texts have theirs (see Skinning and Morphing, below), which are the frame's and no column of the mirror. Merging and sharing keep group 0 inside WebGPU's default limit of eight storage buffers per stage, which cog keeps everywhere, with one free for later. The world transform stays a column of its own: it is public, it changes most, and merging it would gather rows on the CPU. At a frame's first draw only the chunks stamped since are copied, column by column, those whose slots follow one another in one buffer update of at most 256 KB, since on web each update costs the browser's answers to its error scopes, so an entity that does not change costs nothing after its first frame, and a pass writes indices, never data. A mirrored column's C layout is its WGSL layout.
- Per-entity values a shader needs, such as a dissolve amount, are material instance data: a material's desc names one component, its `instance_component`, 0 for none, and that component's bytes on each entity it draws are the entity's instance data, zeroed for an entity without it. The game keeps the component's C struct in step with the WGSL struct, padding included, so its registered size is the WGSL struct's size. Several materials may name one component. This keeps per-entity values out of the material, so a thousand entities with different values still share one material and one draw.

scene's hooks:

- scene calls others at three moments of its work, through hooks, and knows nothing of who listens (see Hooks, in Plugins). Their names and what they give are in its header. Decided in [skeletal: poses worked out on the GPU or on the CPU](https://github.com/dvoyni/cog/issues/2286).

  | Hook | When | What it gives |
  |---|---|---|
  | `cog.scene.update` | in `scene_api->update`, right after the clock has moved and before anything is derived | the scene |
  | `cog.scene.draw` | inside the render, once a frame for each view, a camera's or one with matrices of its own, its entities chosen and its first pass not begun | the scene, the entities the view shows after culling, for each where its joints' matrices and its moved vertices begin, and the view: its two matrices and its measure of detail |
  | `cog.scene.move_vertices` | right after it, where a subscriber asked for room for moved vertices, once all have asked and before the view's first pass, and where the buffer had to be made anew after views given some | the scene, the buffer they go into, and whether it is a new one |

- At `cog.scene.update` a subscriber changes the world as the game may: a transform it writes, or an entity it makes by a buffer it applies, counts in that same update.
- At `cog.scene.draw` it reads the world and does not change it. It may give an entity joints' matrices: it asks `scene_api->joint_matrices_add` for room in the frame's own, fills it, from several threads if it likes, and writes where they begin beside the entity. That stands for the frame's later views, so each entity's are made and uploaded once a frame, and several entities may share the same.
- **It may give an entity moved vertices,** one for each of its mesh's, for `cog:wgsl/morph` to read: it asks `scene_api->moved_vertices_add` for room in the same buffer, writes where they begin beside the entity, which stands for the frame's later views too, and writes the vertices at `cog.scene.move_vertices`, by a compute dispatch as a rule. They are asked for and written at two moments since the buffer may grow until all have asked. Where it had to be made anew in the middle of a frame the subscriber is told, in a view where nobody asked too, since it may show them, and writes those of the views before again. A frame with no more room gives 0, and the entity is drawn in its mesh's own shape (see How the vertices are moved, in Morph targets). Decided in [morph: where the targets' data lives, its form, and how many a mesh may have and show at once](https://github.com/dvoyni/cog/issues/2389) and [morph: in lit, in unlit and in a game's own shader, before the skin, and in a pass of depth alone](https://github.com/dvoyni/cog/issues/2392).
- **It may have an entity drawn any number of times in that view,** by `scene_api->drawing_add`, each time with a number of 32 bits that the shader reads by its instance, `cog_number_get(instance)` in `cog:wgsl/scene`. Decided in [terrain: levels of detail, what chooses one, how two meet, and how a terrain is culled](https://github.com/dvoyni/cog/issues/2338).
  - It gives the entity by its place among the view's, a mesh, or 0 for the entity's own, and how many times, 0 for not at all in this view, and is given room for as many numbers, which it writes before it returns. It holds for that view alone, unlike joints' matrices, and a second for the same entity takes the place of the first.
  - All of an entity's drawings are one draw. Its material, layers, tint, order, visibility and clip are as for any entity, and it counts once among those drawn. The numbers stand where a skinned mesh's joints begin, beside the instances' slots, so no binding is added, and an entity given joints' matrices or moved vertices in that view, a sprite or a text cannot have them.
  - An entity with `cog_local_bounds` and no mesh is drawn only so.
- **With a drawing it may give the entity bindings of its own,** textures, samplers and buffers in group 3, where a sprite's atlas goes, their place in the list being their `@binding`, 8 at most, and flags that choose its shader's variant beside the mesh's and the material's. Entities of one material with different ones are drawn apart, and in no more draws than that takes. What they name the plugin keeps until the frame has been drawn; the list itself, the flags and a binding's data are copied as they are given. A shader declares its group 3 outside every `#if`, as it does group 1. An entity whose shader declares nothing in group 3 is then not drawn, with one warning for its material, naming the entity and the shader. Decided in [terrain: its shader, cog's own and a game's, with lights, shadows, fog and decals](https://github.com/dvoyni/cog/issues/2342).
- With no subscriber none costs anything to be noticed: what a view shows is listed only where someone listens.

Detail:

- **How large a thing stands on the screen is one measure, scene's,** for all that is drawn simpler with distance: how many pixels a metre covers at a place in a view, `cog_scene_detail_get_pixels`. It follows from the distance, the zoom and the picture's height alone; an orthographic camera gives one answer everywhere. Terrain chooses its levels by it, and meshes' levels will. Decided in [terrain: levels of detail, what chooses one, how two meet, and how a terrain is culled](https://github.com/dvoyni/cog/issues/2338).
- **One control for the whole game,** `scene_api->set_detail`, 1 by default: at 0.5 everything counts as half as large, so it is drawn simpler sooner, in every view, from the next frame drawn. One that is not a number above 0 is refused.
- **Each view has its own,** a second camera and each half of a split screen, by the size of its viewport. A pass with matrices of its own measures by them, unless it gives another view's, had from `scene_api->camera_get_detail`: a shadow's view gives that of the camera it serves, or a thing would shade itself by another shape than it is drawn in.
- **A shader reads it too,** by `cog:wgsl/scene`'s `cog_detail_pixels(place)`, `place` in the world.

Skinning:

- **To bend a mesh is to multiply one more matrix into its entity's:** `cog_world(instance) * cog_skin(instance, joints, weights)`, the same line in `lit`, in `unlit` and in a game's own shader. `cog_skin` is `cog:wgsl/skin`'s, scene's own include, so `lit` compiles with no `mesh_anim` in the game. Decided in [skeletal: skinning in lit, in unlit and in a game's own shader, and for a pass of depth alone](https://github.com/dvoyni/cog/issues/2292).

  ```wgsl
  #include cog:wgsl/scene
  #include cog:wgsl/skin

      @location(5) joints: vec4u,
      @location(6) weights: vec4f,
  ...
      let world = cog_world(in.instance) * cog_skin(in.instance, in.joints, in.weights);
      let position = world * vec4f(in.position, 1.0);
      let normal = cog_normal_to_world(world, in.normal);
  ```

- **The matrices** are 48 bytes a joint, those that a subscriber of `cog.scene.draw` gave, in group 0's binding 7, beside moved vertices (see Morphing, below), which sprites and texts use for theirs, since a skinned mesh is neither. So the eighth storage buffer stays free, and no shader includes `cog:wgsl/skin` together with `cog:wgsl/sprite` or `cog:wgsl/text`. All of a frame's are in one buffer, those a later view adds after the others, so each goes up once; only in a frame that outgrows it do they go up again, into a larger one. Where each instance's begin follows the view's indices, in a view that shows an entity given any.
- **An entity given none** gets the matrix that moves nothing, and is drawn in its bind pose. A shader that does not call `cog_skin` draws every mesh so.
- **Meshes with no joints pay nothing for it:** in `lit` and `unlit` the two attributes and the call stand under `//#if`, by `HAS_JOINTS` and `HAS_WEIGHTS`. The `#include` stands at the top, as the preprocessor takes none inside an `#if`, and leaves the other variants a declaration, so that all of a shader's variants keep one layout of group 0.
- **4 joints a vertex,** in 8 or 16 bits, their weights floats or normalized, divided by their sum. A second four stay in the mesh, at locations 11 and 12, for a game's own shader: of the free packs' 184 skins 2 have a fifth weight, of 0.075 at most.
- **Characters of one mesh and one material are one draw,** each instance with its own joints.
- **Normals** are right under uneven scale, by `cog_normal_to_world`, and a body scaled to 0 gives no broken pixel: a normal or a tangent that the scale leaves no length stays as the mesh has it. A mirrored character is drawn as any mirrored entity is. One mirrored joint alone turns its triangles inside out, which is not handled.
- **`lit` and `unlit` place a vertex by one function,** which each pass's vertex entry point calls, so a pass of depth alone bends a mesh as the picture does.
- **A game's own shader draws a model's other meshes too:** a mesh lacking a location its variant reads is not drawn, but for locations 5 and 6, which it need not test a flag for: a mesh without them gives zeros there, by a buffer of one value for all vertices, and `cog_skin` then moves nothing. So one shader serves a body and the sword that shares its material.

Morphing:

- **A shader takes a mesh's shape by one call,** `cog_morph`, from `cog:wgsl/morph`, before `cog_skin` bends it: a vertex's position, normal and tangent in the mesh's own space, and the same moved by its entity's morph targets (see Morph targets). The include is scene's own, as `cog:wgsl/skin` is, so `lit` compiles with no `mesh_anim` in the game. Decided in [morph: in lit, in unlit and in a game's own shader, before the skin, and in a pass of depth alone](https://github.com/dvoyni/cog/issues/2392).

  ```wgsl
  #include cog:wgsl/scene
  #include cog:wgsl/morph
  #include cog:wgsl/skin

      @builtin(instance_index) instance: u32,
      @builtin(vertex_index) vertex: u32,
  ...
      let shape = cog_morph(in.instance, in.vertex, CogShape(in.position, in.normal, in.tangent));
      let world = cog_world(in.instance) * cog_skin(in.instance, in.joints, in.weights);
      let position = world * vec4f(shape.position, 1.0);
      let normal = cog_normal_to_world(world, shape.normal);
  ```

- **It only reads a vertex moved already,** by its instance and its number, so it is the same however many targets are on. The entry point reads both numbers itself, as D3D12 needs. A shader that needs less, as one for depth alone, gives zeros for the rest.
- **A mesh without targets comes back as it is,** with no `#if` in the author's shader: the include tests the mesh's flag, `HAS_MORPH_TARGETS`, itself, and its other variant has nothing of this in it. So one shader draws a face and the hat on it. An entity given no moved vertices, its weights all 0, is drawn in its mesh's own shape, in the same draw as those given some. A shader that does not call `cog_morph` draws every mesh so, with no warning.
- **The tangent is made square to the moved normal,** and keeps its sign. A mesh with no normals is shaded flat, by its triangles as moved.
- **`lit` and `unlit` alone do it.** The one function by which each places a vertex for every pass takes the shape too, so a pass of depth alone gives the picture's position. Sprites and texts have their own data in that binding, and a terrain has no targets.
- **One binding for matrices and vertices:** group 0's binding 7 is declared by one include, `cog:wgsl/moved`, which `cog:wgsl/skin` and `cog:wgsl/morph` both include, since an entry point may have one variable for a binding. It is an `array<vec4u>`: a joint's matrix is three of them and a moved vertex one, and what is a float is had by `bitcast`. Declared as floats it would not be safe: a packed normal's bits may be a NaN, or a number so small that a GPU may make it 0, and WGSL lets it change either as it is read.
- **An instance has one number,** after the view's indices, in a view that shows an entity given either, as skinning has it. With its highest bit 0 it is where its joints' matrices begin. With the bit 1 the rest is the place in the same buffer, counted in 16 bytes, of a pair, where its joints' matrices begin, or 0, and where its moved vertices do, which scene writes for each entity given vertices in the view. So a skinned mesh without targets reads what it did, and one with both reads 16 bytes more a vertex. `cog_number_get`'s numbers stand in the same place and are told apart by the draw: one with numbers has nothing of a joint's or a target's.
- **A mesh's flag is any module's to give:** `scene_api->mesh_create_with_extra` makes a mesh that counts as having a flag, as it has those of its attributes, and that carries data of the module's own, had back by `scene_api->mesh_get_extra` and let go of by one call of the module's when the mesh goes, a lost device's among the ways, and as the game quits. The call comes on the main thread once a frame ends, with no update running, and never inside one of scene's. scene knows the meaning of neither. Decided in [morph: a mesh with targets made in code, and what the glTF loader makes of a file's](https://github.com/dvoyni/cog/issues/2393).

Cameras:

- A camera is a component, `cog_camera`. Its entity's world transform places and aims it: it looks down the entity's -Z axis with +Y up. The camera itself only describes the projection and where the image goes.
- Perspective cameras take a vertical field of view. Orthographic cameras take the world height they show; 0 means the viewport's height in pixels, so one world unit is one pixel, for pixel-perfect 2D.
- The aspect ratio always comes from the viewport's size in pixels. Scene keeps a depth buffer for each target the forward pipeline draws cameras into, sized to it and made again when that size changes, and every camera drawing into that target shares it; it goes once no camera draws into the target for a frame. A custom pipeline passes its own depth target.
- A camera draws into the target given to the render pipeline, or into its own render-target texture, for minimaps or mirrors, which other materials can then bind. A viewport picks part of the target, for split screen, measured from the target's top left, each edge rounded to a whole pixel, so viewports sharing an edge neither overlap nor leave a gap.
- A camera draws only entities whose layers share a bit with its own. Cameras of a scene draw in ascending order, those of one order by entity index. Each clears color and depth unless told to keep them, so a later camera can draw a UI layer over the world. A UI can also be its own scene, rendered after the world.
- A camera keeping depth tests against what the earlier cameras drew into its target in the frame. The first camera drawing into a target in a frame clears all of its depth even so, whatever its viewport, since what the buffer holds is the last frame's.
- A camera clears only its viewport. A pass's load clears the whole target, so where the viewport leaves part of it out, the forward pipeline keeps the target and draws `cog:shaders/clear` over the viewport instead. A custom pipeline drawing split screen through `scene_api->draw` clears its viewports itself.
- Target pixels are positions in the target a camera draws into: (0, 0) is its top-left corner and (w, h) its bottom-right, with +Y down, as mouse positions and gfx's viewport and scissor are. A camera's viewport does not change them, so the mouse position over the window is already a target pixel for every camera that draws to the window.
- `scene_api->camera_get_ray` turns a target pixel into a world ray for picking. It returns whether the pixel is inside the camera's viewport and gives the ray either way, extended past the viewport's edge, so split-screen picking asks each camera until one says yes. The ray starts on the near plane, so a raycast along it never finds what is nearer than the camera shows.
- `scene_api->camera_get_target_pixel` gives the target pixel where a world position appears, for anchoring UI to objects. It returns whether the camera shows the position: inside its viewport and between its near and far planes. Whether geometry hides it is not tested, and layers do not apply to a position. The pixel is given either way. A perspective projection would mirror a position behind the camera through the centre, so its pixel is mirrored back onto the position's side: clamped to the edge, it places an off-screen marker that points the right way. A position in the camera's own plane gets a pixel far outside the target in its direction.
- Both use the target size of the camera's last render; before its first render, both return false and give zeros.
- Later: multisampling and HDR, with post-processing.

Lights:

- A light is a component, `cog_light`, of three fixed types: directional, point and spot. Its entity places it, by the world transform `scene_api->update` derives, so the entity carries `cog_transform`; directional and spot lights shine down the entity's -Z axis.
- A light only describes itself: color, intensity as a plain multiplier, range, cone angles, layers, and whether it should cast shadows. Nothing in it names a rendering technique; shadow map sizes and similar settings belong to the render pipeline, and a pipeline without shadows ignores the request.
- A light affects only entities whose layers share a bit with its own, so a UI or a first-person weapon can stay unlit by the world. The mirror's layers and `CogLight` in `cog:wgsl/scene` carry them, and the lit shader skips a light whose layers share no bit with the entity's.
- **A light that does not reach a point costs next to nothing there:** a point or a spot light gives nothing past its range, and `cog:wgsl/lighting` skips it there before anything is worked out, for `lit`, terrain and a game's own shader that calls `cog_lighting` alike. Over the research's landscape seen from the air, at 1080p on a small Radeon, 8 point lights that reach nothing add 0.6 ms to the colour pass, where they added 9.1 before, by the least times of three runs of each. Decided in [terrain: its shader, cog's own and a game's, with lights, shadows, fog and decals](https://github.com/dvoyni/cog/issues/2342).
- **An intensity of 1** in a directional light lights a white surface that faces it to 1/π of full white, since `lit` divides by π as glTF's BRDF does. So intensities are Blender's: a sun's strength in W/m², and for a lamp of so many watts, those over 4π, in W/sr (see Lights and cameras, in Models).
- Each scene also has an ambient light: a flat color, black by default. Environment lighting from an image comes with [environment light](https://github.com/dvoyni/cog/issues/2121).
- A light whose entity is not shown is off: it gives no light and no camera lists it, until it is shown again.
- `scene_api->update` computes the lights' world positions and directions; at a frame's first draw scene culls them per view by range, and gives shaders the visible ones in one array in group 0. Every pipeline reads the same array. A camera's visible lights are listed in no particular order.

Render pipelines:

- Scene owns the data: the world's components, world transforms, lights. A render pipeline owns the technique: which passes are drawn, into which targets, and how shadows are made. Lights are therefore the same for every pipeline.
- A render pipeline is a plain function that renders a scene into a target. cog provides the forward pipeline, `scene_api->render_forward`, and a deferred one later. A game's own pipeline is its own function, built from the same public calls as the built-in ones, so it can do anything they do.
- The work all pipelines share is done before them: the CPU's by `scene_api->update`, and the GPU's at the frame's first draw of the scene, which uploads the mirror's changed chunks, the lights and the animation data once per frame, so a scene drawn by two pipelines never uploads twice.
- A pipeline then draws passes with `scene_api->draw`. A pass has a name, a view (a camera entity, or explicit matrices such as a light's shadow view), targets, and the pipeline's own bindings in group 2. Scene culls the entities for that view by their world bounds (see Transforms and visibility, above), sorts them by their materials' blend modes, batches them into instanced draws, writes their instance indices, and draws them in one gfx pass.
- Each material draws through one gfx pipeline for each pass name, mesh layout, mirrored or not, and set of target formats and samples it is drawn with, carrying its render state: blending, culling, depth comparison and depth writes. It is made the first time it is drawn so and reused on later frames, so a pass's targets need not be known before it is drawn. A material whose shader is not ready yet draws nothing, and starts drawing once it is.
- To plan its passes, a pipeline reads the scene's camera entities in order, from `scene_api->get_cameras`, the lights visible to each camera, from `scene_api->get_visible_lights`, and their components and world transforms.
- The forward pipeline draws a `color` pass per camera, in order, and has no group 2 of its own. It has no shadows yet; they come in v0.3.0 (see Roadmap).
- Different scenes can use different pipelines in the same frame, such as a deferred world and a forward UI.

What entities draw:

- An entity carries at most one of each component, so an entity that needs two meshes gets a child node for the second.
- Scene's passes walk, through its kept queries, only the chunks that hold what they need, so an entity costs only what it carries. Custom kinds, such as particles, are the game's own components and queries.
- Sprites and texts are components scene turns into others: in `scene_api->update`, an entity whose `cog_sprite` or `cog_text` changed gets the mesh, the material and the derived data drawing needs, through scene's own command buffer, and one that loses its `cog_sprite` or `cog_text` loses what scene derived, found by scene's removal queries. A flipbook is a sprite playing a flipbook animation.

Sprites:

- An entity with `cog_sprite`, a sprite, a size and a color, draws the sprite. On a change, `scene_api->update` gives it the quad mesh, scene's sprite material unless the entity has a material of its own, which stays, and `cog_sprite_data`: the sprite's page, UV, size, pivot, 9-slice, flags, color and design size, laid out as `CogSprite` in `cog:wgsl/sprite`, which render mirrors into group 0's binding 7, shared with `cog_text_data`. Removing `cog_sprite` removes that data, the quad and the sprite material, and a material of the entity's own stays. A mesh the game sets on a sprite entity holds until its `cog_sprite` next changes what it shows: its sprite, size or color.
- A sprite may change every frame, as a particle that fades or one the game animates does. An entity that has what scene derives for it is written in place, by its chunk, each column stamped once and only where it changed, so a change of color uploads `cog_sprite_data` and moves no row; each sprite shown is looked up once an update, however many entities show it. Only an entity that lacks a part, or whose sprite is not placed, takes scene's command buffer. Outside the tree it costs little more than moving the entity does.
- Scene keeps one sprite material: the built-in sprite shader, alpha blending writing no depth, with no bindings of its own. The atlas is no material's: scene binds each sprite's atlas itself, for each batch, in group 3, its texture as `cog_atlas` and a sampler with its filter, nearest for pixel art, as `cog_atlas_sampler`. So a material is a shader, its state and its own bindings, and serves sprites from any atlas, in the world too. The built-in shader finds a sprite's place on its page, its clip and whether it is sliced in the vertex stage, so a large sprite's many fragments sample and no more, but for a sliced one's, which find their points one by one. All sprites of one atlas share a mesh, the material and the atlas's binding, and draw as one instanced draw, whatever their pages, sizes and colors.
- `cog:sprites/white` is a built-in white sprite, in an atlas of its own, so a plain coloured rectangle is a sprite of it in that colour. It is one pixel, placed as it is embedded, at its first get, so an entity given it draws from its first update, with no load to wait for.
- The size is in world units, and defaults to the sprite's design size, its image's own pixels × its scale, so one unit is one design pixel with a pixel-perfect camera. A 9-slice sprite stretches to the size while its corners keep their design size, and a wrapped one repeats at its design size to fill it (Atlases, in Graphics); other sprites scale. Mirroring is a negative scale.
- The pivot, from the sprite's desc, is the point of the sprite that sits at its entity: measured from the sprite's centre in sprite sizes, +Y up, so (0, -0.5) stands the sprite on its entity. A sprite entity is culled by where it draws: its mesh's bounds scaled to its size around its pivot.
- The color multiplies the sprite, for tints and fading: white shows it as it is, and a zeroed color shows nothing, so an entity given a zeroed `cog_sprite` by a buffer draws nothing until the game sets one.
- A sprite not placed yet, its image still decoding or its id still loading, draws once it is placed, with no further call from the game: at its design size for a size of {0, 0}. Until then its entity has no mesh, so it draws nothing. A sprite of 0, one that failed, or a stale one, which the update logs, leaves the entity nothing scene derived, as removing `cog_sprite` does.
- A custom sprite material, such as a dissolve or an outline, extends the sprite rather than replacing it. Its shader includes `cog:wgsl/sprite`, which reads the entity's `CogSprite` from scene's sprite binding; it places the quad with `cog_sprite_position` and samples the atlas with `cog_sprite_sample(instance, uv)`, which reads group 3's `cog_atlas` and `cog_atlas_sampler` itself and clips, so its 9-slice, wrapped and clipped sprites draw as the built-in shader draws them. Its own fields are its instance component, the game's alone; the built-in sprite material has none. Entities sharing a custom material and an atlas still batch.

Flipbooks:

- A flipbook animation is a list of frames, each a sprite of one atlas, with a duration per frame or one frame rate for all. Uneven timings, as exported by tools like Aseprite, are kept exactly. The frames go to the GPU as a table: each frame's page, UV, size, pivot and end time.
- A flipbook is a sprite entity playing a flipbook animation. While it plays, the sprite shader finds the current frame from the time since the start and takes the page, UV, size and pivot from it; color and 9-slice still come from its `cog_sprite`, and a custom material's fields from its instance component. So flipbooks batch with still sprites of the same atlas, and a custom sprite material works on them unchanged. `cog:wgsl/sprite`'s `cog_sprite_position` and `cog_sprite_sample` find the frame through `cog_sprite_frame`: they reach the entity's animation in the mirror through the draw's index, so they read it themselves, and a flipbook's data starts with a mark that tells it from other formats, so a sprite entity playing any other animation shows its own sprite. The frame is the first whose end lies past the time into the flipbook, else the last.
- With size {0, 0}, each frame keeps its own design size, so frames of different sizes don't stretch. Culling uses the largest frame.
- A flipbook is played on a sprite entity of its frames' atlas, since scene binds the atlas of the entity's sprite.
- `scene_api->animation_create_flipbook` returns at once, as other creates that take resources do, and waits for frames not placed yet, decoding or their id loading; its table is filled once all are, on the main thread. A frame that fails, or frames then found in several atlases, fail the animation, logged with no last error; frames placed already in several atlases, a stale frame, or no duration nor frame rate fail the call. Until it is ready, entities playing it show their own sprite and `scene_api->animation_get_flipbook_frame` gives 0.
- Flipbooks cut from one animation to the next: a fade is ignored, since blending two frames reads as a smear.
- `scene_api->animation_get_flipbook_frame` tells game logic which frame is shown at a time, from the end times kept on the CPU, for hitboxes or footstep sounds.
- Later: an Aseprite loader, ping-pong playback, and billboarding.

Text:

- An entity with `cog_text` draws a `cog_gfx_text`, gfx's laid-out text (see Fonts), with a color and an outline of its own. Scene keeps one glyph mesh per `cog_gfx_text` an entity shows, built once the text is ready and rebuilt in its handle when it is updated, and only then, shared by every entity showing it: each corner's position at location 0, its UV on its atlas's page at location 2, and the page, a `u32`, at location 7, whose spare bits say which of the text's two atlases it reads, its font's or its icons'. The glyph meshes of a scene are runs of one vertex buffer, four corners of 20 bytes a glyph, over one index buffer whose indices never change. An update writes the texts laid out again into a copy in memory, and the frame's first draw takes them to the GPU in one write, with what lies between them where that is less than 64 KB, so a frame that lays out many texts again makes no buffer: on web making one or writing into one costs the browser's answers to its error scopes, about 30 µs, more than the bytes do. Outgrown, the buffers are made again twice as large. A glyph mesh is scene's to lay out, so `scene_api->mesh_update` refuses it. A text drawing nothing, such as a space, has a mesh of one empty quad, so its handle stays. The mesh goes at the end of the update in which no entity shows it any more, and with the scene. On a change, `scene_api->update` gives the entity that mesh, scene's text material unless the entity has a material of its own, which stays, and `cog_text_data`, its colors and outline laid out as `CogText` in `cog:wgsl/text`, mirrored into group 0's binding 7, which it shares with `cog_sprite_data`, so an entity shows a sprite or a text, not both. Removing `cog_text` removes what scene derived, as for sprites, and a mesh the game sets on a text entity holds until its `cog_text` next changes what it shows.
- A text not yet whole when an entity is given it, its glyphs rasterizing or its font's id loading, leaves the entity no mesh until the update after it is, with no further call from the game. A text of 0, or one that failed or went before it was ever whole, the stale one logged by the update, leaves the entity nothing scene derived; one that fails or goes later keeps the glyphs it drew. An id's text whose font failed is whole, and shows nothing (see Fonts).
- Scene keeps one text material: `cog:shaders/text`, alpha blending writing no depth. Scene binds each text's font atlas itself, for each batch, in group 3, as for sprites: its texture as `cog_atlas` and the sampler its rendering needs, nearest for pixel fonts, as `cog_atlas_sampler`. Entities showing one text with one material batch into one draw.
- A text's icons (Markup, in Fonts) are quads of its glyph mesh, so a text with icons is one draw still, and no icon parts from its text in depth. Group 3 holds their atlas beside the font's, with a sampler of its own, so icons keep their atlas's filter and mips; a text with no icon has the atlas of `cog:sprites/white` bound there. Two texts batch only where both atlases are the same.
- The size is the em size in world units, so one unit is one pixel with a pixel-perfect camera. The pivot places the text block around the entity, as for sprites.
- A color multiplies the text. SDF fonts also take an outline, with its own color and a width in ems, clamped to the font's widest outline, `max_outline`; bitmap and pixel fonts ignore it. An icon keeps its own colors, takes the text's alpha alone and has no outline. It is its whole sprite in its box: the sprite's pivot, 9-slice and wrapping are not read.
- A text appears once every glyph it needs is rasterized, fallback glyphs included, and its icons' sprites and its runs' fonts are there, never half drawn, after a device loss too, and an update of the `cog_gfx_text` keeps the glyphs drawn before until the new layout is whole, the entities showing it unchanged.
- `cog:shaders/text` draws letters and icons through `cog:wgsl/text`'s `cog_text_sample`, and the three renderings through its `cog_text_color`, by the rendering `CogText` carries: an SDF glyph's edge, and its outline's, widened by the field's screen-space derivatives to about a pixel, so it stays sharp drawn large and smooth drawn small; a bitmap glyph's coverage as it is; and a pixel glyph's hard edges, whole or nothing.
- A custom text material, such as a gradient or a wave, extends `CogText` as custom sprite materials extend `CogSprite`: its shader includes `cog:wgsl/text` after `cog:wgsl/scene`, reads the entity's `CogText` from scene's text binding with `cog_text(instance)`, takes each fragment's colour from `cog_text_sample(text, uv, page)`, which samples the right one of group 3's two atlases, a glyph's as `cog_text_color` gives it and an icon's its own at the text's alpha, called in uniform control flow, and clips by calling scene's clip helper. Its own fields are its instance component. A shader that samples `cog_atlas` itself and calls `cog_text_color` instead draws a text without icons right, and icons wrongly.

Time and animation:

- Each scene has a clock. `scene_api->update` advances it by the loop's time, `platform_api->loop_time`, which stands still while the app is suspended and while the loop is paused, since its previous update, or since the scene was made for its first, multiplied by the scene's time scale. A time scale of 0 pauses the scene. A scene not updated keeps its time.
- An animation is a resource: a block of data on the GPU plus a duration. Scene does not interpret the data; the material's shader does. So built-in and user animations are the same thing: `cog:shaders/sprite` reads the flipbook format, and a user shader can define its own, such as vertex animation textures or a waving flag.
- An animation's data also stays in CPU memory, since keyframes are small: each `scene_api->update` packs the data of every animation its entities play, each once, which the frame's first draw uploads into group 0's `animation_data`, and again after a device loss. An entity's `data_offset` is where its animation's data starts there, in `u32`s.
- Playing an animation only stores its start, with its speed and whether it loops. Shaders get the scene time and each entity's animation fields, and compute the frame or pose from the time since the start. Nothing changes on the CPU while an animation plays. A character's motions are no such animations: their poses are worked out on the CPU, of those in view (see Skeletal animation).
- An entity's starts and fades count from when its state came onto it, `cog_animation_state`'s `spawned`, a spawn time (see Described components, in ECS), which ecs fills from the world's time, and scene sets that to its clock as it is made and at each `scene_api->update`. An entity drained between two updates counts from the last one, as an animation played then does, and one that appears in a paused scene waits at its start. So state given with a start of 0, in a creation or by a prefab, plays from the moment the entity appears, whatever the clock says, and one of 0.5, at a speed of 1, begins half a second later, held at 0 until then, or, where it loops, coming round to it; a hundred copies made at different times each play from their own. `scene_api->animation_play` does the sum for the game, and scene does it for its shaders, which get what they did.
- The speed is the entity's: 1 by default, and kept for the animations it plays next. The time into an animation is the scene time since `spawned`, times its speed, less its stored start, so a speed of 0 holds it and a negative one plays it backwards; it wraps at the duration when the animation loops, and is held between 0 and the duration when it does not. `cog:wgsl/scene`'s `cog_animation_time` computes it on the GPU as `scene_api->animation_get_time` does on the CPU, so shaders need not know how the start is stored.
- Playing a new animation can fade from the previous one over a given time; shaders get both animations and the fade, which `cog_animation_fade` gives from 0 to 1. Fading from no animation is a cut. Changing the speed moves the stored start time, so the animation continues from the same point instead of jumping. Stopping leaves the entity with no animation, which shaders see as a duration of 0, at time 0.
- `scene_api->animation_get_time` computes on the CPU how far into its animation an entity is, for game logic such as footstep sounds.
- What an entity plays is its `cog_animation_state`, public and read directly, and written through `scene_api->animation_play`, `scene_api->animation_stop` and `scene_api->animation_set_speed`, which take its scene for the clock: a call per entity, for what changes more rarely than movement. Each writes the component at once, through scene's own buffer, so the next call reads what it did; one that adds the component, to an entity that had none, moves the entity's row as a drain does, so the pointers a walk holds into its chunks are not valid after it. An entity not alive in the scene's world is ignored, silently.
- An animation is ready as soon as it is created, from any thread. A managed one still loading can be played: shaders see it, and its time counts, once it is ready, from when it was played. Until then, and once it is destroyed or its id unloaded, the entity plays nothing, silently, and its time reads 0.
- Animating transforms, such as a door swinging or a platform moving, is not scene's job: it changes hierarchy, culling and game state, so the game sets transforms from its update, and `mesh_anim` those that a model's clips move (see Plain nodes that move, in Skeletal animation).

Threads and sound:

- Render pipelines run on the main thread, inside the render callback.
- `scene_api->update` moves each sound emitter's voice to its entity's world position, playing or not, and the listener to its entity's world position and rotation, so 3D sound follows the scene without the game doing anything. Shown is drawing's, so a hidden entity's sounds follow it too. A scene not updated leaves its emitters and the listener where they were, and an emitter or the listener removed keeps its last place. No emitter is removed: one whose voice has ended stays on its entity and does nothing, and a created voice on it moves with its entity while silent, so played again it is heard from the entity's place. Removing an emitter, or destroying its entity, leaves its voice playing, for the game to stop or destroy. An emitter on an entity without `cog_transform` has no world position, so its voice stays where it is; one whose chunk's emitter and world transform are unchanged since the last update is sent nothing. A sound emitter does not belong in a prefab, whose copies would all move one voice (see Prefabs, in ECS).
- Audio has one listener, so at most one entity, in any scene, is the listener: `scene_api->set_listener(scene, entity)` takes it from whichever had it, and entity 0 gives up the scene's. While an entity is the listener, each update of its scene sets the listener over what the game gave `audio_api->set_listener`.
- Mesh, material and animation functions are thread-safe and queued, like gfx resource functions, so loaders running as background jobs can create them. Scene's other calls are not, as the world's are not (see ECS): they are made from the update, from `main()` before `cog_run`, or from render, and `scene_api->update` never runs beside a render.

## Models

A model is a glTF 2.0 file, `.glb` or `.gltf`, loaded as any resource and put into a world as any prefab: its nodes entities, with their meshes, materials and textures as the artist made them. A file is a prop, or a whole level laid out in Blender. Decided in the map [cog: glTF models, a file's meshes, materials and nodes loaded and put into a world](https://github.com/dvoyni/cog/issues/2115).

```c
cog_plugin_register_builtins();
cog_plugin_register_builtins_3d();     // skeletal animation and cog_gltf_loader_register(), and what later 3D work adds
cog_decoder_register_builtins();       // its images are read by the decoders

cog_prefab hero = ecs_api->prefab_get("hero.glb");
...
ecs_api->command_buffer_instantiate_prefab(buffer, &(cog_prefab_copies){.prefab = hero, .count = 1});
```

- **It is a loader and no plugin,** with no api: a game calls `cog_gltf_loader_register`, declared in `cog/gltf.h`, or the 3D call that makes it (see The 3D call, in Plugins), and nothing else of glTF's. It registers `*.gltf` and `*.glb`, each with its file and its traits. What it makes is ecs's, scene's, gfx's and mesh_anim's own, asked for by their calls. Decided in [gltf: the 3D plugins and their register call, and what glTF's is made of](https://github.com/dvoyni/cog/issues/2140).
- **It gets ecs, scene and gfx from the registry when it first runs.** In a composition without one of them the model fails, the error naming the one missing. It gets mesh_anim so too, and does without it (see Skeletons, skins and clips, below). It reaches no device, so there is no headless one: it runs over headless gfx unchanged.
- **What an id holds:** the file's own is the prefab, and each thing in it has a sub-id, its number the file's, so it may change with a new export:

  | Sub-id | What it holds |
  |---|---|
  | `hero.glb#mesh/3/0` | the file's mesh 3, its primitive 0 |
  | `hero.glb#material/2` | the file's material 2 |
  | `hero.glb#material/default` | the material of a primitive that names none |
  | `hero.glb#image/3` | the file's image 3, one inside the file alone |
  | `hero.glb#skeleton/0` | the first skeleton the loader made |
  | `hero.glb#skin/0` | the file's skin 0; two alike are one |
  | `hero.glb#motion/Walk` | the clip of that name |
  | `hero.glb#motion/7` | the file's clip 7, where it has no name or one that a clip before it has |

  A game may take one by itself, `scene_api->mesh_get("hero.glb#mesh/3/0")`, which loads the whole file. By a part's name, which outlives an export, it finds the part in the prefab and reads its mesh or its material there with no copy, `ecs_api->prefab_find` then `ecs_api->prefab_read`.
- **Placing one:** a copy is made, placed, changed and searched as any prefab's (see Prefabs, in ECS). A transform given to a copy replaces the root's whole, as in any prefab, and the root of a file with a single top node is that node, which may have a scale or a rotation of its own. A game that wants to keep them reads the root's transform from the prefab and changes the position alone:

  ```c
  cog_transform at = *(const cog_transform *)ecs_api->prefab_read(hero, (cog_entity){0}, scene_api->transform_component());
  at.position = (cog_vec3){4, 0, 2};
  ```

- **A `.glb` for props, and for levels a `.gltf` with its images beside it.** Files are read whole, so a level's images packed inside it stand in memory beside what is made of them: a level of 54 MB takes 145 to 147 MB of the game's memory on the web as a `.glb`, and 133 to 136 with its images beside, and is ready a little sooner. In a pack both take 145 to 147. Models that name one image by its path share its texture.
- **A model loaded stays as it is** until its id is unloaded, its prefab among it; unloading it takes its meshes, its materials, its skeletons, skins and motions and the images inside it, and lets go of the images beside it.

### What of a file is read

The reader is cog's own, over the JSON reader. Decided in [gltf: how much of glTF is read, by which reader, and what a file that asks for more gets](https://github.com/dvoyni/cog/issues/2135).

- **`.gltf` or `.glb` is told by the first bytes,** and not by the name. A buffer is the one packed in a `.glb`, a file beside it, found by the rules of an image's path (see Images, below), or base64 in the JSON. One that nothing in the file reads is not looked for, such as the one a packed view falls back to, which may have no data.
- **A view packed by meshopt** is unpacked once, where a mesh, an image, a skin or a clip of the model lies in it. One that holds only what is not read is left packed.
- **Accessors of every kind,** interleaved or not, sparse ones too, and one with no buffer view is zeros.
- **The extensions:**

  | Extension | |
  |---|---|
  | `KHR_texture_transform`, `KHR_materials_unlit`, `KHR_materials_emissive_strength` | read (see Materials, below) |
  | `KHR_mesh_quantization` | read (see Meshes, below) |
  | `KHR_lights_punctual` | read (see Lights and cameras, below) |
  | `KHR_node_visibility` | read: a hidden node |
  | `KHR_animation_pointer` | not read: the clip's other channels play, with one line in the log |
  | `EXT_texture_webp` | read: the game registers the WebP decoder, and the error in a game that did not names the call |
  | `EXT_meshopt_compression`, `KHR_meshopt_compression` | read, with their filters, always, with no call to register, and both alike: a view of either may be packed by the versions and the filters of the other |
  | `KHR_draco_mesh_compression` | not read; the error of a file that requires it suggests exporting with meshopt |
  | `KHR_texture_basisu` | not read, since cog's KTX2 takes no Basis Universal; the texture's PNG or JPEG is used where there is one |
  | `EXT_mesh_gpu_instancing` | not read, with a warning where a file only uses it, since Blender does not mark it as required, and copies would be missing in silence |
  | `KHR_materials_transmission` | read as alpha blending (see Materials, below) |
  | any other `KHR_materials_*` | not read; a file that requires one loads without the effect, with a warning naming it |
  | any other | not read |

  A file that requires any other that cog does not read fails, naming it. Those a file only uses are named in one info line for the file, but for `EXT_mesh_gpu_instancing`, whose warning names it.
- **A file that breaks the specification loads as far as it can be used:** with a scene that names a node which is no root, an image that is missing, a colour a little above 1, or bounds that are wrong, since cog works out its own. A fifth of the free packs' files break it somewhere.
- **It fails whole, the message naming the place in the file,** for:
  - JSON that is broken, with its line, as [JSON](#json) says;
  - a `.bin` that is missing;
  - data past the end of its buffer, an index past the vertices, or a packed view that is damaged;
  - attributes of unequal counts;
  - a skin whose joint is no node, or which has fewer matrices than joints, and a vertex that follows a joint past its skin's last;
  - a morph target whose vertices are not as many as its mesh's;
  - a clip's channel that names no node or no sampler, one whose sampler names no accessor, times that are no floats, values that are not of what it moves, or not as many as its times, for weights one for each target of its mesh at each;
  - nodes that go round, or one with two parents;
  - a glTF version cog does not read, 1.0 among them.
- **A damaged or crafted file fails and is never read outside its memory:** every offset, count and index is checked before it is used, in 64 bits, since `size_t` has 32 on the web. That is more than cog promises of its decoders, through which a model's images still go (see Data, in Errors).
- **A small file that asks for far more than its size fails too,** before it fills the game's memory or holds it for minutes, by limits that no real file meets:

  | Limit | What a file without it could do |
  |---|---|
  | 1 048 576 entities, a node's own and one for each primitive of a mesh of several, and 1 GB of their materials' names | a few nodes that name one mesh of many primitives multiply: 2000 of each, in 120 KB, are 4 million entities and 1.9 GB |
  | 1 GB of vertices and indices in all its meshes, and 256 MB in one | many primitives name one accessor, which may have no data and be zeros by its count alone: 40 of them, in 1.5 KB, are 10 GB |
  | 1 GB in all its views packed by meshopt, unpacked, and 256 MB in one | a run of equal bytes packs to almost nothing |
  | 1 GB of keys in all its clips, a curve's counted as the 32 that each may become, a morph target's weight as two, and its track as 64 bytes and its name's | many channels name one sampler, and each reads its keys |
  | for its tangents, the squares of the triangles at each vertex add up to 2³⁰, about 32 000 triangles at one vertex | meshoptimizer compares each with each: 65 000 at one take 2 s, and time grows by the square; different points that its table puts in one place count as one vertex, since it compares those too |
  | 134 217 728 vertices read to tell how far its skins reach, a mesh's once for each skin it has | many skins name one mesh, and each reads it whole |
  | 1 GB of morph targets in all its meshes, each counted as the 24 bytes a vertex that its positions and normals are in floats | targets name accessors that have no data and are zeros by their count alone |
  | 256 extensions in each of its lists, and 1024 materials in its traits | each is looked for among the others: 40 000 in the traits of 40 000 materials take 7 s |
- **Skins and clips are read** (see Skeletons, skins and clips, below), and so are **morph targets** (see Morph targets of a file, below).

### The tree

A model is a prefab whose tree is the file's. Decided in [gltf: a model as a prefab, what it holds and what its file's nodes become](https://github.com/dvoyni/cog/issues/2137).

- **The scene:** the one the file marks as its own, else its first; the others are left out, and the log names them. A file with no scenes gives all its nodes that have no parent. The scene's list is followed: a node it names whose parent is outside the scene is a top node, and that parent is dropped, as in Kenney's files; one it names together with a node above it stands once, under its parent.
- **The root:** a single top node is the prefab's root, with its name, its transform and its mesh. With several, or none, the loader adds one above them, with no name, no mesh and a transform that moves nothing. So a second top node added by the artist puts a root above the first, and a game finds the parts it needs by name rather than taking the root for one.
- **A node is one entity,** but for a bone, which is a joint of a skeleton and no entity, and a skinned mesh, which stands directly below its character (see Skeletons, skins and clips, below), with a `cog_node`, a `cog_transform` and, where it has one, its mesh and material. One with no mesh is an entity too, as a spawn point must be. None has a `cog_visibility`, since an entity without one is visible on layer 1, but for one hidden by `KHR_node_visibility`, whose own says it is not visible, on layer 1.
- **A mesh of several primitives,** one for each material as a rule: the node's entity has neither mesh nor material, and each primitive is a child of it with a transform that moves nothing, after the node's own children, named after its material. So the glass below the car is found by name, whatever the materials' order in Blender. One with no material, or whose material has no name, has no name.
- **Names** are prefabs' own, exactly as the file has them, never made unique, and `ecs_api->prefab_find` gives the first in tree order, in the whole or below one entity, which is how a name that repeats is told apart: Blender repeats them under each instance of a collection. A node with no name is not found by one.
- **Transforms:** a negative scale is kept. A `matrix` is split into position, rotation and scale; one that is skewed gets the nearest, with a warning naming the node.

### Meshes

Decided in [gltf: a file's meshes in cog's one interleaved layout, and what a file leaves out](https://github.com/dvoyni/cog/issues/2134).

- **A primitive is a mesh,** made once however many nodes have it. Primitives that share a list of vertices store it whole each.
- **A mesh has the file's vertices exactly as they are:** the same values, in the same order and number, each attribute in the file's own format, interleaved into the mesh's one buffer. None is packed smaller, dropped, or left out because `lit` does not read it, so a game may rely on them. A game that wants smaller vertices runs gltfpack on the file, whose smaller formats are kept too.
- **Each attribute is at one location in every model,** so one shader fits them all:

  | Location | Attribute |
  |---|---|
  | 0 | `POSITION` |
  | 1 | `NORMAL` |
  | 2 | `TEXCOORD_0` |
  | 3 | `TANGENT` |
  | 4 | `COLOR_0` |
  | 5, 6 | `JOINTS_0`, `WEIGHTS_0`, by which a mesh is bent (see Skinning, in Scene) |
  | 7, 8, 9 | `TEXCOORD_1`, `TEXCOORD_2`, `TEXCOORD_3` |
  | 10 | `COLOR_1` |
  | 11, 12 | `JOINTS_1`, `WEIGHTS_1` |
  | 13, 14, 15 | the artist's own, such as `_WIND`, in the order of their names |

  Those that do not fit are named in a warning, a matrix of the artist's own among them, since it takes several.
- **What differs from the file:**

  | In the file | In the mesh | Why |
  |---|---|---|
  | 8-bit indices | 16-bit ones | WebGPU has none of 8 |
  | positions and UVs in plain integers, of `KHR_mesh_quantization` | floats of the same value | `lit` reads floats |
  | a colour of three parts in 8 or 16 bits | an alpha of 1 beside them | WebGPU has no such format |
  | any other attribute of three parts in 8 or 16 bits, or of one | a part of 1 after the three, or of 0 after the one, as a shader reads what a format lacks | the same |
  | a normal map and no tangents | tangents added | the map cannot be shown without them |
  | a base colour texture that is moved, or on another UV set | the UVs at location 2 moved, as floats, or that set and `TEXCOORD_0` swapped | else every shader would do it |
  | strips and fans | the same vertices, their indices as a list of triangles | a mesh draws only that |
  | points and lines | left out, with a warning | the same |

- **Tangents** are made as the file loads, by meshoptimizer's `meshopt_generateTangents` in its mode that agrees with MikkTSpace, only where the primitive's material has a normal map, the file's or one that its traits' keys name, and the file gives none; a material's file that the traits name is not looked into, so a mesh on one with a normal map needs its own. A vertex that needs two is repeated at the end, so the file's vertices keep their numbers; two that differ by rounding alone are one. They are made from the vertices as the mesh has them, its UVs at location 2 among them. A mesh without normals or UVs gets none, and leaves its normal map out. A shader that needs tangents without a normal map gets them by a tick in Blender's export. There is no public call that makes them for a mesh made in code.
- **Normals are not made:** `lit` shades a mesh without them flat, as glTF asks.

### Materials

Decided in [scene: what lit gains for glTF's materials, and what a mesh without them pays](https://github.com/dvoyni/cog/issues/2133). What `lit` does with each value is in Scene, Materials.

| In the file | In cog |
|---|---|
| the core material | `cog:shaders/lit` |
| `KHR_materials_unlit` | `cog:shaders/unlit` |
| `KHR_materials_emissive_strength` | multiplied into `emissive` |
| `doubleSided` | no culling, else back faces are culled |
| `alphaMode` `BLEND` | alpha blending, with no depth written |
| `alphaMode` `MASK` | opaque, with the file's cutoff as `alpha_cutoff` |
| `KHR_materials_transmission` | alpha blending in any `alphaMode`, with no depth written, the clearest glass at an alpha of 0.25 |
| a normal scale or an occlusion strength of 0 | that texture left out, since 0 means 1 to `lit` |
| `KHR_texture_transform` and `texCoord` | the base colour texture's, applied to the mesh's UVs as it loads; where there is none, its first texture's |
| a primitive with no material | glTF's default: white, fully metallic and rough |

- **Each material is made once** and shared. The loader writes every number of `material`, glTF's default where the file leaves one out, 1 for `metallicFactor` among them, since Blender leaves it out exactly where it is 1.
- **A texture that needs other coordinates than the base colour's is left out,** with a warning naming it. What is lost is mostly occlusion baked on a UV set of its own. Where it is the emissive or the metallic and roughness texture, that material is made with no emissive or no metal: the texture kept either to a part of the surface, and the number alone would have the whole of it glow, or be metal. A mesh that lacks the UV set its material names has no UVs at location 2, so `lit` draws it with no texture, and a warning says so.
- **The specification is followed where packs look wrong by it:** a file whose materials are fully metallic with nothing to reflect stays so, and masks an author kept in vertex colours are multiplied in.
- **Glass is alpha blending,** though glTF asks for more: what is behind it bent, blurred by its roughness and coloured by its volume, which needs a copy of the picture behind it, until [its own ticket](https://github.com/dvoyni/cog/issues/2258). Blender writes this extension for a material's Transmission, the usual way to make glass there. The alpha is 1 - 0.75 × the transmission × the greatest channel of the base colour, its texture left aside, since light takes the glass's colour on its way, so that dark glass hides what is behind it and clear glass still shows itself. A cutoff is multiplied by it too. Highlights fade with the glass, and its far side shows through its near one in no order. These stay opaque:
  - one whose transmission has a texture, which keeps it to a part of the surface: the number alone would make glass of a lamp's stand too;
  - a metal, by its number, where no texture says what is metal;
  - one with `KHR_materials_scatter`, as wax, which spreads the light that gets into it.
- **[Clearcoat](https://github.com/dvoyni/cog/issues/2259), [iridescence](https://github.com/dvoyni/cog/issues/2260), sheen and the like** are not read: a game writes a shader for them (see A shader of the game's own, below).

### Images

Decided in [gltf: a model's images, shared by path between models, colour or data, and their samplers](https://github.com/dvoyni/cog/issues/2132).

- **An image named by path is an ordinary id,** relative to the model's folder, so models that name one share its texture, and it is a dependency of the model. `%20` and its like are decoded and `../` folded before the id is made, so every model names one image by one id. A web address, an absolute path, or one that leaves the game's root is warned about and counts as missing.
- **An image inside the file,** packed in a buffer or written as a `data:` URI, is `hero.glb#image/3`. Only those a material uses are made.
- **Colour or data:** base colour and emissive are colour; normal, metallic-roughness and occlusion are data, and must be linear.
  - An image by path is what its own traits say, `{"linear": true}` in `rock_normal.png.traits`, since it belongs to no one model (see A file's traits, in Resources). One used as data that came out as colour is warned about, with the fix: `rock_normal.png is a normal map in rock.gltf: add {"linear": true} to rock_normal.png.traits`. The loader waits for its images beside the model to be made, not decoded, but for a shader of the game's own (below), by `core_api->resources_wait`, then sees it by `gfx_api->texture_get_format`, which tells nothing of a KTX2 not decoded yet, and does not change it, since the image would then depend on who loaded it first.
  - One inside the file has no traits: the loader makes it linear where only data slots use it. One used both ways is colour, with a warning: a wrong base colour shows far more than an occlusion or a roughness read too dark. Khronos' VirtualCity has twenty such.
  - `cogtool write-traits <folder>` writes the traits a folder of models lacks (see Files, Pack files).
- **A missing image, or one by path that does not decode, leaves the model loaded:** its error is logged as any image's, and the material draws with that slot's default (see Scene, Materials). One loaded as something else than a texture, as a file of a format no loader is registered for is, and a texture whose only image is Basis Universal, count as missing too, each with a warning. One inside the file is a resource of the model's own, so where it does not decode the model fails, as any id does, the error naming the call to add where no decoder takes it.
- **The format is told by the bytes,** as of every image: the file's `mimeType` is not read, so a resource set's KTX2 under a `.png` works.
- **One sampler for each material,** the base colour texture's, else its first texture's; a texture that asks for another is warned about. It is one of cog's own, `cog:samplers/linear_repeat` and its like, by the wrap and by the magnification filter, which decides linear or nearest. Mips are always used. Where the two directions wrap differently, the one that is not clamp wins, or the first where neither is, with a warning. There is no anisotropic filtering.

### Skeletons, skins and clips

What of a file `mesh_anim` moves, and what the loader makes of it. What is done with it is in Skeletal animation. Decided in [skeletal: what a character is in a world, whether its bones are entities, and how its meshes share one pose](https://github.com/dvoyni/cog/issues/2287), [skeletal: a clip as a resource, its form, its name, and clips from another file and from code](https://github.com/dvoyni/cog/issues/2288) and [skeletal: clips that move plain nodes, a chest's lid or a windmill, with no skin](https://github.com/dvoyni/cog/issues/2291).

- **It is made through `mesh_anim_api`.** In a game without that plugin a model loads with its bones as plain nodes and its meshes in their bind pose, and a line in the log says so.
- **The character's entity** is the lowest node above all the joints of a skeleton and all the meshes skinned to them, a file's root as a rule, and carries the `cog_skeleton`. In a level each armature has its own.
  - Nodes between it and the first joint are joints too, so an armature scaled by 100, as FBX2glTF writes it, comes out right.
  - Skins that share a joint are one skeleton. Where two skeletons would fall on one entity, or one's entity would stand above another whole, as with meshes laid beside their armatures in a level, each takes the lowest node above its joints alone, and those that still meet are one skeleton.
- **Bones are no entities,** so `ecs_api->prefab_find` does not find them.
- **A skinned mesh** stands directly below the character with a transform that moves nothing, since glTF ignores a skinned mesh's own, with its `cog_skin`. Two skins of the file with the same joints and matrices are one, had by the number of the first.
  - What stands below its node in the file stays where the file has it: a node with others below it leaves an entity with no name in its place, and they stand below that.
  - One hidden by its own node or by one between it and the character is hidden.
  - A skin with no joint, or with one outside the model's scene, is left out with a warning, and so is one on a mesh whose vertices follow no joint. Its mesh is an ordinary one.
- **What the artist hung on a bone,** a mesh, an empty, a light or a camera, hangs on its joint: each joint that holds something has one entity, named after it, `node/12` where that is the joint's name, below the character, with a `cog_joint_bind`, and the artist's nodes stand below that as in the file. A bone with a component in its custom properties has such an entity too, with that component. A joint that holds nothing has none.
- **A plain node that some clip moves from its rest** is a joint and keeps its entity, with a `cog_joint_bind` by its own name. Its character is the lowest node above all that clips move together: the nodes one clip moves belong together, and so do those that stand one below another. A clip that moves a skin's joints and plain nodes is one motion on one skeleton.
  - Whether a node is moved is told by its keys, read before the skeletons are made, since exporters write channels for nodes that stand still too. One whose keys cannot be played is a joint at rest, so that its clip's motion warns of it.
  - Moved nodes whose character would be a skin's too, or one of its joints, are of that skin's skeleton. Clips alone never join two skins' skeletons, so nodes that a clip moves with the joints of both are of the one it moves most.
  - A skinned mesh's node with nothing below it is no joint, whatever moves it, since glTF ignores its place.
  - A node between that character and a moved one, or between two moved ones, is a joint too, at rest, with its entity and a `cog_joint_bind`, so that what is below it stands where the file has it.
  - Any other node is an ordinary entity, the game's to move. A file with no skins, in which clips move nothing below a root and no morph target, has no skeleton.
- **The root is never moved:** a clip's channels for the character's own node are left out, with a warning that names the clip and the node and says to put the object below an empty, and the rest of the clip plays. Channels that keep it at its rest, as exporters write them, are left out silently. So a file whose only node is moved, such as a windmill exported as one object, stands still. The root the loader adds above several top nodes leaves them all to move.
- **More than 8 groups of moved nodes that no clip ties together,** those whose morph targets move among them, below one root are warned of, since a character plays 8 motions at once.
- **A joint with no name in the file,** or with one that a joint before it has, is named by its node's number, `node/12`, and a repeated name is warned of.
- **Every clip of the file is a motion,** loaded with it, each in a piece of its own, and none of it goes to the GPU. It is had by the clip's name, `hero.glb#motion/Walk`, since numbers change as an artist adds an action. One with no name, and the second and later of one name, go by the clip's number, `hero.glb#motion/7`, a repeated name warned of, and one whose number is another clip's name is left out with a warning. A name the file lacks is an error that lists those it has, once the file has loaded: `mesh_anim` keeps an id asked for before that until then.
  - A clip that moves joints of several skeletons is a motion of the one it moves most, with a warning.
- **`CUBICSPLINE` keys** become ordinary ones as they load: the file's own, and between two of them one each 60th of a second, but no more than 31, which keeps the lines between them within about a thousandth of the way from the curve where the two keys are half a second apart or more, and three where they are a quarter. `STEP` stays.
- **A channel whose data cannot be played,** with times that do not rise, a number that is not finite, no key, or a node that a channel of the clip before it moves in the same way, is left out, with one warning for the clip that names the first and says how many. One that names what is not there fails the file (see What of a file is read).
- **Not read:** clips that move a colour, a light's strength or visibility, `KHR_animation_pointer`, with one line in the log. Those that move morph targets' weights are (see Morph targets of a file, below).
- **A file loaded for its motions alone:** `{"motions_only": true}` in its traits, for a library of clips that brings a body along, as many packs' do. It has its skeletons and its motions by the same ids, and no mesh, skin, material or image is made or asked for. Its prefab, copied, is an entity with a skeleton and no mesh.
  - That entity is the character, at the place and by the name the file gives it, and beside it stand only the nodes above it, where it is not the root, and the root. A plain node that moves is a joint of its skeleton as ever, and has no entity. Lights, cameras and custom properties are left out too.
  - Nothing of what is left out is read or waited for: no view it lies in is unpacked, and a buffer with nothing of the clips' is not looked for. So a file whose mesh or image has damaged data, or none, loads, while one whose JSON describes them wrongly fails as it does without the trait.
  - The other traits mean nothing beside it: no shader or texture that `materials` names is loaded, and `light_scale` has no light. They are still read, and a wrong one fails the file.
- **A damaged one** is refused or warned of as the rest of the file is, and never read past its end.

### Morph targets of a file

What the loader makes of a mesh's targets. What is done with them is in [Morph targets](#morph-targets). Decided in [morph: a mesh with targets made in code, and what the glTF loader makes of a file's](https://github.com/dvoyni/cog/issues/2393) and [morph: weights moved by a clip, with a skeleton or without, and what the game's own do over them](https://github.com/dvoyni/cog/issues/2391).

- **They are made through `mesh_anim_api`,** `morph_mesh_create`. In a game without that plugin a model loads without its targets, with one line in the log.
- **Read in every form accessors come in:** floats, 8 and 16 bits, normalized or not, sparse, with no data, and packed by meshopt. A vertex that the loader repeats for its tangent has its targets repeated.
- **Names** are the mesh's `extras.targetNames`, else its first primitive's, else numbers, `target/0`. Where the list is shorter than the targets the rest go by number, with a warning, and so does the second of one name, and one named as another's number.
- **Default weights** are those of the first node that has the mesh, else the mesh's own, else 0. Another node with others gets the first's, with a warning.
- **A target that moves nothing in a primitive** keeps its name there and takes no memory. Of a face's targets most are empty in most of its primitives.
- **UVs and colours that a target moves,** and what else it moves but positions and normals, are left out, with one line in the log, and its tangents silently. So are its normals on a mesh that has none.
- **More than 256 on a mesh:** the first 256 are kept, with a warning. **Primitives of one mesh with different numbers of targets,** which glTF forbids, each keep their own, with a warning.
- **What fails the file:** a target whose number of vertices is not its mesh's, data past the end of a buffer, a number that is not finite, and targets past the limit of memory (see What of a file is read, above).
- **A mesh and all its targets are made in one piece** of the loader's work, as any mesh is, so it is never drawn without some. A face of many targets may hold a frame on the web, which `zig build bench-characters` measures.
- **A clip's weights** are tracks of its motion, one for each target, by its name, on steps, lines and curves as joints' are.
  - One that stays at the default from end to end is left out, and one held at another value is kept with one key: in 16 of 20 real clips that move joints and weights together no target changes, and they would else hold a face still. So a clip that keeps a face neutral on purpose does nothing over another that moves it. A weight within 0.0001 of the default is at it, and what is left out does not count for the motion's length.
  - A clip that moves one name in two ways on two meshes keeps the first, with a warning that names both. A target that stays at its default on one of them is moved in the other's way alone, and nothing is said.
  - A clip that moves targets and no joint is a motion of the skeleton that the first of their meshes is below, one that has its skeleton for its targets alone before the others. Weights that a clip moves on a mesh of another character than its motion's, or on a node that has no targets, are left out as a channel that cannot be played is, with that warning.
- **A model whose clips move targets of meshes that no skeleton stands above** gets a skeleton for them, with no joints where nothing else moves, on the lowest node above those that clips move together, as for doors and windmills, and on the mesh's own entity where that is the file's root. A mesh below a skeleton uses that one. Flags side by side in a level's file so share a character and its 8 motions, and each below an empty, or in a file of its own, has its own.
  - Whether a clip moves them is told by its weights, read before the skeletons are made, for these meshes alone. One whose keys cannot be played counts, so that its clip's motion warns of it. A model none of whose clips takes such a target from its default, or moves anything else, has no skeleton, and so no motion of them.
  - A clip that moves such a mesh's targets and joints too is one motion on one skeleton, as with a plain node: beside a skin's armature the character is then the lowest node above both. The mesh is no joint, and nor is a node on the way to it alone.
- **`motions_only`** reads the names and the default weights, which tracks need, and no target.
- **Nothing in the model's traits** is about them: the heaviest real face takes 3 to 5 MB, and an artist leaves a target out of the export.

### Custom properties

What an artist writes on an object in Blender for the game becomes a component on its entity. Decided in [gltf: a node found by its name, and what an artist writes on it for the game](https://github.com/dvoyni/cog/issues/2138).

In Blender an object has a property `game.spawn`, of the type Python, holding `{"team": 1}`. The file has

```json
{"name": "Cube.003", "extras": {"game.spawn": {"team": 1}}}
```

and the entity a `game.spawn` with `team` 1, in every copy, which the game finds by a query.

- **A property named after a described component is that component,** the game's or cog's own, such as `"cog_visibility": {"layers": 2}`, but `cog_node`, since the tree is the file's. The component is registered and described before the model is loaded, as for any prefab.
- **Its value is what stands beside the component's name in a prefab's file,** read by the same code, `cog_component_read_json` (see A prefab's file, in ECS), in a game that leaves that file's loader out too: a field left out has its default, and `{}` is a tag or a component of defaults. It goes over what the loader sets, only the fields written.
- **An entity field holds a node's name,** `"game.button": {"door": "Door.003"}`, found in the whole model, the first in tree order where it repeats, as `ecs_api->prefab_find` gives it, and in a copy it is that copy's own door. A name that is not there warns, and the field is none.
- **A prefab field holds an id's string,** `{"torch": "torch.prefab.json"}`. It only names that prefab: nothing is copied in, and the game makes the copies.
- **On nodes alone,** which are Blender's objects, and not on meshes, materials or scenes. It goes on the node's entity, not on the children made for its materials, and a bone's on an entity made for it, hung on its joint.
- **What does not fit:** a field the component lacks, or a value of the wrong kind, is warned of, naming the file, the node and the field, and skipped, as is a resource written in place that cannot be made, which in a prefab's file fails it. A property that names no described component is ignored, and one debug line for the file lists those, so that a mistyped one can be found. No raw JSON is given to the game.

### Lights and cameras

Decided in [gltf: the lights and cameras in a file, taken or left, and their units](https://github.com/dvoyni/cog/issues/2139).

- **Every directional, point and spot light of the file's scene** is a `cog_light` on its node's entity, as bright as in Blender: glTF counts in lux and candela, which Blender makes by 683 lumens a watt, so the loader divides by 683, and cog's numbers are Blender's watts again (see Lights, in Scene).
- **`light_scale` in the model's traits** takes the place of 1/683, for a file whose numbers are in other units: `{"light_scale": 1}` for one exported as Unitless, and 0 leaves the lights out. The file does not say which mode wrote it, and the loader does not guess.
- **A lamp with no range,** as most of Blender's are, gets the distance where a white surface that faces it has 1% of full white, by its brightest colour channel: the square root of its intensity × 100 / π, about 50 m for 1000 W and 5 m for 10 W. One the file gives is kept. A directional light's is not read.
- **One with no intensity or a black colour is left out,** since `cog_light` reads zeros as its defaults. A spot's inner angle of 0, glTF's default, is given as the smallest above 0, as `cog_light`'s 0 is 30 degrees.
- **Beside Blender's own render,** in its Standard view transform with no light that bounces, a floor, plastic and smooth metal are within about 3% in linear light. Two things differ, as cog follows glTF's formulas, and the loader changes nothing for either:
  - **The edge of a spot is softer:** Blender fades it over a narrower rim than the inner angle it writes says, so a spot of 50° with a Blend of 0.3 gives 0.75 of Blender's light in all, though its middle is within 3%.
  - **Rough metal is darker:** gold is 0.97 of Blender's at a roughness of 0.4, and 0.63 at 0.8. Blender's materials give back the light that a rough surface scatters more than once, "Multiscatter GGX", their default; with its plain "GGX" all are within 2%. That is what a white floor's 2 to 3% is, too.
- **It casts no shadows unless the artist asks,** by the property `"cog_light": {"cast_shadows": true}`. Other fields written so are `cog_light`'s own numbers, not scaled. Where the file's own light on the node is left out, by its brightness or by a `light_scale` of 0, its `cog_light` property is left out with it, while one on a node with no light in the file makes a light.
- **A camera is taken only where its node has the property `"cog_camera": {}`,** since a `cog_camera` in a copy draws at once and clears what the game's own drew. It then has the file's vertical field of view, or for an orthographic one its height, twice `ymag`, and its near and far planes, and what the property holds goes over them. A perspective one with no far plane has `cog_camera`'s default, and an orthographic one's near plane of 0 is given as the smallest above 0, as `cog_camera`'s 0 is 1000 behind it. `aspectRatio` is not read, as cog takes the viewport's. Without the property the node is an ordinary entity with a name and a place, where a game puts a camera of its own.

### A shader of the game's own

A model's traits name a shader of the game's own for its materials, so that it works on a pack nobody here made, outlives a new export and needs no code. Decided in [gltf: a model's materials on a shader of the game's own, and a copy's own colour](https://github.com/dvoyni/cog/issues/2195). In `hero.glb.traits`:

```json
{"materials": {
  "Water": {"shader": "shaders/water.wgsl", "textures": {"noise_texture": "textures/noise.png"}},
  "Ghost": {"shader": "shaders/dissolve.wgsl", "instance_component": "game.dissolve", "vars": {"edge_width": 0.1}},
  "Gold":  "materials/gold.material.json",
  "*":     {"shader": "shaders/toon.wgsl"}
}}
```

- **A name is every material of that name in the file,** and `"*"` is all the others, those with no name and the default one among them. A name the model does not have warns. Ids are whole, not relative to the model, as in a prefab's file.
- **The keys are those of a material's file,** read by the same code and meaning the same (see Materials, in Scene): `shader`, `features`, `textures`, `samplers`, `vars`, `blend`, `cull`, `depth_compare`, `depth_write`, `alpha_cutoff` and `instance_component`. They are laid over what the model gives, so what they do not name stays the model's own, its shader too. Decided in [scene: a material's file, and variants for every shader](https://github.com/dvoyni/cog/issues/2348).
- **What the keys make of its own,** a list of images' texture and a sampler described in place, is the model's, under the sub-id of the first material that has them, `hero.glb#material/2/noise_texture`, and shared by the others.
- **A string in their place names a material's file,** which takes the place of the model's material whole; the model waits for it, and fails with it. `hero.glb#material/2` is then not made, nor an image that it alone would draw, and its mesh keeps the UVs it has. The game registers the loader of such files, as the 3D call does.
- **The shader gets what `lit` would,** under `lit`'s names: `material`, `base_color_texture`, `metallic_roughness_texture`, `normal_texture`, `emissive_texture`, `occlusion_texture` and `material_sampler`, for a material that the file marks unlit too. `material` is a `CogLitMaterial`, which `#include cog:wgsl/material` declares, so that a shader does not write it again and it may grow.
- **Only the names it declares are set,** so nothing is logged for the rest: the loader waits for the shader, by `core_api->resources_wait`, until it has compiled, and reads its reflection, before it chooses the textures and moves a mesh's UVs for them. So such a model stays pending until there is a device. An image that only undeclared names would draw is not made. One it declares and the file has not, or whose image failed, gets `lit`'s default, so one shader fits all models; a texture whose `HAS_<NAME>` it tests is not set then, and its variant does without. To see one fail, the loader waits until the images beside the model that such a material draws have decoded.
- **Textures of its own** are named in `textures`, by the shader's name and an id; a name the shader does not declare warns. One of `lit`'s names there takes the place of the file's texture. Its own numbers are its `vars`, which code may change on the material, had from a part of the prefab, by `scene_api->material_set_var`, and all copies share them.
- **A copy's own values** are its material's instance component (see Instancing, in Scene), named in `instance_component` by the name it is registered under, before the model is loaded; one not registered fails the model, the error naming it. A copy's own colour is `cog_tint`, which a custom shader reads by a helper (see Materials, in Scene).
- **Blending, depth writes, culling and the cutoff follow the file,** as on `lit`, where the traits give no other. A shader that does not test `HAS_ALPHA_CUTOFF` draws a cut-out material whole, with a warning.
- **It gets variants as every shader does,** by what a mesh has, the textures set and its features, where it tests their flags. A mesh lacking a location that its variant reads is not drawn, and the location is logged, as with any custom shader. Locations 5 and 6 alone give zeros where a mesh has none, so a shader that bends the body by `cog_skin` draws the sword too (see Skinning, in Scene).
- **A shader that fails** fails the model, the error naming it, as one that is no shader does.
- **One object with a wholly different material** is given a `cog_material`, by code, in a prefab's file that wraps the model, or in its custom properties, `"cog_material": {"id": "materials/gold"}`.

### A large file

Decided in [gltf: a large file loaded without a hitch, on the web above all](https://github.com/dvoyni/cog/issues/2136). How any loader does this is in Resources, A loader's work in pieces.

- **It loads in pieces while the game runs:** the JSON first, then each primitive, each skin, each image inside the file and each view packed by meshopt by itself, natively on the workers at once, on the web within the background budget of a frame. What comes out is the same whatever order they end in. The memory vertices are interleaved in is used again from piece to piece, each worker its own, and freed once the model is loaded.
- **The packed views come first,** since the meshes, the skins and the images lie in them, and the materials and the tree last, once all the rest is made. What the file's structure alone tells is warned of before the pieces, in the file's order. Where two things in a file are broken, the error names the one found first.
- **What it makes is uploaded over frames,** within the same budget, and its images decode within a limit of memory. Both are the game's to set: high behind a loading screen, low while playing.
- **Single steps that stay longer than the budget,** on the web, the packed view's, the image's and the copy's by the research, the others as built:

  | Step | Time | How a game has none |
  |---|---|---|
  | tangents added to one very large primitive | 13 ms with the rest of its mesh for 115 200 vertices, 22 to 25 for the research's level's largest, and 28 for the first model loaded | the artist exports them |
  | the JSON of a very large file | about 4 ms for 330 KB, 1000 nodes and 400 meshes, and 5 for 463 KB | the level is several files |
  | the asking for many images beside a file, in no pack | 9 ms for 48 | they ship in a pack |
  | one view that gltfpack packed | up to 6 ms | |
  | the upload of one image of 2048² | about 3 ms | |
  | a large file in no pack, copied into the game's memory | 20 ms for 54 MB | it ships in a pack |

- **What a large level takes,** measured once as built, on a desktop with an RTX 4070: the research's level of 54 MB, 30 of them geometry and 24 its 48 images, from the ask until all of it is uploaded, with the background budget as it is, 4 ms a frame. The web's is Chromium's, at 60 frames a second.

  | | Ready | Longest frames |
  |---|---|---|
  | Web, a `.gltf` with its images beside | 1.68 to 1.70 s | 30 to 38 ms |
  | Web, a `.glb` | 1.72 to 1.78 s | 33 to 38 ms |
  | Web, with a budget of 16 ms | 0.97 to 0.98 s | 44 to 58 ms |
  | Native, a `.gltf` with its images beside | 0.32 to 0.35 s | 20 to 27 ms |
  | Native, a `.glb` | 0.41 to 0.45 s | 20 to 27 ms |

  On the web the images take most of it: the budget pays for each twice, as its decode starts and as it is copied (see Jobs), and with no images the level is ready in 0.25 to 0.27 s. The longest frames are the tangents above, and two or three decoded images that Chromium hands over between the same two frames, 7 to 12 ms each.

### What an artist ticks in Blender

By Blender 5.3.1's exporter, File > Export > glTF 2.0, whose window these steps were followed in. It opens with its panels closed, and in them, off by default, what a game may need:

| Tick | In the panel | Without it |
|---|---|---|
| Custom Properties | Include | no component from what the artist wrote |
| Punctual Lights | Include | no light, and no node where one was |
| Cameras | Include | no camera, and no node where one was |
| Apply Modifiers, but for a mesh with shape keys, which it loses | Data, Mesh | Array, Mirror, Bevel and Geometry Nodes are left out |
| Tangents | Data, Mesh | cog makes them where there is a normal map, as the file loads; a shader that reads them without one gets none |
| Attributes | Data, Mesh | none of the artist's own, whose names begin with `_` and are written in capitals, `_Wind` as `_WIND` |
| Meshopt Compression | Data | the file is larger; Draco is not read |

- **Lighting Mode,** in Data, Lighting, stays at Standard.
- **Remember Export Settings,** at the top, keeps the ticks in the `.blend`.
- **Format:** glTF Binary, `.glb`, for a prop, and glTF Separate, `.gltf` with its `.bin` and images beside it, for a level. `cogtool write-traits` on a level's folder then marks which of its images are data; without it the normal maps are drawn wrong, with a warning (see Images, above).
- **A custom property** is made on the object, in the Object tab of its properties, under Custom Properties: New, then the gear beside it. There its Type is Python, its Property Name the component's, and its Value what a prefab's file has, but by Python's rules: a boolean is `True`. Another object is named by a string, `{"door": "Door.003"}`, and not given as a data-block, which is written otherwise and warned of. A name has at most 63 characters.
- **Backface Culling** on the material, for one seen from outside alone; without it, both sides are drawn.
- **A leaf or a fence** has its alpha go through a Math node, its operation Round, or Greater Than with the cutoff as its second value, and is cut out. Plugged straight in, or through another operation, Compare among them, it is blended, and sorts as a blended thing does.
- **Occlusion** comes only through a node group named "glTF Material Output", its input named Occlusion. The shader editor's Add > Output has it once Shader Editor Add-ons is ticked in the preferences of the glTF add-on.
- **Hidden objects** are exported too, and shown, as are those of a collection left out of the view, beside the copies made of it: Visible Objects, in Include, leaves them out, and Renderable Objects those hidden in renders.
- **Every scene** is exported. The one open in Blender as it exports is the one loaded.

For what moves:

- **A clip never moves the root,** the one object at the top of the file, whose place is the game's. So an object that moves by itself, such as a windmill's sails or a lift, goes below an empty, and so does each door of a level, which is then played by itself. The log warns of a clip whose channels for the root were left out.
- **With two armatures in one `.blend`** the exporter writes each one's current action alone, and does not say so. Characters with several clips each have a file each.
- **Motions to be mixed,** such as a walk and a run, start on the same foot, since a mix keeps them in step from their first keys.
- **A clip's name** is how the game finds it, `hero.glb#motion/Walk`, so it stays the same from export to export, and so do the bones'.

For shapes, which Blender calls shape keys and a game has by the same names:

- **A new shape key starts at 1,** and what it stands at is the game's default, so it is set back to 0 before the export.
- **Apply Modifiers stays off** for a mesh with shape keys, or every key is lost.
- **A key's vertex group is not to be counted on,** nor a key relative to another key than the basis: the group's limit is lost, so all its vertices move, and a key relative to another brings that one's move with it, which shows twice where both are on.
- **The head and its teeth have the same key names,** so that both follow one weight.
- **The face's animation comes out as a clip of its own,** beside the body's, `hero.glb#motion/Talk`, which the game plays on `COG_BODY_PART_MORPHS`.

### What is the game's

- **The scene's ambient light:** Blender's World light and its area lights are not in its files, so a game sets the scene's ambient light itself, with `scene_api->set_ambient_light`. It is black by default, and a fully metallic model is then near black in it.
- **A copy's place, and the scale or the rotation** of a single root that a given transform replaces (see above).
- **When it loads and unloads,** and the budget and the limit of images meanwhile.
- **The game's components on a model it did not make,** in a prefab's file that copies the model in and changes its parts by name (see A prefab's file, in ECS).

### How Khronos' models look

Decided in [gltf: Khronos' models compared by eye with their screenshots](https://github.com/dvoyni/cog/issues/2240). All 157 were drawn with a sun and ambient light alike and compared by eye with Khronos' own pictures, in December 2026, and each other variant with its model's first. The 28 with clips were compared again once skeletal animation played them, each clip at three moments, by [skeletal_anim: Khronos' clips played on the pages of `examples/models`, and compared by eye](https://github.com/dvoyni/cog/issues/2324): the skins bend and the parts move as the pictures show, but for the first two rows. The four with morph targets, AnimatedMorphCube, MorphPrimitivesTest, MorphStressTest and SimpleMorph, were compared once cog moved them, natively and in Chromium, by [gltf: Khronos' samples with targets on `examples/models`' pages, compared by eye](https://github.com/dvoyni/cog/issues/2417), and change their shapes as their pictures show. The tests of alpha, normal maps, tangents, mirrored nodes, UVs, texture transforms, vertex colours, encodings and orientation pass as their READMEs ask. These look different, each for a reason known:

| Why | Which |
|---|---|
| a clip that turns the root, whose place is the game's, is left out | AnimatedCube, AnimatedTriangle, which stand still |
| a clip that moves a colour, a texture's UVs or whether something is visible, glTF's `KHR_animation_pointer`, is not read | AnimatedColorsCube, whose moving cube keeps its red; AnimationPointerUVs; CubeVisibility; LightVisibility; PotOfCoalsAnimationPointer |
| no environment to reflect, until [its map](https://github.com/dvoyni/cog/issues/2121), so metals and glossy things are plain | every model with them, most of all BoomBox, BoomBoxWithAxes, CompareMetallic, CompareRoughness, DamagedHelmet, EnvironmentTest, MetalRoughSpheres, MetalRoughSpheresNoTextures, NegativeScaleTest, NormalTangentTest, NormalTangentMirrorTest, SciFiHelmet, WaterBottle |
| no glow around what is brighter than white, until [the HDR map](https://github.com/dvoyni/cog/issues/2120) | CompareEmissiveStrength, EmissiveStrengthTest |
| glass is plain alpha blending, not bent, blurred by roughness or coloured by its volume, until [its ticket](https://github.com/dvoyni/cog/issues/2258), and its colour is paler | ABeautifulGame, AnisotropyBarnLamp, AttenuationTest, CarConcept, ChronographWatch, CommercialRefrigerator, CompareTransmission, CompareVolume, DispersionTest, DragonAttenuation, DragonDispersion, FlightHelmet, GlassBrokenWindow, GlassHurricaneCandleHolder, GlassVaseFlowers, IORTestGrid, IridescenceLamp, IridescentDishWithOlives, MosquitoInAmber, PotOfCoalsAnimationPointer, SunglassesKhronos, ToyCar, TransmissionOrderTest, TransmissionRoughnessTest, TransmissionTest, TransmissionThinwallTestGrid, USDShaderBallForGltf |
| glass that a texture keeps to a part of the surface is opaque | AnimationPointerUVs, CompareDispersion, CompareIor, LightsPunctualLamp, TransmissionTest's last two columns |
| no light through a thing, which is opaque: scattering and diffuse transmission are not read | DiffuseTransmissionPlant, DiffuseTransmissionTeacup, DiffuseTransmissionTest, MandarinOrange, ScatterAnemone, ScatterAnisotropy, ScatterColorAndDensity, ScatteringSkull, ScatterPlant, ScatterStrength, ScatterStrengthThin-Walled, ScatterTest |
| no sheen, so a cloth whose colour is its sheen is dark | ChairDamaskPurplegold, CompareSheen, GlamVelvetSofa, SheenChair, SheenCloth, SheenTestGrid, SpecularSilkPouf, ToyCar |
| no clearcoat, until [its ticket](https://github.com/dvoyni/cog/issues/2259) | ClearCoatCarPaint, ClearCoatTest, ClearcoatWicker, CompareClearcoat, TextureTransformMultiTest's last three rows |
| no iridescence, until [its ticket](https://github.com/dvoyni/cog/issues/2260) | CompareIridescence, IridescenceAbalone, IridescenceDielectricSpheres, IridescenceLamp, IridescenceMetallicSpheres, IridescenceSuzanne, SunglassesKhronos |
| no anisotropy | AnisotropyBarnLamp, AnisotropyDiscTest, AnisotropyRotationTest, AnisotropyStrengthTest, CarbonFibre, CompareAnisotropy |
| no specular factor or colour | CompareSpecular, IORTestGrid, SpecularSilkPouf, SpecularTest |
| specular-glossiness, an old extension, is not read | SpecGlossVsMetalRough, whose right bottle is white |
| no retroreflection | TrafficCone |
| a texture that needs other UVs than the base colour's is left out | MultiUVTest, which lacks its logos; CompareBaseColor, two of three; AnimationPointerUVs; CompareAnisotropy's grooves; SheenChair's weave |
| a sampler wraps both directions alike | TextureSettingsTest, three of eight, which wrap one direction and clamp or mirror the other |
| points and lines are left out | MeshPrimitiveModes, PrimitiveModeNormalsTest |
| `EXT_mesh_gpu_instancing` is not read | SimpleInstancing, one cube of 125 |
| the file's lights are weak beside a sun of 2, and right with none and a `light_scale` of 1 | DirectionalLight, LightVisibility, PointLightIntensityTest |

- **An occlusion left out for its UVs hardly shows:** CarConcept, ChairDamaskPurplegold, ChronographWatch, GlamVelvetSofa, MorphStressTest, SheenCloth, SheenWoodLeatherSofa and ToyCar lack one, and only their folds are a little lighter.
- **VirtualCity's images,** each used as colour and as data, are made as colour, and look right.
- **To look again,** `zig build run-models` pages through them with the arrow keys, each beside its picture and its clips by Space, one at a time, once `tests/gltf/fetch_models.sh` has fetched them.

### What it costs

- **A static or web game that makes neither call links none of it,** nor of meshoptimizer, which `zig build check-plugins` checks; the dynamic library carries it always.
- **It brings the JSON reader,** and ecs's code that reads a component's value from JSON where the loader of prefabs' files is left out, and not that loader, which `zig build check-plugins` checks too.
- **On the web it weighs 28.4 KB in gzip,** 79 KB unpacked, in a game that registers every builtin and decoder, 337.6 KB without it. There is no limit. Each part was measured by leaving it out:

  | Part | KB in gzip |
  |---|---|
  | the reading and checking of a file's structure, with the packed views' | 9.7 |
  | meshoptimizer's unpacking | 3.2 |
  | meshoptimizer's tangents, with what puts them in the mesh | 2.8 |
  | custom properties, with ecs's reading of a component from JSON | 1.1 |
  | what makes the prefab: its meshes, materials, images, tree and lights | 11.6 |

  Those are of the loader before skeletons, skins and clips, which added 13.4 KB, to 42.3, and `mesh_anim`, which it needs to play them, is 29.2 more (see What skeletal animation costs, in Skeletal animation).

  0.8 of the unpacking is its SIMD, which every browser cog runs in has: vertices unpack about 3 times as fast with it, 129 600 of 12 bytes in 0.5 ms and not 1.9 in Node on a desktop, and indices the same.
- **A game without the loader** pays for what `lit` learned with it, 1.4 KB in gzip: its emissive and occlusion textures 0.6, a material's alpha cutoff 0.4, `cog_tint` 0.3 and the sky and the ground that metals reflect 0.2.
- **A frame pays nothing for it:** what a model made is drawn as what a game made is.

## Skeletal animation

A character moves by its joints: a walk, a turn of the head, a sword that stays in a hand, and a chest's lid that opens, by the same calls. The module `mesh_anim`, `mesh_anim_api`, holds the joints, plays motions on them and gives scene what a skinned mesh is bent by; it is so called since it moves meshes, by their joints and by their morph targets too (see Morph targets). Its words are [CONTEXT.md](../CONTEXT.md)'s: skeleton, joint, skin, motion, body part, mix, character, joint bind, turn, pose. Decided in the map [cog: skeletal animation, a model's skins and clips played, blended and asked for a joint's place](https://github.com/dvoyni/cog/issues/2117).

```c
cog_entity hero;   // the root of a copy of "hero.glb" (see Models)
cog_motion idle = mesh_anim_api->motion_get("hero.glb#motion/Idle");
mesh_anim_api->motion_play(scene, hero, NULL, idle, COG_MOTION_LOOP, 0.2f);            // the whole body

mesh_anim_api->motion_play_mix(scene, hero, NULL, gaits, (float[]){1 - s, s}, 2, 0.2f);  // a walk and a run
mesh_anim_api->motion_play(scene, hero, "spine", shoot, COG_MOTION_GIVE_BACK, 0.1f);   // from the spine up

cog_transform hand;
mesh_anim_api->joint_get_transform(scene, hero, "hand.r", COG_JOINT_SPACE_WORLD, &hand);
mesh_anim_api->joint_turn(scene, hero, "head", look, COG_JOINT_SPACE_WORLD, COG_JOINT_TURN_REPLACE, 1.0f);
```

- **It is a plugin that a 3D game registers,** by `cog_plugin_register_builtins_3d` or its own `cog_mesh_anim_builtin_register` (see The 3D call, in Plugins). It is not in scene, which knows nothing of skeletons and calls it through two hooks (see Hooks, in Plugins, and scene's hooks, in Scene). A static or web game that makes neither call links none of it.
- **It reaches the GPU through scene alone,** so there is no headless one: a server plays motions, asks for joints and places what hangs on them by the same code.
- **`scene_api->animation_play` has no part in it,** and stays for flipbooks and for data a game's own shaders read.

### A character

Decided in [skeletal: what a character is in a world, whether its bones are entities, and how its meshes share one pose](https://github.com/dvoyni/cog/issues/2287).

- **A character is one entity with a `cog_skeleton`,** and what stands below it: its body, its hair, what it wears and holds. A chest or a machine that moves by joints is one too. To move, hide or destroy the entity does so to the whole. A game that copies a file of one character plays on the id the copy gave.
- **Bones are no entities.** A joint is in the skeleton, and is named through `mesh_anim_api`. So a character is some 5 entities where its file's nodes would be 45.
- **The character's own entity is the game's, always.** No motion moves it, for skins as for plain nodes, or the place the game gave it would be lost.
- **A skeleton is a resource:** its joints, each with its name, its parent and its rest pose, the place where it stands while nothing plays, in its parent's space. A joint with no parent stands in the character's own space. It may have no joints, for a character that only changes its shape. The loader of models makes one, or the game by `mesh_anim_api->skeleton_create`, which refuses, naming them, a parent that is no joint of it, a ring of parents and two joints of one name.
- **A character that plays nothing stands in its rest pose,** which is not always the pose its mesh was bound in: in 19 of the free packs' 184 skins it is another.

### Skins

- **A skinned mesh is an entity with a `cog_skin`** beside its `cog_mesh` and its `cog_material`. It belongs to the nearest skeleton at or above it in the tree, and no field names it. It stands directly below the character with a transform that moves nothing, so its own place is the character's.
- **A skin is a resource:** the skeleton it was made for, and for each of the mesh's joints, in the order its vertices count them, which joint that is, its inverse bind matrix, and how far the vertices reach from it, as the box in the joint's space of those that follow it, from which the character's box is made (see Boxes, below). The loader works all of it out, and a game that skins a mesh of its own gives it to `mesh_anim_api->skin_create`.
- **One pose, matrices for each skin:** a pose is worked out once for a character, and from it the joints' matrices once for each different skin on it, since an outfit's rest pose may lie up to 7.5 cm from its body's.
- **To put clothes on is to put their mesh below the character,** and to take them off is to destroy it. A whole outfit in a file of its own is copied below the character, and `cog_skeleton` taken off the copy's root, so that its meshes find the character's.
- **A skin with no skeleton above it** is drawn in its bind pose, with one warning. So is any mesh with joints in a game without this module, with none (see Skinning, in Scene).

### Motions

Decided in [skeletal: a clip as a resource, its form, its name, and clips from another file and from code](https://github.com/dvoyni/cog/issues/2288).

- **A motion is a resource,** `cog_motion`, a glTF clip as a rule: tracks of keys, each turning, moving or scaling one joint in its parent's space, or giving one morph target its weight (see Weights that a motion moves, in Morph targets). It is kept in the CPU's memory alone, and the GPU never sees it. It is no `cog_animation`, whose data a shader reads, and no clip, which in scene cuts drawing.
- **It keeps the keys as they were given,** at no rate of cog's own: a clip of 24 a second sampled at 30 moves a foot by up to 34 mm. A track that never changes is left out where it is the rest pose, and kept once where it is not, as one in nine of them is.
- **Turns take 8 bytes,** four numbers of 16 bits, read along the arc, the signs of neighbours made to agree; places and scales are floats. Keys that step are kept so. 76 motions for 50 joints are 0.7 to 0.9 MB, within some 0.1 mm of the file at a hand and a foot.
- **It runs from its first key to its last,** since Blender's begin at 0.042 s by default. One whose keys are all at one time is a pose, 0 s long.
- **A joint it does not mention stands at rest.**

On another skeleton than its own, a motion of a library's file or a piece of another file's armour:

- **Joints are matched by their names,** never by their order, once for each pair of skeletons, for motions and for skins alike, and the match is kept until either is destroyed: what was made for a skeleton that is gone plays on no other.
- **A motion keeps the character's own proportions:** each joint turns as the motion says, even where that is how it rests in the skeleton it was made for, and stands at its own rest place plus what the motion moves it from the rest place of the skeleton it was made for, times how long the one's rest translation is against the other's. A joint with no rest translation to speak of, and so no proportion, takes the characters' own: how high the joints that both have reach at rest, from the lowest to the highest, which over the free packs is as good as the height of the hips and needs no name for them. A scale is in proportion to the two rest scales. With the same proportions the pose is exactly the motion's. With others each limb keeps its length and takes the motion's direction, and feet may slide or sink a little, as nothing pins them.
- **What does not match:** a joint of the character's that the motion's skeleton lacks stands at rest, and a line in the log says for each pair how many, where there are any; none in common is an error, and the motion shows nothing, but for one with no track of a joint, only morph targets' if any, which fits any skeleton. A joint of a skin's that the character lacks, such as a cape's, stays stiff on the nearest joint above it that the character has, with a line in the log. Joints of other names are not matched: that is retargeting, which cog has not.

### What plays

Decided in [skeletal: what a character plays, a fade, clips mixed by weight and a clip on part of its body, and the calls for it](https://github.com/dvoyni/cog/issues/2289).

- **What a character plays is its `cog_motion_state`,** up to 8 motions at once, those on their way out among them, written through the calls that play, at once, as scene's animation calls write theirs. Everything follows from it and from the scene's clock, with nothing added up from frame to frame: a paused scene's characters stand, and one nobody has seen for a minute is where it should be.
- **A fade:** `mesh_anim_api->motion_play` and `mesh_anim_api->motion_stop` take its length, over which what comes in rises and what was there falls. The whole body played from nothing is a cut, or it would rise out of its rest pose, and stopped it fades to its rest pose.
- **A fade cut short does not jump:** every motion on its way out goes on falling from the weight it had, over the new fade, so that together they fall as what comes in rises, and nothing below shows between them. The same motion played again while it fades out starts anew beside its old self.
- **One motion more than 8** takes the place of the oldest on its way out, the one that began to leave first, which can show as a small jump. One that is to stay is never dropped: with none on its way out, as with 8 doors held open, the call changes nothing, gives false and logs a warning, which names the character and says that all 8 are playing to stay. A mix makes room for all its motions or for none. The way out for a level's doors is an empty above each (see Plain nodes that move, below).
- **At its end** a motion does as the game said when it played it:

  | | |
  |---|---|
  | `COG_MOTION_HOLD` | keeps the last pose: a death, a raised shield |
  | `COG_MOTION_LOOP` | starts over |
  | `COG_MOTION_GIVE_BACK` | fades out so that it ends with the motion, over the time it faded in, and what plays below shows again: a shot, a hit |

  So a shot needs nothing watched or stopped. Below the whole body is its rest pose alone. An attack of the whole body over a run is played on its top joint, such as `"hips"`, and the run is there again after it.
- **A mix,** `mesh_anim_api->motion_play_mix`, is up to 4 motions that keep step: they go through their cycles together, looping, in a length between theirs by their weights, one of no length counting for nothing in it. `mesh_anim_api->motion_set_weights` moves none of them back to the start and holds where they are in the cycle, so a game may call it at each update as a character's speed changes. While its weight is all on motions of no length, as on a stance beside a walk, the others go on in their plain mean length.
- **The speed** is of what plays on a body part, 1 as it is played, and `mesh_anim_api->motion_set_speed` changes it from where the motion stands: 0 holds it, and below 0 it goes back, so a lid held open closes at -1. Unlike `scene_api->animation_set_speed`'s, it is not kept for the next motion.
- **`mesh_anim_api->motion_get_time`** gives the seconds into what plays there, for footsteps and blows, and a mix's first motion's.
- **Joints are mixed each in its parent's space,** as motions are kept: mixed in the character's own, a hand would be 3 cm off on average.
- **A motion still loading** is left out until it is ready, the others filling in for it, and then joins at the time it would have reached.
- **Saves and prefabs** hold it, since the component is described: a save has a character in mid-stride, fades included, and a prefab's file may have one stand idle from the start with no code. Motions are held by their ids and body parts by their joints' names, which last through a new export.

**A body part** is a joint, by its name, and all below it, and `NULL` is the whole body.

- Nothing is made ahead: the name is given in the call that plays. Each part has its own motions, fade and speed, within the 8.
- Of two that overlap the deeper joint's shows, whichever was played first. As a part's motions fade in and out, what plays below shows through by what is left of their weight.
- There are no lists of joints and no weight for each joint.
- `COG_BODY_PART_MORPHS`, given in a joint's place, is the character's morph targets alone, over all of these (see Weights that a motion moves, in Morph targets).

### Joints asked for, hung on and turned

Decided in [skeletal: a joint's place asked, a thing hung on a joint, and a joint moved by the game](https://github.com/dvoyni/cog/issues/2290).

**Asked:** `mesh_anim_api->joint_get_transform` gives a joint's place, by its name, in its parent's space, the character's or the world's.

- It is of the scene's clock as it stands at the call: before `scene_api->update` the moment last drawn, after it the one about to be drawn. In the world's space it is by the character's place now, as `scene_api->entity_world_transform` gives it. It is the same out of view, in a paused scene and in a headless game.
- It is a `cog_transform`, what an entity at the joint would have. A place skewed by uneven scales above it gives the nearest.
- The first ask works out the character's whole pose and keeps it, so forty hit boxes cost one pose, and the draw reads the same one. As it may write the pose, no two jobs ask of one character at once.

**Hung:** an entity with a `cog_joint_bind` that names a joint follows it, and what it holds, a sword with its light and its sound, is its child, with a transform of its own for how it sits in the hand.

- **It is a child of the character,** which is how it knows whose joint it follows, or stands below the entity of a joint above its own, and its place is then relative to that.
- **`mesh_anim` writes its `cog_transform`,** so the game does not, at the hook `cog.scene.update`, before world transforms, so hand and sword show one moment. It does so in the character's own space, so a rider that itself hangs on a horse's joint comes right whichever was made first. Where a joint of a character is turned in the world's space, its pose follows its place there, so that character, and what stands above it, are put at the joints they hang on before what hangs on it. It is done in view or not, since a hidden character's torch may light a wall. One that has not moved is not written again, told by what its `cog_transform` holds, and one with no character above it, or whose skeleton still loads, is left as it is.
- **A joint the skeleton does not have** leaves the entity at the character's place, with one warning for each skeleton and name.

**Turned:** `mesh_anim_api->joint_turn` gives a joint a rotation, in place of what plays, as a head that looks at the player, or over it, as a spine that pitches with the aim and keeps the walk's sway.

- It comes after all that plays, body parts among it, from the root down, so a head turned in the world's space is right though the spine is turned too. The joints below follow, and so do places asked for and things hung.
- It stays until changed, on a still pose too. Its weight, 0 to 1, is the game's to fade, by tween or by hand, and at 0 the joint is let go and is exactly its motion's again.
- Up to 8 joints of a character at once, in a described component, `cog_joint_turns`, so a save holds them.
- A joint is only turned, never moved or scaled: looking, aiming, leaning and a game's own inverse kinematics need no more, and hips are lowered by lowering the character.

### Plain nodes that move

A chest's lid, a windmill's sails and a figure of rigid parts have no skin: their clips move nodes. Decided in [skeletal: clips that move plain nodes, a chest's lid or a windmill, with no skin](https://github.com/dvoyni/cog/issues/2291).

- **A node a clip moves is a joint that keeps its entity,** its place in the tree, its mesh, its children and its name, with a `cog_joint_bind` by its own name. So the one player does everything: the same calls, on the root, with fades, mixes, body parts, turns and asks. The lid is found by `ecs_api->prefab_find`, picked, culled, lit and hidden as any mesh, and nothing about it is skinned.
- **Who owns what:** the root is the game's, and the moved nodes are the animation's, always, even while nothing plays, when they stand at rest. A game that wants a lid for itself turns it by `mesh_anim_api->joint_turn`, or takes `cog_joint_bind` off it. A node no clip touches, such as a turret, is an ordinary entity, the game's to turn, unless it stands between the root and a moved node (see Skeletons, skins and clips, in Models).
- **They are placed in the update,** in view or not, since where a lid is decides whether it is seen and picked. A lid that holds still writes nothing.
- **In a level's file** doors side by side share one root, the level's, and each is played as a body part, `motion_play(scene, level, "door_2", open, COG_MOTION_HOLD, 0)`. An open door that holds counts towards the 8, and a ninth is refused with a warning. For more of them, each stands below an empty, which is then that door's own root, or in a file of its own.

### When a pose is made

Decided in [skeletal: poses worked out on the GPU or on the CPU](https://github.com/dvoyni/cog/issues/2286).

- **On the CPU,** by one code, with the compiler's vectors of 4 floats on every processor. A compute dispatch would take nearly nothing of the CPU, but the CPU would then know no pose, and joints are asked for there; and clips read in the vertex shader, as v1 did, cost a weak GPU 8 times as much and mix clips wrongly.
- **Only of characters a view shows,** at the hook `cog.scene.draw`, once the view has chosen its entities, so exactly for each camera, a split screen and a light's view, and once a frame however many views show them and however many updates ran. A character's meshes and skins share it.
- **Or in the update,** for a character asked for a joint, or that holds something: for that one alone, seen or not, and the draw then uses that pose.
- **It is kept** until the clock moves, or what the character plays or turns changes, or, where a joint is turned in the world's space, its own place does. So one that is hidden, plays nothing or stands still at a motion's end costs nothing.
- **The poses kept** are in one table of the module's, by world and entity, each made at its character's first ask while it plays on its joints or is turned: one that does neither has its skeleton's own rest pose. An entity's goes with it, but not at once: another entity of its index takes it over, and those of the dead are freed as the table fills, before it grows.
- **A crowd is split across the workers,** and a small one is not, as scene's transforms are, with the same result to the last bit: more than 64 characters in a view, 16 to a job's item. By measure on a 16-core desktop a split pays from about 40 that play with 50 joints, and 130 with 15.
- **One thread prepares, and the workers only calculate.** What a character plays and turns, its place in the world and its kept pose are found as the view's characters are gathered, since that reads the world and takes the locks of the resources and of the table. A worker then takes no lock. With those locks taken by the workers, 1000 characters took 1.4 times as long.
- **Only the joints' matrices go to the GPU,** 48 bytes a joint, once a frame.

### Boxes

What decides whether a character is posed cannot come from its pose. Decided in [skeletal: the bounds of a skinned mesh, for culling and for picking](https://github.com/dvoyni/cog/issues/2293).

- **A motion has a box,** made at its first play with a skin on a skeleton, from about 15 poses for each second of it, and kept until one of the three goes. So a motion of another file has one as any other, by its joints matched, and one never played costs nothing.
- **A character's box** joins those of all that plays on it, those fading out among them, and its rest pose's where that shows, and is worked out again only when what plays or is turned changes, at each update while something fades. For a character that plays on, an update only looks whether it did, 18 µs for a thousand on a desktop, and a box that comes out as it was is not written.
- **Margins:** none for one motion; 15% of the character's height on each side while several play, the rest pose counting as one where it shows beside a motion, as in a fade to it or around a body part; and for a turned joint as far as the chain below it swings at that angle, by where the chain stands at rest. How far a turn in place of what plays takes the joint is not known without its pose, so it counts as half a turn. The height is the longest side of the box of the joints and the skin at rest, so a hat has its wearer's margin.
- **One for each skin,** written as `cog_local_bounds` on each mesh with it, at `cog.scene.update` (see Transforms and visibility, in Scene), so culling, the order of drawing and picking follow it. The game does not write that component there. A mesh with a skin that no character's pose bends has none, and so its own mesh's box, as it stands in its bind pose: one taken off its character loses it.
- **What is left:** measured on the free packs' characters, a body is out of its box by over 1% of its height in 0.3% of moments playing one motion, 0.35% with two mixed and 2% with the second from the spine up, where the box of the bind pose missed 76 to 100%. So a fingertip may vanish at the screen's edge while the whole of its box is off it.
- **Picking** tests that box, which is loose in a wide swing. A game that wants the head or an arm asks for the joints and tests shapes of its own.
- **Characters far away** are animated as often as near ones: a crowd that moves in steps is seen to.

### What skeletal animation costs

`mesh_anim`'s time in a frame, all it does in the update and as a view is drawn, by `zig build bench-characters` (`bench/characters/`): the least of 200 frames, on one thread of a 16-core desktop, a Ryzen 9 7950X3D, and in Chromium on the same. A character has 50 joints, and a motion turns each of them, at 30 keys a second.

| | Desktop, 1000 | Web, 100 |
|---|---|---|
| in view, each playing one motion | 0.85 ms | 0.12 ms |
| in view, everything at once: one motion fading into another, two more coming in from the chest up, the chest turned | 3.3 ms, 0.6 of it the boxes | 0.62 ms, 0.24 of it the boxes |
| out of view, playing | 0.018 ms | under 0.005 ms |
| in view, standing still | 0.25 ms | 0.03 ms |

| | Desktop | Web |
|---|---|---|
| 1000 in view, each playing one motion, with a sword in its hand | 1.1 ms | 1.5 ms |
| 1000 windmills | 0.22 ms | 0.32 ms |
| 1000 shut chests, which write nothing | 0.12 to 0.14 ms | 0.16 ms |
| a motion's first play, 1.4 s long, its box made | 0.021 ms | 0.10 ms |

- **What it is held to,** on one thread: at most 1.5 ms for the thousand on the owner's desktop, each playing one motion, and 0.3 for the hundred on the web. It is within both. No phone has been measured.
- **Everything at once** is the load of the research, [skeletal: what poses cost, worked out on the GPU or on the CPU, for a hundred characters on the web and a thousand on a desktop](https://github.com/dvoyni/cog/issues/2283), whose own program took 0.74 ms for the thousand and 0.10 for the hundred, with no entities and no boxes, from clips laid out at one rate for all joints. cog keeps a file's own keys (see Motions, above), and more than half of its time as it draws goes into reading them, a joint at a time. It has no limit, and [a crowd that mixes several motions at once, posed faster](https://github.com/dvoyni/cog/issues/2330) is to bring it down.
- **Morph targets added** to a character without any, by runs of both by turns, 2 to 3 µs to the look at a thousand each update, and to a motion's first play 4 µs, and 25 on the web, most of it to measure how large the joints wear the skin, which a target's growth is multiplied by (see Boxes that grow, below). A thousand windmills take some 0.03 ms more on the web, and no more on the desktop. The rest is as it was, within what the runs of one differ by.
- **Standing still in view** makes no pose. Its time is the joints' matrices of each skin, worked out from the kept pose for each frame's buffer.
- **Across the workers,** as a desktop game runs, the thousand with one motion each take 0.41 ms, and with everything at once 1.3, the boxes staying on one thread.
- **On the GPU** a character of 50 joints takes 2400 bytes for each different skin on it.
- **While profiling is on,** three metrics tell how many characters and joints were posed in a frame, and how long it took (see cog's metrics, in Profiling).

**On the web it weighs,** in ReleaseSmall by `gzip -9`, against `main` before it, `49381c05`, in the `minimal` example, which registers every builtin and decoder and was 340.5 KB:

| Part | KB in gzip |
|---|---|
| in every game with scene, together | 2.2 |
| the hooks, core's and scene's two, with `scene_api->joint_matrices_add` | 0.6 |
| a mesh bent: `cog:wgsl/skin` and its use in `lit` and `unlit`, 0.3, and what scene uploads and binds for it, 0.7 | 1.0 |
| zeros for a mesh with no joints on a game's own shader | 0.6 |
| `cog_local_bounds` | 0.1 |
| in a game that calls `cog_plugin_register_builtins_3d()`, beside the loader of models as it was | 42.6 |
| the module, `mesh_anim` | 29.2 |
| what the loader of models grew by: about 7 for skeletons and skins, 4.7 for clips, 1.4 for plain nodes that move and 0.3 for `motions_only` | 13.4 |

- Those are kilobytes of 1000 bytes. Unpacked they are 7.2 KB in every game with scene, 80.8 for the module and 34.6 for the loader. There is no limit.
- **A static or web game that registers neither** carries nothing of the module, which `zig build check-plugins` checks.

### What it leaves to the game

Inverse kinematics, ragdolls and an animation state machine, which is code over the calls that play; events in a motion, by comparing `mesh_anim_api->motion_get_time` with times of the game's own; and moving a character through the world as it walks, since clips are made in place. There are no additive clips, no root motion and no retargeting between joints of other names, and no 2D skeletons from tools such as Spine or DragonBones.

## Morph targets

A mesh changes its shape by weights: a face smiles and blinks, a body is fat or thin with all it wears, a flag waves. Each other shape is a morph target, which says how far it moves each vertex, and a mesh shows any number of them at once, added up. `mesh_anim` does it, as it moves a mesh by joints, and a shape changes before the joints bend it. Its words are [CONTEXT.md](../CONTEXT.md)'s: morph target, weight, moved vertex, motion, body part. Decided in the map [cog: morph targets, a mesh's shape moved between the ones its model holds](https://github.com/dvoyni/cog/issues/2118).

```c
mesh_anim_api->morph_set_weight(scene, hero, "Smile", 0.7f);   // the head, the teeth and the brows alike
mesh_anim_api->morph_set_weight(scene, hero, "Size", 1.2f);    // the body and all its clothes

mesh_anim_api->motion_play(scene, hero, NULL, walk, COG_MOTION_LOOP, 0.2f);
mesh_anim_api->motion_play(scene, hero, COG_BODY_PART_MORPHS, talk, COG_MOTION_LOOP, 0.2f);   // the face over it

mesh_anim_api->morph_clear_weight(scene, hero, "Smile");       // what talk does shows again
```

- **A target belongs to its mesh,** as its indices do: made with it, destroyed with it, and made again with it after a lost device. It is no resource, and the mesh is an ordinary `cog_mesh`, scene's.
- **It is had by its name,** the artist's as a rule, which lasts through a new export where numbers do not. One with no name goes by its number, `target/0`, and in a file so does the second of one name. Two meshes' unnamed targets share a number's name, so one alone is moved by a weight on its own entity.
- **What a shader does with it** is in Scene, under Morphing, and what the loader of models makes of a file's is in Models, under [Morph targets of a file](#morph-targets-of-a-file).

### Whose weight a mesh takes

Decided in [morph: a target's weight set by the game, by name, for all of a character's meshes](https://github.com/dvoyni/cog/issues/2390).

- **A weight is given on any entity,** by `mesh_anim_api->morph_set_weight`, on the character as a rule, and kept there in a component, `cog_morph_weights`. Each mesh takes, for each of its targets, the first weight given for that name on its own entity or going up from it, as far as the nearest entity with a `cog_skeleton`, or the top of the tree where there is none.
  - `Size` on the hero moves the body and all the clothes, those put on later among them.
  - `Size` on one piece of clothing wins there, and the other names it still takes from above.
  - A rider does not grow fat with the horse, having a skeleton. A sword in a hand has none, and belongs to its holder.
  - A bow, or a face with no skeleton, needs nothing more.
- **A name that nothing gives** shows what the character's motions give it (see Weights that a motion moves, below), and else the mesh's default, which the file or the code that made it gave.
- **0 and let go are two things.** At 0 the target is off, whatever else would move it. Let go by `mesh_anim_api->morph_clear_weight`, it is what else moves it again.
- **Weights are kept as given,** below 0 and above 1 too: artists use -1 to 1 for a pair of opposites, and a real file goes to 1.92. Only a number that is not finite is refused.
- **64 names on one entity,** 1 KB where the component is and nothing elsewhere. A motion uses none of these places, and a face capture's 52 fit. One more gives false and sets the last error. A save writes all 64, some 1.7 KB of JSON for each such entity.
- **`mesh_anim_api->morph_get_weight`** gives what shows, whoever set it, in view or not, at the scene's clock as it stands: at the entity it is asked of, so a mesh with a weight of its own is asked on its own. **`mesh_anim_api->morph_get_targets`** gives the names of the meshes that take their weights from an entity or through it, for a character creator's sliders.
- **A name no mesh has** is kept, and the call gives true, since the clothes that have it may come later, or the model may still load. Once the character is drawn with all its meshes ready and none has it, one warning names both. Which names were looked for is kept in a component of `mesh_anim`'s own beside the weights, so each is looked for once and a crowd whose weights change pays nothing for it.
- **A fade is the game's own,** by tween or by hand.
- **Saves, prefabs' files, an agent's tools and an artist's custom property** hold the component, since it is described.
- **Weights are read as a view is drawn,** and only for what it shows, so one set after `scene_api->update` shows in that same frame.

### Weights that a motion moves

Decided in [morph: weights moved by a clip, with a skeleton or without, and what the game's own do over them](https://github.com/dvoyni/cog/issues/2391).

- **A motion has tracks of targets too,** `COG_MOTION_TRACK_MORPH`, one number a key, by the target's name, on every mesh of the character that has it. So it plays on another file's character, and teeth follow a head though the clip was written for one of the two. The calls that play joints play them, with the same fades, mixes, steps and ends, and values are kept past 0 and 1.
- **For each target the topmost motion with a track for it shows:** the whole body's lowest, then body parts', the deeper joint above, then those on `COG_BODY_PART_MORPHS`. One that the upper motion lacks shows what is below, the mesh's default at last, so a blink leaves a mouth talking.
- **`COG_BODY_PART_MORPHS` is a body part of the targets alone,** given where a joint's name is. Of a motion played there only the targets show, never its joints, so a clip that holds a face and a body can be played for its face. It has fades and a speed of its own, and counts towards the 8 motions of a character. A motion on the whole body moves targets too: cog never guesses the part from what a motion holds.
- **The game's weight stands in place of all of it,** target by target. There is no share and no adding. To let go without a jump a game clears the weight, asks `mesh_anim_api->morph_get_weight`, which then gives the motion's, and sets one on the way to it, each frame.
- **A target that no mesh of the character has** is passed over and not logged: outfits and bodies differ, and a clip of speech often has more than its model.
- **With no joints:** a skeleton may have none, `mesh_anim_api->skeleton_create` taking 0 of them, so that a flag or a lone head is a character, played by the same calls, at whose entity the search for the game's weights ends. A motion that moves targets alone fits any skeleton. Having no joint in common is an error only for one that moves joints.
- **They are worked out as poses are,** once a frame, across the workers, only for what a view shows. What each character plays is listed before, once and on one thread, since that takes the resources' lock for every motion.

### How the vertices are moved

Decided in [morph: where the targets' data lives, its form, and how many a mesh may have and show at once](https://github.com/dvoyni/cog/issues/2389) and [morph: in lit, in unlit and in a game's own shader, before the skin, and in a pass of depth alone](https://github.com/dvoyni/cog/issues/2392), on the measurements of [morph: what each way of moving vertices costs, on a weak GPU and in the browser](https://github.com/dvoyni/cog/issues/2386). No other way is kept.

- **By a compute dispatch, once a frame for each entity,** however many views show it, of what a view shows with a weight that is not 0. Every pass after it, a shadow's among them, draws the vertices it moved and pays nothing more for targets. In the vertex shader the same data costs a weak GPU 4 to 13 times as much for faces, since a file's triangles make it work each vertex out 1.3 to 4.2 times, in every pass. The CPU never has the moved vertices.
- **Any number of targets at once:** the dispatch adds up as many as have a weight.
- **Nothing is kept from one frame to the next.** A `Size` set once is worked out each frame, since about half of the time is reading the vertices back, which keeping them would not save.
- **With every weight 0** there is no dispatch, and the entity is drawn in its mesh's own shape, in one draw with those that have some on. Characters of one mesh with different weights are one draw.
- **A moved normal is made unit length,** and where targets leave it no length the mesh's own stands.
- **The first frames:** the dispatch's shader is compiled in the background as the first mesh with targets is made, so as a model loads. Until it is ready a mesh is drawn in its own shape, and not left out.

**Where they go.** The moved vertices are in the buffer that joints' matrices are in, scene's, in group 0's binding 7, so the last of the 8 storage buffers a stage may have stays free. A moved vertex is 16 bytes, a `cog_moved_vertex`: its position in floats, and its normal in 4 bytes, by its place on an octahedron. Its tangent is made in the vertex shader.

1. As a view is drawn, at `cog.scene.draw`, `mesh_anim` finds the meshes with targets among what it shows, those that no view before it had moved, works their weights out, and for each with one that is not 0 asks `scene_api->moved_vertices_add` for room, which it tells scene by `first_vertices`. Other subscribers ask for theirs, joints' matrices among them.
2. Once all have asked, scene makes the buffer larger where it is too small, and writes to it what the CPU made: the joints' matrices, and a pair for each entity with moved vertices (see Morphing, in Scene). Those writes land before all of the frame's commands.
3. At `cog.scene.move_vertices` `mesh_anim` dispatches: once for each different mesh, whatever the number of its entities, x going over its vertices, 64 to a group, and y over the entities, in more than one where they are over 65 535. A dispatch has no more groups than that along x either, so a mesh with targets has at most 4 194 240 vertices.
4. The view's first pass begins.

- **Places are given from one count,** in steps of 48 bytes, so matrices are counted in 48s from the buffer's start and vertices in 16s, and what the CPU and the GPU write never overlap. The first step is nobody's, so that 0 means none. What one view was given stands for the frame's later ones, which add after it.
- **When it grows,** to twice its size and to 128 MiB at most, the views drawn before keep the buffer they had, and the new one is filled from the start: scene writes the frame's matrices and pairs again, and `is_new` tells `mesh_anim` to dispatch all it did for that scene in the frame again, in a view that asked for no vertices of its own too. It happens as a scene first fills up, and the size then stays.
- **Several scenes** each have a buffer and a list of their own, and each view, a camera's, the other half of a split screen's or a light's, has its dispatches before its first pass.
- **Past the limit** a mesh is drawn in its own shape, with one warning while the game runs, and a smaller one that still fits is moved: 128 MiB is what WebGPU promises for one binding, and every device cog runs on gives it. 8 MiB of it are kept for joints' matrices, 174 000 of them, so 120 are left, some 7.8 million moved vertices in a frame. The crowd of 1000 takes 3 million.
- **What the dispatch reads** is 3 of the 8 storage buffers: the mesh's own one, with its vertices and its targets; one of the view's, with where each entity's vertices begin and the weights that are on; and scene's, which it writes.

### The form of a target

Decided in [morph: where the targets' data lives, its form, and how many a mesh may have and show at once](https://github.com/dvoyni/cog/issues/2389), on the research [morph: what targets files hold, what Blender writes, and how small and how exact each form of them is](https://github.com/dvoyni/cog/issues/2387).

- **Only what it moves is kept.** For each target and each 32 vertices, a bit for each that says whether it moves, and which record is the first of theirs; and for each that moves a record of 12 bytes: how far its position goes, in 16 bits a number, with one range for the whole mesh, and how far its normal does, in 8, from -2 to 2. A record that rounds to nothing is dropped. A target that moves nothing in a mesh keeps its name there and takes no memory.
- **Always, with no option.** The most a position is off is 0.004 mm in a face, and a normal 1.3°, or 5° in the one model whose targets nearly cancel some normals. 17 faces take about 16 MB, of 166 in floats.
- **No tangents are kept,** a file's or a game's: Blender writes a target's the wrong way round. `cog_morph` makes them from the normal.
- **The mesh's own positions and normals are kept a second time,** 16 bytes a vertex in one format, for the dispatch to read, so that the mesh's vertex buffer stays exactly as it was given and the dispatch knows one format. A head of 7000 vertices takes 110 KB for it, beside 0.2 to 1.1 MB for its targets.
- **At most 256 targets on a mesh,** where the largest real face has 175: a mesh made in code with more is refused, and a file's first 256 are kept, with a warning. All of a mesh's data is within 128 MiB, and its vertices are 4 194 240 at most, what one dispatch reaches. One with more is refused, not moved in parts: a single target that moves them all takes the 128 MiB at 4.7 million.
- **On the CPU** stay a mesh's names, its defaults and how far each target reaches, for the boxes, and nothing of its vertices.

### Boxes that grow

Decided in [morph: the box of a mesh whose shape moves, for culling and for picking](https://github.com/dvoyni/cog/issues/2394), which measured it on 61 meshes.

- **A mesh's box is its own, grown by how far each target that is on takes any vertex, times its weight, all added up.** So a shape never leaves its box, and with nothing on the box is the mesh's own. The box is too large a side by 1 to 2% of the mesh's longest side with one target on, and by 19 to 34% with 30.
- **With no skin,** each target has six distances, how far it takes any vertex along each direction, and each side of the box moves out by its own. A weight below 0 swaps the sides, and one above 1 counts in full.
- **With a skin,** joints turn the shape, so a target has one distance, the farthest it takes any vertex, which moves every side of the character's box out, as much larger as the joints wear the mesh, where it was modelled in other units than its skeleton or a motion scales a joint. Meshes of one skin still share the skin's box, and each adds a growth of its own.
- **A motion** has one growth for each mesh, made at its first play and kept as its box is: the largest at any one of its keys, and not each target's own peak added up. The growths of all motions that show are added, each in full whatever its share, and the game's weights on top, and a default of the mesh's own where it may show: not while motions that move its target take all of a body part's weight. So a face that talks on does not touch its box, and one that fades touches it as the fade begins and as it ends. A step in a key counts just before it too, where the other targets have come furthest beside what it had.
- **`mesh_anim` writes it** in `cog_local_bounds`, at `cog.scene.update`, as it does a skin's, and the game does not write that component on a mesh with targets. A mesh with no skin gets the component once a weight other than 0 first reaches it, a default of its own among them, and until then shares its mesh's box and writes nothing. It then stays, and goes when the entity's mesh becomes one without targets. A box that comes out as it was is not written.
- **A weight set after `scene_api->update`** shows in that frame, and its box follows at the next, so a shape that grows at the picture's edge may be missing for one frame.
- **`scene_api->mesh_get_bounds`** gives the box of the mesh's own positions, as before. **Picking** tests the grown box, which is loose while a face talks: a game that wants a nose asks for the head's joint and tests shapes of its own.

### A mesh with targets made in code

Decided in [morph: a mesh with targets made in code, and what the glTF loader makes of a file's](https://github.com/dvoyni/cog/issues/2393).

- **`mesh_anim_api->morph_mesh_create`** takes what `scene_api->mesh_create` takes and a list of targets, each a name, how far it moves each position and each normal, in floats, and a default weight. The loader of models makes its meshes by it too. A target's normals are changes, as its positions are, and not the moved normals themselves.
- **The mesh is drawn and destroyed as any other,** and after a lost device it is there again as any other is. It is READY once its targets are uploaded, before it is first drawn. `scene_api->mesh_update` refuses it, and says to make a new one.
- **Refused,** with 0 and the last error, which names the target: positions or normals that are not one for each vertex, normals for a mesh that has none, two targets of one name, more than 256, a number that is not finite, more than 4 194 240 vertices, and targets that take over 128 MiB together. No target at all gives a plain mesh.

### What morph targets cost

What the research measured, with no cog around it, and what each is held to, as what targets add to a frame. What cog's own takes on the GPU is measured as it is built, by `zig build bench-faces` (`bench/faces/`), and on the processor by rows of `zig build bench-characters`, both below. The small Radeon is a desktop processor's own, and Chromium is on the same machine. The owner's phone has the last word.

| | At most | The research |
|---|---|---|
| GPU: 10 faces of about 7000 vertices, 30 of 52 targets on, the small Radeon, natively and in Chromium | 0.6 ms | 0.31 ms on a test mesh, 0.13 to 0.45 on real heads |
| GPU: 100 characters of 3000 vertices, 2 on, the same | 1.2 ms | 0.65 to 0.89 ms |
| GPU: 1000 of them, the GeForce | 0.5 ms | none that could be told |
| processor: 10 faces, each playing a clip of 52 tracks, one thread of the desktop, and the web | 0.1 ms, 0.2 on the web | not measured |
| processor: 1000 characters on the desktop, 100 on the web, 2 weights changed at each update, boxes among it | 0.6 ms, 0.15 on the web | not measured |

**On the processor,** what targets add to `mesh_anim`'s time in a frame, its update, boxes among it, and its draw, the dispatch's preparation among it, on one thread of a Ryzen 9 7950X3D and in Chromium on the same: the least of 200 frames, the middle one of 6 runs, and of 5 on the web. Each character has 50 joints and a skin, and is timed with targets and without.

| | Desktop | Web |
|---|---|---|
| 10 faces, each playing a clip of 52 tracks over its body's motion | 0.014 ms | 0.035 ms |
| a crowd in view, each playing one motion, with 2 weights of its mesh's 20 targets changed at each update: 1000, 100 on the web | 0.34 ms, 0.16 of it the update | 0.065 ms, 0.03 of it the update |
| the game's calls of `morph_set_weight` for them, beside it | 0.09 ms | 0.01 ms |
| 1000 in view that stand still, with 2 weights on | 0.18 ms, all of it the draw | 0.32 ms, all of it the draw |

| | Desktop | Web |
|---|---|---|
| the first play of a motion of 52 targets, 10 s long, on one face, all of `mesh_anim`'s time in that frame | 0.030 ms | 0.11 ms |
| a face of 60 targets and 7056 vertices packed, one call of `morph_mesh_create` | 1.2 ms | 6.0 ms |
| the longest frame while a model of that face loads, 10 MB | 1.3 ms | 6.2 ms |

- **Both loads are within their limits,** the crowd with the game's calls too. With 2 targets on each mesh in place of 20 the crowd takes 0.29 ms on the desktop, and with 52, 0.39.
- **One that stands still in view** has its weights worked out and its vertices moved in each frame, as any that a view shows. Its box is only looked at.
- **A face packed as it loads** is one piece of the loader's work, which the background budget does not interrupt, so a frame of a game may be longer by the 4 ms of budget before it. The upload to a GPU is not in it.

**On the GPU,** all within the limits, what targets add to a frame at 1080p, the median of 15 turns, in several runs, on Linux, natively in ReleaseFast and in Chromium in ReleaseSmall. The small Radeon is inside a Ryzen 9 7950X3D, and the GeForce an RTX 4070 SUPER. The faces are made in code, with targets that each move a region, after the counts of real heads (`bench/faces/README.md`).

| | Small Radeon | Chromium on it | GeForce |
|---|---|---|---|
| 10 faces of 7056 vertices, 30 of 52 on, at most 0.6 ms on the Radeon | 0.55 to 0.58 ms | 0.54 to 0.58 ms | 0.02 ms |
| the same, each target scattered over the face, as no real one is | 0.54 to 0.57 | 0.54 to 0.57 | 0.02 |
| the first, beside 100 skinned characters, 1000 sprites and 100 texts | 0.56 to 0.64 | 0.59 to 0.62 | 0.02 to 0.04 |
| 100 skinned characters of 3025 vertices, 2 of 8 on, each moving all, at most 1.2 on the Radeon | 0.89 to 0.97 | 0.88 to 0.96 | 0.02 |
| 1000 of them, at most 0.5 on the GeForce | 5.2 to 5.8 | not run | 0.23 |

- **With every weight at 0** those add 0.02 ms for the faces and 0.07 for the 100 characters on the small Radeon, for the number each vertex reads. The buffer that joints' matrices, sprites, texts and moved vertices share costs nothing that can be told.
- **On a slow phone,** a moto g06 with a Mali-G52 MC2, Android 15, neither load holds 60 frames a second at 1080p, and nor does either without targets. What its targets add is the third column:

  | A whole frame | No targets | Targets on | Added |
  |---|---|---|---|
  | 10 faces | 20.9 ms | 25.4 ms | 4.5 ms |
  | 100 characters | 55.9 | 66.3 | 10.4 |
  | 10 faces, at 192 × 108 | 5.0 | 8.1 | 3.1 |
  | 100 characters, at 192 × 108 | 16.4 | 22.0 | 5.6 |

  At a hundredth of the pixels the faces' frame is a quarter as long, and the crowd's less than a third, so most of what both take is `lit`'s pixels.
- **On the GPU's memory:** 16 bytes for each vertex moved in a frame, so 4.8 MB for 100 characters of 3000 vertices and 48 for 1000, beside the meshes' own data (see The form of a target, above).
- **A mesh without targets pays nothing,** nor does a view without one. In a mesh with targets a vertex whose entity has none on reads a number more.
- **While profiling is on,** two metrics tell how many meshes and vertices were moved in a frame (see cog's metrics, in Profiling). A motion's weights count in `cog.mesh_anim.pose`, and the dispatch in `cog.gpu`.
- **On the web** a game with scene that does not make the 3D call gains at most 2 KB in gzip, what scene has of it. The rest is in `mesh_anim` and in the loader of models, with no limit, and in no game that registers neither.

### What it leaves out

Cloth and other simulation of vertices; targets that move UVs or colours; targets driven by a joint's angle, lip sync from a sound and face capture, which are a game's code over the same weights; a target's vertices changed while the game runs; whole animations baked into vertices; and sprites and UI bent out of shape.

## Terrain

A large landscape: hills with a cave in them, painted with grass, rock and sand that blend into each other, simpler the further away it is, with no crack and no line where two pieces meet. The module `terrain`, `terrain_api`, holds the land, draws it through scene, and answers where the ground is. Its words are [CONTEXT.md](../CONTEXT.md)'s: terrain, landscape, ground, splat map, patch, grid step, hole, neighbour, detail. Decided in the map [cog: terrain, a large landscape in seamless chunks, simpler with distance and painted with blended materials](https://github.com/dvoyni/cog/issues/2332).

```c
cog_terrain hills = terrain_api->get("levels/hills.terrain.json");   // or terrain_api->create, from arrays
cog_entity land;   // cog_terrain is a component as cog_mesh is, beside cog_transform
ecs_api->command_buffer_create_entities(buffer, 1, (const cog_component[]){scene_api->transform_component(),
    terrain_api->component()}, (const void *const[]){&corner, &hills}, 2, &land);

cog_terrain_point feet;
terrain_api->get_points(world, &tree_position, &feet, 1);   // the ground under a tree: its place, its normal, which ground

cog_terrain_hit hit;
if (terrain_api->raycast(world, ray, &hit)) explode(hit.point.position);
```

- **It is a plugin a game registers by a call of its own,** `cog_terrain_builtin_register()`, after scene's. Neither `cog_plugin_register_builtins` nor `cog_plugin_register_builtins_3d` makes it, since nothing else needs it: a static or web game that does not call it carries none of it, a 3D one included.
- **It reaches the GPU through gfx's textures and scene's drawing alone,** so there is no headless one: a server asks for the ground, casts rays and digs by the same code.
- **scene and gfx know nothing of it.** What it needed of them is there for any plugin: the measure of detail, an entity drawn several times, and bindings and flags of a plugin's own (see Detail and scene's hooks, in Scene).
- **Registered without the 3D call,** a terrain's file that names a material's needs `cog_material_loader_register()` too (see Materials, in Scene).

### A terrain

- **A terrain is one entity, as a mesh is,** whatever its size, with `cog_transform`, `cog_terrain` and `cog_material`. It is made, shown, hidden, tinted, put on layers and destroyed as any entity, and a scene may hold many. Decided in [terrain: what a terrain is in a world, its entity, its resource, and which module draws it](https://github.com/dvoyni/cog/issues/2336).
- **Two resources.** `cog_terrain` holds the shape and what is where: the heights, the holes and the splat maps. An ordinary `cog_material` holds how the grounds look. So a landscape's terrains share one material, one changed for another turns summer into winter, and two entities may show one terrain.
- **The entity's own `cog_material` counts.** One without gets its terrain's, the one the terrain's file names, or `cog:materials/terrain`, cog's shader with no texture, where it names none, as a sprite's entity gets scene's: at the next `scene_api->update`, until the game sets another, and taken away with `cog_terrain`. ecs is told that it is derived, so it is in no save (see Described components, in ECS).
- **The entity stands at the terrain's corner,** its least x and z: the land runs from there towards +X and +Z, its heights upwards from the entity's own.
- **`cog_terrain` is described,** so prefabs, saves and an agent's tools hold the terrain's id, as they do a mesh's, and never the heights.
- **The entity has no `cog_mesh`.** `terrain` writes its `cog_local_bounds`, the box of the whole terrain, by which scene culls it, and takes it away with `cog_terrain`.
- **Until it is whole a terrain is PENDING** and is not drawn, as a mesh. A lost device takes only what the GPU had: it is made again from what the CPU keeps, changes made in play included.

**All terrains of a scene are of one size and one grid step, and none is turned or scaled.** cog assumes it. Where one differs from the scene's others, or its world transform turns or scales it, it warns once for that terrain, naming what differs, and draws it as it comes, right or not: gaps may open, and `terrain_api`'s answers there are of no use. Decided in [terrain: neighbours, terrains side by side with no crack and no seam in the light or the paint](https://github.com/dvoyni/cog/issues/2339).

A terrain's file, `*.terrain.json`, whose loader `terrain` registers:

```json
{"grid_step": 1, "lowest": -20, "highest": 480, "heights": "hills.r16", "holes": true,
 "patch_squares": 16,
 "splat_maps": ["hills_splat.png"], "grounds": [0, 3, 7, 12],
 "material": "levels/summer.material.json",
 "color_picture": "hills_color.png"}
```

| Key | What it is | Left out |
|---|---|---|
| `grid_step` | metres between two heights, above 0 | the file fails |
| `lowest`, `highest` | the heights 0 and 65535 stand for, in metres above the entity, `highest` the greater | the file fails |
| `heights` | the heights' file, `.r16` | the file fails |
| `holes` | `true`: a height of 65535 is a hole | `false` |
| `patch_squares` | 16, 32 or 64 | 16 |
| `splat_maps` | one or two PNGs | none: the material's ground 0 everywhere |
| `grounds` | the ground of the material's set that each channel is, up to 4 for each splat map | 0, 1, 2 and so on, one for each channel |
| `material` | a material's id | `cog:materials/terrain` |
| `color_picture` | an image of the whole land from above, for far away | none |

- **Its files are named from its own folder:** the heights, the splat maps and the colour picture belong to it, so `hills.r16` lies beside `levels/hills.terrain.json`, and a folder of terrains may be moved whole. The material is shared, and is named by its whole id, as in a prefab's file.
- **Its size is not in it,** since the heights' bytes tell it.
- An unknown key warns, and a wrong value fails the file, each with its line.
- **The heights and the splat maps are read by the terrain's loader itself,** as files, with no traits. The colour picture is a texture by its id, with an image's traits, so it may be a KTX2.
- **The colour picture's outermost pixels stand on the terrain's edges,** as a splat map's points do, so terrains side by side share theirs. It may have any size.
- **Its files are of its own folder or of one below it:** a path that begins with `/` or holds `..` fails the file.
- **It loads in the background, in pieces:** the reading of the files and the least and greatest heights, by rows of patches, so none holds a frame. The pieces are items of background jobs of terrain's own, and not `core_api->resource_run`'s (see A loader's work in pieces, in Resources): one of those is dropped with no call where the id is unloaded, and heights copied in part would have nobody to free them.
- **Loaded again, by `core_api->resource_reload`,** a terrain reads PENDING, but is there as it was, drawn and asked, until its files are read anew and whole, and then changes at once, to another size too. A reload asked for meanwhile takes the place of the one under way.

### Size and heights

Decided in [terrain: its heights, how exact and how large, its holes, and the files and code they come from](https://github.com/dvoyni/cog/issues/2337).

- **2^n squares a side, 4096 at most, and one height more:** 257, 513, 1025, 2049 or 4097 heights a side, 17 the fewest with patches of 16 squares, since a terrain has at least a patch's. Any other number is refused, naming the sizes that fit. cog resizes and repeats nothing.
- **Its size in metres** is its squares times its grid step: 1024 of 1 m and 128 of 8 m are both 1024 m, and exactly 100 m at 1 m cannot be had.
- **A height is a whole number of 16 bits,** 0 to 65535, between the terrain's lowest and highest height: a step of 8 mm over 500 m, 15 over 1000. The range is a terrain's for good. Half floats would show terraces from 1000 m up, 32-bit floats do not bind on many phones, and BC4 would step by 0.3 m over 500 and round two sides of an edge apart.
- **Heights are read from `.r16` alone:** the numbers one after another, little-endian, with no header, as World Machine, Gaea, World Creator, Unity and Unreal write raw heights. The first row is at the entity's corner and rows run towards +Z, each towards +X, so a picture with north at its top lies as on a map. From code they are an array in the same order.
- **Every square is cut in two by one diagonal,** the one from its corner at (x + 1, z) to that at (x, z + 1), x and z counted in squares. One triangle is (x, z), (x, z + 1), (x + 1, z) and the other (x + 1, z), (x, z + 1), (x + 1, z + 1), counter-clockwise from above. It is so in what is drawn, at every level by that level's squares, and in what is asked, so feet stand on the ground that is seen.
- **The CPU always keeps the heights,** 2 MB for 1024 squares and 34 for 4096: questions, changes, a lost device and v0.4.0's physics need them.
- **On the GPU they are an `RG8` texture,** whose two channels are a height's two bytes, the high one in red, read exactly in the vertex shader and never filtered, so gfx has no format for them alone. Its mips are each every second height and not an average, down to the one with 16 squares a side, whatever the terrain's patches are, so that terrains side by side are as simple as one another far away. A mip of 2^n + 1 texels would be one short, so the texture is one texel larger for every 16 squares along its side, 1088 texels for 1024 squares, its last row and column repeated.
- **The texture is made once a scene that is drawn shows the terrain,** in view or not, so a server makes none. Background jobs lay it out and the normals', mips and all, in bands of rows of at most 256 KB, and gfx uploads them within the background budget (see Jobs): 48 MB each for 4096 squares stop no frame. On a desktop whose processor draws in the GPU's place both take 10 frames, and in Chromium 80, 1.4 seconds, since its one thread also lays them out, about 4 ms in each; the heights alone took 8 and 19. A terrain of 1024 squares has a sixteenth of that work.
- **A terrain is drawn once all of it is there.** It reads READY once its heights are in memory, for questions, and is seen those frames later. After a lost device the texture is made again from the heights in memory, by the same way, and the terrain is not drawn meanwhile. One loaded again is drawn as it was until the new one's texture is whole.
- **Normals are worked out by cog** from the heights, into a texture with mips that is read at each pixel, and are in no file. A height's slope is taken over the heights on both sides of it, along x and along z.
  - **An `RG8` texture of the heights' size and mips:** a normal's x and z, a byte each, 1 to 255 for -1 to 1, y being what makes them a unit. A point's x and z are mixed from the four heights' around, here and in `get_points`, so the two agree but for the bytes' rounding, half a degree at most on ground up to 45°.
  - **A mip has the normals of the simpler land,** worked out from every second height of the one above it, and is no average of its texels. So each may be made alone, from the heights, and small furrows go as the land grows distant, where they would flicker.
  - **A mip's outermost texels stand on the terrain's edges,** as its heights do, where a sampler that mixes mips takes them to stand within, so `cog_terrain_normal` chooses the two mips by how far apart the pixels stand, reads each at its own place and mixes them itself.
  - **They are made with the heights' texture,** in bands of the same background jobs and again after a lost device, so a server makes none and the CPU keeps none.

### Holes

- **A hole is a height of 65535, where the terrain says it has holes.** It takes out every square that touches it, so the least hole is 2 × 2 squares. The terrain must say so, since a tool that stretches land to its range puts the highest peak at 65535; without `holes` that is a height as any other.
- **A cave is a mesh the game puts in one.**
- **Exact at every distance:** cog makes a mask from the heights, a texel for each square of the finest level, and the fragment shader discards by it, a depth pass's too, in a variant that only terrains with holes have. The mask itself is cheap, 0.1 to 0.2 ms at 1080p on the small Radeon where no land hides other land. But a GPU cannot tell early that a pixel is hidden where a shader may discard it, so hills behind hills are shaded too: over a whole land of 4 × 4 km with holes a frame takes 2.6 ms more from the air and 1.9 from the ground. Only a terrain made with `holes` pays, so in a land cut into many the few that have caves cost next to nothing: 0.1 to 0.2 ms with 16 of 256 (see What terrain costs, below). A vertex that is not a number, which would cost nothing, no graphics API promises. A hole's edge is jagged, being discarded, multisampled or not.
- **The hole's mark is no height,** and nothing counts it as one:
  - **A normal beside it** is worked out over its own height and those on the side away from it. Along an edge two terrains share, each leaves the marks of both out, so both have one normal there still; a hole on one side alone leaves the other's its own.
  - **A vertex on it stands at the height of the land nearest to it,** and the light there has that land's normal. No pixel shows such a vertex near by, but simpler land has only every second height, or fourth, or eighth, and a mark among them is the corner of a square with land in it still, as it is of one that slides: at 65535, or at the terrain's lowest height, it would be a spike or a pit beside the hole. On a terrain's edge the nearest is looked for along the edge first, which the terrain beside it has too, so that the two still meet. Only at a corner, where four meet, each has two of the four edges alone, so a mark on the very corner may part two terrains a little far away: a hole is best kept off it.
  - **A patch's least and greatest heights** leave it out. In a terrain with holes a patch's box holds those of the patches around it too, whose land its vertices may stand at. A patch whose every height is a mark is not drawn.

### Patches and levels

Decided in [terrain: levels of detail, what chooses one, how two meet, and how a terrain is culled](https://github.com/dvoyni/cog/issues/2338).

- **cog cuts a terrain into patches,** squares of 16 squares a side, or 32 or 64 by the terrain's `patch_squares`, and a game never sees one. Every patch is one shared grid, with one buffer of indices, laid larger at each level: a level doubles the side of a square. The vertex shader reads the heights, so nothing is built as a camera moves. Terrains side by side may differ in it.
- **What chooses a level is how large a square stands on the screen, and nothing else:** it doubles in size where it would cover fewer than 6 pixels at a detail of 1. That is scene's measure (see Detail, in Scene), from the distance, the zoom and the picture's height, so a scope sharpens the land by itself. At 1080 lines and 60° squares of 1 m reach 156 m, of 2 m twice that. A game has one control, `scene_api->set_detail`, and terrain none of its own, nor one for each terrain, which would crack where two meet. The error of each patch in pixels would spare triangles on plains and open gaps, since the join closes only because both sides ask the same of the same place.
- **The join.** Each vertex takes the distance from the view's place to itself, at its true height at the finest level, and slides onto the next level's grid over the last 15 % of its level's range: at the end of it an odd vertex stands on its even neighbour. From there on it is that neighbour, and slides onto the level after by the neighbour's distance, not by its own, which would part the two again and open a crack. It slides so over as many levels as it needs, so where a vertex stands follows from its place and the view alone: two patches meet without a gap whatever their levels and sizes are, a patch that takes another level changes nothing in the picture, and nothing pops. It slides no further than to 16 squares along a terrain's side, in larger patches too, so that terrains side by side agree. An orthographic camera has one level everywhere, and all slide together as it zooms.
- **Each view for itself:** a second camera and each half of a split screen choose their own, and a shadow's view takes the measure of the camera it serves, or the land would shade itself.
- **All of a terrain's patches in a view are one draw,** through scene, with one number for each, its place and its level, so layers, tint, order and a second camera are as for a mesh. Entities that show one terrain with one material are in one draw too.
- **No crack opens far from the world's origin,** where a single float tells places a fraction of a millimetre apart: a vertex's place is counted in whole grid steps from the origin and multiplied by the step once, so two patches, and two terrains, give a shared vertex the same number. For that a terrain within a hundredth of a grid step of a whole one is drawn at it. One that stands between steps is drawn where it is, and its edge may then part from its neighbour's by such a fraction.
- **Culling** is scene's by the terrain's whole box, then terrain's by each patch's, from the least and the greatest height in every patch and in those above it, made as the terrain is made or loads: about 4 ms for 4096 squares a side, 18 in Chromium, a load's in background jobs, a row of patches each. A patch's box so holds it at every level its vertices slide to. Only in a tiny picture or at a detail far below 1 may one slide so far that it leaves its patch, and there a patch is drawn, in view or not.
- **Many small terrains far away get nothing of their own:** a terrain is at its simplest one patch, 512 triangles at 16 squares, and a draw.

Counted on a landscape of 4 × 4 km from the ground, with squares of 1 m to 156 m, and not timed on a GPU:

| Patch | Drawn | Triangles | Choosing and culling, one thread |
|---|---|---|---|
| 16 | 423 | 216 000 | 8.2 µs |
| 32 | 141 | 288 000 | 3.4 |
| 64 | 50 | 409 000 | 1.4 |

As built, choosing and culling a terrain of 4096 squares in patches of 16, on rolling land at 1080 lines, takes at most 0.011 ms on one thread of a Ryzen 9 7950X3D and 0.017 in Chromium, from the ground, where 340 to 440 patches are drawn, and half that from the air.

### Neighbours and the light

- **The shape needs no neighbours:** two terrains of one step whose edges hold the same heights meet with no gap at any distance. Heights that disagree along an edge are a mistake of whoever made the land: the gap shows, cog says nothing and averages nothing.
- **A neighbour is for the light alone.** The slope at an edge takes the heights on both sides of it, or the light would change there along a straight line. In `scene_api->update`, as a terrain loads, moves or changes, cog looks for one standing exactly beside each of its sides and its corners, its place within a hundredth of a grid step, and makes the normals along the shared edge from the heights of all that meet there, the same on each side, in the mips as well. Heights are compared where they stand in the world, so neighbours of other ranges are right too. Where heights along the edge disagree, the light takes their mean, so that it is still one.
- **The game makes no call,** and nothing runs in a frame where no terrain came, moved or changed, but the look that tells so: some 10 µs on one thread for 400 terrains, and about 0.1 ms for each of 256 squares a side that comes among others, the edges beside it included. So 256 that come in one update hold that frame up for 30 to 40 ms, and 40 to 60 in Chromium: a game that makes them as a player moves brings a few at a time.
- **`get_points` has the light's normal,** so a neighbour counts in it from the first `scene_api->update` that finds both. The place, the entity and the height hold at the call, before any.
- **With no neighbour** an edge has the light of its own heights. When one comes the edge is worked out again; when it goes the edge stays as it was. A terrain shown by two entities has one set of normals, so the first neighbour found stands.
- **Nothing hides the land's outer edge:** a sea, mountains or fog is the game's.

### Grounds and splat maps

Decided in [terrain: painting it, how many materials, how they are kept and how they blend](https://github.com/dvoyni/cog/issues/2340).

**What is where** is the terrain's:

- **A splat map holds a weight for each of 4 grounds at each point,** 8 bits each, and the shader divides them by their sum. A terrain has one for up to 4 grounds, or two for up to 8, never more, both of one size; a third is refused, and so is a second of another size. Two are one texture array of two layers, in a variant that a terrain with one does not have, `HAS_TWO_SPLAT_MAPS`.
- **`grounds` says which ground of the material's set each channel is,** in order: red, green, blue and alpha of the first map, then of the second. So the set may be large, and a terrain uses 4 or 8 of it; two terrains side by side meet with no seam where both have the same grounds in the same amounts along the edge, whichever channels hold them. How many it lists is how many channels count.
- **A number the set does not have** is drawn as the set's last ground, with one warning that names the terrain and the number, since a game may change the material. The set's size is the layers of its `base_color_texture`. It is looked at as the terrain is drawn, once for each material, and only for channels that have any weight, so a set of 3 with an RGB map is not warned of.
- **2^n + 1 points a side,** as many as the heights or fewer, so that they stand on the heights' points and an edge is shared exactly. The image's size tells which, and another is refused, naming those that fit.
- **An 8-bit PNG alone, RGB or RGBA,** or bytes from code. It is read to its exact bytes on every platform, by `cog_decoder_read_exact_png`, since a browser's decoder may multiply colours by alpha, which loses three weights wherever the fourth is 0. The fourth weight of an RGB one is 0.
- **A point with no weight at all** has the first channel's ground, as drawn and as asked. A ground with a hundredth of a pixel's weight or less is left out of it, unread, and the others share what it had.
- **On the GPU it is an `RGBA8` texture array with mips,** down to the one with 16 squares a side, as the heights', and one texel larger for every 16 squares, as theirs is. A mip's texel is the mean of the points around it, the nearer the more, out to its neighbours'. One on an edge is the mean of the points along that edge alone, and one at a corner is the corner's point, so two terrains that share an edge have the same numbers there in every mip, whatever lies behind it, and no line is seen between them from afar. Each texel is worked out from the CPU's points and not from the mip above, so any part of any mip may be made alone. The mips of one splat map of 2049 points a side take some 25 to 35 ms of one thread, shared among the background jobs. `cog_terrain_splat` chooses and mixes the mips as `cog_terrain_normal` does, by the splat map's own points.
- **It is made with the heights' texture,** in bands of the same background jobs and again after a lost device.
- **Never compressed:** 2^n + 1 is no multiple of a block, an edge would be rounded apart on its two sides, and a change could not be made in it. Over 4 × 4 km with mips, 4 and 8 grounds take 85 and 171 MB with a point every metre, 21 and 43 every 2 m, 5 and 11 every 4 m.
- **The CPU always keeps them,** as it does the heights: 32 MB for 8 grounds over 4 × 4 km with a point every 2 m.
- **cog makes none from slope and height:** the tools write them, and a game's code may fill one.

**How it looks** is the material's, an ordinary one (see Materials' files, in Scene), most often on `cog:shaders/terrain`:

```json
{"shader": "cog:shaders/terrain",
 "features": ["HIDE_REPEATS"],
 "textures": {
   "base_color_texture":         ["grass.webp",   "rock.webp",   "sand.webp"],
   "normal_texture":             ["grass_n.webp", "rock_n.webp", "sand_n.webp"],
   "metallic_roughness_texture": ["grass_m.webp", "rock_m.webp", "sand_m.webp"]},
 "vars": {"repeat_every": [4, 6, 3]}}
```

- **Each texture is an array with a ground's number as its layer,** so all images of one kind are of one size and format. The whole set is loaded, used or not, and a larger one does not slow a pixel.
- **`repeat_every`** is how many metres of land one copy of a ground's textures covers, a number for each ground, up to 256. Metres and not squares, since a material knows no grid step; counted from the world's origin, so the pattern runs on across an edge. A ground with none, or 0, has 4.
- **`cog:shaders/terrain` reads, under `lit`'s names,** `base_color_texture`, `normal_texture` and `metallic_roughness_texture`, and one more, `height_texture`, whose red is how high the ground stands at a point of its pattern. It is data under a name `lit` has not, so a material's file writes it `{"images": [...], "linear": true}`. Each costs only where it is given. With no base colour a ground is white, and with no metallic-roughness it is rough and no metal. It is lit through `cog:wgsl/lighting`, as `lit` is, so land and what stands on it look alike.

| Feature | What it does | Left out |
|---|---|---|
| `OCCLUSION` | the red of `metallic_roughness_texture` darkens the ambient light, as Poly Haven packs it | no occlusion |
| `HEIGHT_BLEND=<number>` | how sharply grounds meet where there is a `height_texture`: each weight is multiplied by 2 to the power of the height, 0 to 1, times this number, and a ground left with a hundredth or less is not read further | 12 |
| `HIDE_REPEATS` | each ground is read a second time, its pattern laid larger, at 0.171 of its repeats, and the two mixed half and half, so it is not seen to repeat. Every map is, the heights too, so that a stone and its height stay together | read once |
| `TRIPLANAR` | steep points mix three projections (see Steep ground, below) | one projection |

- **One colour picture of the whole land,** optional and the terrain's, takes the grounds' place far away, mixed in from 200 m on and alone from 300: repeats are hidden there, and it is cheaper. The two distances are fixed for now, constants in `cog:wgsl/terrain` that no feature, var or key changes, until one place for a game's quality holds every such value (see the Roadmap). The author gives it, and a terrain without one pays nothing: `HAS_COLOR_PICTURE` is a variant too. In `cog:shaders/terrain` the grounds' textures are not read where it is alone, and there the land is smooth, rough and no metal. What lies between is mixed, so no line shows but one: grounds that shine, seen from near the ground against a low sun, stop shining between the two distances. The distance is from the camera's place. A terrain is first drawn, or changed by a reload, once its picture has loaded, and one whose picture failed, or was destroyed, has its grounds everywhere.

### Steep ground

Decided in [terrain: steep slopes, triplanar mapping, one projection or neither](https://github.com/dvoyni/cog/issues/2341).

- **Ground steeper than 45° is laid from the side,** facing the nearest of 8 compass directions, and all else from above, so rock on a cliff is not stretched. It is so for every ground, always, with no setting: each map of a ground is still read once, and its normals are turned with it. A picture's top is up the slope, and its right is to the right of whoever looks at the slope. A faint line may show where the direction changes. On rough land of about 45°, and where grounds meet by height, single triangles laid from the side stand among others laid from above with hard edges, seen from some 20 m; `TRIPLANAR` shows none. A game that minds what it costs flat land writes its own shader.
- **`TRIPLANAR`** mixes three projections instead, on steep points alone: from above and along x and z, each by the fourth power of the normal's part towards it, less 0.05, so land up to about 25° is laid from above alone. It shows no line, and blurs and doubles the pattern where two mix, so it suits a soft and even ground, such as sandstone or snow.
- **With `HIDE_REPEATS`** too a steep point reads each map of a ground up to 6 times. cog drops no read by itself, which would make a cliff look unlike the ground beside it.

### A shader of the game's own for terrain

Decided in [terrain: its shader, cog's own and a game's, with lights, shadows, fog and decals](https://github.com/dvoyni/cog/issues/2342). Two includes, `cog:wgsl/terrain`, which knows the land, and `cog:wgsl/ground`, which brings it and knows how grounds blend. This one whole, `shaders/wet_land.wgsl`, has a map that cog's has not, how wet each ground is, and two features of its own. `test-terrain` runs the shader as it stands on this page:

```wgsl
#include cog:wgsl/ground
#include cog:wgsl/lighting

// How much of the wetness there is, which the feature RAIN=<number> changes.
//#const RAIN=1

@group(1) @binding(2) var base_color_texture: texture_2d_array<f32>;
@group(1) @binding(3) var wetness_texture: texture_2d_array<f32>;
@group(1) @binding(4) var height_texture: texture_2d_array<f32>;

struct Fragment {
    @builtin(position) position: vec4f,
    @location(0) world_position: vec3f,
    @location(1) @interpolate(flat) instance: u32,
}

fn place_vertex(instance: u32, corner: vec2f) -> Fragment {
    let world_position = cog_terrain_place(instance, corner);
    return Fragment(scene.projection * scene.view * vec4f(world_position, 1.0), world_position, instance);
}

@vertex fn vs_color(@builtin(instance_index) instance: u32, @location(0) corner: vec2f) -> Fragment {
    return place_vertex(instance, corner);
}

@fragment fn fs_color(in: Fragment) -> @location(0) vec4f {
    // These take derivatives, so they come first, before any branch.
    let normal = cog_terrain_normal(in.instance, in.world_position);
    let at = cog_ground_place(in.world_position, normal);
    var splat = cog_terrain_splat(in.instance, in.world_position);
    cog_terrain_cut_holes(in.instance, in.world_position);
    // These may stand anywhere.
//#if HAS_HEIGHT_TEXTURE
    splat = cog_ground_weigh(height_texture, splat, at);
//#endif
    var color = cog_ground_blend(base_color_texture, splat, at).rgb;
    let wetness = cog_ground_blend(wetness_texture, splat, at).r * f32(RAIN);
//#if DARK_WHERE_WET
    color *= 1.0 - 0.5 * wetness;
//#endif
    let surface = CogSurface(in.world_position, normal, color, 0.0, 1.0 - wetness, 1.0);
    return vec4f(cog_lighting(surface, cog_layers(in.instance)), 1.0);
}

// For a pass named depth, with a fragment stage only where there are holes to cut.
@vertex fn vs_depth(@builtin(instance_index) instance: u32, @location(0) corner: vec2f) -> Fragment {
    return place_vertex(instance, corner);
}

//#if HAS_HOLES
@fragment fn fs_depth(in: Fragment) {
    cog_terrain_cut_holes(in.instance, in.world_position);
}
//#endif
```

A material's file on it, an ordinary one:

```json
{"shader": "shaders/wet_land.wgsl",
 "features": ["DARK_WHERE_WET", "RAIN=0.5", "HIDE_REPEATS"],
 "textures": {
   "base_color_texture": ["grass.webp", "rock.webp", "sand.webp"],
   "wetness_texture": {"images": ["grass_w.webp", "rock_w.webp", "sand_w.webp"], "linear": true}}}
```

- **The includes are there once terrain's functions have first run,** in `terrain_api->create`, `terrain_api->get`, the loading of a terrain's file, by a prefab that names it too, or, once terrain is registered, `scene_api->update`. A shader made before that fails, its include not found, so a game that makes its own by `gfx_api->shader_create` makes it after one of them. So does `cog:shaders/terrain`, which comes with them: a material's file on it is had after a terrain, not before. The material that a terrain's own file names always is.
- **It is compiled with no flag too,** beside each variant, so what a flag alone gives stands under it: `weights[4]` to `weights[7]` of a `CogSplat` under `//#if HAS_TWO_SPLAT_MAPS`. A loop to `COG_SPLAT_GROUNDS` needs nothing.
- **Holes, levels, both splat maps and steep ground come by the includes alone.** The colour picture does not: this shader reads none, so its grounds are drawn however far away. One that is to have it calls `cog_terrain_picture` among the first calls and mixes its colour in by its `a`.

| Function of `cog:wgsl/terrain` | What it gives |
|---|---|
| `cog_terrain_place(instance, corner)` | the vertex's place in the world, at its level, slid and at its height; `corner` is the shared grid's, a `vec2f` at location 0 |
| `cog_terrain_normal(instance, world_position)` | the smooth normal there, in the world. Called in the fragment stage alone, in uniform control flow, so before any branch, since it takes derivatives |
| `cog_terrain_splat(instance, world_position)` | a `CogSplat`: the numbers in the set of the terrain's grounds there and their weights, which add up to 1: `COG_SPLAT_GROUNDS` of each, 4, or 8 under `//#if HAS_TWO_SPLAT_MAPS`. Called as `cog_terrain_normal` is |
| `cog_terrain_cut_holes(instance, world_position)` | nothing: it discards the fragment in a hole. Called in the fragment stage, once all derivatives are taken; without holes it is empty |
| `cog_terrain_picture(instance, world_position)` | the colour picture's colour there, linear, and in `a` how much of the grounds' place it takes, 0 near by and without one. Called as `cog_terrain_normal` is. Where `a` is 1 the grounds need not be read, since `cog:wgsl/ground`'s blends take no derivatives |

| Function of `cog:wgsl/ground` | What it gives |
|---|---|
| `cog_ground_place(world_position, normal)` | a `CogGroundPlace`, whose fields are cog's own: from where a point is laid, for the calls below, which may stand after a branch. Itself called as `cog_terrain_normal` is |
| `cog_ground_blend(map, splat, at)` | the blend of any texture array by the grounds, a `vec4f` |
| `cog_ground_blend_normals(map, splat, at)` | the normal in the world, from an array of normal maps |
| `cog_ground_weigh(height_map, splat, at)` | the splat with its weights changed by the grounds' heights, the red of `height_map` |

- **Group 1's bindings 0 and 1 are `cog:wgsl/ground`'s,** `repeat_every` and `material_sampler`, and the shader's own begin at 2. One that includes `cog:wgsl/terrain` alone has all of group 1.
- **Group 3 is `cog:wgsl/terrain`'s,** by which scene gives a terrain's own textures; a game's shader reads it through the functions alone.
- **The features of the includes are any shader's that has them:** `HIDE_REPEATS`, `TRIPLANAR` and `HEIGHT_BLEND`, which are `cog:wgsl/ground`'s. `OCCLUSION` is cog's own shader's. A shader's own `#if` flags are features too.
- **A depth pass** has `vs_depth` over `cog_terrain_place`, and an `fs_depth` that cuts the holes, under `//#if HAS_HOLES` so that others pay no fragment stage.
- **Textures:** cog's own shader takes at most 9 of a stage's 16: heights, normals, holes, the splat maps, the colour picture and four kinds of map. 7 are left for shadows, environment light, decals and a game's own.
- **A shader made for something else,** `lit` say, declares nothing in group 3, so a terrain with it is not drawn, with one warning naming the entity and the shader.

### Changing it

Decided in [terrain: changed while the game runs, its heights, holes and paint](https://github.com/dvoyni/cog/issues/2343).

```c
cog_terrain_area area = {.x = 120, .z = 88, .width = 17, .depth = 17};
float heights[17 * 17];
terrain_api->read_heights(world, area, heights);
// lower them into a bowl
terrain_api->write_heights(world, area, heights);

uint8_t burnt[17 * 17];
terrain_api->read_ground(world, area, burnt_ground, burnt);   // its number in the material's set
// raise them towards the middle
terrain_api->write_ground(world, area, burnt_ground, burnt);
```

- **The calls take a world and an area,** counted in grid steps from the world's origin, which all of a scene's terrains share, and cog finds the terrains under it: a crater across an edge goes into both, the row they share alike. A terrain whose corner is not at a whole step counts at the nearest. There are no such calls for one terrain.
- **Heights are in metres,** in the world, and kept as the terrain's whole numbers. One outside its range is cut to it. Where there is no terrain, or a hole, a height reads as `COG_TERRAIN_HOLE`, and a write where there is none does nothing.
- **Holes:** `COG_TERRAIN_HOLE` written as a height opens one, and a height closes it, on a terrain made with `holes`. On another the point stays as it was, with one warning for that terrain. There the highest whole number stands for the hole, so the highest height written is one step below it.
- **Grounds are painted by their number in the material's set,** by `read_ground` and `write_ground`, 0 to 255 for each point of the same kind of area, the point's other grounds sharing what is left in proportion; where they had nothing, the ground written has the point whole, so a ground is taken away by painting another. Each number is as the ground is drawn, its share of all there is at the point: without a splat map ground 0 reads 255 everywhere, and painting it changes nothing. Where splat maps are coarser than the heights only the values on their points count, and a read gives each point the value mixed from those around it. So one area serves a crater and its burnt ground.
- **A terrain's `grounds` are fixed once it is made.** Painting one it does not have does nothing, with one warning, and it reads 0. Writing back the 0 that was read is no painting.
- **Painted a little at a time,** by a brush that adds 1 or 2 a frame, the other grounds keep their proportion, to a hundredth or two while a good part of them is left. A point's weights are whole numbers that add up to 255, so each write rounds the others, one up and another down, by turns: to the nearest each time it would take from the strongest until all were alike. Two terrains round the points they share alike, whichever channels hold the grounds, and a step there and back leaves them as they were.
- **Seen in the same frame, whatever the size.** The CPU's heights and weights change at the call, so a read after it gives them, and `get_points` too. The rest follows once a frame, before drawing, for all that changed: normals, a neighbour's along the edge too, the simpler levels, each patch's least and greatest height, the holes' mask.
  - **In two steps,** the heights: `scene_api->update` measures the patches and makes the normals kept along edges, and the next draw writes the rectangles that changed into the textures, mip by mip. So a write made between the two is seen a frame later. A server that has no scene goes without either: a patch's range is widened at the write already, so it always holds the land. Paint needs the draw alone, which works out the texels of each mip that a changed splat point counts in.
  - **What changed alone:** the points whose height, or whose weights, are others than they were, in up to 32 rectangles a terrain for each of the two, and as much around them as rests on them: at each mip a square of its own for the normals, and beside holes as far again as land may stand in for a mark. A frame with no write does nothing but look.
  - **While the textures are first made,** or made again after a lost device, the rectangles wait until they are whole, and are then written before the terrain is drawn.
- **Two entities showing one terrain** both show a change. Where they are in two worlds, the light along its neighbours' edges follows in the world that updates first alone. To change one alone, the game gives it a terrain of its own.
- **Saves hold no changes,** a terrain's id alone, and a save loaded in the same session finds the terrain in memory still changed. Keeping them is the game's: a list of its craters, or the changed areas read and stored. On loading it calls `core_api->resource_reload` for each changed terrain, which brings the file's heights and splat maps back, then writes the changed areas again, which are held until the reload is done, as every update to a resource is. So it keeps the heights themselves and not how much was dug: until the reload is done a read gives what was there before it.
- **A terrain that has never loaded holds no writes,** as there is none yet: in a new session the game waits until its terrains are READY before it writes. Those of a reload are all made, whichever reload they came after, so a game that loads two saves one after the other waits for the first one's reload before it asks for the second.

A game that keeps its craters in its own save notes each area it writes, and reads the areas whole as it saves:

```c
typedef struct change { cog_terrain_area area; float *heights; uint8_t *burnt; } change;   // the game's own, one for each crater

// saving: the land as it is now, after every write
for (uint32_t i = 0; i < change_count; i++) {
    terrain_api->read_heights(world, changes[i].area, changes[i].heights);
    terrain_api->read_ground(world, changes[i].area, burnt_ground, changes[i].burnt);
    save_change(&changes[i]);   // the game's own file: area, width * depth heights and as many weights
}

// loading, once the save's world is read: the files' land, which in this session may hold other changes
for (uint32_t i = 0; i < changed_id_count; i++) core_api->resource_reload(changed_ids[i]);
```

```c
// in each update after that, until it is done: no terrain is still on its way, for the first time or again
bool are_ready = true;
for (uint32_t i = 0; i < changed_id_count; i++)
    are_ready &= core_api->get_resource_state(changed_ids[i]) == COG_RESOURCE_READY;
if (are_ready) {
    for (uint32_t i = 0; i < change_count; i++) {
        terrain_api->write_heights(world, changes[i].area, changes[i].heights);
        terrain_api->write_ground(world, changes[i].area, burnt_ground, changes[i].burnt);
    }
    is_restored = true;
}
```

`changed_ids` are the ids of the terrains that were written, `"levels/island/island_x0_z0.terrain.json"` and so on, a hole is a height like any other here, `COG_TERRAIN_HOLE`, and `burnt_ground` is the number of the burnt ground in the material's set. The other grounds are the file's, in their proportion there; since a write of one ground changes how much there is of the others, a game that paints several over one another keeps its strokes instead, and makes them again in their order. Where all of them have loaded before, as when a player goes back to an earlier save, the writes may follow the reloads at once, and are held.

The research's figures, on one thread of a Ryzen 9 7950X3D, for a change of heights with all that follows it but the sending:

| Area | Native | WebAssembly, in Node | Sent to the GPU |
|---|---|---|---|
| 64 × 64 | 0.01 ms | 0.02 ms | 22 KB |
| 256 × 256 | 0.1 | 0.3 | 350 KB |
| 1024 × 1024 | 1.5 | 3.5 | 5.6 MB |

As built, natively on the same machine, in a landscape of four terrains of 1024 squares, each time the middle one of 200 frames. The sending counts up to gfx's copy of the texels, with no device behind it:

| Area | The write | `scene_api->update` | The draw | With holes, the draw |
|---|---|---|---|---|
| none | | 0.001 ms | 0.005 ms | 0.009 ms |
| 65 × 65 | 0.009 ms | 0.007 | 0.03 | 0.06 |
| the same over the corner of all four | 0.01 | 0.05 | 0.035 | 0.07 |
| 256 × 256 | 0.14 | 0.07 | 0.34 | 0.7 |
| 1025 × 1025 | 2.3 | 1.5 | 5.3 | 11 |
| 20 of 9 × 9, apart | 0.01 | 0.01 | 0.04 | 0.1 |

And of a ground in the same landscape, each point given another weight, on a terrain of 4 grounds and one of 8, whose splat maps have a point every 2 squares or every one. `scene_api->update` has nothing to do for it:

| Area | Grounds | A point every 2: the write | the draw | `read_ground` | Every 1: the write | the draw | `read_ground` |
|---|---|---|---|---|---|---|---|
| 65 × 65 | 4 | 0.01 ms | 0.013 ms | 0.05 ms | 0.04 ms | 0.05 ms | 0.036 ms |
| | 8 | 0.02 | 0.026 | 0.07 | 0.08 | 0.1 | 0.046 |
| 256 × 256 | 4 | 0.16 | 0.11 | 0.8 | 0.6 | 0.45 | 0.55 |
| | 8 | 0.3 | 0.22 | 1.1 | 1.2 | 0.9 | 0.7 |
| 1025 × 1025 | 4 | 2.6 | 1.5 | 13 | 10 | 9 | 9 |
| | 8 | 4.8 | 2.9 | 18 | 19 | 17 | 12 |

On a real GPU, the small Radeon, 256 × 256 heights changed before every frame of a land of 4096 squares take 0.14 ms for the write and 0.5 in the update and the draw, the sending included, and make a whole frame 0.1 ms longer; in Chromium 0.24, 1.1 and 0.2 to 0.3.

### Asking it

Decided in [terrain: what a game asks of it, a height, a normal, the ground's material and a ray's hit](https://github.com/dvoyni/cog/issues/2344).

- **One call for points,** `terrain_api->get_points`, of any number: each place, its y ignored, gives the terrain's entity, the position on the ground, the normal, and the number in the set of the strongest ground there. The entity is 0 where there is a hole, no terrain, or one still loading. Where two terrains stand over one place, the first of the world's gives it. A terrain has ground up to a hundredth of a grid step past its edges, as far off as a neighbour may stand, so rounding opens no gap between two.
- **A ray has a call of its own,** `terrain_api->raycast`: the nearest place where it meets the ground of any of the world's terrains, with the distance along it and all that a point gives. It hits from above only, as the ground is drawn, and goes through holes. It stands until v0.4.0's physics, whose rays then cover terrain with everything else.
- **`scene_api->raycast` leaves terrains out:** a terrain's box would hide what stands in its valleys. A game that wants the nearest of both casts both and compares the distances.
- **Always the true ground,** at full detail, never what is drawn, so an answer hangs on no camera, and a server and its players agree. Far away the two differ:

  | Distance | Half the points, within | 95 % | 99 % | Worst, on a cliff |
  |---|---|---|---|---|
  | 200 m | 0.12 pixels | 0.5 | 1.2 | 30 |
  | 800 m | 0.21 | 1.3 | 5 | 27 |
  | 3000 m | 0.29 | 3.1 | 5.8 | 14 |

- **The height is the triangle's,** so feet touch the ground. **The normal is smooth,** mixed from the four points of the grid around, as the light has it, the same from both sides where two terrains meet, so a car does not tilt in jerks. The two are about 3° apart at half the points.
- **As the terrains stand at the call,** not as the last `scene_api->update` left them, so a game can place a loaded terrain and plant it in the same frame. Whether a terrain is shown, and on which layers, does not count: this is the ground, not the picture.
- **Without a GPU** all of it works, since every answer comes from what the CPU keeps.
- **From several threads at once,** beside walks of chunks a query handed out before, while none makes another call on the world, writes it or changes a terrain.
- **For v0.4.0's physics nothing is built:** the whole numbers, their range, step and holes, and the diagonal are kept already.

The research's figures, on one thread of the same machine, over 4 × 4 km at 1 m; what cog's own give is in What terrain costs, below, and no phone was measured:

| | Native | WebAssembly, in Node |
|---|---|---|
| 1000 points: height and smooth normal | 0.03 ms | 0.05 ms |
| their strongest ground of 8 | 0.09 to 0.10 ms | 0.17 to 0.18 ms |
| a ray, a click from 50 m up | 0.5 µs, 2.6 at worst | 1.1 µs, 4.2 |
| a ray along the ground, 2 m up | 0.9 µs, 2.1 | 1.9 µs, 4.8 |
| a ray to the sky | 0.4 µs, 1.3 | 1.1 µs, 2.8 |

### For artists

- **Make wide land of terrains of about 1024 squares.** Many small ones far away cost more: 256 of 256 m draw 3.6 times the triangles of one of 4 km. A terrain far larger loads and changes as one.
- **Cut a landscape's terrains from one land, by `cogtool cut-landscape`,** so that both sides of an edge hold the same numbers, with one range of heights, one `lowest` and one `highest`. Leave room below for what is to be dug, since the range never grows.
- **A splat point every 2 m** is enough for paths and shores, and takes a quarter of one every metre.
- **KTX2 for grounds,** all of a kind with the same size, format and mips: 12 grounds of 3 maps at 1024² take about 50 MB as BC7, against about 200 from PNG or WebP, and need no decoding. Resource sets ship BC to desktops and ASTC to phones.
- **List the grounds of paths to come from the start,** in a terrain's `grounds`: one it does not have cannot be painted in play. Unused it costs no pixel, unless it is a fifth, which brings a second splat map.
- **Sink trees and houses a little,** and keep them off the edges of cliffs: far away the ground is drawn simpler than it is, and by the table above it may stand some pixels off there.
- **Few values of a feature that takes a number:** `HEIGHT_BLEND=12` in one material and `HEIGHT_BLEND=11` in another are two shaders compiled.
- **`TRIPLANAR` with `HIDE_REPEATS`** reads each map up to 6 times on a steep point. On a cliff that fills the screen that is the dearest a terrain gets (see What terrain costs, below).
- **Change about 256 × 256 points a frame at most:** 1.3 ms of the main thread on the web on a desktop, and a slow phone may take several times that.
- **Make the colour picture as the grounds are drawn:** where they meet by height the higher takes nearly the whole point, so a picture of the splat maps' weights alone has other colours there, and they change as one comes near.
- **Holes in as few terrains as may be,** a small one around a cave, since all of one with holes is shaded, what hills hide too: 1.9 to 2.6 ms a frame where the whole land has them (see What terrain costs, below).

`cogtool cut-landscape <name>.landscape.json <folder>` cuts one large land into terrains. Decided in [terrain: what `cogtool` does for a landscape, cutting a large one into terrains](https://github.com/dvoyni/cog/issues/2346).

```json
{"squares": 1024, "folder": "levels/island",
 "grid_step": 1, "lowest": -20, "highest": 480, "heights": "island.r16",
 "splat_maps": ["paint_0.png", "paint_1.png", "paint_2.png"],
 "grounds": [0, 1, 2, null, 3, 4, 5, null, 6, 7, 8, null],
 "material": "levels/summer.material.json",
 "color_picture": "island_color.png"}
```

- **A landscape's file is a terrain's, for the whole land,** with `squares`, how many a side each terrain gets, and `folder`, the written folder's path from the game's root, which the prefab names the terrains by; left out, that is the root itself. It may name any number of splat maps, four `grounds` to each, and a `null` among them is a channel that holds none, whatever it says: World Creator writes 255 all over an alpha it does not use. cog never reads this file, so it need not ship. Its own files are named from its folder. Every key it does not cut, the material's among them, goes into each terrain's file as it stands.
- **It writes** `island.prefab.json`, a root with an entity for each terrain at its place, so the whole land loads by one call, and for each terrain, by its place from the land's corner, counted in terrains: `island_x0_z0.terrain.json`, `island_x0_z0.r16`, `island_x0_z0_splat_0.png` and `_splat_1.png`, and `island_x0_z0_color.png`. The numbers are copied and never worked out again, so shared edges are the same to the bit. It writes over what it wrote before, so a new export is cut again, and leaves other files alone.
- **`"holes": true`** is written only for the terrains that have a hole, where the landscape says it has them. A game that opens holes elsewhere in play sets it by hand.
- **Each terrain keeps the grounds it uses anywhere,** in one splat map for up to 4 or two for up to 8, with its own `grounds` to match. Where it uses more than 8, the 8 with the most paint stay, with a warning that names the terrain, the grounds left out and how much they covered: a seam may show there. A point with no weight at all has the land's first ground, so a terrain with such a point keeps that one, as its first.
- **The land has a whole number of terrains a side,** and need not be square: 1025, 2049 or 3073 heights for terrains of 1024. Where exactly one row and one column are missing, as in Gaea's 2^n, the last ones are written twice, and it says so, which leaves a flat strip one square wide at the outer edge. Any other size is refused, with the nearest that fit. Splat maps, all of one size, follow the same rule at their own detail, and the colour picture at its own, which need not be a power of two.
- **Heights are read from `.r16`,** and from a 16-bit grey PNG, which more tools write than any other, and which a land that is not square needs, since a raw file tells no shape. An 8-bit PNG is refused for heights. TIFF and EXR are converted by GDAL first. Splat maps are 8-bit PNGs, RGB or RGBA, and the colour picture one of any kind; one of 16 bits is refused for either. Alpha is a number like any other: nothing is multiplied by it, and a colour where it is 0 stays.
- **Which tools fit:** World Machine, Gaea and World Creator write both forms, and World Creator's `.raw` of 16 bits is a `.r16` by another name, to be renamed. It flips nothing: where a tool writes heights from the north and splat maps from the south, as World Creator does in TGA, an image editor flips the splat maps. World Creator's tiles of a large land are first put together: each shares a row and a column with the next, and the last ones hold padding alone.
- **It is quick:** a land of 8193 heights a side, 64 terrains of 1024 squares, takes about 0.15 s and 18 MB from `.r16`, of which it holds one row of terrains at a time, and 0.7 s and 260 MB from a PNG, which it unpacks whole. Three splat maps of 8193 points a side add about 14 s, most of it the writing of 128 PNGs, and 790 MB: they are unpacked one at a time, 270 MB each and as much again while one is, and of each only the weights that the terrains use are kept. With a point every 2 m that is a quarter of both.
- **It checks no folder of terrains made in another way.** Edges that differ are their author's mistake, and cog warns of sizes and steps as they are drawn.

### What terrain costs

The research's figures, on a landscape of 4 × 4 km at 1 m, at 1080p, GPU time of the whole colour pass from the air, with 4 weights and two maps a ground, the small Radeon being the one inside a Ryzen 9 7950X3D. No phone was measured.

| | Small Radeon | Extra | GeForce | Extra |
|---|---|---|---|---|
| Laid from above alone | 3.45 ms | | 0.113 ms | |
| One of 3 projections | 3.85 | +0.4 | 0.112 | none |
| Triplanar on steep points | 4.34 | +0.9 | 0.151 | +0.04 |

- **The shape is cheap,** 0.5 to 0.8 ms in a pass of depth on the small Radeon. The grounds and the lights cost.
- **Grounds by height, and their repeats hidden,** measured on cog's own shader as it was built, over the same land and at the same size: `cog.gpu`, a whole frame of one colour pass with no depth pass before it, on the small Radeon, a colour and a normal map in BC7 and the heights in BC4:

  | | From the air | Extra | From the ground | Extra |
  |---|---|---|---|---|
  | Neither | 3.95 ms | | 3.38 ms | |
  | `HIDE_REPEATS` | 4.35 | +0.4 | 3.65 | +0.3 |
  | A `height_texture` | 4.69 | +0.7 | 3.99 | +0.6 |
  | Both | 5.30 | +1.3 | 4.42 | +1.0 |

- **Steep ground laid from the side** came after that table and is in every figure since, 0.1 to 0.2 ms. Measured the same way, with no heights, the flat land and the cliff each filling the screen, the cliff of 61° and more:

  | | Flat land | From the air | A cliff |
  |---|---|---|---|
  | All from above, as it was | 2.71 ms | 3.95 ms | 4.47 ms |
  | The nearest of 8 directions, as it is | 2.82 | 4.12 | 4.82 |
  | and `HIDE_REPEATS` | 2.99 | 4.50 | 5.13 |
  | `TRIPLANAR` | 3.23 | 5.29 | 6.30 |
  | and `HIDE_REPEATS` | 3.52 | 6.22 | 7.26 |

- **On the small Radeon** the research found 1 to 1.4 ms for hidden repeats in a shader of its own; each more map of a ground adds 0.2 to 0.4 by estimate; anisotropic filtering 1.8 at 4 times and 2.2 at 8; the colour picture takes 3.5 down to 2.4 from the air. In cog it gives less there, and from the ground it costs, as the table below shows.
- **A light that reaches no ground** costs next to nothing (see Lights, in Scene).
- **What it is held to,** with a third map, at 1080p under one sun, on the small Radeon, for a whole frame: 6 ms with 4 grounds and 8 with 8, and in Chromium 7 and 9. terrain's own work in a frame is at most 0.1 ms on one thread, 0.3 on the web. `zig build bench-terrain` prints it, with what has no limit. The owner's Android phone has the last word on 60 frames a second.
- **What it gave,** all within it: the least time of a whole frame in several runs, at 1080p, on the small Radeon inside a Ryzen 9 7950X3D, on Linux, natively in ReleaseFast and in Chromium in ReleaseSmall, over the same 4 × 4 km, with one sun, three maps a ground in BC7 and a splat point every 2 m. The medians are at most 0.1 ms above natively and 0.5 in Chromium. No phone has been measured.

  | | Native, from the air | From the ground | Chromium, from the air | From the ground |
  |---|---|---|---|---|
  | 4 grounds, at most 6 ms, 7 in Chromium | 5.1 ms | 4.4 ms | 6.6 to 6.9 ms | 5.6 to 5.8 ms |
  | 8 grounds, at most 8 ms, 9 in Chromium | 6.1 | 4.8 | 8.4 to 8.6 | 6.3 |
  | 4 grounds, in 16 terrains | 5.1 | 4.4 | 6.6 to 7.2 | 5.6 |
  | in 256 | 5.3 | 4.5 | 7.7 to 7.9 | 5.8 to 6.0 |
  | in 256, 16 of them with holes | 5.4 | 4.6 | 7.1 | 5.8 to 5.9 |
  | in one, with 400 holes | 7.7 | 6.3 | 10.1 to 10.8 | 7.9 to 8.2 |
  | with a colour picture | 4.7 | 5.0 | 5.2 to 5.6 | 6.2 to 6.3 |

- **terrain's own work** in such a frame, on the main thread, is 0.01 to 0.03 ms for one terrain and 0.01 to 0.05 in Chromium. For 256 it is 0.1 to 0.25 ms, and 0.13 to 0.38 in Chromium, which no limit covers.
- **A cliff that fills the screen,** the dearest view, with 4 grounds:

  | | Native | Chromium |
  |---|---|---|
  | Plain | 6.0 ms | 7.4 ms |
  | `HIDE_REPEATS` | 6.6 | 8.0 |
  | `TRIPLANAR` | 7.9 | 9.9 |
  | Both | 9.6 | 11.3 |
  | Plain, with 4 point lights that reach all of it | 10.4 | 12.0 |
  | with 8 | 14.8 | 16.7 |
  | with 8 that reach none of it | 6.7 | 8.2 |

- **Loading** 12 grounds of 3 maps at 1024² takes 10 to 16 ms from KTX2 and 0.3 to 0.5 s from PNG, 30 to 50 ms and 0.6 to 0.8 s in Chromium, from files in memory and with no budget to spread them over frames. The land itself, from its arrays to its first frame, takes 0.2 to 0.9 s and 0.4 to 1.3, by what else the machine does.
- **1000 points** take 0.07 to 0.15 ms over the land with 8 grounds, 1000 rays down from 50 m up 0.7 to 1.2, and 1000 level ones 1.4 to 1.6; in Chromium 0.1 to 0.2, 1.7 to 1.9 and 3.1 to 3.7.
- **While profiling is on,** three metrics tell how many patches were drawn, and how long choosing them and following changes took (see cog's metrics, in Profiling).

**On the web it weighs 29.5 KB in gzip,** 86 KB unpacked, in a game that calls `cog_plugin_register_builtins_3d()`, 428.2 KB without it, and 29.1 beside `cog_material_loader_register()` alone. There is no limit. Each part was measured by leaving it out:

| Part | KB in gzip |
|---|---|
| choosing patches, culling them and giving them to scene | 5.6 |
| the loader of a terrain's file | 4.6 |
| of it the exact reading of a PNG | 1.7 |
| its WGSL: the two includes and the shader | 3.8 |
| what is read and written in play, and what follows it | 3.7 |
| points and rays | 2.5 |
| of it rays | 1.6 |
| neighbours, for the light along an edge | 2.5 |
| holes | 0.7 |
| the rest: a terrain made and kept, its textures, normals and splat maps | 6.1 |

**In a game without it,** against `main` before it, `c32c5763`, in the `minimal` example, `game.wasm` and `cog.js` together, which were 367.6 KB:

| Part | KB in gzip |
|---|---|
| in every game with scene, together, held to 10 | 8.7 |
| the fields of a shader's uniforms, 1.0, and a material's vars set by their names, 1.2 | 2.2 |
| an entity drawn several times in a view | 1.7 |
| a shader's flags, variants for every shader and a material's features | 1.4 |
| textures, buffers and flags of a plugin's own | 1.1 |
| the measure of detail and its control | 0.7 |
| texture arrays and cubemaps from files | 0.6 |
| what the loaders of materials' files and of terrains ask of gfx, scene and core | 0.8 |
| what has the browser unpack a PNG's bytes, nearly all of it in `cog.js` | 0.2 |
| in a game that calls `cog_plugin_register_builtins_3d()`, the loader of materials' files, beside those | 4.8 |

- Those are kilobytes of 1000 bytes, in ReleaseSmall, by `gzip -9`. The `sprites` example grew by 8.9 and `ui` by 9.0.
- **A static or web game that does not register terrain** carries nothing of it, which `zig build check-plugins` checks.
- **Nothing a game without terrain does is slower:** `bench-sprites` and `bench-characters` give the same times before and after, within what the runs of one differ by.

### What it leaves to the game

Making and destroying terrains as a player moves, which are objects as any other; grass, trees and stones scattered over it, by `get_points`; water and roads; the land's outer edge; and the saving of its changes. There is no editor, no brush and no generator of noise or erosion, no land made of volumes, and nothing for physics until v0.4.0.

## UI

ui lays out and runs a game's interface on scene's tree. An element is an entity: a `cog_ui_element` beside a `cog_node`, made, changed and destroyed through the game's ordinary command buffers. ui has no elements, strings or creation calls of its own. Each update it lays the tree out and derives what scene draws, writing only what changed, so a still screen costs a few calls into cog whatever the number of its elements, and writes, stamps and uploads nothing. Scene draws it all: images, texts, order, clips, cameras and hiding. ui adds layout and interaction, and calls scene, gfx and platform directly.

Where a rule below is "Go's", it is the Go engine's UI as its design has it, `plugins/ui/docs/design.md` at `6986f91c`, under the section named, with entities in place of its IDs; what is written here wins where the two differ.

The object and the update:

- ui's components, `cog_ui_element` and `cog_ui_box`, are public structs in `cog.h` with no fixed ids: ui registers and describes them, and its other components, as its plugin is registered (see Described components, in ECS), and `ui_api->element_component()` and `ui_api->box_component()` give their ids. What the game writes is in the main table, `cog_ui_element`, `cog_ui_field` and `cog_ui_name` with their flags, states, layouts and alignments by name, and what ui derives or keeps, such as `cog_ui_box`, `cog_ui_state` and `cog_ui_selection`, is among the fields tools may only read. A field's `allow` and its payload, being the game's own function and pointer, are declared nowhere.
- `ui_api->create(scene)` makes one ui object over a scene, one per scene; whoever made it destroys it with `ui_api->destroy` before its scene. Scene knows nothing of it. Destroying it leaves the entities as they are. `ui_api->get_uis` lists those there are, in the order made, and `ui_api->get_scene` gives each one's scene, for what is told of no ui, as an agent's tool.
- An update with UI runs, in order:
  1. `ui_api->input(ui)`, which takes the update's input against the last layout and answers the interactions;
  2. the game, which reacts, writes its elements and drains its buffers;
  3. `ui_api->update(ui)`, which lays the tree out and derives;
  4. `scene_api->update`.

  So a click is handled and shown in one update. Neither call drains the game's buffers. `ui_api->update` may run twice in an update, as a game that needs a size before it places something does.
- ui writes through a command buffer of its own, drained by itself, and stamps only what changed.
- ui reads the loop's time, `platform_api->loop_time`, at each `ui_api->input`, never the scene's, which a time scale can stop: it stands still while the loop is paused and while the app is suspended, so a glide goes on from where it was. Under `cog_test_run` it is the steps' time, so a test's double clicks, long presses and dwells repeat exactly. Every event of an update happens at that one time. The game passes no time.
- Its settings, set on the object, are Go's, each 0 for its default; one below 0 or not finite is refused, logged, and changes nothing:

  | Setting | Default |
  | --- | --- |
  | drag threshold | 4 points times the window's scale |
  | double-click time | 500 ms |
  | long-press time, dwell time | off |
  | scroll step | 60 units a wheel notch |
  | scroll glide | 100 ms, slowing by the square of the time left |
  | scroll coast | 500 ms, slowing evenly from the release's speed |
  | `instant` | off: notches glide and drag-scrolls coast |
  | `always_show_focus` | off: the focused look hides while the pointer is in use |
  | focus repeat delay and interval | 400 ms, then every 100 ms |
  | stick threshold | 0.5, for a direction and for scrolling |
  | stick scroll speed | 800 units a second |
  | caret blink | 530 ms, solid while typing; `steady_caret` turns blinking off |
  | text drag scroll | 200 ms |

The element:

- `cog_ui_element` holds an element's layout and what it shows, a `cog_gfx_sprite` or a `cog_gfx_text`, with its colour. With both set the sprite draws, and that is logged. A label is an element showing a text, so a button is an element with a child label.
- A label's text is a `cog_gfx_text` the game makes, updates and destroys. The element holds no string and no pointer, and the game owns its texts: destroying a tree, the game destroys the texts it names. Several labels may show one text, as the copies of a prefab do; one ui wraps is wrapped to one width, so labels of different widths have a text each. A text a prefab's file made is the file's, and goes with it (see Prefabs, in ECS).
- Its fields: what it shows (`sprite`, `text`, `color`), `flags`, `states`, the layout and alignments, the sizes and their shares, limits, padding, edges, gaps, stretch, `aspect`, `pivot`, `offset`, `material`, `text_material`, `tint`, `fit` and `cursor`. `cog.h` gives its layout and locks its size.
- Its flags, in `flags`, each a role ui gives it:

  | Flag | What it does |
  | --- | --- |
  | `COG_UI_AUTO_WIDTH`, `_HEIGHT`, `COG_UI_AUTO_SIZE` for both | As large as its content |
  | `COG_UI_LEFT`, `_RIGHT`, `_TOP`, `_BOTTOM` | That edge is set, at `edges` and `edges_share` |
  | `COG_UI_FILL_X`, `_FILL_Y`, `COG_UI_FILL` for both | Both opposite edges set, giving the parent nothing |
  | `COG_UI_WRAP` | A horizontal breaks into lines, a vertical of a set height into columns, a text wraps |
  | `COG_UI_FLOATING` | Out of its parent's line, as Go's `IgnoreLayout` |
  | `COG_UI_STAY_ON_SCREEN` | Floating, and slid back into its root's area once placed |
  | `COG_UI_COVER_SCREEN` | A root that ignores the safe area |
  | `COG_UI_KEEP_WIDTH`, `_KEEP_HEIGHT` | Never shrunk |
  | `COG_UI_IGNORE_SPRITE`, `_IGNORE_CHILDREN` | That gives the element no size; an ignored sprite gives no ratio either |
  | `COG_UI_TARGET` | Gets interactions |
  | `COG_UI_PASS_POINTER` | Lets the pointer through, though it draws |
  | `COG_UI_DRAGGABLE` | Is dragged; implies `COG_UI_TARGET` |
  | `COG_UI_OWN_CURSOR` | Gives the cursor its `cursor` shape, inherited down |
  | `COG_UI_SCROLL_X`, `_SCROLL_Y` | A scroll area along that axis |
  | `COG_UI_DRAG_SCROLL` | Its content is dragged to scroll |
  | `COG_UI_TRACK_X`, `_TRACK_Y`, `COG_UI_THUMB` | A scrollbar's track, and its thumb |
  | `COG_UI_FOCUSABLE` | Takes focus; implies `COG_UI_TARGET` |
  | `COG_UI_FOCUS_FIRST` | Takes focus first inside a focus keeper |
  | `COG_UI_KEEP_FOCUS_INSIDE` | A focus keeper, such as a dialog |
  | `COG_UI_ADJUSTABLE_X`, `_ADJUSTABLE_Y` | Takes directions along that axis while focused |
  | `COG_UI_CARET`, `COG_UI_SELECTION`, `COG_UI_COMPOSITION` | A text field's caret, selection and composition underline |

- The game's states are in `states`: disabled and active, and any bits above them for its own looks.
- **An element may have a name,** `cog_ui_name { const char *name; }`, a component of its own whose id `ui_api->name_component()` gives: a shared string (see Described components, in ECS), a literal or what `core_api->string_keep` gives, so it costs a pointer on the elements given one and nothing on the rest. It is for an agent to find the element by, whatever the language, no player sees it, and ui does nothing with it. Several elements may share one. A game may add names only in its builds with MCP.
- There are no IDs: the entity is the element's identity. Focus, interactions, neighbours and scrolling all name entities, and an element's state between updates is components on its entity.

What `ui_api->update` derives, through its own buffer:

- `cog_transform`'s **position alone,** adding a transform of no rotation and a scale of 1 to an element that has none. Scale and rotation are the game's: layout ignores them, and the children follow them. `offset` slides the element after layout, unrounded, with everything inside it: its box, its transform and its clip follow, it is cut where it slides out of the boxes around it, and the pointer hits it where it is. A free root's own offset does nothing, since the game places it.
- `cog_sprite` or `cog_text`, from what the element shows, its colour, white for 0, times its own `tint` and that of every element it is in, 0 counting as white, and its looks. A sprite draws in the content box, as Go's does; a text where layout puts its block. ui places the entity where the sprite's or text's pivot lies, and its children around that point.
- `cog_ui_box`, its rectangle in its root's space, +Y down from the root's top left, with its content box: the game reads it through a query and never writes it. It is stamped only where it changed.
- `cog_ui_state { uint32_t states; }`: hovered, pressed, focused and editing, stamped only where they change, and kept out of the element so a hover marks no element changed. Hovered is the target under the pointer in the layout just made, so an element laid out under a still pointer looks hovered at once, though its `COG_UI_IN` comes at the next `ui_api->input`; pressed is what holds a press. A disabled element is neither.
- `cog_clip`, where something sticks out of a box around it (Drawing, below).
- `cog_material`, and a copy of its instance component, below an element with a `material` or `text_material`.
- `cog_ui_scroll` on a scroll area and `cog_ui_selection` on a text field, which ui adds and the game may write.
- Removing `cog_ui_element` takes away the sprite or text, the box, the state and the clip ui derived, and leaves the transform. A sprite, text or mesh of the game's own, on an element that shows nothing, is left alone.
- An element changed to show nothing loses the sprite or text and the clip ui derived for it, as in Go, where clearing a sprite hides it. ui marks an entity it derived them on with a component of its own, kept out of `cog.h`, so an entity without the mark keeps the game's own. By that mark ui also tells ecs what it derived, which a world's save leaves out (see Described components, in ECS).

Roots and cameras:

- An element whose parent is an orthographic camera is a root laid out in that camera's viewport, inside the safe area unless it has `COG_UI_COVER_SCREEN`. Several under one camera each get the whole viewport and draw in tree order. Split screen is two cameras.
- Any other element with no element for a parent is a **free root**, one below a perspective camera included. The game places it by its own `cog_transform`, whose position ui leaves alone, and gives it an exact or `AUTO` size; edges and shares do nothing on it, and its own box is the area `COG_UI_STAY_ON_SCREEN` keeps to. Its transform's scale turns layout's units into world units, so a panel or a health bar draws at its size in the world.
- A free root's `pivot` is the point of its box that lies at its transform, in shares of its size from its top left, `{0.5, 0.5}` its centre. One that shows a sprite or a text is placed by that sprite's or text's own pivot instead, as the same sprite would be anywhere, and its `pivot` counts only when it shows nothing.
- An element hidden through `cog_visibility`, its own or a node's above it, takes no room, so opening a dialog is one write. It is left out of the layout with all inside it until it shows again: it takes no pointer and no focus, focus on it passes on as from one out of sight, and a focus keeper inside it goes. `cog_visibility`'s layers are not inherited, so a HUD is best a world and a scene of its own.
- A node that is no element, under an element, is not laid out and follows its parent. An element below such a node is a free root.

Units:

- One unit is the world unit of the camera the root is under; ui has no unit of its own. `cog_camera`'s `height` decides it: 0 is pixels, the window's height over `platform_api->get_window_scale()` is points, and 720 is a screen that grows with the window. Texts' em sizes, gaps and 9-slice corners follow it.
- Under an orthographic camera boxes lie on whole pixels, counted from the viewport's top left and rounded by Go's rules (*Sizing*). A free root's lie anywhere. No switch turns rounding off.
- Layout is +Y down from its root's top left, turned over once as transforms are written.

Layout:

- Go's rules, under *Sizing*, *The passes* and *Containers and placement*, but for what follows.
- **Zero is zero.** With no `AUTO` flag a size of 0 is 0, so a zeroed element is 0×0 and is never under the pointer. An alignment of 0 is start for children, and the parent's for the element itself.
- **What counts towards the parent, and what is taken from it, are kept apart.** The exact value counts towards the parent, or the content's size with `AUTO`. The share is taken of the parent once it is sized, and the parent is not sized again, so no cycle can arise. Where the parent's size is known before layout, shares count while sizing it too.
- **An exact value is added to its share,** not replaced by it: `.width_share = 1, .width = -40` counts 0 towards the parent and ends as the parent less 40. With `AUTO` and a share, the content counts and the share is the final size. Edges add up alike.
- Minimums and maximums are limits: the exact one and the share both apply, the tighter winning. A minimum of 1 lets an element shrink below its content.
- Set edges count with the element's size. A fill's edge values inset it and count nothing. **Two opposite edges always give the final size,** and `width` then only counts towards the parent.
- A floating element counts nothing, and its shares are of its parent's whole box.
- **Stretching** has weights, and grows an element from its set size across a line as well as along it, so a spacer is `.stretch_x = 1` alone. A parent's stretch alignment reaches only children `AUTO` along the axis it stretches, with no share there, so across a vertical it widens a child with `COG_UI_AUTO_WIDTH` but not one with `COG_UI_AUTO_HEIGHT` alone.
- **Shrinking** is on and takes from the largest first, with no weights, so shares above the whole are cut to fit, but for `KEEP` ones.
- **Layouts:** overlay, horizontal, vertical and grid: wrapping horizontals, wrapping verticals of a set height, grids that choose their shape where neither `columns` nor `rows` is set, columns as wide as their content, and children past a grid with both set left out, with all inside them: not laid out, their boxes empty. All seven alignments, baseline among them.
- **Pivot:** one, in shares of the element's own size, counted in from the side its edge places. It does nothing between two opposite edges or with no edge set.
- **Ratio:** a sprite with no 9-slice keeps its ratio where one side is `AUTO` and the other is not, so an icon is `.width = 32, .flags = COG_UI_AUTO_HEIGHT`. `aspect` gives another.
- **Mistakes stop nothing.** A negative size, limit, padding or weight counts as 0, a size only once its share is added; negative gaps and edges are allowed. NaN, infinity, or an unknown layout or alignment counts as 0, the first logged with its entity.
- Left out of Go's: shares of padding and gaps, pivots in exact units, shrink weights, `WithFloating`, the switch for whole pixels, and `Measure`.
- **How it runs.** The tree is gathered into one flat depth-first array, each element with its child count and its subtree's length, and laid out in Go's order with scratch arrays beside, and no recursion: one loop down it finds what is known before layout, then two more along X, and two along Y, so that a height follows the final width, each pair counting what the children give their parents from the last item up, then giving the final lengths and places from the first down. Counting along X counts the heights with nothing wrapped too where they are read: those a wrapping vertical breaks its columns by and a grid chooses its shape by, with all inside them, and a scroll area's along X that sizes the sprite whose ratio it keeps. Each element's values along each axis, its layout and each text's measures are read once a layout. The array is kept for `ui_api->input`'s hit tests and focus. Only changed positions and boxes are written back.
- **What it reads:** a sprite's design size and 9-slice from `gfx_api->sprite_get_info`, the size 0 until its image has decoded; a text's from `gfx_api->text_get_info`.

Text in layout:

- A text's sizes are its own, as a sprite's are: layout reads `gfx_api->text_get_info` (see Graphics), which answers at once from the string and style last asked for, in layout's units. A still screen measures nothing.
- A label is as large as its text only with `AUTO`. Layout reads the text's unwrapped size and widest word first, then its height at the final width, and its baseline where a row aligns on it.
- **Wrapping.** An element with `COG_UI_WRAP` that shows a text wraps it at its content box's width. ui writes only the style's `max_width`, through `gfx_api->text_update(text, NULL, &style)`, and only when it changes; a still screen writes nothing. A text on an element without the flag is only read, so a width the game set holds.
- The game changes a string with a `NULL` style. A whole style from the game loses ui's width only until ui writes it again in the same update.
- Two elements wrapping one text at two widths overwrite each other each update. ui logs it once: two widths need two texts.
- **Wrapping to a ratio.** On a wrapping text with `COG_UI_AUTO_WIDTH`, `aspect` makes layout pick the narrowest width whose block is at least that ratio, between the widest word and the unwrapped line, within the element's maximum and its room, by trying widths through the text. ui keeps the width it chose with the text's `revision` after its own last write and its room, on the element's place in the flat array, and searches again only when either changes, or when the tree before the element changes its place. The chosen width counts towards the parent as content.
- **A text in a larger box** sits by the element's `align_x` and `align_y`, as a child would. A wrapped block is as wide as the box, and the style's `align` arranges its lines. ui places the entity wherever the text's pivot needs it.
- A text whose font is still loading measures 0, so its box jumps once the font arrives, as a text with icons moves a little once a picture that is not square does, and one with a run once the run's font does, and after a new width the drawn layout trails its box by a frame or more while glyphs rasterize. Games load fonts before showing a screen.

Drawing:

- ui uses scene's general features (see Scene): clips, draw order, and materials free of atlases.
- **Clips.** Every element clips what is inside it. ui writes `cog_clip` only on entities that stick out of a box around them: the intersection of those boxes, in the entity's own space. It removes the clip once nothing sticks out, but inside a scroll area that can move, where it leaves one that cuts nothing, so a row scrolling across the area's edge keeps its archetype and its chunk. `COG_UI_FLOATING` escapes every clip up to its root; `COG_UI_STAY_ON_SCREEN` alone is still cut. An element wholly clipped away is culled by scene.
  - The boxes are the laid-out boxes of the elements around it, in its root's space, each cutting its children to its box and its own clip. The camera's viewport cuts nothing of ui's, since it shows nothing past itself. A box sticking out by a hundredth of a unit or less fits, as sums of shares come out a hair past their whole, as in Go.
  - A clip goes on an element ui shows something on, with the sprite or text it derives, and a cover's is the intersection with its content box. An element lying wholly outside what those around it leave, only touching it aside, gets an empty clip, `{0, 0, 0, 0}`, so it is culled and its clip does not change as it moves.
- **Order.** ui writes no `cog_draw_order`: within a root, depth and the tree decide. A tooltip that must cover later siblings gets a `cog_draw_order` from the game, or is a later root.
- **States.** An element is in its own states, ui's, and its parent's; a floating one takes none of its anchor's.
- **Looks.** An optional `cog_ui_looks` beside the element holds four entries, each a state mask, a sprite and a colour, 0 keeping the element's own. The highest state with an entry wins and replaces what ui derives: its sprite a sprite's or a colour panel's, nothing on a text, and its colour the element's. A look never changes a size: layout reads the element's own sprite.
- **Materials over a subtree.** `material` applies to the sprites inside the element and `text_material` to its texts, inherited down: ui derives `cog_material` on every element inside that shows a sprite, a colour panel or a text, the nearest material set at or above it for what it shows, a floating one's too, and takes it away when none is set again, leaving a game's own on an element under none. It copies the instance component of the element that set the material, the one the material's desc names, onto the elements inside, so values set there reach the whole subtree.
- **Tint** multiplies down into every colour ui derives. Overlapping parts show through each other as they fade.
- **A colour panel** is an element with a `color` and neither a sprite nor a text: ui derives a sprite of the built-in `cog:sprites/white`, sized to the box. It gives no content size and no ratio.
- **Fit**, for a sprite: stretch, the default; contain, sized inside the box with its ratio and centred; or cover, sized past the box with its ratio and cut by a `cog_clip` of the element's own box.
- 9-slices are scene's, their corners in layout's units.

Pointer and touch:

- **Reading what happened.** `ui_api->get_interactions(ui, &count)` gives this update's interactions in the order they happened, valid until the next `ui_api->input`: each a `cog_ui_interaction` with the target `entity`, its `kind`, the `button` (a finger is the left one), the pointer's `position` in the target's root's units, +Y down from its top left, how far a drag `moved` since the last report, and the target a drag is `over`. "Interaction" is ui's word, kept apart from platform's events.
- **What takes the pointer.** `COG_UI_TARGET` marks an element that gets interactions. What is inside it and no target, such as a button's label, gives its press to the target. An element blocks the pointer if it shows something, a sprite, a text or a colour, or is a target; a bare container passes it, so a HUD root needs no flag. `COG_UI_PASS_POINTER` lets even a drawn element through, as a tooltip or a dragged item needs. A disabled target, by `states`, takes the pointer and reports nothing.
- **What is under it** is the topmost by scene's own order, reversed: `cog_draw_order`, then depth, then tree, so the pointer hits what draws on top. An element counts only where it is not clipped away. Hits are tested against the laid-out boxes in their root's space, so a scale or rotation the game adds inside a root is ignored, as layout ignores it.
- **Cameras** are tried topmost down, by `order` descending, then the later entity, as scene draws them, among those drawing into the window whose viewport holds the pointer and whose layers show the root, the root entity's own `cog_visibility` layers, 1 without one. A root under an orthographic camera is reached through that camera alone. A free root, under a perspective camera too, is reached through each camera that shows it, hit by `scene_api->camera_get_ray` against its own plane, the plane z = 0 of its transform, so a panel in the 3D world takes clicks, and the pointer's position on it is where the ray meets that plane, in its units. Its depth is how far along the ray that is, and a root under an orthographic camera lies in that camera's own plane, so the nearer of two panels is on top. A UI drawn into a texture takes no pointer.
- **Kinds,** Go's pointer kinds but `Hover`, which `cog_ui_state` covers:

  | Kind | When |
  | --- | --- |
  | `COG_UI_DOWN`, `COG_UI_UP` | A press and its release |
  | `COG_UI_CLICK` | A release over the same target |
  | `COG_UI_DOUBLE_CLICK` | A second click soon after the first |
  | `COG_UI_LONG_PRESS` | A hold kept still for the long-press time; its release is no click |
  | `COG_UI_IN`, `COG_UI_OUT` | The pointer arriving and leaving |
  | `COG_UI_DRAG_START`, `COG_UI_DRAG`, `COG_UI_DRAG_END` | A drag, only on `COG_UI_DRAGGABLE`, never also a click |
  | `COG_UI_CANCEL` | A hold lost without a release: a cancelled touch, lost window focus, the element disabled or gone, or a drag-scroll taking over |
  | `COG_UI_DWELL` | Once, when the pointer has rested on a target for the dwell time |

- A tooltip is a `COG_UI_DWELL` the game reacts to, with no timer of its own.
- ui reads platform's ordered events (see Input), so two clicks in one update are two and a press is tested where it happened.
- **Touch.** ui follows the mouse alone, which the first finger drives. When a finger lifts the pointer leaves, telling `COG_UI_OUT`, until the mouse moves again, so nothing stays hovered after a tap. Until the mouse's first event ui knows no pointer.
- **Order within an update,** as Go's: each press and release is told as it happened, and the pointer's arriving, leaving and dwelling, and a hold becoming a long press, where the pointer is once the update's events are taken. A press whose release never came, followed by another of its button, cancels the first.
- **The pointer taken.** `ui_api->is_pointer_taken(ui)` is true while the pointer is over something that blocks it, or while ui holds a press. The game then keeps the click and the wheel from its world.
- **Drags,** as Go's, of a `COG_UI_DRAGGABLE` target alone, whether it is settled as it is pressed, by any button, each hold on its own. A hold passes the drag threshold, in window pixels, measured from its press where the pointer is as an update's events are taken, or at its release; from then on it is a drag, and never a click, though it was a long press first. `COG_UI_DRAG_START` comes once, with nothing `moved`, its `position` where the pointer is once past the threshold, as the update ends or at the release, not where it was pressed, then `COG_UI_DRAG` as each update ends, in the order the holds were pressed, after the pointer's arriving and leaving, though nothing moved, `moved` since the last report, the first since the press. Its release tells `COG_UI_DRAG_END`, its start first where no update ended past the threshold, then `COG_UI_UP`. `moved` is in the root's units through the camera as it is now, so a camera that moves moves no pointer. `over` is the target under the pointer, disabled or not, {0} over nothing; a dragged item lets the pointer through to it with `COG_UI_PASS_POINTER`. A drag is lost as any hold is, with one `COG_UI_CANCEL`.
- **The cursor.** An element with `COG_UI_OWN_CURSOR` has its `cursor`, a `cog_cursor`, so the arrow is one too; one without has its parent's, a floating one its anchor's, and a root without has none. ui sets, through `platform_api->set_cursor`, the shape of the first held target, else of the topmost element under the pointer, disabled or not, in the layout just made; where that gives none, or the pointer leaves or a finger lifts, it gives the game's own shape back, read with `platform_api->get_cursor` as ui first set its own, or set by the game since, which ui tells from its own by its differing, as Go does. `ui_api->destroy` gives it back too. A `cursor` that is no `cog_cursor` counts as none, logged. A text field without the flag has the text shape.
- **Where an element is.** `ui_api->get_window_rect(ui, entity)` gives its visible box in window pixels, through its camera, the bounding rectangle of its projected corners for a free root in 3D, and an empty one where it is out of sight. `ui_api->get_target_at(ui, window_point)` gives what the pointer would hit there.
- **Which uis there are.** `ui_api->get_uis(&count)` gives them, in the order made, and `ui_api->get_scene(ui)` each one's scene, so a tool finds every element from ui's api alone.

Scroll areas:

- Go's rules, under *Scrolling*, but for what follows.
- `COG_UI_SCROLL_X` and `COG_UI_SCROLL_Y` make one. It needs no `COG_UI_TARGET`: the wheel finds it by walking up from the topmost element under the pointer, to the innermost area that can still move that way.
- Along a scrolled axis its parent sees its content's size and its minimum is 0. Its content is never shrunk, and stretched only when shorter than the box. Its children's shares are of the visible box.
- **Its position is on the entity:** ui adds `cog_ui_scroll { cog_vec2 position; cog_vec2 range; }`, the position from the content's start and the range ui writes. A position the game writes ends any glide or coast along that axis and holds within the range; one past the end means the end, so a log follows its end by writing `FLT_MAX`. Glides and coasts under way stay in ui.
- **Into view.** `ui_api->scroll_into_view(ui, entity)` glides every area around the element, from the innermost outwards, just far enough, at the next `ui_api->update` by what it places.
- **The wheel** comes through platform's ordered events with its `precise` flag: notches glide, and precise points apply at once.
- **Dragging content,** with `COG_UI_DRAG_SCROLL`: past the threshold it takes the drag over from what was pressed, which gets `COG_UI_CANCEL`; a `COG_UI_DRAGGABLE` element and a text field keep their hold. The innermost area that can still move that way takes it. Content coasts after the release and stops at the ends, and a press stops a coast without clicking.
- **Scrollbars** are the game's own entities: a child of the area with `COG_UI_TRACK_X` or `COG_UI_TRACK_Y` is its bar on that axis, and the track's child with `COG_UI_THUMB` its thumb. ui sizes and places both, and hides them while there is nothing to scroll. Their interactions carry the track's or the thumb's own entity. A bar lies over the area's edge, the thumb drags with no threshold, and a press on the track jumps there and drags.
- **Cost.** An element wholly out of sight gets an empty clip once, which does not change as it moves, and its transform is not rewritten until it shows again; its `cog_ui_box` still is. Only rows crossing the area's edge get a new clip as they move, so a scroll uploads the rows in sight and those at the edges, whether the rows draw or not, and a still screen uploads nothing. Rows that draw nothing share a chunk with the elements around them, the header's and the root's, and a row moving in sight stamps it; scene stamps only the world transforms that change, so neither those elements nor a row out of sight, nor what they hold, uploads anything.
- **Long lists** are laid out whole each update. A game with longer lists than it can afford keeps elements only for the rows around the view.

Focus:

- Go's rules, under *Focus and navigation*, but for what follows.
- **One focus a ui object,** an entity. `ui_api->focus(ui, entity)` moves it there, a zero entity clearing it, and `ui_api->get_focus(ui)` tells what has it. It takes an element with `COG_UI_FOCUSABLE` as the world holds it then, so a game focusing an element it has just made drains that buffer first; it fails for anything else, changing nothing. Nothing has focus until the game focuses an element, a focus keeper appears, or the player clicks a text field; while nothing has focus, ui reads none of its bindings.
- A focused element destroyed, without its flag, or out of sight, shown by no camera drawing into the window, as the pointer finds them, a free root's included, passes focus to the nearest one navigation can move onto, by the straight distance between their rectangles. A disabled one keeps focus and its look but is not pressed, and navigation never moves onto one; only `ui_api->focus` focuses it.
- A click by any button moves focus only if something already has it, and only onto the target itself.
- **Sharing buttons with the game.** `ui_api->is_navigation_taken(ui)` is true when something had focus during this update's `ui_api->input`, or a field is edited, so ui read its bindings. It stays true for the rest of the update even if the game clears focus, so a Resume pressed by Enter does not also act in play. While it is true the game reads none of its own buttons, keys and sticks.
- **Focus keepers.** An element with `COG_UI_KEEP_FOCUS_INSIDE` keeps navigation inside it. It appears when its entity first has the flag in an update, laid out in sight as focus needs, and goes when it is destroyed, loses the flag or is out of sight. Appearing, it takes focus to the first focusable element inside, or the one with `COG_UI_FOCUS_FIRST`, and brings it into view, unless the game focused an element inside it since the last `ui_api->update`, as it does making the keeper, which keeps focus, the keeper giving back what had it before; going, it gives focus back to what had it, or to the nearest where that is gone. Keepers stack, the innermost the last to appear or one inside another; one that goes from under another leaves what it would give back to the one left. `ui_api->focus` of an element outside the innermost keeper, or of none, says what has focus once the keepers it is outside go, as Go's requests outside a keeper. With nothing focusable inside, the keeper itself counts as focused, pressed and adjusted as an element with focus is. While one is up, a click outside takes no focus and starts editing no field, and editing ending gives focus back to nothing outside; it does not block the pointer, which a cover element with `COG_UI_TARGET` does.
- **Dismissing.** Cancel reports `COG_UI_DISMISS` to the innermost keeper, at the pointer, and shows the focused look; with none, ui reports nothing, shows nothing, and cancel is the game's. A disabled keeper keeps focus and is not dismissed. Android's Back is cog's close request, whose callback is the game's: `ui_api->dismiss(ui)` sends `COG_UI_DISMISS` to the innermost keeper, told at the next `ui_api->input`, which the callback comes before, and returns whether there was one, a disabled keeper counting though it is told nothing, so the game's `platform_api->on_window_close` callback calls it and quits, or asks to, when it returns false.
- **Moving.** A direction goes by the laid-out rectangles in window space, through each element's camera as hit tests are, to the nearest that way, preferring those in line, with no wrapping. An optional `cog_ui_neighbours { cog_entity up, down, left, right; }` names neighbours; one that cannot be moved onto counts as none. Next and previous go in tree order, wrapping, through the roots in the order they draw. Each move brings the newly focused element into view with `ui_api->scroll_into_view`.
- **Pressing.** Press acts as a left press and release on the focused element, told as `COG_UI_DOWN`, `COG_UI_UP` and `COG_UI_CLICK` at the element's centre, and clicks only if released while the element still has focus; two close together are a `COG_UI_DOUBLE_CLICK`.
- **Adjusting.** While an element with `COG_UI_ADJUSTABLE_X` or `_ADJUSTABLE_Y` is focused, directions on that axis report `COG_UI_ADJUST`, at the press and each repeat, with the direction as ±1 in `moved`, instead of moving focus and before any neighbour named for them. The flags make no element focusable, and a disabled one takes none.
- **Told** as interactions: `COG_UI_FOCUS_IN` and `COG_UI_FOCUS_OUT` on the element that gains or loses focus, `COG_UI_DISMISS` and `COG_UI_ADJUST`.
- **The focused look.** `cog_ui_state`'s focused is set only while the look shows: while ui's bindings were the last input used, until the pointer moves or a button is pressed, unless `always_show_focus`. While it is hidden, the first direction, next, previous or press only shows it and brings the focused element into view; cancel and scrolling act at once. `ui_api->is_focus_shown(ui)` tells.
- **Scrolling without a pointer.** The right stick scrolls the innermost area around the focus that can scroll along that axis, each axis on its own, past the stick threshold at up to the stick scroll speed, ending a glide or coast along that axis. Page up and down glide by a visible box, along Y, or along X where nothing around the focus scrolls along Y, and repeat while held. A focused scroll area with nothing focusable inside is scrolled by the directions, a step each, until its end.
- **Bindings** are `cog_ui_bindings`, read and written with `ui_api->get_bindings` and `ui_api->set_bindings` at any time: for each action up to four `cog_key`s and a mask of `cog_gamepad_button`s, with no chords and no mouse buttons; the move stick and the scroll stick, each left, right or none; and the gamepad slot, any or one. cog has no keyboard gamepad, so keys are bound directly. Defaults:

  | Action | Gamepad | Keyboard |
  | --- | --- | --- |
  | Directions | d-pad, left stick | arrows |
  | Press | `COG_GAMEPAD_SOUTH` | Enter |
  | Dismiss | `COG_GAMEPAD_EAST` | Escape |
  | Next, previous | none | Tab, Shift+Tab |
  | Page up, page down | none | Page Up, Page Down |
  | Scroll | right stick | none |

- Shift+Tab is the one chord: Shift held turns next into previous. A held gamepad direction repeats on ui's timing, a key on the system's, read through `platform_api->is_key_repeated`. Press and dismiss act once a press, never on a repeat.
- OK and cancel stay positional on every pad: a game that wants Nintendo's layout, its confirm button on the east, rebinds.

Text fields:

- Go's rules, under *Text fields*, but for what follows.
- **A field** is an element that also carries the game's `cog_ui_field`: its flags, `COG_UI_FIELD_MULTILINE` and `COG_UI_FIELD_SUBMIT_ON_ENTER`; its `kind`, a `cog_text_input`, which a field with a mask defaults to password; and its limits. A field is `COG_UI_FOCUSABLE`.
- **The string is the entity's own,** `cog_ui_field.string`, what the player has typed, `NULL` reading as empty (see Described components, in ECS). ui applies an edit to it and reports `COG_UI_EDIT`. Typing costs the game no calls. The game reads `field->string` when it cares, usually on `COG_UI_EDIT` or `COG_UI_SUBMIT`, and may change it at any time by `ecs_api->string_set`; ui keeps the caret's place, clamped to the end. cog frees it with the entity, and an input copied from a prefab begins with the prefab's string and then has its own.
- **The text the element shows gives the font and the style alone,** so any number of fields may share one, and its own string is not shown. From them ui makes each field the laid-out text it draws, at the first `ui_api->update` that lays the field out, so one hidden or gone before then has none. The ui object keeps these texts in a table by entity, no component, so no prefab and no save meets one, and destroys each at the next `ui_api->update` once the entity has gone or lost its `cog_ui_field`, which a removal query tells, or all with the ui, whether its world is still there or not. Each `ui_api->update` compares a field's string and style with its text's, which costs no layout where they are the same, and makes the text anew where the font changed. A label that wraps does not share a field's text: ui writes its width into the style (see Text, above). A field whose element has no text, or one not loaded, shows nothing, keeps its string and cannot be edited.
- **The selection** is `cog_ui_selection { uint32_t anchor, caret; }` in byte offsets, which ui adds and the game writes to set it; equal offsets are a bare caret. It is kept after editing ends, so editing can resume where it was.
- **A character** is gfx's: a code point with the combining marks after it (see Graphics). The caret, Backspace, Delete, the length and the mask go by it.
- **A field's text is plain:** the game leaves its element's text's style's `markup` off (Fonts, in Graphics), which ui does not check. With it a field's keys would step through a marker a character at a time, one half deleted would show as written, and one a player types would be read.
- **Editing is apart from focus.** It starts with a left press, which places the caret, or with press on a focused field, which puts the caret at the end at its release. It ends on cancel, a click anywhere else, focus moving, the field disabled, or its entity gone; the first cancel ends editing and the next reaches a keeper. At most one field is edited at a time. Focus a click gave a field goes back when editing ends. `ui_api->start_editing(ui, entity)` and `ui_api->stop_editing(ui)` move no focus, act at once and are told at the next `ui_api->input`; the first takes a field as the last `ui_api->update` laid it out, so a game starting to edit a field it has just made lays it out first, and does nothing for a disabled one. `ui_api->get_editing(ui)` tells which field is edited.
- ui turns text input on, through `cog.text_input`, of the field's kind, as editing starts, and off as it ends; the game leaves it alone meanwhile. A press in the field already being edited turns it on once more, so an on-screen keyboard the player closed comes back; the caret and the selection follow the press as ever. Each update it gives it the field's line and the caret within it, in window pixels, with `text_input_api->set_text_input_area` (see Input).
- **Told** as interactions: `COG_UI_EDIT_START`, `COG_UI_EDIT` when the text changed, `COG_UI_SUBMIT` and `COG_UI_EDIT_END`.
- **Limits,** in `cog_ui_field`: `max_length` in characters, 0 for none, and `allow(allow_payload, code_point)`, NULL allowing everything. Both apply before ui writes. A line break in a multi-line field counts as a character and is put to `allow`. An insert takes as many whole characters as fit once the selection is gone; where none fit nothing changes, and the selection stays. A string the game sets longer than the limit stays so, and takes nothing new. Control characters and line and paragraph separators are never typed.
- **Passwords** are the text's style's `mask` (see Graphics): gfx draws a mask glyph for each character and never lays out the real ones, so no password reaches the log, while `cog_ui_field.string` is the real one. Two clicks select all of a masked field.
- **Caret, selection and composition** are the game's own child entities, as scrollbars are: `COG_UI_CARET`, `COG_UI_SELECTION` and `COG_UI_COMPOSITION`. ui places, sizes and hides them from gfx's caret calls. What is inside each is laid out within the box ui gives it, unrounded as that box is, and hidden with it, so a game draws an underline as a thin child, as wide as its composition rectangle and at its bottom. Without right-to-left text a selection or a composition is at most three rectangles, the rest of its first line, a block of whole lines and the start of its last, so the game makes up to three, which ui uses in order, the block as wide as the text's; with none, nothing shows. The selection draws over the text, as the tree draws a child after its parent, cut to the field's box, so the game gives it a translucent colour: an opaque one hides the text it selects. ui writes no `cog_draw_order` to lift the text over it, since that order is global and would lift the text over popups too. The caret blinks, and is solid while typing.
- **One line and many.** The text never sets the field's width, but it sets its height. A single line slides sideways just far enough to keep the caret in view, on whole pixels, and only while edited; otherwise it lies as a label does. A multi-line field wraps, as `COG_UI_WRAP` does, and is a vertical scroll area: it grows up to its maximum height, then scrolls through `cog_ui_scroll`. Its text sits at the top, where a single line sits in the middle. Typing or moving the caret brings it into view at once, on whole pixels, moving no area around the field; gfx lays a text out apart, so a caret an edit moves is brought into view once the text's layout is made, an update later. A text that sticks out of the field's box is cut to it.
- **Keys while editing.** Enter on one line submits and ends editing. In a multi-line field it breaks the line; with `SUBMIT_ON_ENTER` it submits and Shift+Enter breaks. A repeat never submits. The gamepad's press ends editing, submitting where Enter would. Cancel ends it without submitting, the text staying as typed. The keys that type or edit are the field's, so the arrows move the caret, not focus; next and previous end editing and move focus; a gamepad's buttons and sticks do what they are bound to. The key that started editing types nothing until it is released.
- **System habits** are Go's table, picked by `platform_api->get_platform_info()`, and on the web by the browser's OS, macOS's on macOS and iOS and Windows' on Windows, Linux's elsewhere, read as the ui object is created: Ctrl on Windows and Linux, Option and Cmd on macOS, Shift extending, select all, moves by word and line, deleting a word, and Up and Down keeping their column. There is no clipboard, so copy, cut and paste do nothing. Nothing held with Ctrl or Cmd types, by the modifiers typed text comes with; Ctrl with Alt does, for AltGr. Select all is the A key's place with Ctrl, or Cmd on macOS, since keys are places and carry no label. Page Up and Page Down do nothing in a field of one line; in a multi-line field they move the caret by as many lines as show whole in its content box, at least one, no further than its first line or its last, keeping the column as Up and Down do. There is no undo.
- **The pointer** places the caret with the left button alone, at the nearest place on the line under it. A drag selects at once, by words after two clicks and by lines after three; Shift+click extends; a drag past the box's edge scrolls as far in the text drag scroll time as the pointer is past it. A field keeps its own drags: no `COG_UI_DRAG_*` unless it is `COG_UI_DRAGGABLE`, and it keeps its hold in a `COG_UI_DRAG_SCROLL` area. Words split at spaces and punctuation, each ideograph a word of its own.
- **The game driving a field,** as an on-screen keyboard of its own does: `ui_api->insert_text(ui, entity, utf8)` and `ui_api->delete_backward(ui, entity)` act as typing does, limits included, at the caret or at the end of a field never edited, in the order called, at the next `ui_api->input` before the player's input; their `COG_UI_EDIT` is in that update's interactions. A disabled field takes none.
- There is no placeholder: a game shows and hides a label of its own.

Composition in a field:

- An IME's composition (see Input) is drawn in place by gfx: ui sets it on the text it made the field with `gfx_api->text_set_composition` at the caret, so the field's string never holds half-typed text and no `COG_UI_EDIT` is told for it. The composition's underline is the `COG_UI_COMPOSITION` children, and the caret child stands at the composition's caret.
- A composition that starts over a selection deletes the selection first, told as `COG_UI_EDIT`.
- Leaving a field commits its composition. The committed text, coming while no field is edited, goes to the field left mid-composition, as typing would, with its `COG_UI_EDIT`, until another field starts editing or the composition changes again; other text typed while no field is edited goes nowhere.
- **The on-screen keyboard.** ui keeps the edited field clear of `text_input_api->get_keyboard_area` (see Window), by Go's rule: the scroll areas around the field scroll it above the keyboard first, and what still reaches into it moves the field's root up, on whole pixels, until editing ends or the keyboard goes. A `COG_UI_COVER_SCREEN` root never moves, nor does a free root, which the game places. A field in a viewport or a 3D panel is mapped through its camera.

Ready-made behaviour:

- cog ships no widgets and no theme. A button is a target with a label; a slider is `COG_UI_ADJUSTABLE_X`, a `COG_UI_DRAGGABLE` thumb and a click on its track; a checkbox is `COG_UI_CLICK` and the `active` state, which gives it its looks. The `ui` example shows each, with the helpers a game copies.

## Tween

tween keeps what a game shows apart from what it is. The game keeps its true state, its **model**, wherever it likes: plain structs, its own components, anything. An update changes the model at once and schedules **overrides** on a **timeline**: timed replacements of one value's shown value, which make what is shown catch up. A click moving a unit from A to B over a second sets its position to B in the model and schedules a **tween** of that position from A to B, starting now, lasting a second. A view draws the shown values: for each value, the overrides active at the timeline's now, blended, or the model's own value when none is.

cog never sees the model. It holds overrides alone, named by string paths, and a view hands each value in as it reads it. tween depends on core alone: it names no world, scene or ui, and none of them knows of it. Where a rule below is "Go's", it is the Go engine's mux as its spec has it, `plugins/mux/docs/specs/mux.md` at `6986f91c`, under the section named; what is written here wins where the two differ. Its decisions are the map [cog: tweens on the game's own model, named by string paths, its values read back through the game's callbacks](https://github.com/dvoyni/cog/issues/1795), in [the module's shape](https://github.com/dvoyni/cog/issues/1796).

Its words:

- A **path** names one value of the model by a string such as `"units[].position"`, with a **hole** for each index or key on the way. The string is free: cog only hashes it.
- An **address** is a path with its holes filled, naming one value: one unit's position.
- An **override** replaces an address's shown value over a span, which may start in the past or the future. A **tween** interpolates between two values over its span, with an **easing**. A **hold** keeps one value over its span: a tween whose two ends are that value.
- A **sequence** places overrides and markers one after another, or alongside each other, working out their starts.
- A **marker** is a number of the game's that comes due at a moment of the timeline, for the game to act on: purge a dead unit when its fade ends, play a sound when a hit lands.
- A timeline is **idle** when nothing is playing or still to come on it.

Timelines:

- `tween_api->timeline_create()` makes a timeline and its creator alone destroys it, with `tween_api->timeline_destroy`; its handle goes stale then, as a resource's does. A game has as many as it likes, such as the game's and the menu's, and steps each from its update as it wants.
- A timeline keeps its own time, in seconds as a `double`, as `scene_api->get_time` does, from 0 when made. Only `tween_api->timeline_step(timeline, seconds)` advances it, by `seconds` times its speed, so a test or a replay that steps it alike sees the same values. It reads no clock: a game on scene time passes the scene's delta, and one on real time the frame's.
- `tween_api->timeline_get_now` gives its time, the moment every read between two steps evaluates at and the "now" an update schedules from.
- `tween_api->timeline_pause` and `tween_api->timeline_resume`: a paused timeline's steps advance nothing, and its markers come due at no step. `tween_api->timeline_set_speed` scales each step, 1 by default; 0 holds time, though unlike a pause its steps still bring due the markers at or before now, and a negative speed does nothing and logs.
- `tween_api->timeline_skip` moves its time to its last end at once, so every override has ended and every marker has come due, those passed included, to be drained as after a step.
- `tween_api->timeline_get_last_end` gives when everything scheduled ends: the latest end of an override, or due time of a marker not yet drained, or now when that is earlier. A sequence started there queues behind everything, as the AI's turn behind the player's.
- `tween_api->timeline_is_idle` is true when no override is active or yet to start and no marker waits to come due or to be drained, so input, the AI's turn or a modal can wait until a move has been shown.

Paths, holes and addresses:

- `tween_api->path(string)` hashes a path's string into a `uint64_t`. It is pure: nothing is registered or kept, and the same string gives the same number in every run, on every platform; a NULL string gives 0, and logs. A C game may call it inline at each call; a binding hashes once and keeps the number, since its string would be copied into C at every call.
- Holes are `uint64_t`s, passed as a pointer and a count, never as variadic arguments, which cgo cannot call: an index, a `cog_entity`, an id the game interns itself. Nothing checks a count against the `[]` in the string, or the string against the model: cog sees neither.
- An address is one 64-bit key, the path's hash with its holes folded in, the key of the timeline's hash map. There is no cap on holes, and two addresses sharing a key is accepted as vanishingly rare.
- An address's value type is fixed by its first override while it has any. An override or a read of another type on it does nothing, a read answering the model's value, and logs. An address whose overrides have all left forgets its type.
- Two paths that overlap in the model, as `"units[]"` and `"units[].position"`, are not detected: they are two addresses to cog.
- An element that stays a slot of its own while overridden keeps its address: a game holds dead units in place while they fade, or names them by id, never by an index that moves.

Values:

- Overrides and reads come per value type: `float`, `cog_vec2`, `cog_vec3`, `cog_vec4`, `cog_color` and `cog_quat`, the `<type>` ending their fields' names as `float`, `vec2`, `vec3`, `vec4`, `color` and `quat`, but the float override's, `f32`, since a field cannot be named `float`. Floats and vectors lerp component by component; a colour lerps in linear space, as gfx makes it linear wherever it reaches a shader, its alpha linear already, and goes back to sRGB to be read; a quaternion slerps the shorter way round, as `cog_quat_slerp` does.
- An integer, a bool or an enum is a float path: integer health shown draining from 3 to 2 is a float path whose model value is `(float)health`, as Go's projections were, and a unit kept visible until its entrance is a hold on a float the view reads as a bool.
- There are no interpolators of the game's and no holds on other types.

Overrides:

- `tween_api-><type>(timeline, path, holes, count, from, to, start, length, easing)` schedules a tween, both ends explicit, `start` absolute on the timeline's time. A hold is the same call with `from` and `to` alike, exact under any easing. These are the only kind of override.
- A start may lie in the past, so the override begins partway through. A length must be positive: zero or less schedules nothing and logs. Nothing links overrides to each other.
- `tween_api->cancel(timeline, path, holes, count)` removes every override on an address, running or yet to start, at once: the next read answers the model's value, which may jump.
- `tween_api->get_end(timeline, path, holes, count)` answers when an address is next free: the end of its last override, or now when none is left or the last has ended. A sequence started there never starts in the past.
- `tween_api->get_state(timeline, path, holes, count)` answers `COG_TWEEN_ACTIVE`, `COG_TWEEN_PENDING` or `COG_TWEEN_NONE`, so a view draws a unit otherwise while something plays or is queued on it. An override past its end is active until it leaves, since a read still shows it.
- An override leaves at the first step taken at or past its end, where its weight is 0: until that step, a read at or past its end shows its end.

Blending, Go's *Blending and leaving*:

- Every active override on an address has the weight `w = 1 − |2p − 1|`, where `p` is its progress through its span: none at its start and end, full at its midpoint.
- The shown value is their normalized weighted average, folded through the type's lerp: starting from the first override's value, each next one adds its weight to the sum `W` and moves the value toward its own by `w / W`. A lone override is shown exactly as it is.
- When every weight is 0, the latest start wins; of overrides starting together, the one scheduled last.

Easings:

- An easing is a number naming a curve from `t` in 0..1 to its eased value. cog builds in the 31 Penner curves, numbered 0 to 30 by `COG_EASE_*` constants: Linear, which is 0, then Quad, Cubic, Quart, Quint, Sine, Expo, Circ, Back, Elastic and Bounce, each In, Out and InOut. Numbers 0 to 255 are cog's.
- `tween_api->register_easing(number, easing)` registers a game's curve, `float (*)(float t)`, at a number from 256, for every timeline, before any tween uses it, so the order of registration does not matter. A number below 256, one registered already, or a NULL curve is refused and logged. It is the one place cog calls the game's code, from whatever thread reads or steps, and only for the game's own curves.
- A tween naming a number with no curve schedules nothing and logs.

Sequences, Go's *Scheduling*:

- `cog_tween_sequence` is a plain struct the game holds on its stack: cog stores nothing of it, and what it places are ordinary overrides and markers, scheduled as it places them. `tween_api->sequence_make(timeline, start)` begins one.
- `tween_api->sequence_<type>(&sequence, path, holes, count, from, to, length, easing)` places a tween, or a hold, after everything placed so far; `tween_api->sequence_with_<type>` places one alongside what was placed last, or at the sequence's start when nothing was.
- `tween_api->sequence_wait(&sequence, seconds)` adds a gap; a negative one does nothing and logs. A `with` after it still starts alongside what was placed last.
- `tween_api->sequence_mark(&sequence, value)` places a marker after everything placed so far and answers its id. A marker has no length, so a `with` after it starts with it.
- What the timeline refuses, as `tween_api-><type>` or `tween_api->mark` would, a length of zero or less among them, a sequence places nothing of and stays as it was, its refusal logged under the sequence's own call.
- What is placed next starts when everything placed so far has ended, the waits after it included. "Walk, then attack while turning, then drain the health, then purge" reads as it plays.

Markers, in place of Go's callbacks and cues:

- `tween_api->mark(timeline, at, value)` schedules a marker carrying the game's `uint64_t` and answers its id, unique on its timeline. `tween_api->unmark(timeline, id)` cancels one not yet due; an id drained, cancelled or unknown does nothing.
- A marker comes due at the first step that reaches its time; one scheduled at or before now comes due at the next step.
- `tween_api->timeline_next_marker(timeline, &value, &due)` drains the markers that have come due, one per call, false when none is left: in time order, those due together in the order scheduled, each exactly once, those a skip passed included, with when each was due. A game reads `due` to drop a sound a skip passed, and still purges the unit.
- The game acts on a marker itself, under its own rules: it changes its model, schedules more, plays the sound. What it schedules from a marker it starts at the marker's due time. cog calls no code of the game's at a marker.
- A marker keeps its timeline from idle, and counts toward its last end, until it is drained.

Reading:

- `tween_api->get_<type>(timeline, path, holes, count, model_value)` answers the shown value: the overrides active at now, blended, or `model_value` as it was given when none is. The view hands in the model's value whether or not an override hides it, a load, so cog never reads the model, and no hole can miss: the game knows a removed unit.
- A read evaluates at the timeline's now, which only a step moves, so every read between two steps shows one instant. There is no sample kept between steps.
- There is no walk over a collection: the game walks its own model, reading each value it draws.

Threads and allocation:

- A timeline's calls are not thread-safe and nothing guards them. Reads, `tween_api->get_*`, `tween_api->get_state`, `tween_api->get_end`, `tween_api->timeline_get_now`, `tween_api->timeline_get_last_end` and `tween_api->timeline_is_idle`, may run on several job items at once while nothing writes the timeline. Every other call runs on one thread at a time, ordered by the game. Timelines are separate, so two threads may each work on their own.
- `tween_api->path` is `COG_THREADSAFE`. `tween_api->register_easing` is called before any tween uses the number, and not while another thread reads or steps.
- Nothing on a frame's path allocates once a timeline's stores have grown: steps, reads and draining markers. Scheduling allocates only while a store grows.
- Saving a timeline is not offered: its overrides are not written out, by path or otherwise.

## Storefront

What a game tells the store it is sold on, and what it asks of it. A game calls the same functions on every store and on none. Decided in the map [cog: storefront, what a game tells the store it is sold on and asks of it, Steam's plugin the first](https://github.com/dvoyni/cog/issues/1895); the Go engine's `plugins/storefront` and `plugins/steamworkshop` at `6986f91c` are its prior art. The words are [CONTEXT.md](../CONTEXT.md)'s: store, storefront, standalone, achievement, stat, upload, store page, overlay.

- **What a store does for a game is four apis,** so that a store's plugin takes the place of each whole: `cog.storefront`, and platform's `cog.locale`, `cog.browser` and `cog.text_input` (see Platform info and device, and Input).
- **`storefront_api->unlock_achievement(name)`** unlocks an achievement, and one already unlocked changes nothing. **`storefront_api->set_stat(name, value)`** sets a stat, an `int32_t`, absolute and never added to. The names are the store's own configuration's.
- **The game's own records are the truth.** Nothing is read back from the store, and sending again what it has does no harm, so a game may send all its records at each start. There are no float stats, no progress towards an achievement and no batches.
- **`storefront_api->get_player_name`** gives the player's name in the store, `""` for none.
- **`storefront_api->has_store_page`** says whether there is a store page to open, so a game hides its button where it is false. **`storefront_api->open_store_page(id)`** opens the page of the game with the store's id, as text, since Steam's are numbers and Google Play's are package names: a playtest opens the full game's page. NULL is this game's own page. The game holds no URL.
- **Nothing for the game to schedule:** the api has no start, frame or stop. A store's plugin drives itself through its lifetime, and times its own uploads: changes go up soon, a failed upload is tried again, and what is left goes up as the plugin shuts down, after the last update, so an unlock in the update that quits is in it.
- **Failures are not returned.** A name the store refuses is logged as an error naming it, and a failed upload as a warning. A NULL or empty achievement's or stat's name does nothing and sets the last error, in every implementation.
- **Threads:** every call works from any thread, and in `main()` after the composition, before `cog_run`. The strings are read once and stay valid and unchanged until the process ends.
- **Games alone depend on it:** no builtin calls it.

### Standalone

A game on no store runs on `src/storefront/standalone/`, `cog_storefront_standalone_register()`, which `cog_plugin_register_builtins` calls: it is this module's builtin. It accepts every unlock and stat and sends them nowhere, gives `""` for the player's name and false for the store page, and opens nothing. It reaches no device, so there is no headless one beside it.

### Steam

`cog_storefront_steam_register(uint32_t app_id)`, in `src/storefront/steam/`, puts the game on Steam. It implements `cog.storefront`, and wraps `cog.locale`, `cog.browser` and `cog.text_input`.

- **Its place in the composition** is after the builtins, since it calls core and platform as it registers, after a plugin wrapping either, and after `cog_plugin_register_files` for the folder that holds Steam's library, since Steam opens inside the call.
- **On every target the function exists.** On the web, iOS and Android it registers nothing, and standalone stays. On Windows arm64, for which Valve has no library, the game runs without Steam.
- **Steam's library is loaded at run time,** never linked, with `platform_api->library_load`: `steam_api64.dll`, `libsteam_api.so` or `libsteam_api.dylib`. A link would make every game on the dynamic cog need it to start. Neither cog's repository nor its zips carry it, nor Valve's headers or text from them, which Valve's licence does not allow: the plugin declares the few flat functions it calls itself, in cog's own words. The docs name one SDK, 1.65, since each release's library exports only its own version of an interface, and a library lacking a function the plugin needs counts as Steam missing.
- **Opening,** inside the call, so before any window and before the GPU device, whose making the overlay must see:
  1. The library is loaded and its functions got.
  2. `SteamAPI_IsSteamRunning` is asked; where it is false, Steam is missing.
  3. `SteamAPI_RestartAppIfNecessary` is asked. Where it is true, the game was started outside Steam and Steam starts it again: the plugin logs one line and calls `exit(0)`. It is asked only while Steam runs, since it answers true with no Steam at all, and the game would never start. So a game started directly with Steam closed plays without Steam that time.
  4. `SteamAPI_InitFlat` opens Steam. A refusal is Steam missing, with Steam's own reason.
- **While developing,** `steam_appid.txt`, holding the app id, in the current folder turns the restart off. It is never shipped.
- **Steam missing,** its library, a function, Steam itself or its consent: one warning with the reason, and no retry in the run. The language, links and text input stay platform's. Unlocks and stats are accepted and go nowhere, the player's name is `""`, and `storefront_api->has_store_page` stays true, the page opening in the browser.
- **An app id of 0** is logged as an error, and the plugin registers nothing, so the game runs on standalone.
- **The language** is the one the player picked for the game in Steam, its code turned to a tag by a table: Go's, `brazilian` to `pt-BR`, `latam` to `es-419`, `schinese` to `zh-Hans`, `tchinese` to `zh-Hant` and the rest, with `malay`, `ms`, which Go's lacked. A code the table lacks gives the system's language, from the implementation it wraps.
- **Uploads:** what Steam already has, by `GetAchievement` and `GetStatInt32`, is ignored. A new unlock uploads at the next frame, since only the upload shows its popup. Stats alone upload at once the first time, then at most once a minute, since Valve asks for minutes between uploads. A failed upload is warned of and tried again after a minute. What is left goes up in `shutdown`. So the popup of an achievement that Steam itself unlocks from a stat may come up to a minute late.
- **Calls:** one mutex round every Steam call, since Valve does not say that they may overlap, and `SteamAPI_RunCallbacks` once a frame, in the lifetime's `frame`. No callback is read, so an upload that Steam accepts and that fails later is not reported. `SteamAPI_Shutdown` is not called, as the Go engine never did.
- **Links:** the overlay's browser takes `http` and `https` while Steam's `IsOverlayEnabled` is true. Every other scheme, a link with `COG_BROWSER_EXTERNAL`, and every link while the overlay is off go to the implementation it wraps, platform's. The overlay is off for the first seconds of a run, so a link opened then goes to the browser.
- **The store page:** in the overlay while it is on; else `steam://store/<id>`, in the Steam client, where the player is signed in; and with Steam missing, `https://store.steampowered.com/app/<id>/` in the browser. The last two go through platform's `open_url`. An id that is no number is logged as an error and opens nothing.
- **Steam's keyboard:** the plugin passes every text input call on, and beside that shows Steam's keyboard. Each `text_input_api->set_text_input` that turns text input on, one with the kind it already has among them, asks for it at the plugin's next `frame`, with the field's area, and again at the one after where that frame came before the area was given; turning it off dismisses it. Steam shows it on a Steam Deck and in Big Picture alone and answers false elsewhere, so the plugin never asks where it runs. It types ordinary key presses, so its text arrives as any typed text, through platform.
  - **Its mode** follows the field's kind: email for `COG_TEXT_INPUT_EMAIL`, numbers for `COG_TEXT_INPUT_NUMBER`, and several lines for `COG_TEXT_INPUT_TEXT`, `_URL`, `_PASSWORD` and `_DECIMAL`. Several lines, since Enter then leaves the keyboard open: in a field of one line ui ends editing at Enter, which dismisses it, and in one of many the player types on. Decimal among them, since Valve does not say whether the number keypad has a decimal point.
  - **Its area** is not told by Steam, which places it clear of the field, so `text_input_api->get_keyboard_area` stays platform's.
  - **The player closing it** does not end editing. A press in the field brings it back (see Text fields, in UI).
- **What cog leaves out:** resetting a tester's stats, for which the Steam client's console has `reset_all_stats <appid>` and `achievement_clear <appid> <name>`; telling the game that the overlay opened; and anything special for Wayland: until the overlay has been seen over a native Wayland window, a player can force X11 with a launch option. Cloud saves need no code: Steam Auto-Cloud syncs the save folder.

### Adding Steam's library to a game

Since cog may not carry the library, the plugin's documentation, in api.md, and the `storefront` example's README tell a game's author step by step where to get it and where to put it:

1. **Download** the Steamworks SDK 1.65 from [Valve's partner site](https://partner.steamgames.com), signed in with a Steamworks account, which accepts Valve's licence.
2. **Copy** the library of each system the game ships for from the SDK's `redistributable_bin/` into the game's own folder of files, `files/` here:

   | The game's target | The SDK's file | Goes into |
   |---|---|---|
   | Windows x86_64 | `win64/steam_api64.dll` | `files/windows-x86_64/lib/` |
   | Linux x86_64 | `linux64/libsteam_api.so` | `files/linux-x86_64/lib/` |
   | Linux arm64 | `linuxarm64/libsteam_api.so` | `files/linux-aarch64/lib/` |
   | macOS | `osx/libsteam_api.dylib` | `files/macos-aarch64/lib/` |

   Windows arm64 has none, and the game runs there without Steam.
3. **Keep the files out of a public repository,** as Valve's licence asks: git ignores the folders they are in, and each developer copies them.
4. **Register** the folder, then the plugin, in this order, after the builtins: `cog_plugin_register_files("files")`, then `cog_storefront_steam_register(<app id>)`.
5. **Run** from the project's root, with Steam running and a `steam_appid.txt` holding the app id there.
6. **See that it worked:** the log has no warning of Steam's, Steam's overlay shows its notice as the game starts, where the system lets it into a game started by hand, and `storefront_api->get_player_name` gives the player's name.
7. **Bundle** with the same path: `cogtool bundle <platform> --plugin-files files ...`, which puts the library where the game finds it, signs it on macOS, and stops where the game uses the plugin and the library is missing.

## Network

What a game says to servers: HTTPS requests, and WebSockets held open, on desktop, on phones and in the browser, none of it blocking an update. Decided in the map [cog: network, HTTPS requests and a WebSocket from a game, native and on the web](https://github.com/dvoyni/cog/issues/1902). There is no prior art in the Go engine, whose games used Go's own libraries. The words are [CONTEXT.md](../CONTEXT.md)'s: network, request, answer, linger, WebSocket, drop.

- **One api, `cog.network`,** got as `network_api`, holds both, since they share their session, errors and threads and no game would replace one alone. Its builtin is `src/network/builtin/`, `cog_network_builtin_register()`, which `cog_plugin_register_builtins` calls after gfx's and before audio's, so that at the end, where lifetimes shut down in reverse, the sound has stopped before network waits.
- **It offers only what every system can do,** the browser included. The one exception is why something failed: natively the log says, and on the web it says only that it failed, since a browser does not tell a page more.
- **Threads:** every call works from any thread, and in `main()` after the composition, before `cog_run`. There is no event and no callback: the game polls a handle, as it does a file's, so a background job's item waits on one by returning false (see Jobs). A system's client runs on threads beside the game's, in single-thread mode too, where core's mutex does nothing, so `base/` guards what the two share by a lock of its own.
- **Games alone depend on it:** no builtin calls it.

### Each system's client

network is built on the client each system has, so certificates, TLS and its fixes are the system's. No TLS library, certificate list or decompressor is in cog.

| System | A request | A WebSocket | What a game must do |
|---|---|---|---|
| Windows | WinHTTP | WinHTTP | nothing |
| macOS, iOS | `NSURLSession` | `NSURLSessionWebSocketTask` | allow `http://` and `ws://` in its `Info.plist` where it uses them |
| Android | `HttpsURLConnection`, through JNI | cog's framing over an `SSLSocket`, through JNI, or over a plain socket for `ws://` | ask for `INTERNET`, and allow `http://` in its manifest where it uses it |
| Linux | libcurl, loaded at run time | cog's framing over a libcurl connection, `CURLOPT_CONNECT_ONLY` | nothing |
| Web | `fetch` | `WebSocket` | its server allows the page's origin |

- **The framing is cog's own on Linux and Android,** written once, in C, in `base/`, over a stream each of the two gives. Android has no public WebSocket, and many Linux systems' libcurl lacks one: Ubuntu 24.04's, Debian 12's and the older Steam runtimes'.
- **On Linux** `libcurl.so.4` is tried, then `libcurl-gnutls.so.4`, by `dlopen`, as X11 is, so a game links neither. Without either there is no fallback: each request and each WebSocket fails, and one line says why, logged once. One was on every system checked, 7.64.0 the oldest ([the research](https://github.com/dvoyni/cog/issues/1919)). Requests go out on one thread of cog's own, which the first starts and which ends as the process exits. Each WebSocket is on a thread of its own, from its opening to its end.
- **On Android** both of Java's classes block and call nothing back, so they run on threads of cog's own, driven from C, with no Java class added: no APK's `classes.dex` grows. Requests run on up to 8, which end once none is left, and one more watches their timeouts. Java's client by itself sends a request with a body again where its connection is lost, though the server may have it already, so cog gives it the body's length ahead, which keeps it from that. It names a form's type for a body the game gave none, so cog names `application/octet-stream`. Each WebSocket is on three of its own, from its opening to its end: one minds its time and ends it, by closing the plain socket, since an `SSLSocket`'s own close waits for a server that takes nothing more, one connects and then reads, and one writes. It connects to the server straight, not through an HTTP proxy the phone is set to, and an `SSLSocket` is told to check that the certificate names the host, which by itself it does not. The threads attach to the process's Java VM, which core keeps as platform's activity gives it.
- **On Windows** the system's and the user's proxy settings are followed. Requests and WebSockets go through one WinHTTP session, which the first of either opens. WinHTTP's own limit on a receive, 30 seconds by default, does not hold for a WebSocket once it is open, as found on Windows Server 2025 and on Windows 11, though Microsoft does not say so. cog sets none of WinHTTP's limits on one all the same: however long a server says nothing, it stays open, and what is late ends by cog's own timers. Where a server breaks the protocol, WinHTTP fails the receive with its error 12152, whatever the break, and then sends nothing more, a close included, so the connection is dropped and the server is told no code. Text that is not UTF-8 is such a break to some versions of WinHTTP, such as Windows 11 25H2's on ARM, while others, such as Windows Server 2025's on x86-64, give it to cog, which refuses it and sends the close. WinHTTP tells nothing of a message until it is gone, so a large one goes out in fragments of 64 KB, by which a close knows that something still leaves.
- **On macOS and iOS** requests and WebSockets go through one `NSURLSession`, which the first of either makes and which keeps no cookie, cache or credential, in memory either. From macOS 15.4 and iOS 18.4 it uses the system's newer loader, [`usesClassicLoadingMode`](https://developer.apple.com/documentation/foundation/urlsessionconfiguration/usesclassicloadingmode) off. Before them there is only the older, which takes an answer sent in chunks for a whole one where its connection is cut between two of them, so such a request reads READY, and which names a `POST`'s body `application/x-www-form-urlencoded` where the game gives no `Content-Type`. Where the game sets no `User-Agent` or `Accept-Language`, the session sends its own: the program's name and the system's version, and the user's languages; a WebSocket's handshake always has them.
- **A WebSocket's end on macOS and iOS** differs in three ways, since `NSURLSessionWebSocketTask` does the framing. Closing one drops what it has taken and not sent yet, and nothing tells how much that is, so cog sends a ping after the last message, and closes once the server has answered it, or has gone too long without. The task sends the close and ends at once, waiting for no answer. And the task itself refuses text that is not UTF-8 and a message larger than `max_unread`, which cog sets as its `maximumMessageSize`. It leaves out a byte order mark that begins a text, both ways.
- **Redirects cog follows itself on Windows and Android,** by a browser's rules, which `base/` holds: what WinHTTP makes of a method but `POST`'s is not documented, and Java's client follows none between `http://` and `https://`.

What a game must do outside cog, which api.md says on the calls too:

- **`INTERNET` on Android:** the game's manifest asks for `android.permission.INTERNET`, which `cogtool bundle android --permission android.permission.INTERNET` writes. Without it nothing connects.
- **`http://` and `ws://`,** with no TLS, work where the system allows them:
  - Android refuses `http://` unless the game's manifest allows cleartext, with `android:usesCleartextTraffic` or a network security config. A plain socket, which `ws://` uses, [is not held to that](https://developer.android.com/guide/topics/manifest/application-element#usesCleartextTraffic).
  - Apple's App Transport Security refuses both unless the `Info.plist`'s `NSAppTransportSecurity` allows them, but to localhost and `127.0.0.1`, where a request is let through with no exception, from an app and from a program with no bundle alike. Elsewhere a macOS program with no bundle is held to it too from macOS 15.4, by the newer loader, and lifts it by an `Info.plist` linked into its executable, `-sectcreate __TEXT __info_plist`; before 15.4 it is not, so a game that asks an `http://` server while it is developed there may be refused once bundled. `ws://` is refused as `http://` is by the newer loader, while the older lets cog's through, from an app too, so a game that lacks the exception may work on an older system alone.
  - An `https` page refuses both, as mixed content, but to localhost.
  - `cogtool bundle` writes neither Android's nor Apple's exception, so a game it bundles talks `https://` on both, and `wss://` on Apple's.
- **The page's origin on the web:** a server elsewhere answers a page only where it allows the page's origin. For a request that is CORS, `Access-Control-Allow-Origin` in the answer, and an answer to the browser's preflight, an `OPTIONS` request it sends first, where the request has a JSON body's `Content-Type`, `Authorization`, `Content-Encoding` or a header of the game's own. A WebSocket has no CORS, but its handshake names the page's origin, and a server may refuse one it does not expect, as some libraries do by default.
- **Certificates in Valve's older runtime:** the system's list alone is asked, and that of Steam's `soldier` runtime is old: it lacks newer authorities' roots, so a certificate from one is refused there. A game on Steam chooses `steamrt4`, or its server a certificate from a long-established authority.

### Requests

A request works as a file read does: sent, polled by its handle, read, closed.

- **`network_api->request_send(&desc)`** sends one and gives a `cog_request`. The desc's strings and bytes are copied at the call:
  - `url`, `https://`, or `http://` where the system allows it (above);
  - `method`, a string, NULL for `"GET"`;
  - `headers` and `header_count`, name and value pairs;
  - `body`, whole, in memory. Compressing one is the game's, which then sets `Content-Encoding` itself: cog has no compressor;
  - `timeout`, seconds for the whole request, counted from the call, 0 for 30. It is not a time without progress, since `fetch` does not tell an upload's;
  - `max_answer`, the most bytes an answer's body may have, 0 for 16 MB;
  - `linger`, seconds, 0 for none (see Quitting and suspending).
- **Refused at the call,** which returns 0 and sets the last error, on every system alike: a bad URL, one that holds a user's name or password, or a character a URL holds percent-encoded alone, among them; a body with a `GET` or a `HEAD`; any method but `GET`, `HEAD`, `POST`, `PUT`, `PATCH`, `DELETE` and `OPTIONS`, all that both a browser and Android's client send; a line break in a header, or anything but printable ASCII, which some clients refuse and others send; and each header [a browser forbids a page](https://fetch.spec.whatwg.org/#forbidden-request-header), such as `Host`, `Cookie`, `Referer`, `Content-Length` and `Accept-Encoding`. `Authorization` and `Content-Encoding` are allowed. api.md has the whole list, which `base/` checks.
- **`network_api->request_get_state(request)`** gives PENDING, READY or FAILED. Request 0 and a stale one read FAILED, and a stale one is logged.
- **READY is any answer,** a 404 or a 500 included. **`network_api->request_get_status`** gives its status, and **`network_api->request_get_body`** its body, valid until the request is closed. The answer is whole, and one the server compressed arrives unpacked. Its headers are not readable.
- **FAILED is none, or not a whole one.** The reason, such as no such host, refused, timed out or a bad certificate, is logged at `COG_LOG_WARN`, since being offline is no mistake of the game's, and there are no error codes, as everywhere in cog. An answer past `max_answer` fails too: running out of memory ends a cog game, so an endless answer must not reach it.
- **Redirects are followed,** and no cookies and no cache are kept, on any system. One from `http://` to `https://` is followed everywhere, by cog itself on Android and Windows (see Each system's client). One from `https://` to `http://` is not followed natively, and the request fails, the reason logged; on the web the browser's own rule holds.
- **`network_api->request_close(request)`** lets the answer go, and cancels a request in flight, whether it has a `linger` or not, though the server may have it already. To send and forget, a game keeps the handle until it is no longer PENDING.
- **No limit on requests at once** that a game sees. On Android, where each holds a thread, 8 run and the rest wait, PENDING, their timeouts counting.

### WebSockets

A WebSocket is a handle too, polled and read from any thread. Its messages wait in a queue until the game takes them.

- **`network_api->websocket_open(&desc)`** gives a `cog_websocket`. The desc has `url`, `wss://`, or `ws://` where the system allows it (above); `timeout`, seconds to connect in, 0 for 30; and `max_unread`, 0 for 16 MB. A bad URL, one with a `#` among them, which a WebSocket's may not have, returns 0 and sets the last error, on every system alike; api.md has the whole list. There is no subprotocol and there are no headers on the handshake, which a browser does not give a page: a token goes in the URL or in the first message.
- **`network_api->websocket_get_state(websocket)`** gives CONNECTING, OPEN or CLOSED. A closed one stays closed. WebSocket 0 and a stale one read CLOSED, with the code 1006, and give false to a receive and a send; a stale one is logged.
- **`network_api->websocket_receive(websocket, &message)`** takes the oldest message off the queue, and returns false when there is none. Each is whole, marked text or binary, its bytes valid until the next receive on that WebSocket, or its close. What came before a close is still read after it, so a server's last word is not lost.
- **`max_unread` is the most bytes of messages waiting for the game,** and so the largest one message too. Each that waits already counts with the few bytes cog keeps beside it, 24 at most, so that empty ones without end meet the limit too. Past it the connection closes, the reason logged, on every system alike: a browser cannot be told to slow a server down. The server is told 1009, or 1000 by a page, which may not send that. What waited already is still read.
- **`network_api->websocket_send`** copies a message, text or binary, and queues it, while CONNECTING too, to go out as it opens. **`network_api->websocket_get_unsent`** gives the bytes still queued. Once CLOSED, or with more than 16 MB unsent, a send returns false, which is an answer and no error: nothing is logged, and no last error is set. Each message unsent counts there with the few bytes cog keeps beside it, as in `max_unread`, though `websocket_get_unsent` gives the messages' bytes alone. On the web both take the browser's own count of what it was handed, `bufferedAmount`, which has the bytes alone. With 16 MB unsent or less, a message of any size is taken. Text that is not UTF-8, which some systems refuse and others send, is an error: the send returns false and sets the last error, as for data that is NULL with a size.
- **`network_api->websocket_get_close_code(websocket)`** gives the server's code once it reads CLOSED, 1005 where its close had none, and 1006 where it dropped, never opened, or was closed past `max_unread`, as browsers do; 0 until then. The reason is logged at `COG_LOG_WARN`, without its control characters where it is the server's own.
- **`network_api->websocket_close(websocket)`** lets what was sent go out, then closes with 1000. The handle is done with at once.
- **A server that never answers a close** is not waited for without end: natively, once 5 seconds pass with nothing sent, the client ends the WebSocket, `cog_network_close_limit` in `base.h`. On macOS and iOS, which tell nothing of a message until it is gone, a large one has longer, a second for each 16 KB. The game has let go of the handle by then, so it sees nothing of it. On the web the browser alone waits, for as long as it chooses.
- **Text the server sends that is not UTF-8** closes the connection, as the protocol has it: the server is told 1007, or 1002 by macOS, iOS and Chromium, or nothing by the versions of Windows that drop the connection instead (see Each system's client), and the game reads CLOSED with 1006, the reason logged.

**A dead link is the game's to notice.** A connection can die in silence, as when a phone leaves its network, and then reads OPEN for long after. cog has no ping, since a browser gives a page none; it answers the server's pings and tells the game nothing of them. So the game's server sends a small message every so often, such as every 25 seconds, and the game counts how long it has heard nothing.

**Dialling again is the game's too,** by opening another WebSocket: how often, when to give up and what to say on return are its own rules. The pattern, with times a game picks for itself:

```c
#define QUIET_LIMIT 60.0   // seconds with nothing heard: the server sends something every 25
#define MOST_DIALS  8      // failed in a row before giving up

static cog_websocket server;
static double heard_at;    // when the last message came, or the dial began
static double dial_at;     // when to dial next
static int    dials;       // since the last message

static void dial(void) {
    server = network_api->websocket_open(&(cog_websocket_desc){.url = "wss://game.example/play"});
    heard_at = core_api->get_time();
    dials++;
}

static void update_server(void) {   // each update, once dial() was called
    double now = core_api->get_time();
    if (server.id) {
        // Before the messages, so that a CLOSED one has no more to come.
        bool closed = network_api->websocket_get_state(server) == COG_WEBSOCKET_CLOSED;
        cog_websocket_message message;
        while (network_api->websocket_receive(server, &message)) {
            heard_at = now;
            dials = 0;
            handle_message(&message);   // the game's own
        }
        if (!closed && now - heard_at < QUIET_LIMIT) return;
        network_api->websocket_close(server);
        server = (cog_websocket){0};
        dial_at = now + (1 << dials);   // 1 s after one that worked, then 2, 4, 8...
    } else if (dials < MOST_DIALS && now >= dial_at) {
        dial();
    }
}
```

### Quitting and suspending

Both are in network's lifetime, its `shutdown` and `suspend`, so they come after the last update and after the file writes in flight (see Window events and lifecycle).

- **At a quit** a request in flight is dropped, unless it has a `linger`: then the quit waits for it, up to that many seconds, and drops it once they run out. The player waits for nothing: on desktop the window is hidden before any wait, and the sound has stopped.
- **The game does not learn how it ended** after a quit. One that must know holds its own quit back: `platform_api->on_window_close`'s callback notes the request to close, and the game calls `platform_api->quit` once the request is no longer PENDING.
- **At a suspend** the wait is the same, but for 4 seconds at most, whatever the `linger`, to stay within what the phone gives: on Android the 4 seconds `onStop` has in all, on iOS about 5. A request with no `linger`, or whose `linger` ran out, is left alone: the system finishes it or cuts it, and the game reads READY or FAILED once it resumes. There are no background transfers on iOS.
- **On the web nothing waits.** A request with a `linger` is sent with `keepalive`, so that it outlives the page, which a browser allows only while what is in flight so totals 64 KiB or less; a larger one is sent without it, and goes with the page. A browser may go on with a request sent so though the game closes it or its `timeout` runs out, as Chromium does: the game is done with it, and the server may still have it.
- **A WebSocket at a quit** is closed with 1001, and the quit waits at most 1 second for what was sent to leave the machine, as it does for one the game closed just before. It has no `linger`, and its second runs beside the requests', not after them. On the web, where a page may not send 1001, `platform_api->quit` closes it with 1000, with no wait, one still CONNECTING once it opens, and the browser sends 1001 as the page itself goes. While the page stays, the browser sends all it was handed. As the page goes, a small message sent just before still arrives: Chromium lost none of 100 KB or less, even of those sent inside the page's `pagehide`, but of 8 MB sent there none arrived. One still CONNECTING goes with the page, and what was sent on it with it.
- **A WebSocket at a suspend** is left alone. A phone's system may cut it, and then the game reads CLOSED after the resume, or notices the quiet, and dials again. In a hidden tab it stays open, and its messages wait, under `max_unread`.

### What it costs a game that uses none

- **At run time, nothing,** on every system: no thread, no session, no allocation, and on Linux no libcurl loaded, before the first request or WebSocket, whose setting up is off the update's thread.
- **In its size,** a static or web game that registers its builtins one by one and leaves network out links none of it: on Windows it does not import `winhttp.dll`, and on the web none of network's JavaScript is imported. A game that calls `cog_plugin_register_builtins` links it, and the dynamic library carries it whole.

What network adds to a static game's program, in ReleaseSmall and stripped, measured by linking one game composed of every builtin with it and without it:

| System | In the program | Compressed, by gzip |
|---|---|---|
| Windows, x86_64 | 31 KB | 15 KB |
| Linux, x86_64 | 35 KB | 20 KB |
| Android, arm64 | 44 KB | 21 KB |
| Web, `game.wasm` | 16 KB | 6 KB |
| macOS, arm64 | 50 KB | 32 KB |
| iOS, arm64 | 34 KB | 15 KB |

Those are kilobytes of 1000 bytes. On the web `cog.js` is one file for every game, so it holds network's JavaScript, 3 KB minified and 1.1 in gzip, in a game that leaves network out too.

## Localization

A game shows its text in the player's language: its strings are in tables it loads, each found by a key the game's code uses, with names, numbers and counts put in as that language wants them. Decided in the map [cog: localization, a game's strings in the player's language, and the scripts they are written in](https://github.com/dvoyni/cog/issues/2054). There is no prior art in the Go engine, whose games brought their own tables. The words are [CONTEXT.md](../CONTEXT.md)'s: localization, string key, translation, string table, chosen language, placeholder, plural form.

- **One api, `cog.localization`,** got as `localization_api`. Its builtin is `src/localization/builtin/`, `cog_localization_builtin_register()`, which `cog_plugin_register_builtins` calls last, after storefront's. A game or a mod may wrap or replace it, for example to show stretched test text. It reaches no device, so there is no headless one beside it, and it has no tools for an agent.
- **It depends on core alone,** and no builtin calls it. scene and ui know no string keys: the game asks for a translation and gives them the finished string. `cog.locale` says what language the player has, `cog.localization` what the game shows.
- **Threads:** every call works from any thread, and in `main()` after the composition, before `cog_run`. Only `localization_api->format` is not for the render callback (see Values).

### String tables

- **A string key is a name the game chooses,** `menu.play` or `MenuTestRoom`, never the source language's text. Any text can be one, and cog gives a dot no meaning.
- **`localization_api->table_insert(res, language, entries, count)`** puts keys and texts of one language into the string table in `res`, a `cog_resource`, copying them. It knows no format. The first insert makes the table, and each later one extends it, for the same language or another, so a loader inserts as it parses; into a file's table, no one else inserts. An insert of no entries makes the table too, so an empty file loads. A NULL language, key or text does nothing, inserts none of the entries and sets the last error.
- **`res` is the handle a resource is created into:** the one cog hands a loader for its file, or one from `core_api->new_resource_id` for a table the game makes in code, which the game destroys with `localization_api->table_destroy(res)`. Destroying is for those alone: a file's table goes with `core_api->resources_unload`, and destroying it is an error, as for any managed resource.
- **`localization_api->set_language(language)`** chooses the language, by its tag, at once. It need not have any table yet. **`localization_api->get_language`** gives the tag as the game wrote it, `""` until one is chosen, valid until the next `localization_api->set_language`. Choosing NULL does nothing and sets the last error, and choosing `""` chooses none again.
- **`localization_api->get(key)`** gives the key's translation in the chosen language: a pointer into its table, copied nowhere, never NULL. **It lasts until the game unloads the file it came from,** or destroys the table it made itself: later inserts, another table's end and a change of language leave it valid. A NULL key gives `""` and sets the last error.
- **Which text wins:** in one table, the later insert's; among tables, the later table's. A file's place is its `localization_api->load_translations` call's, whatever order files finish in, and a table made in code has its first insert's. So a mod's or a DLC's file, loaded after the game's, adds to it and replaces what they share. Once the later table goes, the text it hid shows again.
- **Tags are compared without regard to case,** and otherwise whole: `pt-br` finds `pt-BR`, and `pt` does not. A game chooses one of its own tags, which `localization_api->find_closest` gives it (see The closest language).

### Files

- **`localization_api->load_translations(file)`** loads a file's translations, in the background, as any resource loads: it counts in the loading progress, and `core_api->get_resource_state` tells when it is there. They show once the id is READY, never in part, and a reload keeps the table as it is, in its place. Each call counts one, as `core_api->resources_load` does, and a call for a file already loaded loads nothing again and leaves its place as it was.
- **cog does nothing else about loading.** It keeps no list of a game's files, loads none when a language is chosen and drops none when it changes. What was loaded stays until the game calls `core_api->resources_unload`, which takes the file's translations away.
- **A file holds one language or several, and a language may have several files.** A game that splits its files by language loads only those it shows, which matters most on the web.
- **cog's own loader reads `*.strings.json`,** by `cog/json.h` (see JSON): an object with an object of keys and texts for each language, `{"en": {"menu.play": "Play"}, "ru": {"menu.play": "Играть"}}`. The pattern is not `*.json`, which would take a game's other data. JSON's escapes are read, `\u` and its surrogate pairs among them, so the marker `\i{food}` is written `\\i{food}` in the file.
- **A file that is wrong fails its id and leaves nothing behind:** one that is no JSON, or holds anything but texts under its languages, is logged with the line it is wrong at, and one that is missing fails as any resource's does.
- **A game with CSV, PO or a format of its own** registers a loader for it, `core_api->loader_register("*.strings.csv", true, load_strings, NULL)`, which parses the file and calls `localization_api->table_insert`. What a text holds, its placeholders and plural forms, is written the same whatever file it came from.

### A missing translation

- **The key itself shows,** where a translation is missing, where its text is empty, while its file still loads, and before a language is chosen. A game that wants to show no key loads a language's files before it chooses it.
- **Only the chosen language is looked in.** There is no fallback to another language. An empty text in a later table counts as none, so an earlier table's still shows.
- **It is logged as an error, once for each key and language,** however often it is asked for, and not while any file is still loading, since cog cannot know which languages it will hold. With no language chosen the line says so.

### Values

**`localization_api->format(text, values, count)`** puts a game's values into any text, a table's or the game's own, by the chosen language's rules:

```c
const char *values[] = {"3"};
const char *coins = localization_api->format(localization_api->get("coins"), values, 1);
```

- **Values are strings, an array and a count,** which any language can call, with no varargs. The text names each by its number, from 0, and says how it is read, in a subset of ICU's MessageFormat. A placeholder is one of three:

  | In the text | Gives |
  |---|---|
  | `{0}` | the value as given, for names, years and ids |
  | `{0, number}` | the number the language's way (see Numbers) |
  | `{0, plural, =0 {no coins} one {{0} coin} other {{0} coins}}` | the exact count's text where there is one, else its plural form's (see Plural forms) |

- **A translation may reorder values,** repeat them and leave some out. Spaces may stand around a placeholder's parts, or not.
- **Braces that hold no number first stay as written,** so gfx's marker `\i{food}` passes through, and `\i{2x}`, whose name only starts with a digit. **A marker's name may be a value,** `\i{0}` or `\l{0}`: the marker keeps its braces, so `\i{0}` gives `\i{food}`. ICU's `#`, `select`, `selectordinal`, `offset` and quoting with apostrophes are not read: an apostrophe is a letter like any other, as in `l'{0}`.
- **A value is put in untouched** and never read for placeholders, so a player named `{0}` does no harm.
- **A player's own words have each backslash doubled by the game** before `localization_api->format`, for a text whose style sets `markup` (see Markup, in Fonts). `localization_api->format` cannot tell a player's backslash from a marker the game meant, such as an icon in a price.
- **A string from `localization_api->format` lasts until the update or the job item returns.** It is built in the calling thread's arena, with no allocation of its own once the arena has grown. So none is made in the render callback, where nothing releases that arena. A text with no placeholders, a string key that `localization_api->get` gave back among them, comes back as it is.
- **A wrong translation shows as written and never crashes:** a placeholder whose value was not given or is NULL, one whose brace does not close, and one cog cannot read, `{0, date}`, each logged as an error once for each text, while the rest of the text is put together as ever. A NULL text gives `""` and sets the last error.

### Numbers

- **`{0, number}` writes a value as the chosen language does,** `1,234,567.8` or `1.234.567,8`: its decimal mark, the mark between groups, how the groups are cut, `12,34,567` in Hindi, and the fewest digits before grouping starts, `1234` in Spanish. They are Unicode CLDR's, for every language it has. A region's own style is taken where it has one, `de-CH`, else its language's, and a tag CLDR does not know, or none chosen, gets CLDR's root's. Case makes no difference in a tag, `_` counts as `-`, and a part the style does not turn on, such as the script in `de-Latn-CH`, is passed over.
- **The styles are a table,** `src/localization/builtin/number_styles.h`, made from CLDR 49.1 by `tools/cldr/tables.py`, which says how to run it for a new release. Each way of writing a number is there once, with the languages and regions that have it, those that write as their language or the root does left out. cog writes with the marks CLDR gives a language for the digits 0 to 9, also where the language's own digits are others, as in Egypt's Arabic.
- **The digits are the game's,** 0 to 9 in every language, one for one and as many as given: `"1.50"` gives `1,50`, and a number may be longer than any integer type. A number is an optional `-`, digits and, where it has decimals, a `.` and digits. A value that is none, such as `1e6`, is put in as given, logged as an error once for each text.
- **Minus is a plain `-`, and every kind of space is U+00A0,** the no-break space, whatever the language's own, U+202F among them, since fonts often lack the others. gfx draws U+00A0 as a font's own space where the font lacks it (see Fonts), and no line breaks at it.
- **A number by itself** is `localization_api->format("{0, number}", values, 1)`, with no call of its own.

### Plural forms

- **`{0, plural, …}` holds a wording for each of its language's plural forms,** under Unicode's names, `zero`, `one`, `two`, `few`, `many` and `other`, and the value chooses by CLDR's rules for whole numbers, for every language it has. `one` is not always 1: Russian's covers 21. An exact count, `=0`, wins over the form its rule gives, wherever it stands, and is compared as a number: `-0` and `00` are 0, and `-1` is not 1. Of two wordings for one form, the later is taken.
- **Placeholders inside a wording are read,** `{0, number}` among them, and gfx's markers pass through. Another plural is one of them, so a sentence with two counts can word each, up to 8 deep: a deeper one shows as written, so that no text runs out of stack.
- **The rules are a table,** `src/localization/builtin/plural_rules.h`, made by `tools/cldr/tables.py` as the number styles are: each different rule once, a short text that `plural.c` reads, with the languages that have it. What CLDR asks of decimals is left out. A rule asks only for a number's last 6 digits and whether it is small, so a number may be longer than any integer type.
- **A form that is missing gives `other`,** and with no `other` the last one written. CLDR's rules change, about every second year for some language games ship in, so a text translated before its language gained a form still reads.
- **A value that is not a whole number gives `other`,** `1.0` among them, with nothing logged, and a negative one its size's form.
- **The language** is told as for numbers: a region's own rule, `pt-PT`, else its language's. One that CLDR does not know, or none chosen, has `other` alone.
- **A plural that does not close, or holds no form,** shows as written, as any wrong placeholder does. So does one with a name that is neither a form nor an exact count, such as `offset:1` or a form's name translated.
- **Plural forms for decimals, ordinals, and forms chosen by gender or anything else** are not there: a game uses a key for each meanwhile. Nor are percent, currencies and dates.

### The closest language

**`localization_api->find_closest(wanted, languages, count)`** gives the one of the tags the game has that is closest to `wanted`, in whatever form a system or a store writes it: the pointer the game gave, or NULL where none is close, where `wanted` is empty and where there are no languages.

- **The same language is always close,** whatever its script or region: the nearest where the game has several, else the one it has. **Another language never is:** Catalan gets no Spanish and Ukrainian no Russian, and a game that wants that says so itself.
- **The nearest** has the same script, then the same region, then is on the same side of its language's divide, the Americas or not for Spanish and Portuguese, and for English the United States or not, whose side CLDR gives its territories, Canada, the Philippines and the Marshall Islands too, then has the language under the same name, as `nn` and `nb` have not; among those as near, it is the first given. A tag with no region counts as CLDR fills it up, `en` as the United States', `pt` as Brazil's and `es` as Spain's, for the languages games ship in. Case makes no difference.

  | The player's | Gets |
  |---|---|
  | `zh-TW`, `zh-HK`, `zh-Hant-TW` | `zh-Hant`, else `zh-Hans` |
  | `zh-CN`, `zh-SG` | `zh-Hans`, else `zh-Hant` |
  | `pt-PT` | `pt-PT`, else `pt-BR` |
  | `es-MX` | `es-419`, else `es` |
  | `en-AU` | `en-GB`, else `en-US` |
  | `en-CA` | `en-US`, else `en-GB` |
  | `nn-NO` | `nn`, else `nb` |

- **Only Chinese and Serbian are told by script.** With none in the tag, Chinese is `Hant` in Taiwan, Hong Kong and Macau and else `Hans`, and Serbian is `Latn` in Montenegro and else `Cyrl`.
- **Only a tag's first parts are read,** its language, script and region, after `-` or `_`: a variant, an extension and an encoding such as `.UTF-8` change nothing. A NULL `wanted`, `languages` or tag among them gives NULL and sets the last error.
- **A language's other names are the same language,** so none of them breaks the rule above: `iw` is `he`, `in` is `id` and `tl` is `fil`; `no`, `nb` and `nn` are all Norwegian; and `yue`, Cantonese, is written as `zh-Hant` is and taken for it.
- It is the short method of [the research](https://github.com/dvoyni/cog/issues/2055), about 0.8 KB in gzip, not CLDR's whole one, 51. Unlike CLDR's, it gives a player of `zh-TW` a game's `zh-Hans` where that is all there is.

### What is the game's

cog decides none of these and has no call for any:

- **Which files it loads, and when.** `core_api->get_resource_state` tells when one is there.
- **Setting its texts again.** A text already made keeps its string, and the game called `localization_api->set_language` itself, so it knows when.
- **The menu's list of languages,** each by its own name, beside the tags it gives `localization_api->find_closest`, so that the menu loads no file.
- **Saving the player's choice.**
- **Fonts by language.** Chinese, Japanese and Korean share characters and draw them differently, so the game puts the chosen language's font first with `gfx_api->font_set_fallback`. That call lays out no text already made, so **the fallback is changed before the texts are set.** Nor does a font give its glyphs to a text made while it still loads, so the texts wait for the font too, as `gfx_api->font_get_state` tells. For a few words in another language, a font run does it (see Markup, in Fonts).

A game's start, with a file for each language:

```c
static const char *const languages[] = {"en", "ru", "ja"};

static const char *wanted_language;   // chosen once its file is there; NULL when none waits

static void load_language(const char *tag) {
    localization_api->load_translations(find_strings_file(tag));   // the game's own: "strings/ru.strings.json"
    wanted_language = tag;
}

// In main(), after the composition.
static void start_language(void) {
    const char *closest = find_saved_language();   // the game's own: what the player picked, or NULL
    if (!closest) closest = localization_api->find_closest(locale_api->get_language(), languages, 3);
    if (!closest) closest = "en";                  // the game's choice
    load_language(closest);
}

// Each update, and the menu calls load_language as the player picks another.
static void update_language(void) {
    if (!wanted_language) return;
    if (core_api->get_resource_state(find_strings_file(wanted_language)) == COG_RESOURCE_PENDING) return;
    localization_api->set_language(wanted_language);
    gfx_api->font_set_fallback(font, find_fallback(wanted_language));   // the game's own; before the texts
    set_texts();                                                        // the game's own: each got, formatted and set
    wanted_language = NULL;
}
```

One that keeps all its languages in one file loads it once, and only chooses.

### Scripts

- **Supported,** in every text cog draws: Latin, Cyrillic, Greek, Chinese, Japanese and Korean, and Vietnamese in composed form, NFC.
- **Not supported:** Arabic, Hebrew, Thai, Lao, Khmer, Myanmar, and Devanagari and the other Indic scripts. They need text laid out right to left, or shaping, which picks and places a script's letters by their neighbours, and cog has neither: it draws a glyph for each character, left to right. Both are on the Roadmap with no release. A language in one of them still has its tables, plural forms and numbers, since those are CLDR's for all.

### What it costs a game that leaves it out

- **Nothing:** a static or web game that registers its builtins one by one and leaves localization out links none of it, which `zig build check-plugins` checks. A game that calls `cog_plugin_register_builtins` links it, and the dynamic library carries it whole.
- **With it,** 17.8 KB in `game.wasm` and 7.5 KB in gzip on the web, the whole module but for the JSON reader, which gfx brings, measured by building the `minimal` example in ReleaseSmall with every builtin and with every one but localization; the research's estimate was 4.5 KB in gzip. Of that, numbers, with every language's style, are 2.6 KB in `game.wasm` and 1.5 KB in gzip, and plural forms, with every language's rules, 3.3 KB and 1.6 KB, each measured the same way, before and after it was added. At run time it holds what the game loaded, the keys it logged as missing and the texts it logged as wrong.

## MCP

Through MCP an agent, a person's AI assistant or a script, attaches to a running game, looks at it and plays it: it sends input, pauses the game and steps it, sees its frame, finds its ui's elements and hears of its voices, looks into its worlds and changes them, and calls what tools the game adds. It speaks the [Model Context Protocol](https://modelcontextprotocol.io), over HTTP on the same machine. Decided in the map [cog: MCP in C, an agent looking at a running game and driving it](https://github.com/dvoyni/cog/issues/1904); its prior art is the Go engine's `plugins/mcp` at `6986f91c`. The tools over a world were decided after it, in [mcp: an agent's tools over a world, its entities and components read and changed](https://github.com/dvoyni/cog/issues/2151). The words are [CONTEXT.md](../CONTEXT.md)'s: MCP, agent, tool, pause, suspend, step, element name.

- **A plugin the game registers itself,** `cog_mcp_builtin_register(port, name, instructions)`, in `src/mcp/builtin/`, never by `cog_plugin_register_builtins`. It implements one api, `cog.mcp`, got as `mcp_api`, requires core alone, and so runs over any composition, a headless one too, with no headless implementation of its own.
- **It names no other module and has no tool of its own.** Each module offers its own tools, by a function the game calls, and a game's take the same call. So a tool is there only where its module is.
- **A game writes two lines,** after its composition and under a build flag of its own, since an agent has no place in what players get. cog refuses nothing by itself in a release build, since a trailer is recorded from one:

  ```c
  cog_plugin_register_builtins();
  cog_decoder_register_builtins();
  #ifdef GAME_MCP
      cog_mcp_builtin_register(0, "wickwalk", "A puzzle of candles and walls. Enter starts a level.");
      cog_plugin_register_builtin_mcp_tools();
  #endif
  ```

- [`docs/mcp.md`](mcp.md) is the guide for a game's author: these lines, connecting each agent, adding a tool, naming elements and phones.

### The server

- **What the game gives:** a port, 0 for 7654; a name, which tells an agent which game answered; and instructions, a text on what the game is, NULL for none. A few lines of cog's own, on how its tools go together, come before the game's. The version beside the name is cog's, since the protocol asks for one.
- **HTTP alone,** with no stdio, since the game is already running when an agent attaches, and no bridge between them. It is served from the plugin's `frame`, on the main thread, over sockets of its own that never block, since network only calls out. There is no thread, so it is the same in single-thread mode, and a call waits up to a frame. Several connections are served at once, none holding up another or the frame: each by one request a frame at most, a request after a tool's call waiting for its answer, as HTTP orders them, and where all 16 places are taken, a new one takes that of the one quiet longest, but for those that wait for an answer. Slow work of a tool's is a background job.
- **Both eras of the protocol,** since agents ask for both: 2026-07-28, which has no handshake and begins with `server/discover`, and the older ones, which begin with `initialize`. One plain JSON answer a POST, `ping`, `tools/list` and `tools/call` beside those two, 202 to a notification, and 405 to a GET or a DELETE. There is no session and no stream, so a game started again on its port answers an agent's next call. Each request tells its era by the version it carries: the newer one's headers must say what its body says, and the older ones are 2025-11-25, 2025-06-18 and 2025-03-26, without that last one's several messages in one body. A version it lacks is refused with those it has, but for a handshake's, which is answered with the newest of the older ones. JSON nested deeper than 64 is refused as broken JSON is. The HTTP is MCP's own, and the messages are read and written by cog's JSON (see JSON).
- **A port that is taken stops nothing:** one error names it, the server tries it again each second while the game runs on, and says so once it listens. No free port is searched for, since an agent's configuration names one, and no environment variable is read. Two games take two ports; two copies of one game are told apart by an argument of the game's own.
- **Who is refused:** it listens on 127.0.0.1 alone, and answers 403 to a request whose `Host` is not this machine, whatever its port, which stops a web page that points its own name here, and to one that has an `Origin`, which only a web page sends. There is no token, so another program on the same machine may call it. Whether VS Code or Cursor sends an `Origin` is not yet known; where one does, those of this machine are let in. A body over 1 MB is refused, and one sent in chunks, with no `Content-Length`, which none of the agents tried does. A refusal is the connection's last answer.
- **The socket** takes `SO_EXCLUSIVEADDRUSE` on Windows, where `SO_REUSEADDR` would let two programs share a port, and `SO_REUSEADDR` elsewhere, so that a restarted game gets its port back. A suspend closes it, since iOS takes it from a suspended app, and the first frame after listens again; the connections stay.

### Offering a tool

- **`mcp_api->tool_register(&desc)`,** from the game or from any plugin: a name, a description, a table of parameters, one function with its `payload`, the size of its state, a `cancel`, and `is_read_only`.

  ```c
  static bool find_unit(void *payload, void *state, cog_mcp_call call) {
      const unit *found = unit_find((int)mcp_api->call_get_number(call, "id", 0));   // the game's own
      if (!found) return mcp_api->call_fail(call, "no unit has this id");
      mcp_api->call_write_number(call, "health", found->health);
      mcp_api->call_write_string(call, "terrain", found->terrain);
      return true;   // answered; false: call me again next frame
  }

  static const cog_mcp_parameter parameters[] = {
      {.name = "id", .type = COG_MCP_NUMBER, .description = "The unit's id.", .is_required = true},
  };
  mcp_api->tool_register(&(cog_mcp_tool_desc){
      .name = "game_unit", .description = "A unit's health and the terrain it stands on.",
      .parameters = parameters, .parameter_count = 1, .call = find_unit, .is_read_only = true});
  ```

- **When:** after MCP is registered and before `cog_run`, since an agent reads the list once, as it connects; once the loop runs it is refused. With no MCP registered, a tool's registering stops the game with a fatal log naming `cog.mcp`, as any missing api does, through `src/mcp/api.h`; a game's own code, which gets `mcp_api` itself, gets NULL there, as of any api.
- **Its name** is given whole, its plugin's first by convention, `ui_elements`, of the characters the protocol allows. A name registered again replaces the tool before it, in its place in the list.
- **Its parameters** are each a name, a type, a description and whether it is required. The types are a number, a string, a bool, one of a set of names, a list of objects with a table of their own, a list of strings, and a JSON object of any keys. MCP makes the schema an agent reads from the table, and refuses a missing or a wrong argument before the tool runs, in words an agent can act on: a tool error, as the protocol asks, so that the agent reads it and calls again. An argument the table does not name is refused too, since it is most often a name misspelt, and a `null` counts as not given. They are read once, before the tool runs, and the tool reads each by its name.
- **An object of any keys,** `COG_MCP_OBJECT`, is for what no table can name ahead, as components by their names are. The schema says that its keys are free. MCP checks that it is an object and no more, and `mcp_api->call_get_object` hands its text over as the agent wrote it, a `null` inside it and a 64-bit number whole, for `cog_json_open`; what is wrong in it is the tool's to refuse. JSON packed in a string was turned down, since agents get it wrong.
- **A list of strings,** `COG_MCP_STRINGS`, has its size from `mcp_api->call_get_count`, as a list of objects has, and each from `mcp_api->call_get_item_string`. An item that is no string, a `null` among them, is refused.
- **Its answer** is one JSON object, which MCP opens and closes: the tool writes fields, lists and nested objects into it, or hands over a finished piece of JSON, so a game in Zig or Go may use its language's own library. The agent gets it as the protocol's text, which every version has, and not a second time as `structuredContent`. What the tool writes where it does not fit is left out and logged, and what it leaves open is closed, so the answer is JSON whatever a tool does. A picture, a PNG given to `mcp_api->call_write_picture`, goes beside it, one at most, as the protocol's image: it is copied, and its base64 is made in a background job, since 10 MB of it took 7 ms in a release build and 41 in Debug, on one machine, and the answer is sent once it is there. A failure is a text the agent reads, the protocol's tool error. A 64-bit id is written as a string, since a JSON number may lose its last digits.
- **`"update"` is in every answer,** how many updates the game has run, as `between_updates` is given it: two answers with one number describe one moment. `mcp_api->call_get_update` tells the tool the number, and one whose answer describes a moment before the one it ends at, as a picture does, calls `mcp_api->call_keep_update` at that moment, and MCP writes the number it was then.
- **`is_read_only`** is false when left out, since an agent may repeat a call marked so, and may make several at once.

### When a tool runs

- **On the main thread, in MCP's `between_updates`** (see A plugin's lifetime): once a frame, after the render, with no update running. So it sees what the picture on the screen shows, and may change the game as an update may. It runs while the window is minimised, on headless and while the loop is paused, but not while the app is suspended.
- **A tool that needs more frames returns false,** as a job's item does, and is called again the next frame. Its `state`, of the size its desc gives, is zeroed as the call begins and kept until it ends, as is what it has written of its answer.
- **Each frame every open call runs once,** in the order they came, and none holds up another.
- **A call is given up** after 30 seconds of the machine's clock, since a paused game's own time stands still, as the agent hangs up, closing its connection, and as the game quits. The tool's `cancel` then runs once, if it has one, on the main thread with no update running, so that nothing is left behind and the next call works. It never runs once the tool has answered. After the 30 seconds the agent, still there, gets a tool error that says so.
- **In a frame the tool is called first,** and only a call it leaves open is given up, but for the game's quit, which may come before its first run. An agent that only stops sending counts as one that hung up, since the two look the same until something is sent to it; so it still gets an answer that takes one frame, as a script may ask for.
- **A suspend gives no call up:** its time counts in the 30 seconds, but for what the device itself sleeps, and the first frame after calls the tool again before the call may be given up.

### cog's tools

Each module's are registered by a function of its own, `cog_platform_mcp_register()`, `cog_gfx_mcp_register()`, `cog_ui_mcp_register()`, `cog_audio_mcp_register()`, `cog_ecs_mcp_register()` and `cog_core_mcp_register()`, and **`cog_plugin_register_builtin_mcp_tools()`** registers all of them but those of a module the game did not register. They reach their module through its public api alone, so they work with whichever implementation is there.

| Tool | What it does |
|---|---|
| `platform_pause`, `platform_step`, `platform_resume` | Pause, step by a number of updates, and resume the loop, each answering whether it is paused |
| `platform_input` | Sends input, a list of steps |
| `platform_input_state` | What the last update saw held: keys, buttons, fingers, the pointer and gamepads |
| `gfx_capture` | The finished frame, as a PNG |
| `ui_elements` | The ui's elements an agent could name or click |
| `audio_voices` | What plays, and what ended lately |
| `ecs_worlds` | The worlds there are: how many entities each has, and how many of them have each component |
| `ecs_entities` | A world's entities, one level of its tree at a time, or searched by their components |
| `ecs_entity` | One entity with its values |
| `ecs_change` | Sets, adds and removes one entity's components |
| `ecs_create` | A new entity, from components, a prefab or both |
| `ecs_destroy` | Destroys an entity and all below it |
| `core_metrics` | What the next frames cost: each metric's mean, highest value and value in the longest frame, where the game has profiling on (see An agent's tool, in Profiling) |

**Time.** Each of the three answers `is_paused`, which is true after a pause and after a step.

- **A step answers once its last update has run and been drawn,** with that update's number, so a picture taken next shows it. That is the first `between_updates` after it, in the frame that draws it. At 60 updates a second about 1800 fit in a call's 30 seconds.
- **Two agents may step at once:** the second's updates come after what is left of the first's, as `platform_api->loop_step` adds them, and each call answers after its own last.
- **A step given up runs no further:** what is left of it is dropped, the loop still paused, and another agent's step runs its own updates to their end. A pause takes nothing off a step under way.
- **A resume ends every step,** whoever asks for it, and each answers that the loop is not paused. In a game with no update callback a step is over at once, and so answers at once.

**Input.**

- **A list of steps in one call:** keys, text, a composition, the mouse, the wheel, fingers and gamepads, down, up and moved, with a click and a key's tap as shortcuts, and waits counted in updates. A step that is wrong refuses the whole list, and nothing is pressed. Positions are window pixels, as in pictures and in ui's rectangles.
  Each names its `kind`, a key by its constant without `COG_KEY_`, a gamepad's button and axis by theirs without `COG_GAMEPAD_`, in small letters, and a step without a field its kind needs, or with one it does not take, is wrong too.
- **While the game runs** the call answers once the update that saw its last input has been drawn. A wait then is that many updates at least: a frame that catches up runs several, and input goes in between frames.
- **While it is paused,** input with no wait is kept for the next step and the call answers at once, and a wait runs that many updates and leaves the game paused. So "input, step, picture" works, and one list plays the same each time.
- **A game with no update callback** runs no update to wait for, so the call answers at once.
- **It answers `is_paused`,** as time's tools do.
- **Steps with no wait between them reach one update,** a click's and a tap's press and release among them. It is a player's quick tap: `platform_api->is_key_pressed` and `platform_api->is_mouse_button_pressed` read true, ui takes the click, and `platform_api->is_key_down` reads false, so a key is held with a wait between its down and its up. A click needs no update of its own, then, and one with no wait runs none while paused.
- **What a list leaves down stays down** after its answer, until a later list lets it go or the focus is lost.
- **Two lists at once,** two agents' or one's, each keep their own order, and mix only at their waits: what is between two waits goes in whole. While paused their waits run one after the other, as two steps do.
- **A pause or a resume during a wait** takes nothing off it: paused, the call has what is left of it run as a step; resumed, it waits for the game's own updates.
- **A call given up** sends no more of its list, drops what is left of its wait and lets go of what it holds: the keys, the buttons and the fingers it put down, the gamepad's axes it moved, back to 0, and the composition it began, ended with nothing typed. A paused game stays paused, and the gamepad connected.
- **It goes in through the calls tests have** (see Injected input, in Input), mixed with the player's. Its fingers are never the player's own, whatever numbers the system gives those.
- **There is one gamepad between all agents,** with an empty name and no family. It connects into the first free slot at the first step that needs it, and stays, from one call to the next, until a step disconnects it. With no slot free the call fails at that step, saying so, and lets go of what it holds; the steps before it were sent.
- **Text and a composition reach the game whether or not it takes text at that moment,** which a step cannot know: a game that takes none ignores them. A composition stays, focus lost or not, until an empty one ends it, since no input method is there to end it.
- **`platform_input_state` tells what is held,** the player's and the agent's alike, as the last update saw it: the keys, the mouse's position and buttons, where each finger touches, and each gamepad's slot, name, buttons and axes. What was sent since, as to a paused game, shows once an update has run. After a lost focus it shows no key, button or finger held; an axis stays where it was, as a real pad's does.

**A picture.**

- **`gfx_capture` always gives a PNG,** since cog carries no JPEG encoder, of the window's full size, so a position in it is a position to click. With no path it is in the answer, as the protocol's image. With an absolute path it is written there, over what was there, and the answer gives its size. A path that is not absolute or cannot be written fails, in words; on Windows an absolute one begins with a drive and a separator, or with a share's two. Since it may write over a file, the tool is not marked `is_read_only`. The PNG has the colours the player sees and no alpha, whatever the frame's was, since a window shows none.
- **It is encoded in a background job:** a real screenshot of 1920×1080 took `stb_image_write` 209 ms, and was 3.3 MB, on one machine. The job holds the frame with the call, so a call given up waits for none of that, but at most for the base64's few milliseconds.
- **One too large for an answer fails and asks for a path,** past about 10 MB of PNG, which a 4K window may reach, since Claude Code refuses an answer over 16 MiB and base64 adds a third. The limit is a variable of the tool's private header, `src/gfx/mcp.h`.
- **Its `"update"` is the drawn frame's,** not the one the PNG was ready at: the frame's size, `gfx_api->readback_get_size`, is there from the frame that draws it on, and the tool keeps the number then. A covered or a minimised window is drawn for it offscreen (see Readback, in Graphics), and headless gfx, which draws nothing, fails it and says why.

**ui's elements.**

- **By default** those visible that have a name or a text, or are targets, each ui's in the order made and each in its tree's order; `all` adds the hidden ones and the plain boxes. It filters by a `name`, whole, and by a part of the `text`, both in the same case. 100 at most unless `max_count` asks for more or fewer, with `count`, how many there were.
- **Each has** its `id`, a string, its entity's index and generation as `12:1`, its `name`, its `text`, its `picture`'s file, its `rect`, what is visible of it in window pixels, its `states`, and `is_reachable`, whether a click at its middle would reach it, false under a dialog. What it lacks is left out, as the rectangle of a hidden one is.
- **A label is reached through its button:** an element that is no target is reachable where the click hits the target it is in, so an agent that finds a button by its text clicks the label it found. What a click hits is asked of `ui_api->get_target_at`, so the tool and the pointer never disagree. A disabled target is hit and does nothing, as its states tell.
- **Its states** are those its looks go by, its parent's among them: `disabled`, `active`, `focused`, `hovered`, `pressed`, `editing`, and the game's own as `game_0`, its `COG_UI_GAME_STATE`, `game_1` and on.
- **A masked text,** a password, is left out and never matched.
- **It can wait:** given a number of updates, `wait_updates`, it answers as soon as something matches, or once they have passed. Paused, it answers at once.
- **It clicks nothing.** An agent gives the rectangle's middle to `platform_input`, the one way in for input.

**Voices.**

- **Each that plays,** in `playing`, in the order they began: its `voice`, its id; its sound's `file`; its `position` and its `length` in seconds; its own `volume`; its `bus`, an id or `master`; and whether it `is_looping` and `is_paused`, by itself or by a bus above it. Ids are strings, as cog's log writes them. `has_output` tells whether there is a device to play them, so "nothing plays" and "no sound card" are two answers.
- **One played while the game is paused** is listed as playing, at position 0, where it waits for the next step.
- **The last 32 that ended,** in `ended`, the latest first, each with the updates it began and ended at, `began_update` and `ended_update`, so a short sound between two calls is not missed. The tool keeps them itself, looking once a frame in a `between_updates` of its own, and as it is called, so audio keeps none and a game without the tool pays nothing. A sound that begins and ends between two looks, shorter than a frame, may be missed, as its description says. A created voice played again while it plays, seen by its place going back, ends one entry and begins another, but for one that loops, whose place goes back by itself.

A picture's and a sound's file is what `core_api->resource_id_of` gives, and one the game made from memory has none. What a world's sprites and texts mean is a game's own tool's to tell, in the game's words.

**A world.** Three tools look and three change, so that an agent sees what a game's state is, tries a value and sets up a situation with no rebuild. They are few, since the Go engine had six such and no script of its games' called one. They know a component by its description (see Described components, in ECS), so a game that describes its own for prefabs and saves has them in the tools too. They are in `src/ecs/mcp.c`, over ecs's api and its plain exports, name no component of scene's or ui's, and work in a game without either.

How things are named:

- **An entity is its id as text,** `"12:1"`, its index and generation, as `ui_elements` has it, so an element found there is looked into here. An id is of one world alone in the whole process, so a tool that takes one asks for no world. What is no id, and an id of nothing alive, fail the call in words; one that a command buffer reserved is alive only once drained.
- **A world is its id,** `"1:1"`, its handle's index and counter in the same form. It has no name: what it holds tells which it is, the one full of `cog_ui_element` being the ui's. `ecs_entities` and `ecs_create` take it as `world`, which may be left out where there is one world; where there are several the call fails and names them.
- **A component is the name it was registered under.** A name nothing is registered under fails the call, wherever it is given.

Looking, with no flood of answers in a world of thousands:

- **`ecs_worlds`** takes nothing and answers `worlds`, in the order made: each its `id`, its `entity_count`, and in `components` how many entities have each, by its name, those that none has left out.
- **`ecs_entities`** takes `world`, `below`, `with`, `without`, `values` and `max_count`, each optional.
  - **With no filter it lists one level:** the world's roots, or the children of the entity given as `below`.
  - **With `with` or `without`,** lists of components' names, it searches at every depth, in the world or below that entity, for those with every one of the first and none of the second. There is no filter by a field's value.
  - **The order** is a world's save's (see A world's save): the tree's, then what stands in no tree, in the order it was made. As there, what has no parent, or one no longer alive, is a root, so where nothing marks a parent all are.
  - **`below` tells the world,** so none is needed beside it, and another one there fails the call.
  - **It answers `entities`,** 100 at most unless `max_count` asks for more or fewer, and `count`, how many there were. Each has its `id`, its `parent`, its `child_count`, those directly below it, and `components`, the names of all it has.
  - **`values`** names components whose values are wanted too: each entity that has one of them shows it in `values` and `inspected`, as `ecs_entity` does in `components` and `inspected`. One not described, or with no field described that is no tag, fails the call, since there is nothing to show.
- **`ecs_entity`** takes `entity`:

  ```json
  {"id": "12:1", "world": "1:1", "parent": "3:1", "child_count": 2,
   "components":  {"game.turret": {"aim": "nearest", "range": 5, "barrel": "13:1"},
                   "cog_transform": {"position": [0, 1, 0]}},
   "inspected":   {"game.turret": {"heat": 0.2}},
   "derived":     ["cog_mesh"],
   "undescribed": ["game.path"]}
  ```

  - **`components`** has the fields of the main tables, all of them, where the example has a few, written as a prefab's file writes them (see Described components, in ECS), but an entity as its id and what JSON cannot say as below. Any part of it can be sent back to `ecs_change`, but for those last.
  - **`inspected`** is what can only be read: the inspected fields, and every field of what a module derived.
  - **`derived`** names what `ecs_api->component_is_derived` claims, and **`undescribed`** what cog knows only the name of, one described with no field that is no tag among them. A derived one that is not described is in both.
  - What there is none of is left out: a root's `parent`, and any of the last three that is empty.
- **Looking stamps nothing,** so no `COG_TERM_CHANGED` query sees it. The three are marked `is_read_only`.

Changing:

```json
{"entity": "12:1", "components": {"game.turret": {"range": 8}, "game.burning": {}, "game.frozen": null}}
```

- **`ecs_change`** takes `entity` and `components`, an object read as a prefab's file reads a copy's: of a component the entity has, the fields given change and the rest stay; one it lacks is added, what is left out taking its default; and `null` removes one, and does nothing where the entity lacks it. It answers with the entity as it is after, as `ecs_entity` does.
- **All or nothing, unlike a file:** anything wrong changes nothing and stamps nothing, and the call fails with every problem named, each with its component and its field. Refused are:
  - a component or a field not known, and a component given twice;
  - a value of the wrong kind, and an entity field naming nothing alive in that world;
  - an inspected field, and a spawn time, which ecs fills;
  - a component not described, though `null` removes it;
  - a component a module derived, `null` for it among them, since the module's next update would undo it;
  - a value for the component that has the parent, on an entity that has it already, since writing over a living `cog_node` is the game's error. `null` removes it, and the children become roots, as by any command;
  - a resource in place that cannot be made, as a text with no font, and components that together do not fit a chunk's row.
- **`ecs_create`** takes `world`, `components` and `prefab`, an id, and needs one of the last two. It answers with the new entity, a prefab's copy's root, as `ecs_entity` does.
  - **Components given go over the prefab root's own,** field by field, as in a prefab's file: what is left out keeps the root's value, an entity field among them naming the copy's own entity, and `null` leaves a component of the root's out.
  - **The parent** is given in the component that has it, `{"cog_node": {"parent": "3:1"}}`, as any value is; the new entity has none yet, so it is not refused.
  - **A prefab not loaded yet** is loaded, as by `ecs_api->prefab_get`, and the call waits for it, as any call for at most 30 seconds. One that failed to load, or is no prefab, fails the call, which names it and says that the game's log has the reason, since core keeps none. One that loaded stays loaded, and its meshes may come later.
  - It refuses what `ecs_change` refuses, and then makes nothing. What a prefab's root has counts in the row that must fit, though `null` leaves it out, since the copy has it first.
- **`ecs_destroy`** takes `entity` and destroys it with all below it, by the field that marks the parent, and answers `count`, how many went. A command to destroy leaves the children as roots, which was turned down here.

When a change lands:

- **At once,** between two updates, as every tool runs. Ordinary commands go into a buffer of the tool's own, applied on the spot by `ecs_api->command_buffer_apply`, and the game's own waiting buffers stay in their queue. So `COG_TERM_CHANGED` and `COG_TERM_REMOVED` queries, the game's and scene's, see it as they see the game's own changes, by chunk as always.
- **What scene and ui derive follows with the next update,** and so does the picture. The answer shows those values as they were, and a paused game is stepped once to see them, as the three tools' descriptions say.

Resources and strings:

- **A text is shown as its font, string and style,** even where it has an id, since an id tells an agent nothing. One sent makes a new text for that entity alone, as a save's load does, so others that shared the old one keep it. Nobody destroys it once it is set, so it stays until the game exits, which is accepted in a build made for agents. An agent that changes a label's colour alone sends the colour alone.
- **Any other resource is its id,** and one sent is loaded as by its get. One whose file is missing fails by itself, logged, and the change stands. What a refused change named by its id stays loaded, and the texts made for it are destroyed.
- **A string of the entity's own** is replaced as by any command, the old characters freed, and a shared one goes through `core_api->string_keep`.

**What JSON cannot say** is shown so that an agent notices it, since it is often the bug, and is a value of the wrong kind where it is sent back:

- a number that is none is `"NaN"`, `"Infinity"` or `"-Infinity"`, where a file has 0 or the largest;
- a resource with no id is its number, `"0x0000000100000005"`, as cog's log writes it;
- a spawn time is how many seconds ago it was, and is refused as said above.

An entity field naming one that is gone shows its id still, as the component holds it. And a password typed in a text field shows, though `ui_elements` hides it, since ecs cannot tell which string is one.

**Not there:** saving a part of a world to a file and loading it back. A save is the game's, and an agent can write a prefab's file by itself.

### Phones and the web

- **Phones have the same server.** On Android a computer reaches it through `adb forward tcp:7654 tcp:7654`, and the game's manifest asks for `android.permission.INTERNET`, which `cogtool bundle android --permission android.permission.INTERNET` writes, without which it opens no socket: `wickwalk` was reached so on the emulator, no phone was tried. The iOS Simulator shares the Mac's network. A real iPhone needs a tool that forwards the port, and is not checked.
- **The web has none:** a page cannot listen, so an agent cannot reach it. Registering MCP there logs one line, and its tools are registered and never called.

### What a game must know

- **The game is started before the agent.** Codex and Gemini CLI look for it only as they start, and Claude Code for some seconds more. One started again later is found by the agent's next call.
- **The list of tools is read as an agent connects,** so a game rebuilt with other tools is seen by a new session.
- **An agent sees the fields a game described,** and of any other component its name alone (see Described components, in ECS).
- **A game that reads the wall clock is not stopped by a pause** (see Pausing and stepping, in Main loop).
- **Clicking on the agent's terminal takes the focus from the game,** which releases what the agent holds, as it does the player's.

### What a game without it carries

- **Nothing, in a static game:** neither MCP nor its tools are linked where the two lines are not. Each module's tools are in a file of their own, which only their register function brings in, never the module's constructor, since a linker keeps whatever a constructor points at. gfx's brings the PNG writer. `zig build check-plugins` checks it.
- **The dynamic library** carries the code whatever a game registers, and opens no port until MCP is registered.
- **With it, a frame in which no agent calls** allocates nothing.

What MCP and its tools add, stripped: to a static game's program, by building the release game, `wickwalk`, with `-Dmcp` and without it, its own tool among them; and to the dynamic library, by building it with their files left out.

| System | Program, ReleaseFast | Compressed, by gzip | Program, ReleaseSmall | Dynamic library, ReleaseFast |
|---|---|---|---|---|
| Windows, x86_64 | 152 KB | 70 KB | 132 KB | 139 KB |
| Windows, arm64 | 146 KB | 62 KB | 130 KB | 134 KB |
| macOS, arm64 | 100 KB | not measured | not measured | 100 KB |
| Linux, x86_64 | 152 KB | 71 KB | 131 KB | 145 KB |
| Linux, arm64 | 149 KB | 63 KB | 130 KB | 142 KB |
| Android, x86_64 | 171 KB | 75 KB | 146 KB | 157 KB |
| Android, arm64 | 168 KB | 64 KB | 146 KB | 154 KB |

Those are kilobytes of 1000 bytes. iOS is not measured, and macOS was measured before `core_metrics` and ecs's tools were among them. `core_metrics` added 3 to 6 KB to the others; ecs's six, with the reading and writing of a component's JSON, 38 to 43 KB to a program, and 27 to 30 KB to the dynamic library, which has that JSON without them. With profiling on as well, MCP adds up to 1 KB less, since `core_metrics` and the text share what gathers a stretch of frames.

## Profiling

Profiling tells what a running game's frame costs, its time, its draws and its memory, as **metrics**: named numbers with one value for each frame, cog's, a plugin's and the game's own in one list in core, which a game reads, draws as text or lets an agent read. It is off until the game turns it on by one call. Decided in the map [cog: profiling, where a game's frame goes, in time, draws and memory](https://github.com/dvoyni/cog/issues/2062); the word is [CONTEXT.md](../CONTEXT.md)'s: metric. Which function is slow is a sampling profiler's to tell (see Desktop profilers). [`docs/profiling.md`](profiling.md) is the guide for a game's author: what each metric means and what to do about it, a game's own, and the desktop profilers.

```c
int main(void) {
    cog_plugin_register_builtins();
#ifdef GAME_PROFILING
    cog_core_metrics_register();
#endif
    core_api = cog_core_api_get();
    ...
    game_ai = core_api->metric_get("game.ai", COG_METRIC_SECONDS, false);   // once
    ...
    cog_run();
}

// in the update, on any thread:
double start = core_api->get_time();
run_ai();
core_api->metric_add(game_ai, core_api->get_time() - start);
```

### Turning it on

- **`cog_core_metrics_register()`** turns all of profiling on, for good, under a flag of the game's own or by a choice made at the start, as MCP is registered. It is a plain export and takes nothing. No plugin, tool or build of cog's calls it, and it has no counterpart that turns it off.
- **It goes right after the builtins,** before MCP's lines, before Steam's and before the game gets `core_api`, since it registers a core over the one that is there, and whoever got core earlier keeps one that counts nothing. Steam's plugin loads its library as it is registered, so after it the files that read the disk would be among those, and `cog.core.allocated_bytes` would fall with each file read (see Memory). A game composing plugin by plugin may call it right after core's.
- **Never halfway:** what stands, the entities alive and the bytes held, would be wrong if counted from the middle. Once the loop has started it does nothing and sets the last error. The registry knows by the `COG_PLUGIN_INIT` phase having run. A second call before then does nothing.
- **It needs a core,** at its header's version: with none, or an older one, it does nothing and sets the last error.
- **How it does it:** it registers, under `cog.core`, a copy of the core there is with the metrics' six functions, and those that allocate, replaced. The builtin's own six do nothing. A static game without the call links none of the code that counts, since nothing else names it.
- **A few files of cog's get core before it,** as they register their loaders: gfx's `base/plugin.c`, audio's `base/loaders.c` and localization's `api.c`. They keep the core without metrics, so nothing there counts one.
- **There is no build option for it,** which would mean a second set of libraries for each target, and profiling another library than the players get.

**While it is off,** the default:

- `core_api->alloc`, `alloc_zero`, `realloc` and `free` are the ones every game has, no clock is read, nothing is counted and no metric exists.
- A game's own code is the same either way: `metric_get` gives 0, `metric_add` does nothing, `metric_read` gives 0, `metrics_read` gives 0 metrics and frame 0, `metrics_end_frame` does nothing and `metrics_format` gives `""`. None of them logs or sets the last error, whatever it is given.
- What is left is a test of one kept word where cog would count: about 20 places a frame, and one for each draw and each write to the GPU. It is not told from a cog without profiling (see What it costs).

### A metric

- **`core_api->metric_get(name, unit, stands)`** gives the metric of that name, making it the first time, from any thread. A `cog_metric` is a small number, dense, in the order the metrics were named, 0 for none. It is looked up once and kept; the name is copied. Names are never removed, so a game names its systems so, not each of its enemies.
- **Its unit** is `COG_METRIC_COUNT`, `COG_METRIC_BYTES` or `COG_METRIC_SECONDS`, for whoever shows it. A value is a `double` in that unit, never in milliseconds or kilobytes.
- **Whether it stands:** one that does not starts each frame at 0 and holds what the frame added. One that `stands` keeps its value as a frame ends, such as the entities alive, and each add moves it on.
- **The same name is the same metric,** whoever asks. Asked for with another unit or another `stands`, it fails: 0, and the last error. So do a NULL or empty name and a unit that is none of the three.
- **`cog.` is reserved for cog's:** `cog.<what>` for the frame's own and `cog.<module>.<what>` for a module's. A game and a plugin name theirs freely, `game.ai`, the part before the last dot being the group it is shown in.
- **A plugin in a builtin's place** adds to the builtin's names where they fit, with their unit and `stands`. A platform of a game's own adds `cog.frame` and ends the frames (below).
- **A metric nobody has named is not in the list.** cog's are named as their module first counts them, so one that is missing was never counted, and one that reads 0 was, but not in this frame.

**`core_api->metric_add(metric, value)`** adds to it, from any thread, any number at once, and none is lost. The value may be negative. One to 0 does nothing, and one that is not finite does nothing and sets the last error, since it would stay in what stands. It is an atomic add on one word: cheap a few hundred times a frame, and slow from many threads at once in a loop, 41 ns with 8 of them on the research's machine, so a loop over many rows counts in a variable of its own and adds the total at its end.

### Which frame a read is of

- **A read is of the last finished frame,** whole: every value in the list is that frame's, copied out under a lock, from any thread, and nothing a running frame has added yet shows.
- **`core_api->metric_read(metric)`** gives one value, 0 for metric 0 and for one named since that frame ended.
- **`core_api->metrics_read(out_values, capacity, &frame)`** fills up to `capacity` `cog_metric_value`, each a name, valid for the process's life, a unit, whether it stands and the value, in the order named, and returns how many there are, which may be more. A metric keeps its place, and new ones come at the end. `frame`, when asked, is the frame's number, 1 for the first, by which a reader knows a frame it has seen and one it missed. Before the first frame ends there are none, and it is 0.
- **A frame ends once its render is over, or skipped,** as while minimised, right before the plugins' `between_updates`, so an agent's tools read the frame on the screen. The loop ends it by `core_api->metrics_end_frame()`, on the main thread, under `cog_test_run` and on headless platform too; a game does not call it. It is public since an api has no private part, for a platform of a game's own.
- **The rounds the loop goes while a slow update runs** end no frame: they, and that update's time, belong to the frame that draws it.
- **What is added between two frames' ends** is the later one's, from whatever thread. An add made as a frame ends is in that one or the next, and never in both. So what `main()` made before `cog_run` counts in the first frame, and what a test's body does between two steps in the next step's.
- **Core keeps the last finished frame alone,** with no history. A mean and a worst are for whoever shows them, but for the text's second (see As text).

### cog's metrics

The whole frame's, platform's to add but for gfx's `cog.gpu`. The first is the frame, and the next, but for `cog.updates`, a count, are its parts, which add up to it but for small leftovers: the plugins' `frame` and `between_updates`, the window's events, and a worker's wake. The loop names these eight as it starts, so all are in the list from the first frame, 0 where there was nothing.

| Metric | Unit | Stands | What it is |
|---|---|---|---|
| `cog.frame` | seconds | no | From the end of the last frame to the end of this one; the first frame's from the loop's start |
| `cog.wait` | seconds | no | Nothing to do: waiting for the display, a busy GPU or the next update |
| `cog.uploads` | seconds | no | The work other threads queued to the main thread, most of it gfx's uploads, applied, but for what is applied while an update runs, which is `cog.update`'s time |
| `cog.background` | seconds | no | Background job items run on the main thread, which happens without worker threads, as on the web, and under `cog_test_run` |
| `cog.update` | seconds | no | All of the frame's updates, timed on their own thread, from the first one's start to the last one's end, with the high-priority items they left |
| `cog.updates` | count | no | How many updates it ran: none, one or several |
| `cog.render` | seconds | no | The render callback, the game's or the default |
| `cog.present` | seconds | no | The submit and the present |
| `cog.gpu` | seconds | yes | The GPU's work on a frame, the newest known (see The GPU's time) |
| `cog.platform.process_bytes` | bytes | yes | The whole process's memory, as the system tells it, read once a second (see Memory) |

The modules':

| Metric | Unit | Stands | What it is |
|---|---|---|---|
| `cog.gfx.draws` | count | no | Draws gfx took, scene's and ui's among them; an instanced one and an indirect one count one each, one refused none |
| `cog.gfx.passes` | count | no | Render passes begun through gfx and dispatches, each a compute pass of its own; one refused, or waiting for a texture, none |
| `cog.gfx.writes` | count | no | Writes to the GPU's buffers and textures, a create's data and gfx's own uniforms among them, a frame's uniforms one write for each block of 64 KB |
| `cog.gfx.written_bytes` | bytes | no | Their bytes |
| `cog.gfx.pipelines_made` | count | no | Pipelines made on the device, a strip's for each index format and those generating mips among them, which make one long frame |
| `cog.gfx.texture_bytes` | bytes | yes | Textures gfx made and has not released |
| `cog.gfx.buffer_bytes` | bytes | yes | Buffers gfx made and has not released |
| `cog.ecs.entities` | count | yes | Entities alive, in all worlds |
| `cog.ecs.commands` | count | no | Commands applied, one for each entity made, destroyed or given another component or value by a command buffer; one dropped counts none |
| `cog.scene.update` | seconds | no | `scene_api->update`, inside the update |
| `cog.scene.draw` | seconds | no | Scene drawing its scenes, `scene_api->render_forward`, inside the render |
| `cog.scene.drawn` | count | no | Entities drawn after culling, once for each camera, whatever passes it draws, and once for each pass with a view of its own |
| `cog.mesh_anim.characters` | count | no | Characters posed, at the draw or for an ask in the update, each once for a moment of its clock however many views show it; one whose pose is kept, or that plays nothing, none |
| `cog.mesh_anim.joints` | count | no | Their joints |
| `cog.mesh_anim.pose` | seconds | no | The time posing them took, inside the update or the render, with the matrices of the skins drawn and the weights of morph targets; on the thread that asks or draws, not the workers' times added up |
| `cog.mesh_anim.morphed_meshes` | count | no | Meshes whose vertices the dispatch moved by their morph targets, each entity's counted, once however many views show it |
| `cog.mesh_anim.morphed_vertices` | count | no | Their vertices |
| `cog.terrain.patches` | count | no | Terrains' patches drawn, summed over the views |
| `cog.terrain.draw` | seconds | no | Choosing and culling them, inside the render |
| `cog.terrain.update` | seconds | no | Following what changed in terrains: normals, a neighbour's among them, simpler levels, patches' least and greatest heights, as one is made or loaded too, holes, and splat maps; the times of all threads added up |
| `cog.ui.update` | seconds | no | `ui_api->input` and `ui_api->update`, inside the update |
| `cog.ui.elements` | count | no | Elements laid out, summed over the frame's updates |
| `cog.core.allocated_bytes` | bytes | yes | Held now through `core_api->alloc` and `realloc`: cog's own, and what a game takes through them |
| `cog.core.allocations` | count | no | Blocks asked for, reallocations included |

- **`cog.wait` means the same everywhere.** It is `gfx_api->wait_for_surface`, the acquire, and the time between two rounds of the loop, since on the web, on phones and on macOS the wait is there, outside cog's code. It does not tell a slow display from a busy GPU; `cog.gpu` does, where there is one. `cog.present` may hold a wait on drivers that wait there, as Mesa's software Vulkan does under Wayland.
- **What the main thread does while an update runs is the update's time,** and in no other part: neither the rounds that draw nothing nor the time between them. Of the time between two rounds, what comes after the update's end is a wait.
- **The update and the render are never one number.** They run one after the other on two threads, and which of them is slow is the question.
- **A module's time lies inside the update or the render,** so what is left of those is mostly the game's own. ecs has none, its work being mixed with the game's loops, nor has tween, stepped in many small calls, nor audio, network and the rest, which do little in a frame. Job items are not timed.
- **Left out:** chunks walked and stamped, which tell of cog's insides, and whose cost shows in scene's time and in the bytes written.
- **A browser's clock is coarse,** by 0.1 ms in Chromium and by 1 ms in Firefox and Safari on an ordinary page, so there a short time means something only as a mean over many frames.

**Frames that are not usual** read what happened:

- **Paused:** no updates and no `cog.update`, the render going on, and what stands standing. A step's update shows in the frame that runs it.
- **Suspended:** the frame that suspends ends once its last update and its writes are done, with no render, and its wait for the writes is in none of the parts. No frame ends while suspended, none of the parts is added, and the next one's time starts at the resume, or one frame would last for hours.
- **Minimised:** frames go on ending with nothing drawn, and their times say little of the game.
- **In a test and on headless:** the times are the real clock's, `core_api->get_time`, never the test's steps nor headless platform's clock. A test body's own time between two steps is a wait.
- **On headless gfx,** draws and passes count, since they are checked in what it shares with the builtin. What only a GPU has is not in the list: the writes and their bytes, the pipelines, the textures' and the buffers' bytes, and `cog.gpu`.

### Memory

- **A block's size is asked of the system's allocator,** `malloc_usable_size`, `_msize` or `malloc_size`, about 2 ns a call, with no header added to a block. So `cog.core.allocated_bytes` is what the blocks take, a little over what was asked.
- **What was allocated before the call,** or through a core got before it, was never added, so freeing it takes off what was not there: the number may be a little low by as much for good, but it does not grow by it. No file of cog's that keeps an earlier core, with the call where it belongs (see Turning it on), frees what another allocated, which would make it grow, or allocates what another frees, which would make it fall.
- **A game's own allocator is not counted,** since only it knows its sizes. Where the core that `cog_core_metrics_register` finds already has allocation replaced, it leaves `alloc`, `alloc_zero`, `realloc` and `free` as they are and names neither metric. A wrapper composed after it counts by what it passes on, each block once, and nothing where it passes none. Such a game may add to the two metrics itself.
- **The GPU's bytes are cog's own reckoning,** the same on every platform: each texture by its format, size, layers, mips and samples, compressed ones and grown atlases among them, and each buffer by its size, gfx's own for uniforms and readback among them, but not the few kilobytes `cog.gpu` is measured with. The window's own images, a test's offscreen target in their place, and the driver's padding are not in it, so it is a little under the truth. A device loss takes off what was lost, and its reload adds it again.
- **The process's bytes** hold everything, the driver's, wgpu-native's and a game's own allocations among it. They are read as the first frame ends, then as a frame ends a second or more after the last read, since a read costs more than a frame's other counting together. What it is on each platform:

| Platform | `cog.platform.process_bytes` |
|---|---|
| Windows | The process's private memory, `PrivateUsage` from `GetProcessMemoryInfo`, committed whether or not it is in RAM |
| Linux, Android | Its resident memory, from `/proc/self/statm`, the libraries it shares with others among it |
| macOS, iOS | Its physical footprint, `phys_footprint` from `task_info`, by which iOS judges an app and which macOS's Activity Monitor shows |
| Web | The game's wasm memory, the size it has grown to, which never shrinks; the browser's own is hidden |

So it is compared with itself, over time, and not between platforms. Where the system does not tell, it is not in the list.

- **Not told:** a split by module, which needs a tag on each allocation, and which heap profilers tell already; the largest textures; and what is still allocated at the quit, since what is left to the system on purpose would read as leaks. A growing `cog.core.allocated_bytes` shows a leak while the game runs.

### The GPU's time

- **`cog.gpu`** is from the start of the frame's first pass to the end of its last, the game's, scene's and ui's, and compute. Uploads and the mips of new textures, submitted on their own, are not in it. It is not one of the parts that add up to `cog.frame`, since the GPU works beside the processor.
- **It comes with profiling** and has no switch of its own. gfx asks for the timestamp feature as it makes its device, only while profiling is on and only where the adapter has it, so any other game's device is made as if there were none.
- **It is of an earlier frame** than the other metrics, by one or more: the newest known time stands until the next comes. The frame never waits for it, and one that finds the earlier answers, of up to four frames, still on their way is not measured. A wrong time, such as a negative one, is dropped, the last good one standing, and so it stands after a device loss until the new device answers.
- **On Metal it comes a frame later still.** Metal copies the timestamps without waiting for the passes that write them, in the same commands or in later ones, so it gives an earlier frame's. There they are copied once the GPU has finished the frame, by the commands of the next one to draw, with no submit of their own. Elsewhere the frame's own commands copy them.
- **Metal gives no end to a pass that only clears,** and neither a start nor an end to a dispatch of no workgroups. So the time ends with the newest end of the frame's passes, the clears after it left out. A frame of clears alone, or one that begins with such a dispatch, gives no time, and the last one stands: a game that only clears never has `cog.gpu` there.
- **No time, no metric:** it joins the list with its first real answer. On the web, on headless gfx and on a device without timestamps it is never there, so nobody reads 0 as an idle GPU. The web's `cog.js` carries nothing for it.
- **A GPU that is not busy lowers its clock,** so an easy frame may read longer than at full speed: with vsync on, at 60 frames a second, by up to 5.5 times on a GeForce RTX 4070 SUPER and 3.6 on a Ryzen's Radeon. Compare times taken at the same frame rate.
- **The wait for the window's image is not in it.** With vsync on, a frame that waited 16 ms for the display read 0.007 ms on that GeForce and 0.26 ms on that Radeon, as long there as with vsync off and frames as easy paced by a sleep. So it was measured on Vulkan under X11. On Metal, on an M2 Pro with vsync on, a frame of the debug example that waited 14 ms read 0.3 ms. The other systems were not measured.
- **On phones neighbouring frames' work can overlap,** so the time may read too long.
- **Not checked yet:** what measuring costs on a phone, which the checklist's item on the Android phone asks. On NVIDIA nothing was told from noise.

### As text

- **`core_api->metrics_format(text, size)`** writes the metrics as a few short lines, which the game draws where it likes, or logs, on the web and on phones too. There is no overlay of cog's own, which would have to pick a scene or a ui, a place and a size, and no file.

  ```c
  char text[2048];
  core_api->metrics_format(text, sizeof text);
  scene_api->debug_text_2d(scene, (cog_vec2){8, 8}, text, white, 0);
  ```

- **Each metric's mean and highest value over the last whole second,** a mean alone hiding one long frame. It changes once a second, so it does not flicker. A second is the first frames whose `cog.frame` add up to one, so time suspended is not in it.
- **Grouped** by the name up to its last dot, a group beginning a line, times in milliseconds and bytes in KB or MB, of 1024, in lines short enough for a phone held sideways at debug text's size: at most 64 letters and a comma, a longer group going on in the next, indented. Each metric is its name in the group, then `mean/highest` and the unit:

  ```
  cog: frame 16.7/18.1ms, wait 12.4/15.0ms, update 1.52/2.31ms,
    updates 1/1, render 1.80/2.44ms, present 0.61/0.95ms
  cog.gfx: draws 120/124, passes 2/2, writes 9/14
  game: ai 0.42/3.10ms
  ```

- **`""`** while profiling is off and until the first second is over. A buffer too small gets the metrics that fit, each whole, ended by a zero; a NULL text or a size of 0 gets nothing.
- **For a file,** a benchmark or a CI run calls `metrics_read` each frame and writes what it needs.

`examples/debug` shows the text on the screen, with a metric of its own, `game.raycast`.

### An agent's tool

**`core_metrics`** is core's one tool (see cog's tools, in MCP), registered by `cog_core_mcp_register()` or with the rest. It gives every metric in the list, a game's own too.

- **It watches the next frames,** beginning with the one after the call, 120 unless `frames`, 1 or more, asks for another number, and then answers. It stops after 25 seconds of them, so that a slow game answers within a call's 30. It works while the game is paused, and a call given up leaves nothing behind.
- **It answers** `frames`, how many it watched; `seconds`, how long they took; and `metrics`, each with its `name`, its `unit`, `count`, `bytes` or `seconds`, whether it `stands`, its `mean`, its `highest` value, and `in_longest`, its value in the longest frame, which tells what made that frame long. The values are in the metric's unit, times rounded to a nanosecond.
- **A metric that joins during the stretch,** as `cog.gpu` may, is given over the frames it was there for, with its own `frames`, and with no `in_longest` where it was not in that frame.
- **While profiling is off** it fails, naming `cog_core_metrics_register`. It knows by the list being empty. Registering a tool never turns profiling on.
- **Before and after** a change: the agent calls it twice and compares. Nothing is kept between calls.

### Desktop profilers

- **cog's worker threads are named,** `cog worker 1` and on, by `core_api->job_get_thread_index`, on Windows, Linux and macOS, with profiling or without, so `perf`, Instruments and Windows' analyzer show them so. network's own threads, on Linux and Android, are `cog requests` and `cog websocket`: on Linux a new thread keeps the name of the one that starts it, so without a name of its own one started in an update would be shown as that worker.
- **`-Dkeep-function-names`** builds cog's release libraries with their function names kept, the same code otherwise, for a profiler to name what it samples. Their debug info stays with them, since on Windows the names are in it. It is off by default, and the published zips are built without it.
- **Android's `profileable` line is not added,** nor Tracy or Perfetto's SDK, each of which brings a C++ runtime.

### What it costs

**A frame's time,** measured with `bench/sprites` against the library from before profiling, `1875e743`, and this one, with profiling off and on, the three taking turns. To it was added a scene whose 1000 sprites, of two materials by turns, take a draw each, since the bench's own draw all at once. The machine was Linux on a Ryzen 9 7950X3D and a GeForce RTX 4070 SUPER, with nothing else running. Natively, in ReleaseFast and offscreen, each number is the median of 10 runs of 1200 frames, in µs, with the middle half of the runs beside it:

| Sprites | Before | Off | On | On, more than off, turn by turn |
|---|---|---|---|---|
| 100 | 72.4 (71.6 to 74.5) | 74.6 (73.1 to 75.2) | 82.4 (82.0 to 83.4) | 8.2 (7.2 to 10.3) |
| 1000 | 156.5 (154.7 to 158.3) | 157.5 (157.0 to 159.2) | 164.9 (163.2 to 168.3) | 6.4 (4.8 to 9.9) |
| 10 000 | 618.5 (617.4 to 619.9) | 622.1 (617.2 to 624.9) | 628.8 (627.0 to 631.3) | 8.0 (3.1 to 10.7) |
| 1000, a draw each | 961.1 (959.4 to 966.0) | 972.0 (956.0 to 974.2) | 990.1 (985.1 to 998.1) | 21.9 (16.0 to 27.3) |

- **Off is not told from before.** A second round of 20 runs each, taking turns, had off differ from before by 0.1, -1.5, 0.4 and -2.1 µs at the median, in the table's order, where linking either program again in another order moved it by up to 5.7 µs. So what off costs is below what this can see, about 1 % of a frame. [The research](https://github.com/dvoyni/cog/issues/2064)'s estimate, 0.3 ns for a test and so 0.3 µs for 1000 draws, is far under that, and stays an estimate.
- **On costs about 6 to 8 µs a frame here,** `cog.gpu`'s measuring in it, and about 14 ns more for each draw. It is in the frame, not in the update, whose time did not change by more than it differs between runs. That is 0.05 % of a frame at 60 frames a second.
- **On the web,** in ReleaseSmall, in Chrome through WebGPU on the same machine, 5 runs each in a page whose clock moves by 5 µs: off is not told from before, and on adds about 1 µs to an update, of 48 with 1000 sprites. A whole frame there has the browser's own work in it and differs by up to 250 µs between runs of one kind, so it tells nothing of either.
- **On a phone** it is not measured: the checklist's item on the Android phone asks for it.

**A build's size,** stripped, by building the release game, `wickwalk`, before profiling, with it off, and with `-Dprofiling`. A game that never makes the call still carries where cog's modules count, and the desktops' named threads, which came with it:

| System | Off, more than before | By gzip | On, more than off | By gzip | Off, ReleaseSmall | On, ReleaseSmall | Dynamic library, off or on |
|---|---|---|---|---|---|---|---|
| Windows, x86_64 | 13 KB | 6 KB | 7 KB | 3 KB | 12 KB | 6 KB | 25 KB |
| Windows, arm64 | 11 KB | 5 KB | 6 KB | 3 KB | 23 KB | 5 KB | 35 KB |
| Linux, x86_64 | 26 KB | 10 KB | 7 KB | 4 KB | 24 KB | 6 KB | 39 KB |
| Linux, arm64 | 25 KB | 10 KB | 7 KB | 4 KB | 24 KB | 6 KB | 38 KB |
| Android, x86_64 | 15 KB | 8 KB | 7 KB | 2 KB | 13 KB | 7 KB | 41 KB |
| Android, arm64 | 15 KB | 6 KB | 7 KB | 4 KB | 13 KB | 7 KB | 40 KB |

Those are kilobytes of 1000 bytes, of programs of 8 to 13 MB, in ReleaseFast where no mode is named. On the web, in ReleaseSmall, `game.wasm`, of 894 KB, grows by 13 KB with profiling off, 3 by gzip, and by 6 KB more with it on, 2 by gzip; `cog.js` does not grow. macOS and iOS are not measured.

### How cog's modules count

One way for all of them, in `src/core/api.h`, which every source of cog's reaches core through:

```c
// A metric one file adds to, a static of that file: {"cog.gfx.draws", COG_METRIC_COUNT, false}.
typedef struct cog_kept_metric {
    const char     *name;
    cog_metric_unit unit;
    bool            stands;
    uint32_t        kept;   // an atomic: 0 until asked for, UINT32_MAX where metric_get gave 0, else the metric
} cog_kept_metric;

static inline bool is_metric_on(cog_kept_metric *metric);                          // asks core the first time, from any thread; then a test of kept
static inline void metric_count(cog_kept_metric *metric, double value);            // metric_add where it is on
static inline double metric_begin_timing(cog_kept_metric *metric);                 // core_api->get_time, or 0 with no clock read while it is off
static inline void metric_end_timing(cog_kept_metric *metric, double began);       // adds the time since, where it is on
```

- **That test is the only one of whether profiling is on.** No api has a call that tells it: where cog must know before it counts, as gfx making its device, it asks `is_metric_on` of a metric it always names, `cog.gfx.draws`, and never of `cog.gpu`, which asking would put in the list.
- **None is counted in a register function** or a file one calls, which got core before profiling did (above).
- **A number the module keeps only to count it** is kept only while the metric is on.
- **Each metric is added to by its own module,** so ecs names nothing of scene's, and core nothing of the frame's.
- **The loop** adds the frame's in `src/platform/builtin/base/loop.c`, by `core_api->get_time`, not by `cog_hooks.clock`, which a test steps: `cog.frame` last, right before `metrics_end_frame`, from the clock read that begins the next one. Core's `metrics_end_frame` reads no clock. The update's job adds its own time and count before it says it has ended, and no frame ends before then, so they are in the frame that draws it; it leaves the loop when it ended, and what the main thread does counts from there on alone. The process's bytes are read there too, once that reading is a second past the last.
- **What gathers a stretch of frames is core's,** and shared by the text and the tool: `core_metrics_stretch`, in `src/core/metrics_stretch.c`, at core's top, since the tool is outside every implementation. It is given a frame's values, as `metrics_read` gives them, and keeps for each metric its sum, its highest, its value in the longest frame, the longest by `cog.frame`, and how many frames it was there for, and for the whole how many frames and seconds. `metrics_end_frame` gives it each frame, and a finished second's is what `metrics_format` writes; the tool gives it each frame it watches, into one of its own. Neither the metric's own code nor the tool computes a mean elsewhere.
- **The list and the stretches are the system's `malloc`'s,** as the registry's entries are, so measuring is not in what it measures. A frame allocates only as the list grows.

## Headless

platform, gfx, audio and network each have a second implementation, headless, that does its api's work with no device behind it: no window, GPU, sound card or network. A dedicated server or a tool composes on them, and so do cog's own tests of logic. scene, mesh_anim, terrain, ui, ecs, tween, localization and mcp reach no device themselves, so they have none: their builtins run over headless ones unchanged. Decided in the map [cog: headless platform, gfx and audio, beside the builtins, and cog's logic tests composed on them](https://github.com/dvoyni/cog/issues/1850), and network's in the map [cog: network, HTTPS requests and a WebSocket from a game, native and on the web](https://github.com/dvoyni/cog/issues/1902).

- **Composing:** `cog_platform_headless_register()`, `cog_gfx_headless_register()`, `cog_audio_headless_register()` and `cog_network_headless_register()`, each called in the builtin's place, never after it, since builtin's lifetime would run beside headless's. So a headless composition registers its plugins one by one, without `cog_plugin_register_builtins()` (see Testing for the whole of it). Each stands alone: headless gfx or audio runs under builtin platform, and headless platform over builtin gfx, which then renders offscreen on a real device. Headless platform implements builtin's five apis.
- **What they share with a builtin** is its `base/`, `src/<module>/builtin/base/`: the builtin's code that reaches no device. The builtin and the headless implementation call base by name. Base calls neither by name, only through hooks that the implementation's constructor fills, `cog_gfx_hooks`, `cog_audio_hooks` and `cog_network_hooks`; platform's base needs none for this but the web's `cog_web_run_frame` and `cog_web_end_loop`, which `run` fills with what an animation frame runs, as headless's paces its own, and with what ends the loop.
- **Not linked:** a static program composed of headless ones holds none of the builtins' code outside `base/`, so no wgpu-native, no miniaudio mixer or device, no window system's loader and no network client, which `zig build check-plugins` checks.
- They run on every target.

### Headless platform

- **Window:** a virtual one, made as builtin's is, by the first window setter, or by `cog_test_run` at its desc's size. It is 1280×720 until set, at scale 1, focused and not minimized; its safe area is the whole window and its keyboard area empty. A setter takes effect at the next frame, with its event, and fullscreen reads true from then; as on desktop, a size is raised to the minimum size and waits while fullscreen. The display is the window's size, or 1280×720 without one, at 60 Hz. Setters for another kind of system are recorded and do nothing. `cog_test_desc.offscreen` changes nothing.
- **Render:** once the window exists and gfx is composed, each frame renders into the registered gfx's offscreen target, so scene's render path runs: dropped on headless gfx, real on builtin's. Without a window or gfx nothing renders.
- **Loop:** under `cog_run` a frame runs exactly one update and moves the clock by one step, 1 / the update rate. Frames are paced to wall time at that rate, the loop's only read of wall time, which never feeds the clock. Behind schedule, frames run back to back; lag past the most allowed is dropped from the schedule, and game time skips nothing. On the web each frame gives control back to the browser: an animation frame runs one frame if one is due, so a rate above the display's falls behind and slows down. Paused, a frame runs no update but a step's, delivers the window's events and is paced as before (see Pausing and stepping, in Main loop). In single-thread mode a frame runs every background item waiting, one round, whatever the budget above 0, since the clock that measures it stands still. Under `cog_test_run` a step is builtin's.
- **End:** `platform_api->quit`, as on builtin. On desktop SIGINT, SIGTERM and the Windows console's close ask to close as a window's close button does: `platform_api->on_window_close`'s callback where one is set, else a quit, with the file writes in flight waited for. The next frame hears it, and a signal's own action is back once `cog_run` returns. The console's close is its Ctrl+C, Ctrl+Break, and closed window, after which the system still ends the process within seconds, and the system's shutdown, where it tells a console program of one. Builtin platform handles no signals.
- **Input:** only what is injected, by a test or, under `cog_run`, on the main thread (see Input), as an agent's is. Otherwise nothing is pressed, touched or connected under `cog_run`. Key labels are the US names.
- **The machine:** `platform_api->get_platform_info` gives the real one's, for a server to log, and `locale_api->get_language` its language; files are real, through base's disks, registered folders and libraries among them.
- **Requests to the system** reach none. The cursor, its visibility and text input are recorded and read back. A cursor lock reads locked from the next frame, and nothing releases it but the game and a focus loss a test injects. `open_url`, `vibrate`, rumble and `set_keep_awake` do nothing. Suspend, resume and low memory come only by injection.

### Headless gfx

- **Resources** are decoded by the registered decoders, on the web the browser's, placed and laid out as builtin's, so sizes, states, sprites' placements, fonts' metrics and texts' layouts are the same, and a corrupt file fails the same. They are READY at the next frame, window or not, so a server's meshes give bounds and picks. The data is freed where builtin frees it: no copy is kept. A texture that follows the screen's size reads `{0, 0}` until there is a screen.
- **Shaders and pipelines** are READY once preprocessed and reflected, those errors logged as builtin's. What only the GPU refuses passes: a WGSL type error, a texture past the device's limits.
- **Draws,** dispatches and passes are checked as builtin's, in base, with the same errors, counted as builtin's where profiling is on, and then dropped. Scene's inspection hook sees the same draws.
- **Readback** is checked as builtin's. A good one gives a handle that is PENDING until the frame's present and then FAILED, with nothing logged; a refused one gives 0. `gfx_api->read_frame` gives 0 at once, and there the reason is logged, since a tool or a screenshot button may ask on a server.
- **Device facts:** every format is supported, indirect buffers too; the screen's format is RGBA8_SRGB, NONE until there is a target; the vendor and the name are "".
- **Device loss** never comes by itself. `gfx_api->lose_device` is honoured at the next frame, as on builtin: that frame renders nothing, the resources are lost and reload, and the ids' loaders run again.
- **Under builtin platform** a real window opens and headless gfx never draws into it. Its `present_window` returns false, since nothing was presented, so under `cog_run` on Linux and Windows the loop sleeps after it until the next frame has something to do: it renders once as an update falls due, and once more as that update ends where it outlasts the frame.

### Headless audio

- **Voices** start, loop, pause, fade and end as builtin's, and nothing is mixed. Once a frame, in its lifetime's `frame`, the queued calls are applied, then every voice moves on by the `platform_api->loop_time` that passed, at 48 000 mix frames a second, what is left of a mix frame carried over. So a voice ends on the mix frame builtin's would. Under headless platform that is a fixed step a frame, under builtin's real time; suspended time does not count, nor does the time the loop is paused, and a step moves them by its updates' length. A frame in which less than a mix frame has passed, as every one while the app is suspended, moves nothing on, and the calls wait for the next that does, as builtin's wait while suspended.
- **Sounds** are decoded for their length, state and failure, then their samples are freed. A streamed one is opened for its length, so an error midway through its file, which builtin finds as it plays, is not found. They go through the registered decoders as builtin's do, so on the web the browser decodes them.
- **Pan, position, the listener and volumes** are checked and recorded as builtin's.
- It opens no output and logs no warning for having none; `audio_api->has_output` reads false. `cog_test_desc.no_audio` changes nothing, and `audio_api->test_render` logs an error and gives 0.

### Headless network

- **Always offline:** nothing is sent, ever, so no test of a game's reaches a server by mistake. A request sent is PENDING until the next frame and then FAILED; a WebSocket opened is CONNECTING until the next frame and then CLOSED, with code 1006. It is the same each run, and nothing is logged.
- **What a call refuses** it refuses as builtin does, through `base/`, with the same last errors.
- **A test that wants answers** wraps it with an API constructor of its own (see Testing). It has no scripted answers.
- **A dedicated server uses builtin network,** which needs no window and no GPU, beside headless platform, gfx and audio.

## Resources

Every resource (buffer, texture, sampler, shader, pipeline, sprite, sound and so on) is created into a handle that exists before it does.

- **Managed:** the resource of an id, a name the game chooses, usually a path. An id gets its handle the first time it is used and keeps it for the life of the process. The engine loads, shares, unloads and recovers the resource.
- **Unmanaged:** a resource created into a handle from `core_api->new_resource_id`. The game destroys it, and recovers it itself after device loss.

Getting and loading:

- `gfx_api->texture_get(id)`, `audio_api->sound_get(id)` and the other gets give an id's handle at once, and start loading the id if it is not loaded. A get that starts the load holds the id as one `core_api->resources_load` would; a get of an id already loaded or loading adds nothing. A get returns 0 only when the id already holds a resource of another type. So a game names what it uses, and never waits for a load or stores a handle itself.
- `core_api->resources_load` loads ids ahead of their use, such as a level's assets behind a loading screen, and `core_api->resources_unload` releases them. Ids are names chosen by the game, not necessarily paths.
- `core_api->resource_id(id)` gives an id's handle without loading anything, for a loader creating under a sub-id.
- Using a resource before it is ready is never an error. A draw that needs it, through its mesh, material, bindings or pipeline, is skipped, but for a texture of a `lit` or `unlit` material that failed, drawn as its slot's default (see Materials, in Scene), so an entity given a sprite still loading is in its world but draws nothing until the sprite is ready. A voice played before its sound is ready starts once the sound is. Creates that take other resources wait for them: an insert into an atlas, a material from a shader, a pipeline, a flipbook from its frames. Queries give empty values until it is ready. A resource that fails is logged once, when it fails.
- Every call works in `main()` after the composition and before `cog_run` too, so a game can name its resources while it sets up.
- Ids starting with `cog:` are reserved for embedded resources: built into the engine and always loaded. Each is created by a loader of its own, which no pattern replaces, so device loss reloads it into the same handle as any id. They are default textures and samplers, a white sprite, the built-in scene shaders, a default material, basic meshes (quad, plane, cube, sphere) and a default font. The full list is in api.md. The default font alone is there only where it is registered (see Fonts, in Graphics).
- `core_api->get_resource_state` gives one id's state, for example to start a level once its ids are ready, or to notice that one failed. A `cog:` id reads READY always, since it is always loaded, though what it holds may be pending: before there is a device, or while a device loss reloads it. Its own state is read through its handle instead, as with `gfx_api->font_get_state`.
- `core_api->on_resource_progress` is an event with one overall progress value for everything in flight, dependencies included: what is done, ready or failed, over what has started since loading began, each id, each piece of a loader's work (see below) and each resource an id creates counting as one, so a large file moves it as it arrives, and it steps back as more start. It fires once per update while loading, then once with `loading` false. A game shows its loading screen from it.

Loaders:

- Loaders are registered by pattern with `core_api->loader_register(pattern, flags, fn, payload)`, in core's api since what they make is core's resources, from any thread at any time once core is registered, before `cog_run` or after. Each builtin's register function registers its own file types, so it comes after core's, and a module left out registers none (see Composition, in Plugins). A pattern is a path in which `*` matches any characters, including `/`. When several patterns match an id, the most specific one wins: the one with the most literal characters. So a game can choose loaders by extension, folder, prefix or exact name:

| Pattern | Matches |
|---|---|
| `*.png` | every PNG |
| `levels/*.json` | maps, while other JSON files go elsewhere |
| `*.json` | all other JSON, such as configs |
| `ui/logo.png` | one file with its own treatment |
| `gen/noise_*` | generated resources, registered with no flags |
| `*` | everything no other pattern matches |

- With the built-in `*` loader removed, an id that no pattern matches fails, and is logged.
- Patterns are matched once, when a request starts. Two patterns with the same number of literal characters that both match an id are ambiguous; this is logged, and the later registration wins.
- With `COG_LOADER_READ_FILE`, the engine treats the id as a path, reads the file first and passes its bytes to the loader, valid until the id's work has ended, and closes the file then; if the file is missing, the read fails or the id is no valid path, such as one containing `..`, the id fails without calling the loader, logged with the id. With `COG_LOADER_READ_TRAITS` it reads the file's traits too (see A file's traits, below). With no flags, the loader gets no file and no read is made, for generated resources such as a noise texture with an id like `gen/noise_256`. Waiting for the file blocks no thread: the request stays pending as a background job item, under the background budget.
- A loader is called with the id's handle and creates the id's resource into it. It runs as a background job item under the background budget, and returns nothing: the id is done once the loader, and every read, wait and piece it started, have returned, and ready once everything it created is ready.
- A loader that needs another file reads it with `fs_api->resource_read(res, path, fn, payload)`, and `fn` does the rest: it gets the bytes, valid until the work begun from there has ended, or the file's not-found or failed state, and creates, reads on or fails the id. `fn` runs under the background budget, as the loader does. Reads started from `fn` count for the id too. A read from anywhere but its id's loader, its callbacks or its pieces, or of a path containing `..`, does nothing and sets the last error. A loader that needs other resources gets them, which loads them as its dependencies, and its creates wait for them; one that needs what is inside them waits for them (below).
- A loader that needs what is inside another resource, and not only its handle, as the loader of a prefab's file needs the prefab it copies in, waits with `core_api->resources_wait(res, ids, count, fn, payload)`, as it reads a file with `fs_api->resource_read`. `fn` runs once, as a background job item under the background budget, when each of the ids has its own resource made or has failed, and is told which failed; it creates, reads on, waits again or fails the id, which stays pending meanwhile. Decided in [prefab: a file of its own, in JSON, what it holds and how it is read](https://github.com/dvoyni/cog/issues/2149).
  - It waits for the resource itself and not for what that waits for: a prefab whose meshes are pending, as in a run with no window, holds nothing up. An id whose work ends with nothing in its own handle, as a container's may, counts as failed.
  - The resource may be there a moment before its id is READY, so `fn` reads it by its handle, as `core_api->resource_object` does: a call that gives contents only once the id is READY, such as `core_api->data_get`, may still give none. What a resource has only once it is ready, as a shader has its reflection once it has compiled, `fn` gets by waiting again for the same ids until it is there: a wait begun in `fn` first looks in the next round of background items, a frame later in single-thread mode, so that waiting so blocks nothing.
  - The ids become dependencies of the one being loaded, held as those a loader gets are, and two that wait for each other, or one for itself, fail as any cycle does (Sharing and lifetime, below): the wait that would close it fails its id, whose `fn` is still called, and the other is told that this one failed. A sub-id of the loading id is no exception, since its own work would never end.
  - It works with no worker threads, as on the web, and inside a reload, which loads and holds nothing anew: an id the first load did not keep counts as failed. A wait from anywhere but its id's loader, its callbacks or its pieces does nothing and sets the last error.
- Unloading an id while its file or one of its reads is pending closes the read, and while it waits for other resources drops the wait: neither its loader nor its callback is called, so a callback's payload holds nothing that only the callback would free.
- **A loader's work in pieces:** a loader with much to do, as a model's, splits it with `core_api->resource_run(res, fn, payload, count)`, which calls `fn` once for each index, 0 to `count - 1`, as background job items, so natively on the workers at once and on the web within the background budget of a frame. Decided in [gltf: a large file loaded without a hitch, on the web above all](https://github.com/dvoyni/cog/issues/2136).
  - It is called from the id's loader, from the callback of one of its reads or waits, or from another piece; from anywhere else it does nothing and sets the last error. The pieces run in any order and at once, and the id is done once all its work is.
  - A piece creates, reads files, waits, splits its own work or fails the id, as the loader may. Once a piece fails the id, or the id is unloaded, the pieces not started are dropped, and nothing is left of it.
  - The file's bytes, given to the loader or to a read's callback, stay valid until the work begun from there has ended, and not only during the call. What the pieces share, such as the JSON read by the first, lies in memory from `core_api->resource_alloc(res, size)`, zeroed, which core frees once the id's work has ended, done, failed or unloaded, after the last piece running has returned: no piece can know that it is the last, and a dropped one is never called.
  - A piece that has started is not interrupted, so a loader cuts its work small: one mesh, one image. In single-thread mode the pieces of all ids take their turns in the frame's budget.
- A loader that finds its data wrong fails the id with `core_api->resource_fail(res, reason)`, which logs the reason with the id. An id whose work ends without creating anything under it fails the same way.
- A file holding many resources, such as a glTF model or a sprite sheet, is a container. Its loader creates each of them, in one call or in pieces, into the handle of a sub-id, `core_api->resource_id("<id>#<label>")`, such as `hero.glb#mesh/3/0` or `run.png#frame/3`. A sub-id's id is the part before its first `#`, so an id of its own holds no `#`. Sub-ids belong to their id: they load, unload, fail and reload with it, and getting or loading a sub-id loads its id. A loader creates only into its id's handle and its sub-ids', never an unmanaged resource, which would outlive the id.
- Registering a loader replaces the previous one for the same pattern; NULL removes it. Built-in loaders are ordinary registrations, so a game overrides them for all files with the same pattern, or for some files with a more specific one.

Built-in loaders, all reading their file, each registered by its module's register function, so a composition without the module has none of its loaders (Plugins): gfx's for textures, shaders, fonts and buffers, audio's for sounds, localization's for string tables, and core's for CPU data; a prefab's is registered by `cog_prefab_loader_register`, apart from ecs's own; a material's and a model's, which `cog_plugin_register_builtins` leaves out, by `cog_material_loader_register` and `cog_gltf_loader_register`; and a terrain's with its module, by `cog_terrain_builtin_register`:

| Pattern | Resource | Get |
|---|---|---|
| `*.png`, `*.jpg`, `*.jpeg`, `*.webp` | texture, decoded, with a full mip chain | `gfx_api->texture_get` |
| `*.ktx2` | texture, its blocks as they are, with the mips in the file | `gfx_api->texture_get` |
| `*.opus`, `*.ogg`, `*.mp3`, `*.wav` | sound; streamed if longer than `COG_SOUND_STREAM_SECONDS` (10 s) | `audio_api->sound_get` |
| `*.wgsl` | shader | `gfx_api->shader_get` |
| `*.ttf`, `*.otf` | font, SDF unless its traits say otherwise | `gfx_api->font_get` |
| `*.bin` | GPU buffer with every usage | `gfx_api->buffer_get` |
| `*.strings.json` | string table, a file's translations (see Localization) | none: `localization_api->load_translations` loads it |
| `*.prefab.json` | prefab, a set of entities (see A prefab's file, in ECS) | `ecs_api->prefab_get` |
| `*.glb`, `*.gltf` | a model: a prefab, with its meshes, materials, images, skeletons, skins and motions under sub-ids (see Models) | `ecs_api->prefab_get` |
| `*.material.json` | material, with the textures and samplers that are its own under sub-ids (see Materials, in Scene) | `scene_api->material_get` |
| `*.terrain.json` | terrain, with its heights and splat maps read beside it (see Terrain) | `terrain_api->get` |
| `*` (anything else) | CPU data: the file's bytes kept in memory | `core_api->data_get` |

- **A pattern chooses the resource, not the format:** textures and sounds are read by the registered decoders, by their bytes, so any image format loads under any of the image patterns, and any sound's under the sounds'. Every texture loader makes an sRGB one, unless its traits say otherwise.
- **A container of another format,** where one file holds many resources, has a loader of the game's own, which creates them under sub-ids as the loader of models does, by the same public calls.

A file's traits:

- **A file may have traits:** one optional JSON file beside it, its name with `.traits` after it, that says how it is to be loaded. `rock_normal.png.traits` holding `{"linear": true}` makes the texture data and not colour, with no loader of the game's own. Decided in [core: a file's settings in an optional `.info` beside it, and a resource set's own](https://github.com/dvoyni/cog/issues/2183).

| File | Trait | Values | Left out |
|---|---|---|---|
| image as a texture | `linear` | `true`, `false` | `false`, sRGB |
| image as a texture | `mips` | `true`, `false` | `true`, the full chain; a KTX2 keeps the mips it holds either way |
| image as a sprite | `scale` | a number, 0 or more | 1 |
| image as a sprite | `pivot` | `[x, y]`, as `cog_gfx_sprite_desc`'s | the centre |
| image as a sprite | `nine_slice` | `[left, top, right, bottom]`, design pixels | none |
| image as a sprite | `wrap` | `true`, `false` | `false` |
| font | `rendering` | `"sdf"`, `"bitmap"`, `"pixel"` | `"sdf"` |
| font | `raster_size`, `max_outline` | numbers, as `cog_gfx_font_desc`'s | its defaults |
| sound | `stream` | `true`, `false` | by its length, `COG_SOUND_STREAM_SECONDS` |
| model | `light_scale` | a number, 0 or more: what the file's lights' intensities are multiplied by | 1/683 (see Lights and cameras, in Models) |
| model | `materials` | an object of its materials' names, each the keys of a material's file, or the id of one | the file's own (see A shader of the game's own, in Models) |
| model | `motions_only` | `true`, `false`: its skeletons and motions alone are loaded | `false` (see Skeletons, skins and clips, in Models) |
| any | `game` | whatever the game puts there | nothing |

- **Only a loader registered with `COG_LOADER_READ_TRAITS` has them looked for:** cog's for images, fonts, sounds and models, and not its shaders', buffers', string files' or `*`. Core reads both files, asking for them at once, and gives the loader the bytes of each. Each goes through the file space by itself, so either may come from another mount, and a mod may bring one alone. A reload reads both again.
- **The same from code as from a file:** each create call takes a desc, NULL or all zeros meaning the defaults, and cog's loader fills that desc from the traits and makes the call a game would. The readers, `gfx_api->image_read_traits`, `gfx_api->sprite_read_traits`, `gfx_api->font_read_traits` and `audio_api->sound_read_traits`, are public, so a game's loader reads traits as cog's do, and a sprite's, which no loader of cog's makes, those of a file it reads with `fs_api->resource_read` included.
- **A game's own** traits lie in one object under `"game"`, which cog skips whatever it holds, and are read with the JSON reader by a loader of the game's.
- **No traits are no error:** a file that is not there logs nothing, and the defaults stand. One that cannot be read, is no JSON or holds a wrong value fails the id, logged with the traits' path and, for JSON, the line, since a normal map quietly loaded as colour would be worse. A key cog does not know is a warning with its line, and the rest is read. A sprite's traits, `scale`, `pivot`, `nine_slice` and `wrap`, are no mistake in a texture's, `linear` and `mips`, nor a texture's in a sprite's: one file may be both, and each reader skips the other's silently.
- **What looking costs:** in a pack, a lookup. On the web a file in no pack costs one more request, which is answered with a 404 where it has no traits, and which the browser writes to its console by itself. So a web game ships its images, fonts, sounds and models in a pack.
- **What has none:** an image packed inside another file, such as a `.glb`, whose loader fills the desc by itself. A sampler is no trait, since a material names it, and there are no traits for a whole folder. A material's file and a terrain's say of themselves what they are, and a terrain's heights and splat maps are data by what they are, so none of these has any.

Sharing and lifetime:

- Loading an id that is already loaded or in flight only increments its reference count; the loader runs once.
- Unloading an id that is not loaded is an error: it does nothing, and sets the last error (see Errors).
- When the count reaches 0, the id's resource and its sub-ids' are destroyed. Their handles stay the ids': until they are loaded again, calls with them do nothing, and loading the id again fills the same handles. If that happens while the id's work is still running, what it creates is dropped.
- When an id fails, every resource it created is destroyed, its sub-ids' included, so a failed id leaves nothing half-loaded.
- An id is ready only once its work is done and every resource it created is ready, its sub-ids' included, such as a texture decoded or a shader compiled. If one of them fails, even after the work is done, the id fails.
- A loader may get or load the ids it depends on, from its call or from the callback of a read or a wait. The engine records each as a dependency of the id being loaded, once, whether it was loaded already or not, holding it for that id, and releases it when that id is unloaded, or when the loader unloads it; any other unload a loader makes is the game's. Two models sharing a texture share it this way: it stays while either holds it. The loader need not wait for a dependency: the handle comes at once, and the creates that take it wait for it. One that must see what is inside it asks for that with `core_api->resources_wait`, which makes it a dependency all the same. A loader's own sub-ids are not its dependencies: they load, unload and fail with its id anyway, so a container's loader getting one, such as `model.glb#mesh/3/0` to hand one of its resources to another, gets its handle and nothing more, and loading or unloading one there changes nothing. Cycles are not allowed: a dependency that would close one, an id getting itself included, fails the id that asked for it, and the cycle is logged.
- Creating into a handle that is neither the loading id's nor one of its sub-ids', or into one that already holds a resource outside its own reload, is an error: the create returns handle 0 (see Errors). Creating into a handle from `core_api->new_resource_id` makes an unmanaged resource.
- Handles are 64-bit ids that are never reused: an id keeps its handle, and an unmanaged resource's handle goes stale when it is destroyed, so a handle never reaches a different resource. Using a stale handle is a no-op: nothing is drawn or played, and the use is logged. Calls with the handle of an id that is not loaded, or of an unmanaged resource lost with the device, do nothing and are not logged, as with one still loading. Handle 0 is ignored silently (see Errors).
- A managed resource goes only when its id is unloaded: destroying it directly is an error, and does nothing (see Errors).

Reloading:

- The engine can request any loaded id again. Device loss does this, and hot reload of changed files can later.
- The loader is called with the same handle, so the handles the game stored stay valid with nothing to match. It receives `reload` true, and must then not write game state: the handles are already known, and update may be reading them at the same time.
- During a reload, a create into a handle whose resource is still alive, such as a sound after device loss, keeps it and drops the new data, but for a terrain, whose file is read anew (see A terrain, in Terrain). Only lost resources are made again, and lost pixels: a sprite's insert during a reload after a loss refills the kept sprite. Dependencies got, loaded or unloaded during a reload do not change reference counts: the reload holds what its id held already.
- A reload that does not create an id it created before, or creates it with another type, logs an error, and that resource fails.
- A reload makes a resource as its loader makes it, so a loader must make the same resource every time: a generated texture, for example, seeds its own random numbers.
- A reload shows in `core_api->on_resource_progress` like any loading, so the game's loading screen covers it.

Device loss:

- When the GPU device is lost, for example when a mobile browser drops a background tab's GPU process, the engine creates a new device and requests again every loaded id that owns GPU objects. If no new device can be created, the engine logs the error and exits, as at startup (see Errors).
- The loss is taken as the next frame renders: that frame skips its submit and present, and renders nothing. The engine makes the new device on the old adapter, or on a new one if the old refuses, configures the window's surface or the test's offscreen target for it, makes its own objects again, and requests the ids again; updates keep running meanwhile. `gfx_api->on_lost` is called once, at the start of the next update, before the update callback.
- On the web the browser reports a loss through the device's `lost` promise, as when it drops a background tab's GPU process or the page's own script destroys the device; `platform_api->test_lose_device` destroys the device at the next frame. A browser's adapter gives one device only, so cog asks for a new adapter, then a device, each answered some frames later; until the new device comes, frames render nothing and uploads wait for it, as before the first, and the frame it comes in renders nothing either. A device cog destroys itself is let go at once, so its own report of that never reaches it. No new adapter or device stops the engine, as at startup.
- Unmanaged GPU resources are lost: until the game creates them again, calls with their handles do nothing. `gfx_api->on_lost` tells the game to create them again, into the same handles, so nothing holding them changes. A create into a lost resource's handle makes it again; once it is made, its handle holds a live resource, and another create into it fails as any does.
- A render target following the screen is lost like any: it no longer follows the screen until the game creates it again, and then it is made at the screen's size of that moment.
- A readback pending at the loss reads FAILED.
- A loss keeps what cog holds on the CPU: materials and their bindings, worlds and their components, animations' data, sounds, CPU data, atlas layouts, and fonts, which rasterize again. It loses what only the GPU held. A managed resource comes back as its loader makes it, without the changes made after loading: buffer and texture updates and the mips made from them, sprite and mesh updates, and anything the GPU wrote, such as a render target's contents or a compute pass's results. `gfx_api->on_lost` is where a game makes those changes again.
- An update to a resource that is still loading, or reloading after a loss, is held and applied after the loader's data, in order, so changes made again in `gfx_api->on_lost` are never overwritten by the reload.
- Atlases keep their layout and sprites, and their textures are made again, empty. A managed sprite's id is requested again like any id, and its insert refills the kept sprite's pixels rather than being dropped; an insert whose size differs from the kept sprite fails it, and is logged. Unmanaged sprites are the game's to refill from `gfx_api->on_lost`. Font atlases are refilled by their fonts.
- Scene's own GPU objects, which no id holds, come back by themselves before scene draws again: group 0's buffers and debug drawing's are made again, every chunk copied into the mirror again, the shaders' variants compiled again and the pipelines per material and pass made again on first use, as at start, and each camera's depth buffer as it draws. A mesh holding GPU buffers is lost like any resource, one whose create's buffers are still being made included, so a managed one, the embedded `cog:meshes/*` among them, comes back with its id, and an update to it waits for that reload. The glyphs' buffers go with the device, and a text's glyph mesh is built again in its handle once its font's glyphs are back, and until then the entities showing it draw nothing, so they never show part of them. Worlds, materials and their bindings stay as they were.

## Errors

A call that cannot do what it was asked never stops the game: it reports the error, and the game carries on. Debug and release builds behave the same; `COG_ASSERT` is the only difference between them.

At the call:

- A call that can fail at the call returns handle 0 or false: every create function, a get of an id holding a resource of another type, `audio_api->sound_play`, `gfx_api->read_texture` and `gfx_api->read_buffer` outside the render callback, `gfx_api->read_frame` on a worker or on headless gfx, and the file operations given a bad path, such as one containing `..`. Polling file handle 0 reads `COG_FILE_FAILED`, so code that only polls still works.
- A void call given bad arguments does nothing.
- Either way, `core_api->get_last_error` gives the reason: the calling thread's last error, or `""` if there was none. It stays until the same thread's next failing call; successful calls leave it. There are messages only, no error codes.
- Every call ignores handle 0 silently, as `free` ignores NULL, so a failed create does not turn every later call into another error.
- A bool that answers a question, such as `scene_api->raycast` hitting nothing or `core_api->mutex_try_lock` finding the mutex taken, is not an error.

Found later:

- Creation is queued, so some failures come after the handle was returned: a PNG or a sound that does not decode, a shader that does not compile, a format the device turns out not to support, GPU memory running out. The object then fails: it draws or plays nothing, and the reason is logged. No last error is set, since no call failed.
- Textures, sprites, fonts, shaders, pipelines and sounds tell it through their state functions, such as `gfx_api->texture_get_state`: pending, ready or failed. Handle 0 and stale handles read failed.
- An id fails when any object its loader created fails (see Resources).

Logging:

- Every error is logged at `COG_LOG_ERROR`, in every build. A message is one line of plain English. It starts with the call that failed and names what it was given, such as `fs_api->read: "../save.dat": paths may not contain ".."`; a failure found later starts with the id or path, such as `"ui/logo.png": texture: no registered decoder takes a PNG: call cog_decoder_register_png`.
- On iOS each line goes to stderr and to the unified log, which cuts a line past its limit of about 1 KB, so a longer one is whole on stderr alone (api.md, Logging). The unified log reads each entry's format from the executable's `__TEXT,__oslogstring` section, which Zig 0.17.1's linker merges into `__cstring`, so an executable it links, as `zig build examples` links cog's, gets no line into the unified log: only one linked by Apple's toolchain, as the zip's README line links a game, does.
- The system's own log, logcat in an Android app and the unified log on iOS, is platform's, `platform_api->log_write`, which core's default output writes each line through once platform is registered, the console still getting it but in an Android app; before then, as while the game composes, the line goes to the console alone.
- On Windows the console's line is written holding stdout's lock as well as stderr's. Windows' C runtime writes a stream with no buffer, as stderr is, and stdout where it is no console, in pieces, so without it a line and a game's `printf` on another thread, reaching one console or pipe, could split each other, as they cannot elsewhere.
- Each distinct error message is logged at most once a second. Repeats in between are counted and reported with the next one, as `(repeated 59 times)`. The last error is still set every time. Under `cog_test_run` the second is the steps' clock's, 60 steps at the default frame time, and what was counted before the run is forgotten as it starts; `core_api->get_time` stays the real clock.
- These mistakes are caught in every build:
  - using a stale resource handle, or a destroyed bus; a stale voice is not logged, since voices end by themselves;
  - creating into a handle that is not the loading id's or one of its sub-ids', or that already holds a resource, which returns 0;
  - two loader patterns matching an id equally well, where the later registration wins;
  - a dependency cycle, where the load that would close it fails;
  - gfx drawing outside the render callback, which does nothing;
  - waiting on a job whose items return false, which would hang the single-threaded web build, caught when the wait finds an item's false return before the job is done. In single-thread mode that wait returns with the job unfinished.
- An arena used by two threads at once is not caught.

Ending the process:

- Logging at `COG_LOG_FATAL` writes the message and then ends the process with `abort()`, whoever logs it, so a debugger or crash reporter catches it.
- Running out of memory is fatal: `core_api->alloc`, `core_api->realloc` and arenas never return NULL. A game replaces allocation by wrapping core's `alloc`, `realloc` and `free` in its composition, first thing in `main()`; cog and the C libraries compiled into it then allocate through its wrapper, while `wgpu-native` and the system's libraries keep their own. cog takes what the wrapper gives unchecked, so a wrapper giving memory of its own never returns NULL either: running out, it logs at `COG_LOG_FATAL`, as core's `alloc` does.
- `COG_ASSERT(cond)` logs the failed condition with its file and line at `COG_LOG_FATAL`. Like `assert`, it is compiled out when `NDEBUG` is defined. In the game's own code, the game's build decides; inside cog, it checks in the debug libraries and not in the release ones (see Build).
- If the engine cannot start or go on, because there is no GPU adapter or device, the window or its surface cannot be created, or a lost device cannot be recreated, it logs the reason at `COG_LOG_ERROR` and exits the process with code 1. On web, where a page cannot exit, it logs to the console and stops: `cog.js` calls into the game no more, and shows the page's failure message in the canvas's place. Having no audio output is not such a case: the game runs silent (see Audio).

Data:

- The files the engine decodes are trusted input. A file that is merely wrong fails as above, but a malformed or crafted one may crash a decoder: `stb_image`, `stb_vorbis`, miniaudio's MP3 and WAV decoders and `stb_truetype` are not hardened against them. On the web the browser's own decoders read images and sounds, and `stb_truetype` fonts alone. A model's structure is the one exception: it is checked whole before it is used, so a crafted one fails and never reads past its memory, but its images still go to the decoders (see What of a file is read, in Models). Mods and downloaded content are the game's to vet. Hardened decoders are on the Roadmap.

Version:

- `COG_VERSION` is the version of `cog.h`, as a number from `COG_VERSION_NUM(major, minor, patch)`, so it compares in `#if`. `core_api->get_version` gives the linked library's, for bindings that carry their own copy of the header. The engine logs its version when it starts.
- Until 1.0, a minor release may break the API; a patch release never does.

## Platform code

| Target | Window and input | Language |
|---|---|---|
| Windows | Win32 | C |
| Linux | X11 and Wayland, loaded at run time | C |
| macOS | Cocoa | C, and Objective-C for what talks to AppKit |
| iOS | UIKit | C, and Objective-C for what talks to UIKit and for miniaudio |
| Android | NativeActivity, through cog's subclass `CogActivity` | C, and one Java class |
| Web | Browser, through `cog.js` | C, and JavaScript in `cog.js` |

- **Wayland or X11:** chosen as the window first opens. Wayland is chosen when `WAYLAND_DISPLAY` is set, a compositor answers there offering xdg-shell and `fifo-v1`, which keeps frame pacing from blocking while a window is hidden, and the window can be decorated: server-side through `xdg-decoration` where it is offered, otherwise client-side through libdecor, loaded at run time like the other Wayland libraries, with its Cairo plugin or the GTK one where it is installed. A `libwayland-client.so.0` too old to have every function cog loads counts as no Wayland. Otherwise the window is X11's, XWayland included. With no X11 display to fall back to, since `DISPLAY` is unset or its display does not open, cog takes Wayland anyway where the compositor offers xdg-shell, paced by frame callbacks, and logs why once.
- **Objective-C on Apple:** only the code that talks to AppKit or UIKit is Objective-C: the window, the view that hosts the `CAMetalLayer`, macOS's text input client and iOS's hidden text field, the keys, read from AppKit's events as the main thread takes them, before AppKit sees them, and from UIKit's presses, input, the gamepads, through the GameController framework, iOS's audio session, through AVFoundation, the app and scene delegates, the display link, opening URLs, on iOS keep-awake and haptics, and `cog_run` with the delegate classes beside it. It sits in `.m` files with ARC, compiled by `zig cc` against Apple's SDK, so cog's Apple libraries build on a Mac, and it gives the rest of cog a C interface: gfx gets the `CAMetalLayer` as a `void *` and stays C. miniaudio's engine and devices must be compiled as Objective-C on iOS, so they compile from a `.m` file there, apart from its decoders, which stay C. On Apple platforms miniaudio is built with `MA_NO_RUNTIME_LINKING` and links CoreAudio and AudioToolbox, and on iOS AVFoundation, where the audio session is, since loading frameworks at run time may fail Apple's notarization.
- **Java on Android:** an IME types only into a View that gives it an input connection, which NativeActivity's view does not, and a callback when the insets change is an interface implementation, which JNI from C cannot make. So cog's NativeActivity subclass, `com.dvoyni.cog.CogActivity`, holds only the hidden text field with its watcher, showing and hiding the keyboard, the insets listener, and `onTrimMemory`, which NativeActivity does not forward; its natives, registered with `RegisterNatives`, hand what it learns to C. The game's manifest names it.
- **Binding and calling it:** at the first `ANativeActivity_onCreate` in the process, on the UI thread, cog finds `CogActivity` through the activity's class loader, since `FindClass` on a thread of cog's own sees only the system's classes, checks that the activity is one, and registers the natives of the table in `src/platform/builtin/android/activity.c`, where each native, the text field's and the insets listener's among them, is a row: once per process, whatever activities Android makes again, so a check that the binding happened once covers every native. cog calls the class through JNI from any thread, on the activity alive: each `onCreate` makes its activity the one alive and its `onDestroy` lets it go, under the lock each call holds, so no call reaches an activity after its `onDestroy`, and a thread the VM does not know, such as a job worker, is attached for the call alone. A method cog calls posts its work to the UI thread and never waits for it, since that thread's `onDestroy` waits for the call. Android sets the activity's `isDestroyed()` as it starts destroying it, before NativeActivity's `onDestroy` reaches cog, so a call in between finds it destroying.
- **C through JNI on Android:** everything else, network's `HttpsURLConnection` and `SSLSocket` among it, on threads of cog's own (see Network). Orientation and fullscreen run on the UI thread through a pipe on its looper; low memory comes from NativeActivity's own `onLowMemory` up to API 33, and from API 34, which never calls it, from `onTrimMemory` at `TRIM_MEMORY_BACKGROUND` and above, which `CogActivity` forwards, since the only other level that still comes, `TRIM_MEMORY_UI_HIDDEN`, is the stop's; key labels, the display's size and its refresh rate are read through JNI.
- **Without `CogActivity`:** a manifest that names the framework's NativeActivity still runs. cog logs it once at start, and typed text, safe-area changes, opening URLs, vibrating and low memory from API 34 do not work.
- **The dex:** `src/platform/builtin/android/CogActivity.java` with its `classes.dex` committed beside it, which the Android zips carry. `zig build dex` rebuilds the dex with `tools/dex/dex.c`: `javac --release 11` of JDK 25 against API 35's `android.jar`, then d8 of build-tools 37.0.0 at a minimum of API 29. Each is pinned, since d8 writes its version into the dex and JDKs order some bytecode differently, so it refuses another JDK, naming the pinned one, and where the JDK, the SDK, `android.jar` or d8 is missing it says what to install. The SDK is the one `ANDROID_HOME`, then `ANDROID_SDK_ROOT`, names, and the JDK `JAVA_HOME`'s, else `PATH`'s. CI's Linux job rebuilds it and fails where it differs from the committed one, so cog's build and a game's need no JDK.

## External libraries

On web the browser provides everything but fonts and the unpacking of models, reached through `cog.js` glue.

| Used by | Native | How it is linked | Web |
|---|---|---|---|
| gfx | `wgpu-native` | Prebuilt static library per target, inside cog's libraries | Browser WebGPU |
| audio | miniaudio | Compiled from source into cog | WebAudio |
| decoders, images | libwebp, its decoder alone, with the SIMD every CPU of its target has, SSE2 or NEON; `stb_image`, once for PNG and once for JPEG | Compiled from source into cog, each linked only where the game registers it | Browser (`createImageBitmap`) |
| decoders, sounds | libopus, its decoder alone, behind an Ogg reader of cog's own; `stb_vorbis`; miniaudio's MP3 and WAV decoders, each apart | Compiled from source into cog, each linked only where the game registers it | Browser: `decodeAudioData` for decoded sounds, WebCodecs' `AudioDecoder` for streamed ones |
| gfx (`gfx_capture`, an agent's picture) | `stb_image_write`, its PNG writer alone | Compiled from source into cog, linked only with the tool | None: no agent reaches a page |
| gfx (fonts) | `stb_truetype` | Compiled from source into cog | The same, compiled into `game.wasm` |
| the loader of models | meshoptimizer, its unpacking of vertices and indices and its tangents alone, C++ that needs no C++ library | Compiled from source into cog, linked only where the game registers the loader | The same, compiled into `game.wasm` |
| network | The system's own client: WinHTTP, `NSURLSession`, `HttpsURLConnection` and `SSLSocket`, or libcurl | The system's library; libcurl loaded at run time | `fetch` and `WebSocket` |

## Build

Zig builds cog into libraries for every target, and a game links them with its own toolchain, but for a game in Zig, whose own build builds cog from source (see A game in Zig).

- **Language:** the engine is written in C23, with Objective-C for the code that talks to AppKit and UIKit and one Java class on Android (see Platform code). The public headers, `cog.h` and the headers under `include/cog/` it includes, are plain C11 inside `extern "C"`, so C and C++ games include them, and games in any language that binds to C can use them.
- **Flags and kinds:** in the public headers a set of bits, whose values are combined with `|`, is a `uint32_t`, a `uint64_t` once it outgrows 32 bits, with a `#define`d constant for each bit, `(1u << n)`, and for each mask made of them, never an enum, since a C11 enum constant is an `int` and cannot hold bit 31. A kind, whose values are picked one at a time, is an enum.
- **Inline functions** in the public headers translate to Zig, which `zig build check-headers` checks, so a Zig game can call them. The known trap is a `for` with neither a condition nor a step, such as `for (const char *at = *text;;)`: the translator drops the variable it declares, and Zig then refuses the whole translated file, whether the function is used or not. Such a loop's variable is declared before it. Any other `for` that declares one translates.
- **Toolchain:** Zig (`zig cc` and `build.zig`) is cog's compiler and build system for all targets. Zig is used only for building, not as an engine language: cog itself stays C, and the only Zig beside its build and the check of the headers' translation is the binding for games in Zig. A game's own build does not need Zig, unless the game is written in it.
- **Zig version:** exactly 0.17.1. The minimum in `build.zig.zon` is only advisory, and each of Zig's last four minor releases broke build scripts, so `build.zig` checks the version at compile time and CI installs the same one. Upgrading Zig is a change of its own, with the build migration it needs. Zig 0.18 removes `b.addTranslateC`, with which the build translates the headers for a game in Zig, so moving to the `translate-c` package in its place belongs to the next upgrade.
- **Options:** Zig's own `-Dtarget`, one target per run; when the triple leaves out an OS version, cog fills in the oldest one in Targets below, since Zig's defaults are newer. Zig's own `-Doptimize`. `-Dsingle-thread` builds cog in single-thread mode natively, to run and debug the web's job behaviour; the web build always is. `-Dkeep-function-names` keeps the function names in the release libraries, for desktop profilers (see Profiling); the zips are built without it. Profiling itself has no option of cog's: `-Dprofiling`, as `-Dmcp`, is the release game's, `wickwalk`, and the `characters` example takes it too.
- **SDKs:** on a Mac, the build finds Apple's SDK with `xcrun` and writes the libc file iOS needs itself; `-Dsdk` names another SDK. Of Android's NDK only the sysroot is used, found through `-Dndk`, then `ANDROID_NDK_HOME`, then `ANDROID_NDK_ROOT`. Neither is committed, and a missing one fails with a message saying what to install or pass: Apple's SDK at configure time, and the NDK in the first thing built with it, so `zig build check-zig`, which checks nothing for Android without it, can say so and pass (see Testing).
- **Cross-compiled:** cog's libraries for all targets build from one Mac. From Linux or Windows, all but the Apple targets build, since Apple's SDK may be used on Apple hardware only, so those are built on a Mac, and a release's on CI's macOS runner. A game links for macOS on any host with `zig cc`: against `libcog.dylib` alone, or against `libcog.a` with the framework stubs in cog's macOS zip, our own text files listing the symbols and Objective-C classes it needs from Apple's frameworks. A game's iOS build needs a Mac.
- **Windows ABI:** `zig cc` targets the GNU ABI on Windows by default, so cog's Windows libraries have it and link a GNU build of `wgpu-native`. The DLL works from any toolchain through its import library, MSVC included, since both use the UCRT; the static library works only from MinGW-ABI toolchains such as `zig cc`, MinGW gcc and llvm-mingw. Upstream's releases have a GNU `wgpu-native` for x86_64 only; arm64 has only an MSVC build, which `zig cc` cannot link, so our fork's CI adds an `aarch64-pc-windows-gnullvm` build (see Targets).
- **Web:** Zig compiles cog straight to `wasm32`, without Emscripten. `cog.js` is our own glue: it implements the part of `webgpu.h` that gfx uses on top of the browser's WebGPU, plus input, file loading, decoding and WebAudio. cog is built with WebAssembly's 128-bit SIMD, which every browser with WebGPU has; a game's own code may be built with it or without.
- **Web libc:** the web build targets `wasm32-wasi` and uses wasi-libc, which ships with Zig 0.17, for `malloc`, string and math functions. A web game must not call file or console functions such as `printf`, so the linker drops them and the module imports nothing from WASI. With Zig 0.17.1 a release build imports nothing from WASI; a debug build does, through the undefined-behaviour sanitizer's runtime and the stack protector, unless built with `-fsanitize-trap=undefined` and `-fno-stack-protector`, as cog's debug library is and a game's debug build must be. A test program, built as a game, prints with stdio and reads its arguments through WASI, whose few calls its page stands in for (see Testing). Zig 0.18 drops wasi-libc, so cog stays on Zig 0.17.x until an upgrade worth having needs `wasm32-freestanding` with our own minimal libc.
- **No Rust toolchain:** cog's build fetches prebuilt `wgpu-native` static libraries lazily from our fork's release zips, only its target's own and always the release build. Each must match its target exactly: CPU, OS and, on Windows, the ABI. Rust is needed only to build one for a target that has no prebuilt release.

### Targets

| Platform | CPUs | Oldest | Notes |
|---|---|---|---|
| Windows | x86_64, arm64 | Windows 10 | GNU ABI throughout. arm64 comes from an `aarch64-pc-windows-gnullvm` build of `wgpu-native` in our fork's CI; if that cannot be built, arm64 waits for a later release, and Windows on Arm runs the x64 build under emulation meanwhile |
| Linux | x86_64, arm64 | glibc 2.28 | `wgpu-native`'s own floor |
| macOS | arm64 | macOS 13 | Intel Macs may come in a later release |
| iOS | arm64, and the arm64 Simulator | iOS 15 | The Simulator has a zip of its own |
| Android | arm64, x86_64 | API 29, Android 10 | Vulkan only: no GLES and no 32-bit. Without Vulkan, cog fails to start and logs why |
| Web | wasm32 | Browsers that ship WebGPU by default | Chrome and Edge 113+ on Windows, macOS and ChromeOS; Chrome 121+ on Android; Safari 26+ on macOS and iOS; Firefox 141+ on Windows and 145+ on Apple-silicon Macs. On Linux, only where Chrome enables WebGPU itself |

- `cogtool` is built for the desktop hosts: macOS arm64, Windows x86_64 and arm64, and Linux x86_64 and arm64.

### Libraries

- **Kinds:** every target gets cog as a static library, `libcog.a`. Windows, Linux, macOS and Android also get a dynamic one: `cog.dll` with its import library, `libcog.so` or `libcog.dylib`. iOS takes a dynamic library only as a signed framework inside the app, and the web build has no dynamic linking, so those two get the static library only.
- **Contents:** both hold cog, its vendored libraries and `wgpu-native`, so a game links one library and its system libraries. The vendored libraries are compiled with internal linkage, and those of several files, libwebp, libopus, meshoptimizer and Linux's Wayland protocols' code, under names of cog's own, so a game with its own `stb_image`, miniaudio, libwebp, libopus, meshoptimizer or Wayland protocols does not clash with cog's.
- **Exports:** the dynamic library exports cog's plain exports only (see Plugins), and the entry points below. Each carries `COG_API`, and on Linux and Android a version script hides `wgpu-native`'s symbols. Zig's Mach-O linker ignores export lists, so `libcog.dylib` exports `wgpu-native`'s symbols too, which is harmless under macOS's two-level namespace.
- **Debug and release:** each target's libraries come in both. Debug is Zig's Debug mode: no optimization, debug info, `COG_ASSERT` checking, and undefined-behaviour checks in trap mode, which needs no runtime inside a library that another toolchain links. Release is ReleaseFast natively and ReleaseSmall on the web, where download size counts, without debug info or, unless built with `-Dkeep-function-names`, local function names. Both link `wgpu-native`'s release build.
- **Published:** CI packs each target and build into a zip, `cog-<version>-<target>-<debug|release>.zip`, `<target>` naming the OS and CPU as `wgpu-native`'s zips do: `macos-aarch64`, `ios-aarch64`, `ios-aarch64-simulator`, `linux-x86_64`, `linux-aarch64`, `windows-x86_64`, `windows-aarch64`, `android-aarch64`, `android-x86_64` and `web-wasm32`. It holds `include/` with `cog.h` and the headers under `include/cog/` and `include/cog/plugins/`, `lib/` with both kinds of library, `cog.js` on the web, `classes.dex` on Android, the framework stubs in `stubs/` on macOS, `NOTICES.txt` with the licences of everything inside, and a README with the target's link line. The zips do not carry the binding for Zig, since a game in Zig takes cog from source. `cogtool`, which writes packs and bundles games, comes in a zip of its own for each desktop host, `cog-tools-<version>-<host>.zip`, whose `NOTICES.txt` holds cog's licence and the notices of the stb libraries inside it. Each `v*` tag publishes the zips as a GitHub release, and every CI run uploads them as workflow artifacts.

| Platform | A game ships |
|---|---|
| Windows, Linux, macOS | Its executable, with `libcog.a` linked in, or with `cog.dll`, `libcog.so` or `libcog.dylib` beside it |
| iOS | Its executable, with `libcog.a` linked in |
| Android | Its shared library, with `libcog.a` linked in, or with `libcog.so` beside it |
| Web | `game.wasm` (game + `libcog.a`) + `cog.js` |

### Entry points

- On every target the game writes `main()`, which sets its callbacks and calls `cog_run()`. On desktop and iOS the C runtime calls `main()`.
- On Android, the manifest names cog's `CogActivity`, which loads the game's shared library by the name in the manifest and calls cog's `ANativeActivity_onCreate`, which runs `main()` on a thread of its own, since NativeActivity's callbacks run on the UI thread and must return quickly. With `libcog.so` beside the game's library, `libcog.so` exports `ANativeActivity_onCreate` and `CogActivity`'s native methods too, and cog finds the game's `main` with `dlsym` in the game's library, which must export it; with `libcog.a` linked in, cog links `main` itself. The thread running `main()` is the engine's main thread: it has its own `ALooper` and stays attached to the Java VM. Android never unloads the library, so a later `ANativeActivity_onCreate`, for an activity Android makes again, starts no second `main()`.
- On iOS `cog_run` calls `UIApplicationMain` with cog's app delegate, `CogApplicationDelegate`, by name, and the process's own arguments, from `_NSGetArgc` and `_NSGetArgv`, and never returns. cog uses UIKit's scene life cycle, which Apple requires of apps built with the SDKs after iOS 26's: a scene delegate, `CogSceneDelegate`, beside the app delegate, named in the bundle's scene manifest. The loop starts as UIKit connects the scene, so a window setter called in `main()` opens the window at the first frame.
- On web, the page loads `cog.js` as a module and calls its `run({ canvas, wasmUrl, failureMessage, imports })` with its canvas, the window, the URL of `game.wasm` and, if it has one, the element shown in the canvas's place when the engine fails, as without WebGPU; without one, `cog.js` shows a line saying so. `imports`, if given, is a function called with one that gives the game's memory as bytes, and returns more import modules for `game.wasm` by name, beside `cog.js`'s own `cog`, for a game's own JavaScript or a test program's page. `run` fetches `game.wasm`, compiling it from an `ArrayBuffer` when the server does not send it as `application/wasm`, and instantiates it with `cog.js`'s imports, its clock from `performance.now()` and its console among them, never WASI's. It calls libc's `_initialize`, then cog's start export, `cog_web_start`, which calls `main()` and gives its exit code, through JSPI where the browser has it, so that `cog_test_run`'s steps can wait for frames (see Testing). Once `main()` has returned having called `cog_run`, `run` resolves and calls cog's frame export, `cog_web_frame`, on every animation frame until the game quits. A `main()` that returns without calling `cog_run`, as a test's does once `cog_test_run` returns, ends the game, and `run` resolves with its exit code; one that traps or throws rejects `run` with what it threw. A trap in a frame, such as `COG_LOG_FATAL`'s `abort()`, stops the frames as quitting does, logged to the console, and the page stays. Views of wasm memory are taken again after it grows. Clang names `main` after its signature on wasm, `__main_void` or `__main_argc_argv`, so a weak `__main_void` in cog passes the call on to the other. A web game links as a reactor, with `-mexec-model=reactor`.
- These entry points, the other exports `cog.js` calls, and the app and scene delegate classes that UIKit and AppKit look up by name are builtin platform's, and sit in the same object file as its `run` and `test_run`, each system's `run.c` or `run.m`, which its struct names; but for the web's `cog_web_start`, the `main` it calls and `cog_web_frame`, which builtin and headless platform share, in `src/platform/builtin/base/web/run.c`, a file each one's `test_run` names. `cog_run` itself sits in `src/platform/run.c` and reaches them only through the registry, so it brings none of them along; but a game composing builtin platform names `cog_platform_builtin_register`, through `cog_plugin_register_builtins` or directly, whose struct brings that object file in. So a static link brings them along with no flag and no extra header, and a game composing a platform of its own links none of them.

### Repository

- `CONTEXT.md`, at the root, is the glossary: the words the docs, code and tickets use for cog's parts, and those they avoid.
- `include/` holds `cog.h`, which includes the rest, `include/cog/plugins/` one header per api but core's, and `include/cog/` `core.h`, `plugin.h` for the registry, `decoder.h` for the decoders, `json.h` for the JSON reader and writer, `gltf.h` for the loader of models, `math.h` and `test.h`, each written by hand in its api.md section's order; the bodies of inline functions come after a header's declarations.
- `src/<module>/` holds core, platform, gfx, audio, ecs, scene, mesh_anim, terrain, ui, tween, storefront, network, localization and mcp, each the same shape: at its top `api.h`, how other modules reach its api, and in core, platform, gfx, audio, ecs and ui `mcp.c`, the module's tools for an agent, which reach their module through its api alone, so it is outside every implementation and serves each (see MCP), gfx's with its private header, `mcp.h`, and its encoder, `stb_image_write.c`; and beside them a folder per implementation of the api, `src/<module>/<implementation>/`, the builtin's `builtin/`; storefront's builtin is its `standalone/`, beside `steam/`. platform's holds its five apis, and its `api.h` reaches them all. An implementation's code is its own, sharing nothing with another but the api, and but for a builtin's `base/`: `src/<module>/builtin/base/`, with its OS folders and its private header `base.h`, holds the builtin's code that reaches no device, the one part of a builtin another implementation calls (see Headless). platform, gfx, audio and network have one, beside their `headless/`; network's holds what both refuse at a call, where a redirect leads, and the WebSocket's framing and limits. localization's `builtin/` holds Unicode CLDR's plural rules and number styles as tables, generated by a script kept in the repository and run by hand, and committed with the name of the release they came from, so cog's build needs nothing for them. core's top holds `builtin_mcp_tools.c`, `cog_plugin_register_builtin_mcp_tools` in an object file of its own, `builtins_3d.c`, `cog_plugin_register_builtins_3d` in one too, and three more, outside every implementation: the registry, `plugin.c` and `builtins.c`, which calls core's builtin by name through `core/builtin/core.h`, since it logs and locks before core is registered or where it never is; `promises.h`, the build's promise, which `api.h` includes; `metrics_stretch.c` with its private header, what gathers a stretch of frames' metrics for core's builtin and its tool alike; `traits.c`, behind `traits.h`, over core's api and the JSON reader, the reading that gfx's and audio's readers of a file's traits and the loader of models share (see A file's traits, in Resources); and `matrix_split.h`, over cog's math alone, a matrix split into a position, a rotation and a scale, the nearest for a skewed one, which the loader of models and mesh_anim share. scene's top holds `text_form.c`, behind `text_form.h`, over gfx's api and core's, how a prefab's file writes a text in place, which scene's and ui's components share (see A prefab's file); `material_form.c`, behind `material_form.h`, over the JSON reader and the apis of scene, gfx, ecs and core, the reading of a material's keys, and `material_parts.c`, behind `material_parts.h`, over the apis of gfx, fs and core, the loading and making of what they name, its shader, images and samplers, both of which the loader of materials' files and that of models share; `material_loader.c`, that loader with `cog_material_loader_register`, in an object file of its own, so a game that does not call it, nor the loader of models, carries none of the three; and three inline headers: two that scene's builtin and the reading of those keys share, `material_names.h`, what a material's features and vars are in its shader's reflection, and `linear_color.h`, a colour's channel made linear; and `vertex_format.h`, which scene's builtin and mesh_anim share, where a layout's attributes lie in a vertex and what a shader reads of them, whatever their formats. ecs's top holds `world_tree.c`, behind `world_tree.h`, over ecs's published storage and descriptions, a world's entities laid out as a tree in a save's order, which the writing of a world's save and ecs's tools share (see A world's save). The code that counts is core's builtin's, `src/core/builtin/metrics.c` with `metrics_memory.c`, for allocation, and `metrics_text.c`, which makes the text, and `cog_core_metrics_register` alone names it, apart from the functions that do nothing, which the builtin's struct names (see Profiling). platform's holds one more, `run.c`, the platform api's entry: `cog_run` and `cog_test_run`, which check the composition and call the registered platform's `run` and `test_run`. An implementation's code for one OS sits in its `<os>/` folder, such as `src/core/builtin/windows/`: `windows`, `linux`, `macos`, `ios`, `android` or `web`. Code for several sits in `posix/` (Linux, Android, macOS, iOS), `apple/` (macOS, iOS) or `native/` (all but the web), which the build adds to each of their targets. gfx's code over `webgpu.h`, which every system runs, the web through `cog.js`, sits in `src/gfx/builtin/` itself, behind its private header `gpu.h`, and each system's device gives the few calls that header asks of it. A file in one of them that only some of its systems build, such as `native/`'s gamepad mappings for Windows and Linux, names them in `build.zig`.
- `src/decoder/` holds the decoders, which are no module, having no api and no implementations: `decoder.c`, what is registered, the order it is asked in and the reads; `builtins.c`, `cog_decoder_register_builtins` in an object file of its own; `ktx2.c`, for every target; `image_headers.h`, the readers of a PNG's, a JPEG's and a WebP's headers, which `native/` and `web/` share; `exact_png.h`, the reading of an exact PNG's parts and the undoing of its filters, which they share too; `memory.h`, what gfx asks of a file before it decodes it; `ogg.c`, the reader of Ogg files, which Opus's decoder calls on every target and Vorbis's on the web; `native/`, a file for each other format over its library, `png.c`, `jpeg.c`, `webp.c`, `opus.c`, `vorbis.c`, `mp3.c` and `wav.c`, and `exact_png.c`, `cog_decoder_read_exact_png` over `stb_image`'s unpacking; and `web/`, the same files over the browser, with their JavaScript and the reader of the other sounds' headers. Its private header is `decoder.h`, beside `decoder.c`, which reports a bad registration through core's builtin by name, as the registry does, since a game may register before core is. No other code of cog's names a decoder. Their tests are in `tests/decoder/`.
- `src/json/` holds the JSON reader and writer, no module either: `json.c`, and `double.c`, a `double` read exactly, over libc alone, and `writer.c`, over core's memory, for every target, with their private header, `json.h`. Its tests are in `tests/json/`.
- `src/gltf/` holds the loader of glTF models, no module either, laid out as `src/decoder/` is: `structure.c`, the reading and checking of a file's structure, over the JSON reader and libc alone, so that `cogtool` is built with it too; `skeletons.c`, which nodes of a file are joints, and of which character; `clips.c`, behind `clips.h`, which clips are motions, by which names, and their making; `targets.c`, a mesh's morph targets, their names and their defaults; `loader.c`, the loader itself with `cog_gltf_loader_register`, over the apis of core, platform, gfx, scene and ecs, reached through the registry, and mesh_anim's, where it is registered; and `meshopt.c`, the one file that calls meshoptimizer. Its private header is `gltf.h`. A file that grows is split by what it makes: meshes, materials, the tree. Its tests are in `tests/gltf/`.
- `src/terrain/` holds terrain, a module as the others are, its one implementation in `builtin/`, split by what each file does: `api.c`, its api and its register function; `terrain.c`, the component, the resource, its desc and its checks; `loader.c`, a terrain's file; `embedded.c`, its WGSL, shader, material and the patches' grid; `given.c`, the box and the material an entity that shows a terrain is given; `gpu_copy.c`, what the GPU has of a terrain; `patches.c`, levels, culling and what is given to scene; `normals.c`, normals and neighbours; `holes.c`, the holes' mask and the land beside them; `changes.c`, what is written in play and what follows it; `questions.c`, points and rays; and `wgsl/`. Its private header is `terrain.h`. It reaches core, platform, gfx, ecs and scene through their apis. Its tests are in `tests/terrain/`.
- ecs's builtin, `src/ecs/builtin/`, holds prefabs, and the code of their files: the loader, the reading of one component and the writing, each in an object file of its own that only its plain export brings in, so a game with ecs and no such file carries neither them nor, by them, JSON's. They name no module's components.
- What one module offers another is in its api, public, and reached through the registry (see Plugins). A builtin's private header, `src/<module>/builtin/<module>.h`, holds what its own files share and what its unit tests read; other private headers sit beside their sources. A private header keeps its name under `builtin/` and is included by its path from `src/`, `"core/builtin/core.h"`: no implementation's folder is on the include path.
- Each implementation's JS, and the decoders', sits in its `web/` directory, and the build joins the `*.js` of every `web/` folder `build.zig`'s `sources` names, in its order, core's builtin's first, and by name within one, into one readable `cog.js`, with no bundler and no npm, which a Debug build ships; a release's is that file minified (below). Before them it puts the layout of the `webgpu.h` structs and enums they name, generated from `vendor/webgpu/webgpu.h`: each struct as clang lays it out on wasm32, and each enum's values by their WebGPU strings, so none is typed by hand. The web's libraries compile a check of every offset, size and value against the compiler's own.
- `src/cog.min.js` is that `cog.js` minified, its names shortened, committed as `classes.dex` is, which every web build but Debug's ships as its `cog.js`: installed, in the zip, in a bundle and beside a game in Zig. `zig build minify-js` rebuilds it with `tools/minify/minify.js`, which node runs over terser 5.51.4, found through `NODE_PATH`; that release is pinned, since another may write other bytes, so it refuses any other, naming the pinned one, and says what to install where there is none. A change to a script, or to what is generated from `webgpu.h`, commits the rebuilt file with it. CI's Linux web job rebuilds it and fails where it differs from the committed one, so cog's build and a game's need no node. In bytes:

  | `cog.js` | Size | By `gzip -9` | By brotli at quality 11 |
  |---|---|---|---|
  | Debug's, readable | 179 911 | 48 337 | 41 727 |
  | A release's, minified | 77 146 | 24 274 | 21 563 |
- `bindings/zig/` holds what cog has for games in Zig, apart from the C code and never under `include/` or `src/` (see A game in Zig): `cog.zig`, the binding; its tests; `example/`, Pop, a game with a `build.zig` of its own that takes cog as a package; and `README.md`, the guide for a Zig game's author.
- `build.zig.zon`'s `.paths` names the files cog has as a package, those a game's build fetches: `build.zig`, `build.zig.zon`, `LICENSE`, `include/`, `src/`, `vendor/`, `bindings/` and `tools/`. `build.zig` configures from these alone, leaving out the steps whose files are missing, such as the tests' and the examples', and in the full checkout has every step. `zig build check-zig` keeps the list whole (see Testing).
- `vendor/<name>/` holds third-party code, committed at a pinned version with its licence:
  - meshoptimizer, the files alone that unpack and that make tangents, which `src/gltf/meshopt.c` calls;
  - miniaudio, `stb_vorbis`, `stb_image` and `stb_truetype`, and the decoders' files alone of libwebp and libopus;
  - `webgpu.h` and `wgpu.h` from the pinned `wgpu-native` release, used by every target, the web included;
  - Linux's X11, Wayland, libdecor and xkbcommon headers, with `wayland-scanner`'s output for each protocol, the core one included, since it holds the interface tables the loaded library would otherwise give; cog compiles it in one file, `src/platform/builtin/linux/wayland_protocols.c`, under names of cog's own, so it clashes with no copy a game links;
  - SDL_GameControllerDB, the gamepad mappings for Windows and Linux;
  - the default font's Latin-1 subset, with its OFL text and the command that made it;
  - test fonts, for gfx's tests alone, never in a library, a zip or `NOTICES.txt`: ProggyClean, a pixel font, small subsets of Noto Sans SC and Noto Sans Symbols 2 for fallbacks, and one of Lato, which kerns, with their licences and the commands that made them;
  - `stb_image_resize2` and `stb_image_write`, with which `cogtool` makes icons, and the second also what `cut-landscape` cuts, from PNGs it decodes with `stb_image`, all three compiled into `cogtool`, and `stb_image_write` into cog too, its PNG writer alone, for gfx's tool that gives an agent a picture (see MCP), and into `bench/terrain/`, for its grounds. cog's own icon, the one bundles carry when a game gives none, sits in `tools/cogtool/`, which embeds it; cog's licence covers it.
- Embedded sources stay plain files, pulled into the library by C23's `#embed`: scene's `cog:wgsl/*` sources and built-in shaders in `src/scene/builtin/wgsl/`, terrain's `cog:wgsl/terrain`, `cog:wgsl/ground` and `cog:shaders/terrain` in `src/terrain/builtin/wgsl/`, gfx's own in `src/gfx/builtin/wgsl/`, and the default font from `vendor/`. The WGSL is embedded without its comments and indentation, to keep them out of every game: `build.zig`'s `wgsl_sources` names each file, `stripWgslSources` writes the stripped copies, and `#embed` takes those, as in `#embed <scene/builtin/wgsl/scene.wgsl>`. The preprocessor's `//#` directives stay, and every line keeps its number, so an error still names the source's line, though not its column. The WGSL preprocessor is C in `src/gfx/builtin/base/`.
- `examples/<name>/` holds C programs that cog's `build.zig` builds against the static library: `zig build examples` for `-Dtarget`, and `zig build run-<name>` on the host. Each goes into `zig-out/examples/<name>/` as the folder it ships: its program beside its `files/`, copied as they are, its `data/`, packed into `data.pack` by the host's `cogtool`, for the web with the resource set `web`, with what `cogtool cut-landscape` cuts from its `landscape/`, a folder for each `<name>.landscape.json` there, and `cog.js` on the web, so its read-only disk root finds them when not bundled. `run-<name>` runs it there, with `HOME` and `LOCALAPPDATA` in the build's cache and `XDG_DATA_HOME` unset, so its saves stay from run to run in the cache, never in the user's own folder. `run-storefront` alone runs its program in `examples/storefront/`, as a game under development is started from its project's root, for the `plugin-files/` it registers and `steam_appid.txt`, both of which git ignores, and with the user's own home, where Steam's library finds the running Steam; it saves nothing. Its folder is not named `files/`, which would be shipped as it is. There is one small example per area, written as the area lands: sprites and flipbooks, text, lit meshes, debug shapes, sound, input, files and packs, the lifecycle with device loss, `ui`, every feature of UI with the helpers a game copies, whose files but its `main.c` are its tests' too, in `tests/ui/`, and tweens: `tween`, units moving tile to tile by a sequence, a quick second move blending into the first, and a fade whose marker purges the unit; and `storefront`, on Valve's public test app, 480, whose buttons unlock, set a stat, open a link and open a store page, with a text field and the player's name and language shown, which runs without Steam too, and whose README has the steps for adding Steam's library (see Storefront); and `network`, which does nothing until a button is pressed: one asks GitHub for cog's latest release, the other opens a WebSocket to a public echo server and dials again when it drops, as Network shows, and without either server it says it cannot reach it; and `prefabs`, in 2D: turrets placed by a click as copies of `turret.prefab.json`, a base, a barrel and a label, which fire bullets their component names by prefab, loaded ahead; a tower whose file holds two turrets, one barrel recoloured; a key that puts in 1000 copies at once, one that writes a prefab made in code out by `cog_prefab_serialize`, and ones that save the world beside the count of shots, load it, and save it cut off, which a load refuses; and `localization`, in English, Russian and Japanese, whose buttons switch the language, change a count and lay a second file over the first, showing plural forms, numbers, the fonts' order and a missing key (see Localization); and `models`, a small level of cog's own, a `.gltf` with its images beside it, with a sun, a lamp, a camera marked for the game and spawn points found by a custom property, one material on a shader of its own by the model's traits, a click placing a copy tinted its own colour, and its loading shown as it goes, where on a desktop the arrow keys page through the models `tests/gltf/fetch_models.sh` fetched, if they are there, playing their clips, Space for the next; and `characters`, a figure of boxes with a sword and a chest, in files a script beside it writes: from standing to a walk to a run by a slider, a click that shoots from the spine up, a head that turns to the pointer, a chest that opens and shuts, and a crowd by a key or a button (see Skeletal animation); and `faces`, a rounded head with teeth, brows and a hat, in a file a script beside it writes: sliders for its smile, its jaw, its blink and its size, a clip that talks over a nod of the neck, which a slider takes a target from and a button gives it back, and a flag made in code on a shader of its own (see Morph targets); and `terrain`, an island of 512 × 512 m in 2 × 2 terrains, whose heights, splat maps and six grounds a script beside it writes and the build cuts by the host's `cogtool cut-landscape`: walked or flown over, by touch too, a click that digs a crater and another button that paints a path, both across the edges, a hole into a cave made of a mesh, trees and stones on the ground, summer and winter by two materials, `TRIPLANAR` and `HIDE_REPEATS` switched, and a slider for the detail (see Terrain). One small game exercises all of them at once, as the release's proof: `wickwalk`, the release game, whose files but its `main.c` are its tests' too. It draws its sprites in code and reads the rest from its `data.pack`: the font of its text, Micro 5, a pixel font under the SIL Open Font License, in its `data/fonts/` with that licence and where it came from; its levels and their maps in `data/levels/`; and its music in `data/music/`, a loop made for it by its `music.py`, in Ogg Vorbis and, for the web, Ogg Opus. Its tests mount a file system of their own in the pack's place, holding those files embedded. Built with `-Dmcp`, as `zig build run-wickwalk -Dmcp`, it registers MCP and cog's tools under a flag of its own, with names on its menus' buttons and one tool of the game's; without it, off when left out, it carries none of that, which shows an author how a game has MCP in one build and not in another. Built with `-Dprofiling`, alone or with `-Dmcp`, it turns profiling on, under a flag of its own too. `debug` has profiling on always, and shows its text, and `characters` shows it where it is built with `-Dprofiling`. Before them, `slice`, the thin slice's proof, shows a sprite and a line of text in a window and plays a short sound until its window is closed, so `run-slice` is a check by hand, never a suite step.
- `bench/<name>/` holds benchmarks, such as v0.2.0's proof, built against the static library for the host by `zig build bench-<name>`, `bench-prefabs`, `bench-characters`, `bench-faces` and `bench-terrain` for the web too, the last two for Android as well, which runs them and prints what they measure. They pass or fail nothing, so the suite leaves them out. `bench/prefabs/` is prefabs': 1000 copies of 50 entities and one of 5000, the time to record and drain them, scene's first update and the one after; and a world's save, of 1000 and of 10 000 entities, written, read and drained; with how to run it on the web in its `README.md`; what it is held to is in Prefabs, and what a save took in A world's save, in ECS. `bench/characters/` is skeletal animation's, over a library in single-thread mode: 1000 characters in view and playing, or 100 on the web, the same with everything at once, out of view and standing still, 1000 that each hold a sword, 1000 windmills, 1000 shut chests and a motion's first play, with how to read it in its `README.md`; what it is held to, and what it gave, is in What skeletal animation costs. It has the processor's part of morph targets too, faces that each play a clip of 52 tracks and a crowd whose weights change at every update. `bench/faces/` is morph targets' on the GPU: ten faces and a crowd of 100, or 1000, made in code, and what their targets add to a frame, then with no limit the same with every weight at 0, and skinned meshes, sprites and texts beside moved ones, with how to read it in its `README.md`; what both are held to, and what they gave, is in What morph targets cost. `bench/terrain/` is terrain's: 4 × 4 km with a height every metre, made in code, from the air and from the ground, with 4 grounds and with 8, a whole frame's time and terrain's own work in it, and with no limit 16 and 256 terrains in the place of one, holes, a colour picture, steep ground's features on a cliff that fills the screen, point lights, a change of 256 × 256 points, 1000 points and 1000 rays, and 12 grounds loaded from PNG and from KTX2, with how to read it and how to run it on a phone in its `README.md`; what it is held to, and what it gave, is in What terrain costs. `bench/engines/` is apart: the same scenes in cog and in other 2D engines, built with each engine's own tools by its scripts and not by `build.zig`, with every run's results kept (its `README.md`), and `docs/engine-comparison.md` is the page they are published on, its tables and charts drawn from them by a script there.
- `stubs/macos/` holds the framework stubs the macOS zip carries, one `<Framework>.framework/<Framework>.tbd` for each framework `libcog.a`'s line names.
- `tests/zig/` holds the harness's side of the Zig binding's tests, which are in `bindings/zig/`.
- `tests/<module>/` holds each module's tests through its api alone, those any implementation should pass, and `tests/<module>/builtin/` those that read its builtin's private header, directly or through a helper, with those helpers, its `base/`'s included, and `tests/<module>/headless/` those of what a headless implementation does its own way; all build into one test program per module. A test through the api alone may run on each implementation, to check that they agree. `tests/ui/` the `ui` example's beside ui's, built with the example's own files and driving it offscreen through `cog/test.h`, `tests/wickwalk/` the release game's, built with the game's own files and driving it offscreen through `cog/test.h`, `tests/network/` network's with `server.js`, the server in Node that every system's run of them talks to (see Testing), `tests/localization/` localization's, with no window, `tests/mesh_anim/` skeletal animation's, on headless but for a few that read pixels, `tests/terrain/` terrain's, on headless but for those that read pixels, `tests/gltf/` the loader of models', with `fetch_models.sh`, which fetches Khronos' sample models into its `models/`, which git ignores, and `check_models.c`, the program of `zig build check-models` that loads them (see Testing), `tests/mcp/` MCP's and its tools', with the client they call the game with, `tests/cogtool/` cogtool's with the folder they pack and the games they bundle for macOS, Windows and Linux, one of them using Steam's plugin, `tests/web/` the web's smoke run, small games that `zig build test-web` builds for `wasm32` and its `smoke.js` runs in Playwright's Chromium, with the test programs in its `programs/` that check the runner, the web's test runner, `runner.js`, with the page a test program runs in, `harness.html` and its `harness.js`, and `zip_game.js`, which runs an example linked from a web zip, `tests/android/` Android's test runner, `runner.c`, a host program that runs a test program on a device through `adb shell`, or installs and starts an APK there, `tests/ios/` iOS's, `runner.c`, a Mac program that runs a test program in the booted Simulator through `xcrun simctl spawn`, or as an app where a spawned process gets no Metal, and `tests/test.h` their harness (see Testing).
- `tests/suite.sh` runs the suite, every line of it its machine can, the independent ones at once, and `tests/suite.sh release` the tests in the other modes and the builds for other targets, before a release alone (AGENTS.md, The suite).
- `tests/prune_cache.sh` empties the build's cache, `.zig-cache`, once it outgrows a limit, since Zig keeps every output it ever built and has no command that removes the old ones. It keeps the examples' saves, and leaves alone a worktree a build is running in. `tests/suite.sh` runs it first and last.
- `tools/dex/` holds `dex.c`, the host program `zig build dex` runs to rebuild Android's `classes.dex` from `CogActivity.java` (see Platform code).
- `tools/minify/` holds `minify.js`, the script `zig build minify-js` runs with node to rebuild `src/cog.min.js`, `cog.js` minified (above).
- `tools/cldr/` holds `tables.py`, the script that makes localization's tables from a release of Unicode CLDR, run by hand with Python 3 alone, and copies CLDR's licence beside them, `src/localization/builtin/LICENSE.cldr`, for `NOTICES.txt` (see Numbers and Plural forms, in Localization). `tests/localization/number_samples.js` makes what the tests expect of the numbers, by Node's ICU, and `plural_samples.js` beside it what they expect of the plural forms, from the samples CLDR lists beside its rules.
- `tools/cogtool/` holds `cogtool`, a command-line program in C that writes and lists packs and writes the traits of models' images and cuts a landscape into terrains (see Files), and bundles games (see Shipping), which `build.zig` builds for each desktop host. Its private header, `cogtool.h`, is what its tests reach its icons and files through; what macOS and iOS bundles share, reading the executable, the `Info.plist` writer and `codesign`, is in its `apple.c`, and the folder Windows and Linux bundles both are, with what each adds to it, in its `folder.c`. It reads a model by the loader's own `src/gltf/structure.c`. The APK, its manifest's template and the zip it is packed into are its `android.c`'s. The traits are its `traits.c`'s, and the cutting of a landscape its `landscape.c`'s; PNGs are read and written in its `png.c`, for that and for icons. That a land cut is drawn as the whole one is, is checked in cogtool's own tests, offscreen, since they have both the command and `libcog.a`. The web bundle's page is its `index.html`, a template that `web.c` embeds. Its tests run a stand-in for Binaryen's `wasm-opt`, `tests/cogtool/wasm_opt.c`, so they need none.

### Shipping

Games build with their own toolchains, so cog's build stops at the zips. `cogtool bundle <platform>` packages a game that is already built, calling each platform's own tools where signing needs them; its templates live inside it. cog's examples and the release game ship through it too, and a game in Zig calls it from its build, by `cog.addBundle` (see A game in Zig).

- **What it takes:** `cogtool bundle <platform> <flags> <binary>...`, the platform being `windows`, `linux`, `macos`, `ios`, `android` or `web`, and the binaries the game's, already built: the executable, the `.so` for each Android ABI, or `game.wasm`. Every platform takes the common flags below, and some flags of their own; there is no configuration file.
  - `--out <folder>`: where the bundle is written, made where missing. Windows, Linux and web write the bundle's files into it, macOS and iOS `<name>.app`, and Android `<name>.apk`. What the bundle writes replaces what is there by the same name; the rest stays.
  - `--cog <folder>`: the folder the target's cog zip was unpacked into, the zip the game linked against, since each zip's `NOTICES.txt` differs. `cogtool` takes `NOTICES.txt` from it, `cog.js` on web, `classes.dex` on Android, and the dynamic libcog from its `lib/` where the game links one.
  - `--name`: the game's name as players see it, which every platform needs. Bundles are named after it, so it must be a file's name on every host: no `/ \ : * ? " < > |` or control characters, and no dot or space at either end.
  - `--id`: two or more dot-joined words, each an ASCII letter followed by ASCII letters and digits, the form macOS, iOS and Android all accept, as the Go engine's `cogship` checked it. Those three need it and `--version`; the others take `--version` where they have a place for it.
  - `--category`: one of the platform's own list, or its default when not given: the Desktop Menu Specification's main categories on Linux (`Game`), Apple's `public.app-category.` names without the prefix on macOS (`games`), and Android's `appCategory` values (`game`). Windows, iOS and web have no category and refuse it.
  - `--icon <png>`, repeatable (see Icons).
  - `--files <folder>`, copied to where the read-only disk root is (see Files): beside the executable on Windows and Linux, in `Contents/Resources` on macOS, at the bundle's root on iOS, in `assets/` on Android, and beside `index.html` on web. Every file under it keeps its path relative to it, and its walk is `cogtool pack`'s: names that start with a dot are left out, folders' too, and a path cog would refuse fails. `NOTICES.txt` goes beside the files.
  - `--plugin-files <folder>`, repeatable, a registered folder (see Files a plugin carries), the same relative path as in the game, joined with the folder `cogtool` runs in, so it is written in two places. Of it the target's `all/`, `<os>/` and `<os>-<cpu>/` are taken and no other, and each file goes to its kind's place, keeping its path under `lib/` or `res/`:

    | | `lib` | `res` |
    |---|---|---|
    | Windows, Linux | beside the executable | beside the executable |
    | macOS | `Contents/Frameworks` | `Contents/Resources` |
    | Android | the APK's `lib/<abi>/` | `assets/` |
    | iOS | refused, saying to link it statically | the app's root |
    | Web | refused | beside `index.html` |

    Its walk is `--files`'. `cogtool` does not read the folders from the executable, which a plain path in any language does not allow, nor run the game to ask, which cannot be done for another system, nor search the project, which would guess. A `res` whose folder is forgotten is not caught: the bundled game logs the file as missing.
  - `--resource-set <set>`, given once: the files of the `--files` folder and of each `--plugin-files` folder, `lib/` and `res/` alike, that have a version in the set ship as it, under their own names, a version with no original beside it ships under its plain name, and `cogtool` prints how many it replaced and how many it added (see Pack files). With the flag or without it, no version ships under its own name, and a name holding `.@` that is not a version's fails among the checks, as does a version whose plain name another file or folder of the bundle has, in either case where the target's disks ignore case. A pack among the files is copied as it is: its set was chosen when it was packed.
  - A dynamically linked libcog goes where the binary finds it.
- **Checks come first:** every input is read and checked before anything is written. A bad one gives one line on stderr naming the flag or the file, exit code 1, wrong arguments included, and nothing written: an unknown platform, which names the six, or flag; a missing flag a platform needs, or a bad value; a missing binary, or one that is not the platform's kind, which names the kind; a `--cog` without `NOTICES.txt`; a `--files` that is not a folder, or that holds a `NOTICES.txt` at its top, in the notices' place, or a file where the bundle writes one of its own, such as the executable; a `--plugin-files` that is not there, with the path it was joined into, that holds a `bin/` or, for the web and iOS, a library, or that brings a file the bundle writes itself; a file brought twice, by two folders, by two parts of one, or by one and `--files`, naming both, names that differ only in the case of ASCII letters being one on Windows, macOS and iOS, whose disks, or the Mac's an app is made on, ignore case by default; and an `--icon` that is not a PNG, is not square or repeats another's size.
- **A game that uses cog's Steam plugin** is known by a line inside the plugin, which its executable holds where cog is linked in, and by its importing `cog_storefront_steam_register` where cog is dynamic, since then the library holds the line for every game. `cogtool` stops where no `--plugin-files` brings Steam's library for the target, naming the file and the folder it belongs in, and only warns for Windows arm64, which has none; on Android, iOS and the web the plugin is empty and nothing is asked. The mark is cog's own, and no game or other plugin writes or sees one.
- **Android:** `<name>.apk`, made from the game's shared library for each ABI with the Android SDK's `aapt2`, `zipalign -P 16` and `apksigner`, which needs a JDK.
  - The SDK is the one `ANDROID_HOME`, then `ANDROID_SDK_ROOT`, names, as for `zig build dex`, and its tools are those of its newest build-tools of 35 or later, the first whose `zipalign` aligns to 16 KB pages; the manifest links against `platforms/android-35`'s `android.jar`. The JDK is `JAVA_HOME`'s, else the `java` and `keytool` on `PATH`; `apksigner` runs as `java -jar` on the build-tools' `lib/apksigner.jar`, which needs no script of the host's. A missing SDK, build-tools, platform or JDK fails with the checks, naming the `sdkmanager` package or the JDK to install.
  - It is signed with the debug key, `~/.android/debug.keystore` (`%USERPROFILE%\.android` on Windows), alias `androiddebugkey`, password `android`, which `keytool` makes where missing as Android Studio does, and every later bundle reuses; or with a release key in its place: `--keystore <file>`, `--key-alias <alias>` and `--keystore-password`, given together, and `--key-password` where the key's password is not the keystore's. A password is given as `env:<variable>` or `file:<path>`, the forms `apksigner` reads it in, so it never stands on the command line; any other value is refused, without repeating it. Among the checks `keytool` reads the key with them, so a wrong password or an unknown alias fails, naming the flag, before anything is written.
  - The manifest, from a template inside `cogtool`, has the launcher icon as its icon and names `CogActivity`, exported, the launcher's, `singleTask`, handling every configuration change Android 15 has in place, so a turn never restarts the game, and the library by the name `CogActivity` loads it by. It has the fullscreen theme, keeps Back a key with `enableOnBackInvokedCallback` false, so cog reads it as a close request, and leaves the libraries unextracted. Its package is `--id`, its label `--name` and its `versionName` `--version`; its `versionCode` is the time it is bundled, in minutes since 1970, so each bundle installs over the one before, as the Go engine's `cogship` made it.
  - `minSdkVersion` is 29 and `targetSdkVersion` 35 unless `--target-sdk <level>` raises it; a level below 35 is refused.
  - `--orientation` is `landscape`, `portrait` or `any`, as `platform_api->set_window_orientation` names them, `any` when not given. They are written as `userLandscape`, `userPortrait` or `fullUser`, so the rotation lock still applies, as the Go engine's `cogship` wrote them.
  - `--permission <name>`, repeatable, asks for each permission, such as `android.permission.VIBRATE`, and `--category` is the application's `appCategory`.
  - The launcher icon is made at five densities, mdpi to xxxhdpi, 48, 72, 96, 144 and 192 px (see Icons), compiled by `aapt2` into `res/mipmap-<density>-v4/`.
  - It holds each library in `lib/arm64-v8a/` or `lib/x86_64/`, chosen by its ELF header, `classes.dex` at its root and the files in `assets/`, `--plugin-files`' libraries beside the game's for each ABI bundled, from the folders that match it, every entry stored, so the libraries load from the APK and the assets read in place, the libraries aligned to 16 KB pages. A library that is not a 64-bit shared library for one of those ABIs, two for one ABI, and libraries named apart or not `lib<name>.so` are refused. A library loading `libcog.so` has the `--cog` zip's beside it, which must be of its ABI, so a game linking `libcog.so` bundles one ABI per cog zip; one linking `libcog.a` bundles both. Installing and launching stay with `adb`.
- **macOS:** a `.app` made from an arm64 Mach-O executable, with an `Info.plist` (`LSMinimumSystemVersion` 13.0, high resolution, the category) and an `AppIcon.icns` that `cogtool` writes itself, holding an iconset's ten PNGs, 16 to 512 px and each at 2x.
  - The executable sits in `Contents/MacOS`, with `libcog.dylib` beside it where it loads one, which the rpath of the macOS zip's link line, `@executable_path`, finds there. `--plugin-files`' libraries sit in `Contents/Frameworks`. The files and the notices sit in `Contents/Resources`, and so does the icon, so a `--files` folder holding an `AppIcon.icns` at its top is refused.
  - It is signed ad hoc unless `--sign <identity>` names a keychain identity, which signs with the hardened runtime and a secure timestamp; `libcog.dylib` and each library in `Contents/Frameworks` are signed first, as the app is. With `--sign`, a game that uses the Steam plugin gets the two entitlements Valve asks for, `com.apple.security.cs.disable-library-validation`, to load Steam's library, and `com.apple.security.cs.allow-dyld-environment-variables`, for its overlay; no other game gets any.
  - `--notarize <profile>`, given only with `--sign`, then submits the app to `notarytool` and waits for it, and staples the ticket with `stapler`. `notarytool` takes its credentials from the keychain, under the profile name that `xcrun notarytool store-credentials <profile>` saved them as once, so no password is passed to `cogtool`.
  - Signing and notarizing run on a Mac, with Apple's tools. Elsewhere the `.app` is written unsigned, with a warning on stderr, and `--sign` and `--notarize` are refused.
- **iOS:** a `.app` made from an arm64 Mach-O executable built for iOS devices, or for the Simulator with `--simulator`. It is made on a Mac alone, since `actool` and `codesign` come with Xcode; elsewhere `bundle ios` is refused. Test apps are made the same way.
  - The executable, the `Info.plist`, the files and the notices sit at the bundle's root, beside the icon's `Assets.car` and the two PNGs `actool` copies beside it, `AppIcon60x60@2x.png` and `AppIcon76x76@2x~ipad.png`. So a `--files` folder holding at its top any of those names, the executable's, `embedded.mobileprovision` or `_CodeSignature` is refused. An executable loading `libcog.dylib` is refused too, since an iOS game links `libcog.a`.
  - The `Info.plist` has `MinimumOSVersion` 15.0; iPhones and iPads as its devices, arm64 and Metal required; `UILaunchScreen`, without which iOS runs the app letterboxed; a scene manifest naming cog's scene delegate, `CogSceneDelegate`; `CADisableMinimumFrameDurationOnPhone`, so ProMotion screens reach 120 Hz; and the orientations `--orientation` names: `landscape`, `portrait` or `any`, as for Android, `any` when not given. As Xcode's templates list them, landscape is both landscapes; portrait is the upright portrait, and on an iPad the upside-down one too; any is both landscapes and the upright portrait, and on an iPad the upside-down one too.
  - The icon is an asset catalog's app icon set, made as Icons says at the iPhone's and the iPad's sizes from 20 to 180 px and the App Store's 1024 px, and compiled by `actool`, whose icon keys join the `Info.plist`.
  - For a device, `--profile <file>` and `--sign <identity>` go together. The profile is embedded as `embedded.mobileprovision`, and `codesign` signs the app with the keychain identity and the entitlements the profile grants, its `application-identifier` ending in `--id` where the profile's ends in a wildcard. `cogtool` reads the profile's plist from its CMS signed data itself, since `security cms -D` would import the certificates the profile holds into the user's keychain. Among the checks, a profile is refused, naming why, once it has expired, where its app id does not match `--id`, or where it holds no certificate of the identity, which `--sign` names as `codesign` takes one: by its certificate's SHA-1 hash, its name, or part of its name. A free Apple ID's profile is minted by Xcode once. A device app given neither flag is written unsigned, with a warning, for a signing step of the game's own.
  - `--simulator` makes an unsigned app, which the Simulator runs, so it takes neither flag. A Simulator executable bundled for a device, or the reverse, is refused, naming what it is built for.
  - The app is made beside its place, in `<name>.app.tmp`, then moved there, so a failure leaves none. Installing stays with `xcrun devicectl` and `simctl`.
- **Web:** a folder with `index.html`, `cog.js`, `game.wasm`, `favicon.png` and the game's files or packs. The page, from a template inside `cogtool`, is a full-window canvas with the game's title, the favicon linked, and a message in the canvas's place where the browser lacks WebGPU: `cog.js` finds that it is missing, logs it and stops, and shows the page's message (see Entry points). The favicon is the icon at 32 px, a tab's 16 px icon at twice its scale. A files folder holding any of those four names at its top is refused.
  - The binary is copied as `game.wasm`, whatever its name, and must be a reactor: one that is not a wasm module, or exports no `_initialize`, as a command does, is refused, saying to link it with `-mexec-model=reactor`.
  - `--wasm-opt <path>`, the web's own flag, runs Binaryen's `wasm-opt` over the game, which makes it about 9.5 KB smaller in brotli of a game's 225, page and `cog.js` included, and no slower. It runs with `-O3`, as small here as `-Oz`, and with the features cog's web build uses enabled, SIMD among them, since a stripped module does not name them. Without the flag the binary is copied as it is.
    - `wasm-opt` is the author's to install, such as by `brew install binaryen`: cog ships none, and `cogtool` looks for none, on `PATH` neither. A path with no file there is refused among the checks.
    - It runs before anything else is written, its output shown as it is. Where it cannot be run or fails, `cogtool` fails naming the command, and removes the folder it made, or, where `--out` was there already, leaves it as it was.
  - It is served over HTTPS or on localhost, since WebGPU needs a secure context, and with no COOP or COEP headers.
  - `cog.js` compiles from an `ArrayBuffer` when the server sends the wrong type for `.wasm`.
  - `cogtool` has no server.
- **Windows:** a folder with the exe, a PE executable for x86_64 or arm64, `cog.dll` beside it where the exe imports it, the files and the notices.
  - An exe's icon and version are resources linked when it is built, before it is bundled. So `--resources <folder>`, Windows' own flag, writes `icon.ico` and `resources.rc` into that folder, which the bundle never ships, and given with no exe, the bundle writes only those two, needing the same flags. A game's build runs `cogtool bundle windows` with `--resources` before it links, compiles `resources.rc` with `zig rc`, `windres` or MSVC's `rc`, or hands it to `zig cc` or `addWin32ResourceFile`, links it into the exe, and then bundles the exe with the same flags, `--resources` left out.
  - `icon.ico` holds PNGs at 16, 20, 24, 32, 40, 48, 64 and 256 px, as the Go engine's `cogship` made them: the small and large icons at 100, 125, 150 and 200 percent, and Explorer's largest. `resources.rc` names it as icon 1, which cog's window class loads (see Window).
  - Its version resource holds `--name` as the exe's description and product name, and `--version`, where given, as its file and product versions. The fixed versions are `--version`'s leading numbers, up to four, the rest 0, as in `cogship`: 1.2.3-beta gives 1.2.3.0, and a number above 65535, the most each holds, is refused. The script is UTF-8, as its `#pragma code_page(65001)` says.
- **Linux:** a folder with the executable, an ELF executable for x86_64 or arm64, `libcog.so` beside it where it loads one, the files and the notices, plus a `.desktop` entry and PNGs in `icons/hicolor/<size>x<size>/apps/` at 16, 24, 32, 48, 64, 128, 256 and 512 px, both named after the executable.
  - The executable finds `libcog.so` through its rpath of `$ORIGIN`, as the Linux zip's link line gives it, so one that loads it without that rpath is refused.
  - The entry's `Name` is `--name`, its `Exec` and `Icon` the executable's name, and its `Categories` `--category`, with `AudioVideo` before `Audio` and `Video` as the Desktop Menu Specification asks. Desktops match a window to it by its X11 class or Wayland app id, both the executable's name (see Window).
- **Icons:** one square PNG, or several sizes, decoded to 8-bit RGBA. Each size is the PNG of that size, pixel for pixel; else scaled down from the next larger with Catmull-Rom, in linear light with premultiplied alpha; else scaled up from the largest, with a warning on stderr naming the size and the file, once per size. With no PNG, every size comes from cog's own icon, 1024 px, embedded in `cogtool`. `cogtool` writes `.ico`, `.icns`, the hicolor PNGs and the favicon itself; Android's launcher icons go through `aapt2`, and iOS's catalog through `actool`.
- **Notices:** each zip's `NOTICES.txt` holds cog's licence and every third-party notice inside the libraries: `wgpu-native` and its Rust crates, whose notices our fork's CI generates, miniaudio, stb, libwebp, libopus and meshoptimizer, JetBrains Mono's OFL, Unicode's, for CLDR's plural rules and number styles in localization, and SDL_GameControllerDB's on Windows and Linux. `wgpu-native`'s come last, byte for byte the `NOTICES.txt` at the root of the target's fetched `wgpu-native` zip, which holds `wgpu-native`'s licences, `webgpu.h`'s and those of the Rust crates in that target's library; a fetched zip without one fails the build, naming its release and the file, and the web's zip, without `wgpu-native`, has none of them. `cogtool bundle` copies it from `--cog` into every bundle beside the game's files, and a game can show it by reading it as a file.

## A game in Zig

A game written in Zig asks for cog in its own `build.zig`, imports it as one module, `cog`, and builds for every target cog has. Decided in the map [cog: a game in Zig, its headers translated and checked, and cog a package its build asks for](https://github.com/dvoyni/cog/issues/1906). `bindings/zig/README.md` is the guide for a game's author. A game in Zig has been tried on Linux, on macOS, on the web, on Android, there on the emulator, and on iOS, there in the Simulator.

### The binding

```zig
const std = @import("std");
const cog = @import("cog");
const c = cog.c;

pub const panic = cog.panic;
pub const std_options: std.Options = .{ .logFn = cog.log };
comptime {
    cog.exportMain(start);
}

const Game = struct { ... };   // the game's own state
var game: Game = .{};
var platform: *const cog.Api(c.cog_platform_api) = undefined;

fn update(state: *Game) void { ... }

fn start() void {
    c.cog_plugin_register_builtins();
    c.cog_decoder_register_builtins();
    platform = cog.getApi("platform");
    platform.on_update(cog.makeCallback(update), &game);
    c.cog_run();
}
```

- **What is translated:** `cog.c` is `cog.h` whole, translated by the build for the game's target, so it is never committed and never behind the headers. Its names are C's, `c.cog_transform` and `c.COG_UI_FILL`, so these docs, api.md and the C examples read the same for a Zig game. Descs, handles, flags, enums and strings are used as the translation gives them.
- **What is written by hand:** `bindings/zig/cog.zig`, a small file over the translation that holds only what every Zig game needs and the translation cannot give. It adds 1 to 2 KB to a game, as the prototype measured, before it described components:

  | Name | What it gives |
  |---|---|
  | `c` | The translation |
  | `Api(Table)` | An api's struct with its function pointers never null, which the headers promise and C cannot say, so a call is `core.log(...)`, not `core.log.?(...)` |
  | `getApi(name)` | The registered api of that name, `"core"` or `"ui"`; one not registered panics, naming it |
  | `makeBytes(pointer)` | What a pointer or a slice points at, as `cog_bytes`, without the zero that ends a string |
  | `getSlice(function, arguments)` | What a call giving an array and its count gives, as a slice, `cog.getSlice(ecs.query_chunks, .{query})`; empty for cog's NULL, which Zig would panic on slicing |
  | `getColumn(T, chunk, term)`, `getIds(chunk)` | A chunk's column and its rows' ids, as slices; the column empty where the chunk has none, as for an optional term it lacks |
  | `createEntity(ecs, buffer, parts)` | An entity recorded from pairs of component and value, `.{ .{ component, value }, ... }`, values known at compile time among them, a tag's value `{}`; a value whose size is not its component's panics |
  | `instantiatePrefab(ecs, buffer, prefab, parts)` | One copy of a prefab recorded, its root given components as `createEntity` gives an entity's, by the same code and check of sizes: the root's id, or null where the prefab is not loaded. Many copies are cog's own call |
  | `describeComponent(ecs, component, T, options)` | A component described from its struct as the game compiles (see Described components, in ECS): the names, offsets, kinds and counts of its fields, an enum's names, a packed struct's bits, and the struct's defaults as the component's. `options` names the fields whose types do not tell enough (see below). A type that cannot be described, or a struct laid out otherwise than C's, is a compile error naming the field, or the struct. False where `ecs_api->component_describe` refuses it, and a struct whose size is not its component's panics |
  | `makeCallback(function)` | A callback of cog's from a function that takes its payload as a pointer to its own type, the callback's other arguments, up to five, and its result as they are |
  | `exportMain(function)` | The game's C `main`, which calls the function and returns 0 |
  | `panic` | Zig's panic, through cog's log, which ends the process; before core is registered, it registers cog's own to log through |
  | `log` | A function for `std.log`, through cog's log, a scope's name before its message |

- **What a component's struct tells:** each type of cog's, `cog_color`, `cog_prefab` and the math types, its kind; `?[*:0]const u8` and `?[*:0]u8`, or C's own pointers, the two kinds of string, as `const char *` and `char *` do in C; an enum its values' names, a gap between them having none; a packed struct its `bool` fields' names, the bits of any other, padding among them, with none; and a nested struct its own table. A struct's default counts, nested ones' too, and zeros where there is none. Names stop at the value 1023, so that no value makes a table of millions: one past it, or below 0, is written as its number.
- **A handle is a resource's** where an api has a function that creates one into a `cog_resource`, which the binding finds in the translation, so it lists no types. Any other, a voice's or a timeline's, is a compile error until it is left out, since nothing tells the two apart once the game runs.
- **What the options tell,** each field by its name, one in a nested struct by its path, `"track.start"`, and a name that is no field's a compile error:

  ```zig
  _ = cog.describeComponent(ecs, turret_component, Turret, .{
      .inspected = &.{"heat"},              // for tools alone
      .skipped = &.{"voice"},               // left out
      .spawn_times = &.{"placed"},          // ecs fills it (COG_FIELD_SPAWN_TIME)
      .resources = &.{.{ .field = "model", .form = &model_form }}, // a type of the game's own, or one with a form
  });
  ```

  `.parent` names the field that is the parent, for a game without scene, and `.next_sibling` the one beside it that is the next below the same parent, inspected without being named there.
- **When it changes:** a new function, struct, constant or api of cog's needs no change in it. It changes with the few things of cog's it names, core's `log` and `cog_core_builtin_register`, `cog_bytes`, ecs's readers of a chunk, its `component_info`, `component_describe`, `command_buffer_create_entities` and `command_buffer_instantiate_prefab`, `cog_field` and its kinds, and the types that have one, with the forms it relies on, an api's type and getter named `cog_<name>_api` and `cog_<name>_api_get`, a handle a struct of one `uint64_t`, `id`, a resource's created with its `cog_resource` first, a callback's `payload` first and an array's `count` last, and with Zig.
- **What it leaves to the game:** small constructors, of a colour or a vector, a line each, which a game writes as it likes; and an allocator, since `std.heap.c_allocator` works on Linux and on the web with no WASI import.
- **Main, the panic and the log are the game's to name,** as above, since Zig reads them from the game's own root file. Zig's start code around a `pub fn main` imports WASI on the web and exports no `main` from Android's shared library, and Zig's own panic and `std.log` import WASI in a web debug build, which `cog.js` never gives.

### What Zig cannot call

- **Three inline functions,** `cog_gfx_sprite_placement`, `cog_world_record` and `cog_handle_get`, use the compiler's atomics, which no form tried translates. The first two do not compile once called, and the last does not link. They stay as they are: only a plugin that takes the place of a part of cog needs them, and a game reads a component with `ecs_api->entity_read`. A plugin in Zig that needs one adds a small C file defining it as an external function, which repeats no logic.
- **The macros** have no counterparts written for them in the binding: `std.debug.assert`, which reports through the panic above, stands for `COG_ASSERT`; `comptime` for `COG_STATIC_ASSERT`; and `gfx_api->set_group` and `core_api->arena_alloc`, called directly, for `COG_GFX_SET_GROUP`, `COG_ARENA_ALLOC` and `COG_ARENA_ALLOC_ARRAY`. `COG_BYTES` translates to a function that points at its own copy of the value, so `makeBytes` stands for it. The `COG_FIELD_*` macros do not translate either, since a component's table is made from its struct.

### cog as a package

- **From source alone.** A game's `build.zig.zon` names cog by a git tag, pinned by its hash, or by the path of a local checkout, and the game's build builds what its target and mode need, wgpu-native for its target alone fetched with it. On Linux x86_64 that downloads about 18 MB and takes about 4 s in a release mode. The releases' zips are for games in other languages. A game for an Apple target needs a Mac, and one for Android the NDK, as cog's own build does.
- **Static, and whole.** No option links cog dynamically, since static works on every target and dynamic on neither iOS nor the web, and none leaves a module out, since the linker drops what a game does not register.
- **Exactly cog's Zig** (see Build). cog's `build.zig` stops a game's build with any other, saying which it needs, so a game upgrades Zig as it upgrades cog.
- **The headers are translated** by the build's own `b.addTranslateC`. It takes no libc file, so for a target whose headers Zig does not carry it reads the host's, and fails. For Android they are translated for the same CPU's Linux, on every host. For iOS and its Simulator they are translated on a Mac with the SDK's headers given.

### `addGame`

In a `build.zig`, `@import("cog")` is cog's own, whose public functions a game calls:

```zig
const std = @import("std");
const cog = @import("cog");

pub fn build(b: *std.Build) void {
    const target = b.standardTargetOptions(.{});
    const optimize = b.standardOptimizeOption(.{});
    const game = cog.addGame(b, b.dependency("cog", .{ .target = target, .optimize = optimize }), .{
        .name = "pop",
        .root_source_file = b.path("src/main.zig"),
        .files = b.path("files"),
        .data = b.path("data"),
    });
    b.installDirectory(.{ .source_dir = game.folder, .install_dir = .prefix, .install_subdir = "pop" });
}
```

- **It makes what the target runs:**

  | Target | Program |
  |---|---|
  | Windows, Linux, macOS, iOS and its Simulator | An executable |
  | Android | A shared library, its segments aligned to 16 KB pages, exporting the C `main` cog's activity calls |
  | Web | A reactor, `game.wasm`, importing nothing from WASI in any mode |

- **What it gives the program:** the `cog` module, `libcog.a`, the system's libraries and frameworks, with Apple's SDK where they are Apple's, the libc file on Android and iOS, and cog's oldest OS version where the target names none (see Targets).
- **The game's source is compiled to an object and linked as a C game is,** so Zig puts no start code of its own around the binding's `main`.
- **The target and the mode are said once,** to the dependency, as above. cog's `sdk` and `ndk` options go there too, and are found as in cog's own build where left out.
- **Its options:** `name`, the program's file name, on the web the title of cog's page instead; `root_source_file`; `files`, a folder copied as it is; `data`, a folder packed into `data.pack` by the host's `cogtool`; `resource_set`, the set `data` is packed with, as `"web"` (see Pack files), which a game gives for the targets it has versions for; and `page`, the web's page in cog's place, which other targets pass over. All but the first two may be left out. The set is `data`'s alone: `files` are copied as they are, their versions too, and among those a bundle chooses by `--resource-set` in `addBundle`'s arguments. cog's page is the one `cogtool` bundles, with cog's icon. `page` is for `folder` alone: a web bundle's page is always `cogtool`'s (see Shipping).
- **It gives back** a `cog.Game`:
  - `module`, the game's own, to add imports to;
  - `program`, the finished program's compile step;
  - `files`, a folder of what ships beside the program, the `files` as they are and `data.pack`, empty where the game gave neither;
  - `folder`, the folder the game ships in: the program with those files, and on the web `cog.js` and `index.html` too, with `favicon.png`, which cog's page links, beside that page. On a desktop it is run from there, on the web served from there.

### `addBundle`

`cog.addBundle` is the build step that makes what a game ships to players. It runs `cogtool bundle` (see Shipping), built for the host, and gives back the folder the bundle is in:

```zig
const bundle = cog.addBundle(b, .{
    .games = &.{game},
    .arguments = &.{
        .{ .text = "--name" },  .{ .text = "Pop" },
        .{ .text = "--icon" },  .{ .file = b.path("icon.png") },
        .{ .text = "--files" }, .{ .folder = game.files },
    },
});
```

- **What it fills in:** the platform, from the games' target; the binaries; `--cog`, with cog's `NOTICES.txt`, `cog.js` and `classes.dex`; and `--out`, the folder it gives back.
- **Every other flag is the game's,** written as `cogtool` documents it, `--files` and `--simulator` among them, with no second set of names. An argument is a `text`, or a `file` or a `folder` given as the build's path, which the build watches: a change in it bundles again. `cogtool` runs in the game's root, so a relative path in a `text` is read from there.
- **`games`** takes several builds of one game where the platform bundles them together, as an APK does one for each ABI. Each is an `addGame` over a `b.dependency` of its own, for its own target, in one `zig build`. Pop's `build.zig` shows it: `-Dtarget` names either Android target, whose program `zig-out/pop/` holds, and its bundle is one APK of both. With no `--keystore` `cogtool` signs an APK with the debug key; a release key's flags are the game's to give, and Pop takes its keystore as `-Dkeystore`.
- **On iOS** the game gives `--simulator` where its target is the Simulator, and for a device `--sign` and `--profile`, which Pop takes as `-Dsign` and `-Dprofile`; with neither, the device's app is unsigned (see Shipping).
- **On Windows** it first runs `cogtool` with `--resources` and links the icon and the version it writes into the game's program, then bundles that. The program holds one of each, so there a game bundled twice does not link.
- **On macOS** a build that names no target is for the Mac it runs on, as any Zig build is, so its program asks for that Mac's own version of macOS, whatever the bundle's `Info.plist` says. What ships is built with `-Dtarget=aarch64-macos`, which asks for cog's oldest (see Targets).
- **A game that leaves `--files` out** is bundled without its files, and nothing says so.

### What a game in Zig weighs

Pop's program in its release mode, ReleaseFast and the web's ReleaseSmall, stripped, in bytes, cog and `wgpu-native` in it:

| System | arm64 | x86_64 |
|---|---|---|
| Linux | 8 833 080 | 9 750 000 |
| Windows, with its icon | 11 888 128 | 13 247 488 |
| macOS | 7 520 736 | |
| iOS | 7 445 624 | |
| Android, `libpop.so` | 11 694 040 | 12 706 592 |

The web's `game.wasm` is 938 000 bytes, 338 659 with gzip. All are of Pop with its discs from a prefab's file, built by `check-zig` for each target and stripped by `llvm-strip`, the web's as it is built. The prefab, its component described and its copies made took Pop's `game.wasm` from 936 779 bytes, 338 238 with gzip, cog the same in both, since a game that registers cog's builtins carries prefabs and their files' loader already.

The same game in C was measured with the prototype's Pop alone, a smaller game than today's, in ReleaseSmall: on Linux 8 988 000 bytes in C and 8 989 888 in Zig, on the web 903 404 and 904 987.

## Testing

- **`cog/test.h`** drives the engine from a test one frame at a time, in place of `cog_run`'s own loop: `cog_test_run` is a plain export, and the step, device loss and injected events are platform's api, the mix's render audio's and the element click ui's. It is public: it ships beside `cog.h`, its functions are in every build of the libraries, and games may test their own code with it. `cog_test_run` is in [api.md](api.md#tests), and the test fields in platform's, audio's and ui's sections, under Tests. audio's render and ui's click check that they are called from the body through `platform_api->test_body_ok`, and ui's click injects through platform's test fields.
- **Running:** `cog_test_run` calls the registered platform's `test_run`, which a game's plugin may wrap as it wraps any field (see Plugins, Composition); builtin platform's starts the engine as its desc says and calls the test's body wherever a loop of steps can run. That is directly on desktop, and on cog's own thread on Android. On iOS a windowed test's is inside UIKit's launch: `cog_test_run` hands the process to UIKit as `cog_run` does, and once the scene has connected and UIKit has launched, opens the window with no display link, then calls the body on the main thread, each step pumping the main run loop, as SDL's iOS main does, before its frame; an offscreen test's body runs directly, as on desktop, touching no UIKit. On web it is through JSPI, which lets wasm wait for the browser's next frame: each step suspends the game until it comes, then runs its frame; Chrome and Edge have it since 137, so tests on web run in Chromium. A windowed test's window is shown before the body runs: `cog_test_run` waits until the system shows it, with no time limit, so on a locked screen or a sleeping display it waits for them to come back, and steps never come before the window can be drawn. On macOS the test's window floats above other applications' windows and joins every Space, full-screen ones included, and is shown without bringing the test forward, which macOS refuses a process started in the background while the user works in another application: so the window is shown, and drawn, behind no one's work, and the keyboard stays where it was. Its window is never key unless clicked, so a test needing focus injects it, and it never goes fullscreen. It returns the body's exit code; on iOS, where UIKit never gives control back, it ends the process with it.
- **A step** runs one display frame: the injected events, every update that is due, waited for, one round of the background jobs, on the main thread (see Jobs), then render and present, which draws what those updates left. On the web a background item that asks the browser for a file, by a fetch or an IndexedDB request, or for an image's decode gives control back to it and waits there for the answer, through JSPI, with no time limit, so a step returns with none in flight and a load takes the steps it takes natively: running the whole round again would call the items waiting for a file a step early. Only the step a visibility change runs cannot wait, and the next step begins by waiting for the files it left. builtin gfx's answers from the device still come frames later. Time advances by the desc's frame time, 1/60 s by default, not by the clock, so updates, animations and timeouts counted in frames repeat exactly. The updates due are those whose slots fall within the frame time the step advances over, so at the default rate and frame time every step runs one update, and two at a rate of 120. `platform_api->test_step` returns false once the engine has quit, and the step whose update quit renders nothing; on iOS, where `platform_api->quit` does nothing, it never does, so the tests of quitting skip there, saying why.
- **Offscreen:** with no window, render draws into a texture of the desc's size, in the platform's screen format, which `gfx_api->get_screen_format` gives from the body on, and no system UI is touched. So on iOS and Android an offscreen test runs as a plain executable through `xcrun simctl spawn` or `adb shell`, with no app bundle or APK. The texture stands for the window: `platform_api->is_window_created` reads false, but the window's getters read the texture's size, focus, scale 1 and the whole texture as the safe area, and an injected resize resizes the texture. No display is read, so the display getters give 0, and no keyboard layout or key, so keys keep their US labels, or those the test records. A step whose render starts a readback waits for the GPU to finish the frame, so the readback is ready once the step returns, on any adapter; on web it waits through JSPI until the browser has mapped the frame's copies, then delivers them.
- **Injected events** are queued as if the system had sent them, and the next step's update sees them; those of input work under `cog_run` too (see Input): keys, text, an IME's composition, mouse, touch and gamepads; the window's resize, focus, close, minimize, scale, safe area and on-screen keyboard's area; and the app's suspend, resume and low memory. A key injected down while it is down is the system's repeat, and a mouse move's delta is the move from the last position. A gamepad is injected into a slot without one, named `""` and without motors, and its buttons, axes and disconnection need an injected one in the slot; otherwise the call fails. A test reads no real gamepad, so a pad plugged into the machine never takes a slot the test injects into. An injected resize acts as a real one, resizing the window's surface, and resets the safe area to the whole window, as on desktop; a resize to the size the window has, or a focus it has, delivers no event.
- **Device loss:** `platform_api->test_lose_device` loses the device at the next step, as a real loss would, since no real loss can be caused portably. It also works under `cog_run`, from any thread, losing the device at the next frame, so the release game binds it to a debug key. platform asks it of the registry's gfx, by `gfx_api->lose_device`, and without gfx, which has no device, it does nothing.
- **Audio:** with no audio device, `audio_api->test_render` pulls the next frames of the mix as stereo floats at 48 kHz: from miniaudio's engine running without a device natively, and from an `OfflineAudioContext` on web. Each call applies the queued calls first, so a change made between two calls lands at the frame where the first ended. On web each call renders an `OfflineAudioContext` of its own, exactly as long as the frames it asks for, the mix's nodes built anew in it from where each stands: its gain and fade, and a voice's place, rate, pause and stop. One context suspended between calls could not do that, since it suspends only on its 128-frame render quanta. The call waits for the browser through JSPI, as the steps do, and needs no audio device and no autoplay rule.

cog's own tests:

- **What a test program links:** `libcog.a`, as a game does. On Windows and Linux in Debug, it links cog's own archive with `wgpu-native` in a shared library beside it instead, built once from the same release, so that the build's cache, which keeps every program it links, does not take a copy of `wgpu-native` for each program at each edit. The other modes, `check-wgpu` and the zips' checks link `libcog.a` whole.
- **The harness** is our own, in C. `tests/test.h` registers tests by name, checks with `CHECK` and typed equalities, filters by name, runs a body in a child process whose output it gives without the lines the system wrote into it, started on Windows with no console window, so it never attaches to, or opens, a terminal's window that could take the foreground from a test's window, fails a test on any error cog logs that the test did not declare as expected, and calls what a test set to run at its end, passed or not, where it undoes what would outlive it, such as its mounts, so that no test depends on the order the tests run in. Each module's tests are one program in `tests/<module>/`; `zig build test` builds and runs them for the host, `zig build test-<module>` one alone, and `-Dtest-filter` picks tests. On the host and on the web the programs run at once, each reporting on stderr, which the build shows as the program ends, and its output captured; natively, platform's, gfx's and mcp's, which open windows, keep the terminal's, and with it run while no other windowed program or example runs, so that no window covers another's or takes its input. ui's and scene's, the slowest, run as several shards at once, each the shard its first arguments, `--shard <index>/<count>`, name: the filter's index-th test and every count-th after it. Unit tests may include their module's private header. A helper that waits for something steps as it waits, since background work moves only as the test steps. A test lasts at most a second, and the few that need more at most two (`AGENT-RULES.md`, Tests). Natively, with `COG_TEST_TRACE` naming a folder, each test program keeps a file there naming the test it runs, removed once its tests have run, so a CI step stopped at its time limit, as the Windows jobs' test steps are, says which test it stopped in.
- **Plugins in tests:** the harness's `main` registers the builtins once, after starting the forker, and fills `<module>_api` for the tests run in its own process. A fake is a plugin: where a test needs one, a recording gfx, a silent audio, a clock it steps, it is an API constructor wrapping or replacing the api, written as the tests need it, and the test runs its body in a `SPAWN`ed child, which composes first, the builtins then its fake, since modules keep an api from their first use. A child starts fresh, under kcov too, so each composes its own registry, and the registry has no reset call. A seam below a builtin, what fakes the system or the driver and what reads a module's insides, stays in its private header. Loaders, core's, are tested beside core's resources, and a plugin wrapping core sees each registration arrive. The registry's own tests, in `tests/core/builtin/`, since they read core's private header, run each in a child: register, get, override and drop, versions and `out_version`, payloads, a miss, the entries' growth, lifetimes' order and phases, registered folders, and gets from jobs. A test per boundary between modules wraps the api one builtin calls and sees the calls arrive, so every reach is shown to go through the registry.
- **Decoders in tests:** the harness registers cog's decoders wherever it registers the builtins, by `test_register_builtins()`, and in `test_register_headless()` too, which registers gfx's default font as well. A test of registering, of the order or of a decoder of its own runs in a child that composes its own.
- **Which implementation a test runs on:** a test that runs the engine composes on headless platform, gfx, audio and network, unless it checks what only a device gives: pixels, the mix, a real window or the system's input, an error only the GPU reports, or a server's answer. So platform's, gfx's, audio's and network's tests stay on builtin, but for those of the headless ones, and so do scene's drawing and sound tests, ui's and wickwalk's tests of pixels, and wickwalk's of the mix; scene's other tests, core's plugin tests, ui's and wickwalk's compose on headless, and need no display and no GPU. A child does so by `test_register_headless()`, in `tests/test.h`, which registers the four headless ones and the other modules' builtins one by one, where another calls `test_register_builtins()`. The harness's `main` registers the builtins.
- **A game's tests** fake cog's apis the same way: before `cog_test_run` a test registers the builtins, then, with `cog_api_register`, an API constructor wrapping the api it fakes. A clock it steps, for example, wraps platform's api, keeping every field but the clock's.
- **A game's tests on headless,** for its rules, menus and saves, with no display, GPU driver, sound card or network: `main()` registers the plugins one by one, headless ones in the builtins' place, then `cog_test_run`'s body steps the game and injects its input.

  ```c
  static const cog_platform_api *platform_api;

  static int body(void *payload) {
      start_game();                                    // the game's own
      platform_api->test_key_down(COG_KEY_ENTER);
      if (!platform_api->test_step()) return 1;
      return is_playing() ? 0 : 1;
  }

  int main(void) {
      cog_core_builtin_register();
      cog_platform_headless_register();
      cog_gfx_headless_register();
      cog_network_headless_register();
      cog_audio_headless_register();
      cog_ecs_builtin_register();
      cog_scene_builtin_register();
      cog_ui_builtin_register();
      cog_tween_builtin_register();
      cog_storefront_standalone_register();
      cog_localization_builtin_register();
      cog_decoder_register_builtins();
      platform_api = cog_platform_api_get();
      return cog_test_run(&(cog_test_desc){0}, body, NULL);
  }
  ```

  Every run gives the same result, since loads, updates and voices move only as the test steps. Pixels, the mix and what only the GPU refuses, such as a WGSL type error, need the builtins. A test that wants a server's answers wraps `cog.network` with an API constructor of its own, since headless's never come. So composed, a static program holds none of the four builtins' device code; a module the game does not use is left out the same way.
- **`zig build check-plugins`** links a program whose composition leaves audio, storefront, network and localization out, `tests/build/no_audio.c`, against `libcog.a` as an example is linked, and fails if the program holds any of audio's, miniaudio's, storefront's, network's or localization's symbols: any symbol their own sources for the target, compiled alone as `libcog.a`'s are, define globally, miniaudio's file included. It registers no MCP either, so it may hold none of MCP's symbols, of any module's tools' or of the PNG writer's. A second program, `tests/build/headless.c`, composes headless platform, gfx, audio and network with the other builtins, one by one, and fails if it holds any symbol the builtins' files outside `base/`, miniaudio's mixer and devices among them, define globally for those four, or any of MCP's, of its tools' or of wgpu-native's, its C API or its own crates; where the target is the host it also runs, with no display. Neither registers gfx's default font, so neither may hold its register function, which its file lies beside, nor the loader of prefabs' files, `cog_prefab_serialize`, `cog_component_write_json`, `cog_world_write_json` or `cog_world_read_json`, so neither may hold theirs, nor the loader of models, so neither may hold its symbols or meshoptimizer's, nor that of materials' files, nor `mesh_anim`, which only the 3D call registers, nor `terrain`, which no call but its own does, nor calls `cog_decoder_read_exact_png`, so neither may hold theirs. Rust's runtime, which wgpu-native's archive carries, is not looked for: a linker may take C's math functions, such as `fmod` and `sqrt`, from it, and in a Debug program Zig's undefined behaviour checker may take 128-bit arithmetic from it, which brings much of the rest. They are read with `llvm-nm`, else `nm`, as `check-vendor` reads the libraries. On the web it finds `llvm-nm-19` first, since only llvm-nm 19 or later reads a linked module's name section, an older one its exports alone; a Windows program has no symbol table, which Zig's linker never writes, so there `llvm-pdbutil dump -publics` reads the publics of the program's PDB, and neither program's file may name `winhttp.dll`, network's client, among the DLLs it imports. `ws2_32.dll`, MCP's sockets, is not looked for, since Rust's runtime brings it too. A third is the release game, `wickwalk`, built as `examples` builds it without `-Dmcp`: though its source registers MCP under its flag, it holds nothing of MCP's, of the tools' or of the PNG writer's. None of the three calls `cog_core_metrics_register`, `wickwalk` built without `-Dprofiling` too, and none may hold what profiling counts and formats with, the symbols of `src/core/builtin/metrics.c`, its `metrics_memory.c` and `metrics_text.c`, and `src/core/metrics_stretch.c` (see Profiling). `wickwalk`, which registers the loader of prefabs' files, holds neither of a save's two functions either, nor what lays out a world's tree, nor `cog_component_write_json`. A program for each decoder registers that one alone, with ecs, and holds none of the others', nor the JSON reader, which gfx's and audio's readers of a file's traits and the loader of prefabs' files call and it does not, nor that loader, its reading and its writing of a component, `cog_prefab_serialize` and a save's two functions, and the first two, which register none, hold none at all. One more, `tests/build/models.c`, registers the loader of models, which reads a component by that same code, and holds neither the loader of prefabs' files nor `cog_prefab_serialize`, `cog_component_write_json` nor a save's two functions, nor `mesh_anim`, `terrain` and the loader of materials' files, which it does not register, though it holds the reading of a material's keys and the loading of what they name, which it shares; on the web no program holds a decoder library, libopus, `stb_vorbis` and miniaudio among them, whatever it registers. A missing tool fails the step, naming it, and so does a list of the program's symbols lacking `cog_api_register`, so a program whose symbols could not be read never passes.
- **gfx and scene:** pixels are read back with `gfx_api->read_texture` at chosen probe points, exact where the format allows, and within a step of 8-bit sub-texel precision, D3D12's least, where a filtered sample lies beside a texel of another colour. There are no reference images, which differ between adapters. On web, whose device answers about shaders and pipelines some frames after they are made, where natively it answers at once, a probe reads the first render once every answer has been read, and scene's tests wait for those answers before they count renders, so each reads what natively the first render would. Scene's draws, batches, instance counts and order, and what each frame uploaded to the mirror, per column, in entities and bytes, are read through a private inspection hook, so a test sees an unchanged entity cost nothing. What sits above the GPU, such as the WGSL preprocessor, text layout, atlas packing and glyph rasters, needs no adapter.
- **Decoders** have a test program of their own, `tests/decoder/`, `zig build test-decoder`, over the public calls alone, natively and in Chromium: each format read against known pixels and samples, exact where the format is and within a few levels where it is lossy, a stream against the whole read, and again after a rewind; the web's reader of sounds' headers against what the native decoders tell of each file, whole and cut short; files truncated and broken; the order, each answer, and a file whose decoder is not registered; and decoders of the test's own, one that is still working for some calls among them. The browser is waited for through JSPI, with no time limit.
- **The JSON reader and writer** have a test program of their own, `tests/json/`, `zig build test-json`, over the public calls alone, with no engine started, natively and in Chromium: a file read as a caller reads it, each kind of value, numbers at the ends of their ranges, and strings' escapes; JSONTestSuite's cases that tell something apart, each refused with its message and line; a file cut anywhere; what a caller does wrong; and what is written, its numbers read back. The whole of [JSONTestSuite](https://github.com/nst/JSONTestSuite), its 95 good files taken and its 188 bad ones refused, is run by hand when the reader changes.
- **ecs** needs no window and no device: through its private header, `src/ecs/builtin/ecs.h`, its tests read a world's tables, their chunks and column offsets, its pool, and each chunk's versions, so storage, stamping, removal buffers and draining are checked where the public calls cannot see them, as well as through `cog.h`.
  - **Described components** by tables of the test's own, each refusal among them; cog's own have no test row by row: one writes and reads back every described component through its table.
  - **Prefabs** are ecs's tests too: made in code and by loaders of the test's own, copied, nested, loaded ahead and let go of, with components of the test's own, and counting what is allocated, so that no string or prefab leaks. What scene and ui add, a copy drawn, its animation starting as it appears, a label's words and an input's string, is in `tests/scene/` and `tests/ui/`.
  - **A prefab's file** is read from text in the test: each kind of value, another prefab copied in, each thing that is warned of, by its message and line, and each that fails the load; and what `cog_prefab_serialize` writes, loaded again, is the same prefab.
  - **One component written by itself** is read back over its default, every kind of field among them, and what JSON cannot say is written as an agent sees it.
  - **A world's save** is written and read by components and claims of the test's own: what is written and left out, the order, resources, ages, and a damaged text that changes nothing. That a world of scene's and ui's loads into another and draws the same, with nothing derived in the text, is in `tests/scene/` and `tests/ui/`.
  - The `prefabs` example's smoke runs show copies on screen, a save there is made and loaded by hand, by its keys, and `zig build bench-prefabs` measures both, by hand; no test asks how long anything took.
- **Models** have a test program of their own, `tests/gltf/`, `zig build test-gltf`, natively and in Chromium, on headless but where only pixels tell. Its models are small texts in the source, since a `.gltf` may hold its buffers in base64, so a test shows what it reads. Decided in [gltf: what proves it, an example and its models, the tests' files, and what it weighs and takes to load](https://github.com/dvoyni/cog/issues/2198).
  - **What is read** is checked through the public calls: the tree and its names, a mesh's vertices and layout, materials and samplers, custom properties, lights and cameras, which nodes are joints of which character and how that stands; each thing warned of, by its message; and each that fails the file, naming the place.
  - **Damaged files:** half a second of a fuzz program, from a fixed seed, on the host: models of the tests' with bytes changed, cut and joined, each laid against a page of memory that may not be read, so that one byte too far ends the program, and each loading or failing. `zig build fuzz-gltf` runs it for as long as `-Dfuzz-seconds=<seconds>` says, by hand; it prints its seed, names the one of the file that broke it, from which `COG_FUZZ_SEED=<seed>` begins another run, and keeps that file in `zig-out/fuzz-gltf/`. A change to what reads a file runs it.
  - **Khronos' sample models,** 157 of them, 656 MB: `tests/gltf/fetch_models.sh` fetches one commit of them, `6927e3f7`, into `tests/gltf/models/`: of each the smallest variant cog reads, its screenshot, and the variants that try a form, embedded, quantized, meshopt and WebP, 190 files to load in all. Each file is checked by the hash that commit has of it, and run again the script fetches only what is missing or damaged. `zig build check-models` loads every one on headless, eight at once, images decoded, and prints for each whether it loaded, its time and its warnings, and last those that failed: that did not load, or logged an error, as one does whose image is missing. It is run by hand when what reads a file changes, and by neither the suite nor CI; with nothing fetched it passes and says how to fetch. No model, image or export that was downloaded is ever committed. What each looks like was compared with Khronos' own pictures once, by eye, and those that differ are listed in How Khronos' models look, in Models, with why.
  - **Blender's own export:** a scene made by a script in Blender with no window, exported and loaded, by hand, and its light compared with Blender's render. What the exporter wrote is in the tests' texts.
  - **Its pieces** are run last first, with all that comes out checked again, stopped at each in turn by an unload and by a failure, counting what is allocated, and run on the workers at once under `cog_run`.
  - **Speed** is measured once as it is built, on the research's level, into Models, and no test asks how long anything took.
  - The `models` example's smoke runs show one on screen, and the checklist has its items.
- **mesh_anim** has a test program of its own, `tests/mesh_anim/`, `zig build test-mesh_anim`, natively and in Chromium, on headless but where only pixels tell, on skeletons and motions made in code, asked by their joints' places. Decided in [skeletal: what proves it, an example and its models, the tests, its weight on the web, and Zig](https://github.com/dvoyni/cog/issues/2294).
  - **What plays:** a fade cut short does not jump, a mix keeps step, a part gives itself back, and a save in mid-fade goes on.
  - **Joints:** a thing hung is at its joint in the same update, a rider on a horse's too; one is asked out of view and in a paused scene; a turn of each way is let go exactly, and a save keeps it.
  - **Other bodies:** a motion on other proportions keeps the limbs' lengths, and on the same ones is as it was made.
  - **Boxes** hold a body that lies down, leaps, mixes two motions, turns an arm, or plays another skeleton's motion.
  - **By pixels,** a few: a character's mesh in its pose, and after a lost device.
  - What scene does alone is in `tests/scene/`: its hooks, by a plugin of the test's own, a `cog_local_bounds` of the game's, and by pixels a bent shape beside a sprite and a text, for the binding they share, a body scaled to 0, and one shader of a game's own on a bent mesh and one with no joints. Hooks are core's tests', and what the loader makes of skins, bones and clips `tests/gltf/`'s: a lid that opens and holds, a part below a part, a root that stays where the game put it, and a turret no clip moves.
  - Khronos' clips, the free packs and a clip from Blender are gone through once, by hand, and `zig build bench-characters` measures, by hand; no test asks how long anything took. The `characters` example's smoke runs show it on screen, and the checklist has its items.
  - **Morph targets** are tested in the same program, on meshes made in code: which weight a mesh takes, with clothes put on later, a rider and its horse, letting go, and a save; a face over a walk and a blink over speech; boxes that hold the shape, under a motion and under the game's weights; packing, read back; and each refusal. By pixels, a few: a mesh where the sum of its targets puts it, with a skin and without, in a pass of depth alone too, a target that cancels a normal, and after a lost device. `tests/scene/` has a mesh's flag and another module's data, and `cog_morph` on vertices the test writes itself, in a draw where some instances have none and in one whose first instance is not 0, beside a skinned mesh, a sprite and a text; and `tests/gltf/` what the loader makes of a file's targets and of clips' weights, its fuzz program damaging them too. Khronos' samples, real faces and a face from Blender are gone through once, by hand, and `zig build bench-faces` and `bench-characters` measure, by hand. The `faces` example's smoke runs show it on screen, and the checklist has its items. Decided in [morph: what proves it, an example, the tests, its weight on the web and its time](https://github.com/dvoyni/cog/issues/2395).
- **terrain** has a test program of its own, `tests/terrain/`, `zig build test-terrain`, natively and in Chromium, on headless but where only pixels tell, on terrains made in code and files that are small texts in the source. Decided in [terrain: what proves it, an example, a benchmark, the tests, its weight on the web, and Zig](https://github.com/dvoyni/cog/issues/2345).
  - **The ground:** points on the triangle by the one diagonal, a hole, no terrain, one still loading; the same normal from both sides of an edge; and random rays over a rough land against walking every square.
  - **Files:** sizes and values that do not fit refused with their line, an unknown key warned of, a prefab with a terrain in it.
  - **Changes:** a read gives what was written, over an edge and a corner of four, holes opened and closed, grounds held in different channels, a reload that brings the file's back.
  - **By pixels, cracks:** the sky is one bright colour, the camera goes over the land at many places, and none of that colour is below the horizon, with patches of 16 beside 64 and slides over more than one level. **Seams:** one land drawn as one terrain and as four gives the same picture, far and near, and again with a crater and a path across the corner. **Out of view:** the picture is the same with every patch drawn, and the profiler counts far fewer without. And the ground stands where `get_points` says, holes are exact far away, steep ground is not stretched from any of its 8 directions, each feature shows, a shader of the game's own is drawn as cog's where it asks for the same, and all is there after a lost device.
  - What scene learned is in `tests/scene/`: variants by every kind of flag, `lit`'s and `unlit`'s pictures as they were, features, vars, a material's file, the measure of detail in each view, and, by a plugin of the test's own, an entity drawn several times and bindings and flags of its own, beside sprites, texts and skinned meshes; and that lights out of range skipped and not skipped give the same picture. Arrays and cubes of image files and what a shader tells of itself are `tests/gfx/`'s, a material's keys in a model's traits `tests/gltf/`'s, a PNG's exact bytes `tests/decoder/`'s, and `cut-landscape` `tests/cogtool/`'s.
  - `zig build bench-terrain` measures, by hand, and no test asks how long anything took. The `terrain` example's smoke runs show it on screen, the checklist has its items, and a real landscape out of World Creator is cut, drawn and looked at once, by hand.
- **ui**, through its private header, `src/ui/builtin/ui.h`, runs Go's layout tests on the layout function over its flat array, measuring text with Go's stand-in, each character 10 wide and 20 high, so their numbers stay round, its text infos and writes reaching the stand-in through a gfx wrapper each test's child composes after the builtins, and reads its allocation counter, so a still screen is shown to allocate nothing after its first frame, stamp nothing by ecs's versions and upload nothing by the mirror's per-column counts. Through `cog.h`, offscreen with a real font, its tests check boxes, wrapping and what is drawn through scene's inspection hook, and Go's interaction, focus, scrolling and text field tests run on entities, driven by injected events and `ui_api->test_click`, which clicks an element's centre and fails, injecting nothing, where another target covers it; a text field's tests see the text input ui turns on and the candidates' place it gives, through a text input wrapper, and pick the system whose habits it follows, through a platform wrapper, both of which their child composes the same way. On headless the platform wrapper says Linux unless a test names another system, so the shortcuts tested never follow the machine's, and macOS's are tested everywhere. ui keeps no pointers for tests to swap: it reaches gfx, platform and text input through the registry alone.
- **tween** needs no window, no device and no engine: a test creates a timeline, schedules, steps it by its own seconds and reads values back, so its tests run deterministically on every runner, the web and the phones included. Blending, easings, sequences, markers, skips, pauses and every logged refusal are checked through `cog.h`, by `tween_api`; through its private header, `src/tween/builtin/tween.h`, its tests read its allocation counter, so a step, its reads and its drain are shown to allocate nothing once the stores have grown. The `tween` example's smoke runs show it on screen.
- **storefront:** `standalone` has a test program of its own: what it answers, from any thread and before `cog_run`, and the last error of an empty name. **Steam's plugin has no automatic test:** it is tested by hand, with a game, `examples/storefront`, in one short pass, the "Steam" section of `docs/checklist.md`. A stand-in for Steam's library was refused. What it stands on is tested as the rest of cog is: each api a plugin of the test's own takes the place of or wraps, registered folders, loaded libraries, ui asking for the keyboard again, and `cogtool`'s flags and what it writes.
- **network** is tested through its api by one program, written once for every system, against one server, `tests/network/server.js`, in Node. The server starts on localhost, on one port for `http://` and `https://` alike, runs the test program with that port in the environment, `COG_NETWORK_SERVER`, and exits with the program's exit code. Android's runner passes the port on with `adb reverse`, iOS's through simctl, and the web's to its page. Without Node the tests skip and say so; on GitHub Actions they fail.
  - **Most use `http://` and `ws://`,** since the TLS is the system's. A certificate no one trusts, committed with the server, is refused. The one server outside is `https://api.github.com`, which refuses the WebSocket whose handshake libcurl's test sends over TLS; with no network that skips, but on GitHub Actions. No test takes a good certificate or refuses one of another name: a system's client that did either wrong would show in any game's build. What the tests send says nothing of who runs them.
  - **Failures are made on purpose,** each at an address of the server's: a refused port, no answer in time, a connection cut inside an answer, an answer past `max_answer`, a redirect, a compressed answer, and on the web one CORS does not allow; a WebSocket dropped with no close, a close with a code right after a message, a flood past `max_unread`, a ping, and a message in fragments. The desc's timeouts in them are fractions of a second.
  - **Suspending and quitting,** a `linger` that finishes and one that runs out, are told by what the server received.
  - **On Android** the same program runs as a plain executable, which starts Java's VM itself, through `libnativehelper.so`, as Android 14 lets it. Where the VM cannot be started so, as probably on Android 10 and 11, the tests skip and say why.
  - **In a real app** the client is seen in `examples/network`, whose smoke runs press no button, so they need no server; `test-apk` gives it `INTERNET`. The checklist presses its buttons.
- **localization** has a test program of its own, `tests/localization/`, `zig build test-localization`, over the api, with no window, natively and on the web:
  - **Tables:** which text of a key shows, in one table and across several, as they come and go; pointers from `localization_api->get` that outlive an insert, a change of language and another table's end; a key not found logged once; and calls from several threads at once.
  - **Files:** one language and several, two holding the same key finishing in either order, broken ones that leave nothing behind, and a loader of the test's own for another format.
  - **Values, numbers and plural forms,** the numbers against ICU's, written by its own code from its own copy of CLDR, and the forms against every whole number among Unicode's own samples, for every language, each in one test under a second; and wrong translations, each showing as written.
  - **The closest language,** by a table of what each player gets.

  The `localization` example's smoke runs show it on screen, with no error logged but its missing key's, and the checklist has its items.
- **mcp** is tested by one small program, `tests/mcp/`, with a client of its own written into it: it connects, sends, steps the game until the answer is there, and reads it, so it needs no Node, no thread and no display, and runs on the phones' runners as it is, with nothing forwarded. Requests and their answers are cases in a table, and the tools are tried along one played scenario, running and then paused, rather than each in an engine of its own. A test is there for what could break a game or mislead an agent.
  - **The server:** both eras of the protocol, by the requests Claude Code, Codex and Gemini CLI really send, recorded once; a request broken, or cut off at any byte, harming nothing; a foreign `Host` and any `Origin` refused; a taken port tried again with the game running on; and a game restarted on its port answering. Each run asks the system for a free port and gives it to the register call, so two runs at once never meet.
  - **Time:** a pause, steps and a resume, `platform_api->loop_time` moving by exactly the updates run and nothing jumping.
  - **Input:** a table of lists, each seen the same, update by update, twice on a paused game and once on a running one; a wrong step pressing nothing; and a click at the middle of the rectangle `ui_elements` gives pressing its button.
  - **Calls:** one given up, by time or by the agent, leaves nothing behind and the next works. The 30 s is a variable of the private header, `src/mcp/builtin/mcp.h`, which its test sets short: no test waits.
  - **Cost:** nothing is allocated while no agent calls.
  - **A world:** components of the test's own, looked at, searched, changed, created and destroyed through the tools; each thing refused changing nothing; and what a game's `COG_TERM_CHANGED` and `COG_TERM_REMOVED` queries see of it.
  - **A picture:** headless gfx refusing one, in words. One of a real window has no test here, and is looked at by hand; `read_frame`, which it is made from, has gfx's.
  - **wickwalk's** first level is played through MCP alone, from the menu to its end, on headless, by one of the game's own tests.
  - **By hand,** by whoever builds it: Claude Code plays that level on Linux and on a Mac, where a picture is taken with another window over the game. In the same game it finds the lanterns in the world, changes a value, puts in a prefab and destroys a thing. No agent runs in the suite. Windows is CI's tests' alone, and a real iPhone is not checked.
- **profiling** is tested by each module for its own metrics, in its own program, on headless where it can be, through `core_api`'s list alone, as a game reads it:
  - **In a `SPAWN`ed child,** since it is on for the whole process and before anything else: it composes with `test_register_headless()` or `test_register_builtins()`, then `cog_core_metrics_register()`, then `test_get_apis()`. `tests/metrics.h` finds a metric in the list by its name, and has two clocks for core's place: one that only the test moves, for times that come out exact, and one that moves at each read, for a test that a module's time is counted.
  - **core's,** in `tests/core/`: names, units and what stands; adds from jobs at once, none lost; a frame whole; what each call does while it is off; the call made too late; the text.
  - **The parts of a frame** add up to `cog.frame`, exactly by the first, whatever the machine does meanwhile, which is the only check of a time. No test waits for a second to pass: the text's second is made of frames whose `cog.frame` a test adds itself.
  - **`core_metrics`,** in `tests/mcp/`, by its client: a stretch of a paused game, by the first clock, with a metric that joins midway; its 120 frames and its 25 seconds; a call given up; and its refusal while profiling is off.
  - **`cog.gpu`** is tested on the builtin, where the machine's device has timestamps, and skips saying so where it has none, as the iOS Simulator's.
  - **By hand:** that a profiler shows the threads' and the functions' names, and the checklist's item on the Android phone.
- **audio** is checked from the rendered mix: volumes and fades, pan and falloff, buses and pause, voices ending, streamed sounds, suspend and resume, and the silent run on miniaudio's null backend. A sine decoded and streamed renders alike: natively sample for sample, and on web, where the browser resamples the one and cog the other, within linear interpolation's error on the sine, away from the sound's ends. On web, decoded sounds are also checked with the browser's decoder made to refuse, which fails them, streamed ones looping with no gap in the rendered mix, and voices ending, stopped, paused, and held or stopped by their buses, and streamed voices ending, stopped, paused and pitched, as WebAudio plays them, in its context's own time, which each check waits for with no time limit, and with the autoplay rule relaxed; platform's program, where the rule holds, checks the context waiting for the first input and suspended in a hidden tab. No output, a new one, a changed default and Android's disconnected stream are a fake system's, through audio's private header, whose output the test pulls the mix for; a real headset unplugged is the checklist's.
- **platform:** files, time, jobs and sync are unit tests, and windows are engine tests under CI's display servers. Each system's own translation of input is tested with real events where the system can send them: `SendInput` on Windows, XTest on X11, virtual pads made through `/dev/uinput` for Linux's gamepads, posted `NSEvent`s on macOS and dispatched DOM events on web. Linux's IBus is tested against a stand-in input context, and its keep-awake against a stand-in screensaver, which the test serves on the session bus `dbus-run-session` gives. Windows' IMM32 is tested through its input context's calls replaced, since no IME's composition can be sent there, and a real IME is left to the checklist. No client can make another's keys on Wayland, so its keyboard and `text-input-v3` are tested with events fed as the compositor's through platform's private header, and real typing there is left to the checklist, as the phones are. iOS's view hands each touch to C behind platform's private header, so its touches are tested there without UIKit, and real fingers on the iPhone are left to the checklist.
- **A game in Zig** is kept working by these:
  - **`zig build check-headers`** also translates `cog.h` and compiles every declaration of cog's in it, calling none, and compiles every function of the binding against it, on every target it runs for. It skips by name the three functions Zig cannot call and the macros that do not translate, and by how their names begin those that fill a component's table, `COG_FIELD_*` but for the kinds (see What Zig cannot call), and nothing else; a name it skips that is no longer in the headers fails it. A macro that takes arguments translates to a generic function, whose body Zig compiles only where it is called, so of those it checks only that they translate. It also builds a component of each check `describeComponent` makes, `tests/headers/component_refused.zig`, and expects its error. So a header that no longer translates fails in the commit that makes it, the failure naming the function.
  - **The binding's tests,** `bindings/zig/cog_tests.zig`, run with no window over the headless implementations, in `zig build test` and alone in `zig build test-zig`. They are a test program as each module's is, run by the same harness, which `tests/zig/zig_tests.c` joins them to, each test in a child, so they run wherever the modules' do: on the host, under kcov, in Chromium, on Android and in the Simulator. They cover each thing the binding has, an empty list from cog's NULL and an entity made from values known at compile time among them, and that `getApi` gives every api whose version the headers name. A test is named for what of the binding it covers, and the file does not compile while something has none, so `check-headers`, which compiles it, leaves out nothing of the binding.
  - **`exportMain`'s test,** `bindings/zig/main_test.zig`, a game of a few lines with a main of its own, runs in the same two steps on the host, and is built alone elsewhere. `zig build check-web` builds it for the web too, in Debug and ReleaseSmall, and checks that its log and its panics import nothing from WASI.
  - **`zig build check-zig`** copies the files `build.zig.zon`'s `.paths` names, read from it and never from a second list, and no others, and from that copy builds `libcog.a` for the target, the host's `cogtool`, and Pop, in `bindings/zig/example/`, with cog taken as a package, then bundles it; on Windows it checks that the bundled exe holds a version. So a file cog's build needs and the package does not name fails it. What a build run in the example's own folder leaves there, its cache and its output, is not copied. It is run for each of the ten targets, Apple's on a Mac, and Android's where there is an NDK, saying so where there is none.
  - **Pop runs wherever the C examples run:** its smoke runs are on the desktop hosts, by `zig build run-pop`, which builds it from `check-zig`'s copy with its own `-Dsmoke`, so that it quits once it has drawn a frame with everything it loads, a file from its folder and one from its `data.pack` among them, and runs it from `addGame`'s folder and from `addBundle`'s, with its saves in the build's cache, as the examples' are, in Chromium beside them in `test-web`, where a click pops a disc and the best score is read back after a reload, and its bundle starts with its files, on the Android emulator in `test-apk`, as `addBundle`'s one APK of both ABIs, and in the iOS Simulator, by `zig build run-pop -Dtarget=aarch64-ios-simulator`: `tests/build/simulator_start.sh` installs its bundle in a device of its own and starts it there, with the same `-Dsmoke`, until Pop logs that it has drawn, where the script stops it, since an app on iOS does not quit itself. Real phones are the checklist's.
- **The web's smoke run:** `zig build test-web` builds the games in `tests/web/` and every example for `wasm32` at `-Doptimize`, each example beside the files it ships, and Pop, the example in Zig, from `check-zig`'s copy, as `addGame` makes its folder, checks that none imports from WASI, and that one that leaves network out imports none of its JavaScript, and runs each in Playwright's Chromium, headless and muted, served from localhost with each file's length, as a static host sends it and the read-only disk's stat reads it, `game.wasm` as `application/wasm` and once as `application/octet-stream`. Playwright's clock stands in for the browser's, paused as each page loads and run forward by the test, so `performance.now()` repeats exactly, and the animation frames come every 16 ms on it. Where they fall in its 16 ms grid depends on the real time between the clock's install and its pause, which it replays in whole milliseconds, so a check that counts updates runs the clock to a time whose last 16 ms holds no update's slot, and counts the same updates wherever the frames fall; that time is a whole millisecond, since Playwright runs its clock to the next whole one. The minimal example and the game asking for a window run bundled too, by the host's `cogtool bundle web` with `tests/cogtool/fixture` as their files: started, titled and filling the window, with `game.wasm` served as `application/octet-stream` too, their files, notices and favicon answering beside `index.html`, and without WebGPU the page's message shown. A game that loses its device with `platform_api->test_lose_device` as it first renders runs in Chromium launched as the test programs' runner below launches it, where it has a device: the next frame destroys the device and renders nothing until the new device has come, the lost event comes once, at the start of an update, and rendering resumes, a pixel read back from the screen showing what the new device drew; and with the adapter asked for after the loss answering null, the engine logs why and stops. A game that quits with a save's write in flight ends its frames, and the browser stores the save; one that quits with requests in flight drops the one with no `linger` and leaves the other to the browser. A game whose page is hidden with two WebSockets open reads what came meanwhile once it is shown, one of them closed while it was hidden for passing its `max_unread`, and what it sends on a third as it quits still arrives, before its close; the network tests' server is started for it. Each example runs 60 frames there with no error logged but the missing key the localization example shows on purpose, and one that opens a window draws 60 once its device has come; the files example, whose walk through its file space waits on fetches in real time, runs instead until the walk's last line, however many frames that takes, and logs no error but cog's refusal of `../outside.txt`, which it means to; the prefabs example's 60 frames are counted from its files' being loaded, which also waits on fetches; the browser's own console line for a 404 is the read-only disk's not found, no error of the example's. The release game plays its web build's Opus music there past the end of its loop, on an `OfflineAudioContext` in the page's `AudioContext`'s place, rendered a piece at a time once the game has fed it, so no real time decides what is heard: the second round is the first over again, sample for sample. Pop runs there on cog's page: Playwright's clicks pop a disc, and after a reload Pop logs the best score it reads back from the browser's storage. Its bundle, as `addBundle` makes it, runs until its files are loaded, with a favicon of its own. It also runs the test programs in `tests/web/programs/` through the runner below, to check that a failed test, an undeclared error, a trap and a test that stops stepping each fail the run, that the filter picks tests, and that a launch option reaches Chromium. A scenario that has not ended after 120 s of real time fails, named with the last lines its page wrote, and ends the run, as the runner's test timeout does. `tests/web/smoke.js` finds Playwright through `NODE_PATH` and its browsers through `PLAYWRIGHT_BROWSERS_PATH`.
- **Tests on the web:** `zig build test` for `wasm32` builds each module's test program as a game, a reactor beside `cog.js`, and `tests/web/runner.js` runs it: it serves the program's folder from localhost, with the files its tests read over HTTP, such as the disks' in `tests/platform/served`, laid out as an example's folder, loads its page, `harness.html`, in Playwright's Chromium, muted, with `--enable-unsafe-webgpu --use-webgpu-adapter=swiftshader`, and on Linux `--enable-features=Vulkan`, without which its buffers mapped at creation fail once the canvas has shown a few frames, prints what the program writes to the console on stderr, and exits with its exit code. It is Playwright's full Chromium, never its headless shell, which finds no WebGPU adapter on Linux and elsewhere destroys a device once the canvas has shown a frame of it. On Linux Chromium runs headed, under Xvfb on CI; elsewhere it runs headless. A program can add launch options of its own, such as the autoplay rule's.
  - The page, `harness.js`, stands in for the few WASI calls a test program makes: its stdout and stderr go to the console line by line, its arguments come from the page's URL, `-Dtest-filter` among them, as the port of the server network's program talks to does, and `exit()` ends it. It gives the harness a module of its own, through which the runner hears each test start; a test that runs longer than the runner's timeout, 120 s, fails the run naming it, so a body that stops stepping never hangs the job, and a trap fails it at once.
  - The page gives the animation frames itself, each in a task of its own, one after another, in place of the browser's at the display's rate: a step waits for one, so a test of a hundred steps would take almost two seconds. The browser's answers still come between them, and nothing a test checks rests on the frames' real rate. The smoke run keeps the browser's own frames.
  - `SPAWN` runs its child in a page of its own, an iframe over the program's, as a process of its own natively, and waits for it through JSPI: its output is what it writes and logs, a trap ends it as aborted, and the engine failing, its message shown in the canvas's place, ends it with exit code 1, as natively. The iframe navigates itself to the child's page and its permissions policy allows no autoplay, so the program page's user activation, which an earlier child's trusted input gave it, never lets the child's audio start: that waits for the child's own first input. A child that calls `cog_run` skips its test, since `cog_run` returns at once on the web; the smoke run checks `cog_run` there.
  - A test dispatches DOM events into its page through `test_web_run_script`, which runs JavaScript there; such events carry no user activation, which fullscreen, the pointer lock, audio's start and opening a URL need. `test_web_trusted_click` and `test_web_trusted_key_press` ask the runner for Playwright's trusted input, which gives it. `test_web_devtools` sends a method of the DevTools protocol through the runner's session, for Chromium's own input a script cannot make, as an IME's composition through `Input.imeSetComposition`. `test_web_resize_viewport` asks it to resize the page's viewport, as a user resizing the browser's window would. The runner hears the page through a binding of the DevTools protocol, since Playwright's exposed functions give the page user activation as they return.
  - Tests needing worker threads skip and say why: the web build is single-threaded.
- **Tests on Android:** `zig build test` for an Android target builds `tests/android/runner.c` for the host, which runs each module's test program on the device adb sees: adb on `PATH`, else in the platform-tools of the SDK `ANDROID_HOME` or `ANDROID_SDK_ROOT` names, and the device `ANDROID_SERIAL` names where several are attached. With no device, it fails saying to start an emulator or attach a phone. It pushes the program into a folder of its own under `-Dandroid-test-folder`, `/data/local/tmp/cog` by default, runs it there through `adb shell` with the filter, its temporary files in that folder too and `GITHUB_ACTIONS` as the host has it, so a test that runs only on GitHub Actions' disposable runner, as the audio output's, runs on CI's emulator too, removes the folder, and exits with the program's exit code, which `adb shell` returns, so a failing test fails the step. The same runs on a phone. The program runs as a plain executable, with no APK, its children processes of their own as on desktop; cog's console there is its stderr, so a child's output holds what cog logged, and the lines Mali's driver writes are dropped from it as Apple's NSLog lines are. It ends with `_Exit` once its output is flushed, since Mali's driver crashes in its static destructors at a normal exit while its device lives, and so does `core_api->fail_engine` on Android. Tests needing a window, the activity or JNI skip under `adb shell`, saying why. `zig build test-apk` for an Android target bundles every example with the host's `cogtool bundle android`, each with the files it ships, cog's launcher icons and the `VIBRATE` permission, the network example's with `INTERNET` too, locked to landscape and signed with a release key the JDK's `keytool` makes in the build's cache, never the user's, and beside them Pop, the example in Zig, from `check-zig`'s copy, by its own build, signed with the same key, and the runner takes the APKs in turn: it installs one on the device, starts `CogActivity` with `adb shell am start`, waits with no time limit for cog's start line from the app in logcat, then, for an example that declares lines, below, which may come some updates later, waits with no time limit for the app to end by itself, as the system's `am_proc_died` event tells, as the files example quits once it has shown its reads, or, where the example runs until it is closed, as localization does, for as many errors of cog's as it declares, then stops it, checks the error and fatal lines the app logged since its start, and uninstalls it. As a test fails on an error it did not declare, the check fails on any line but those its example logs on purpose, which the runner declares per example, in full, and on a declared line that never came, so a reworded message cannot hide: the files example's refusal of `../outside.txt` is one, and the key with no translation of localization's another. The lines the system logs in every app's process, which the runner lists, are left out, as the harness drops Mali's stderr line: Mali's driver's as the app makes a Vulkan device, ART's on a debuggable system starting an app that is not, and the emulator's graphics' as the window gets its surface. The app's lines are told by its user ID, since one that quits at once has ended by the time its process is looked for, and from the moment before its start, since an app installed may take the user ID of one uninstalled just before it. An app whose example declares no lines is stopped once its start line came, so errors it would log only after that go unseen, since waiting a set time for them would make the check depend on timing. It installs an app, so on a phone it runs only when the phone may take one.
- **Tests on iOS:** `zig build test` for the arm64 Simulator builds `tests/ios/runner.c` for the Mac, which runs each module's test program in the booted Simulator through `xcrun simctl spawn booted`, with the filter, and `GITHUB_ACTIONS` and `COG_NETWORK_SERVER` as the Mac has them, passed on through simctl's `SIMCTL_CHILD_` prefix, and exits with the program's exit code, which simctl returns, so a failing test fails the step. The programs run at once, scene's and ui's as shards, as on the host, since none opens a window there. With no booted device, it fails saying how to boot one, headless with `xcrun simctl boot`. A spawned process sees the Mac's files, so the program runs where the build wrote it, by its full path, which its children are spawned by, and nothing is copied. It runs as a plain executable, with no app, its children processes of their own as on desktop, so tests needing a window skip, saying why, and `cog_test_run` fails a windowed run there. A spawned process may get no Metal, as where the Mac lends the Simulator no GPU, where an app's process gets it. So the runner first spawns the harness's own child `gets_a_metal_device`, and where that gets no Metal device, or where `COG_SIMULATOR_APP` is set, it runs the program as an app instead: bundled by the host's `cogtool bundle ios --simulator`, which the build passes it, installed in the booted device, launched there with the filter by `xcrun simctl launch --console-pty`, whose console carries its output, and uninstalled, one app at a time, since iOS suspends an app another covers. An app spawns its children there as a plain executable does, and they get Metal. simctl gives no app's exit code, so the program's last line, its counts, tells its outcome: counting a failure, or never written, it fails the step. The children are no apps either, so tests needing a window skip there too; but they share the app's bundle, which `cog_test_run` cannot tell from an app's, so the test of a windowed run outside an app skips. A child the engine ends for want of a GPU adapter still skips its test, saying so, where the test program, which the same Simulator runs, gets no Metal device either, so a missing adapter with Metal there fails. On a device an app cannot spawn processes, so a windowed test needs a test app running one engine test per launch, named in its launch arguments as the harness takes a child's, `--child <name>`.
- **Skips:** a test that needs what its machine lacks skips and says why, such as focus for a background process on Windows, a minimize on bare X or Wayland, or Metal in a spawned Simulator process. A Windows test that takes the foreground for its window, to send it real input or activate it, skips too where another window takes the foreground from it mid-test, naming that window, since what it sent may have gone there: which window takes it is the runner's, such as a terminal's, not the test's.
- **Occluded windows:** a windowed test whose window the system gives no frame to draw, since something covers it, as wgpu's Metal backend reports, skips and says so, before any check of its child's output, off GitHub Actions, and fails on them, where nothing covers it. So a test that draws into a window on macOS, and checks it was drawn, does so in a windowed `cog_test_run`, which shows the window before the body, never under `cog_run`, whose first frames may come before the window server has shown the window it just opened and find it occluded.

CI:

| Job | Runner | Builds the zips for | Runs |
|---|---|---|---|
| Linux tests | `ubuntu-latest` | none | Unit tests; engine tests on lavapipe under Xvfb, bare and with openbox, with XTest; on Wayland under mutter from GNOME 48 or newer, which offers `fifo-v1`, run from a container where the runner's own is older, and under weston, which lacks it and `xdg-decoration`, for the last resort and libdecor's frame, with its output at scale 1 and at scale 2; under openbox, mutter and weston platform's and gfx's tests alone, the only programs that open a window |
| Linux web | `ubuntu-latest` | none | Web tests in Playwright's Chromium with SwiftShader under Xvfb; the check of the minified `cog.js` |
| Linux Android | `ubuntu-latest` | none | Android offscreen tests on an x86_64 API 34 emulator with KVM, and every example's APK installed and started there; the dex check |
| Linux coverage | `ubuntu-latest` | none | The tests under kcov, in Debug, whose lines it counts |
| Linux tools zips, for a release | `ubuntu-latest` | the tools zips for every desktop host | The host's `cogtool` from its zip |
| Linux zips, a job for each target, for a release | `ubuntu-latest` | Windows, Linux, Android and the web | An example linked by gcc against both libraries; an example linked by `zig cc` from each web zip, run in Chromium |
| Linux arm64 | `ubuntu-24.04-arm` | none | Unit and engine tests on lavapipe, under Xvfb, with XTest, and platform's and gfx's again with openbox |
| Linux arm64 on Wayland | `ubuntu-24.04-arm` | none | Platform's and gfx's tests on Wayland under mutter from GNOME 48 or newer from a container and under weston at scale 1 and 2, a job of its own so that each fits its time limit on the slower arm64 runners |
| Windows | `windows-latest` | none | Unit and engine tests on WARP in its interactive session, with `SendInput`, once the hosted agent's console, which Windows Terminal shows over the screen's centre, is minimised |
| Windows arm64 | `windows-11-arm` | none | The same as Windows, once the image's full-screen Microsoft account sign-in window, and the Start and Search it leaves shown, are closed, and the hosted agent's console, which some sessions show in conhost's window, is minimised, and for a release the arm64 `cogtool` from its tools zip |
| macOS, for a release | `macos-latest` | macOS, iOS | Unit and engine tests on the runner's paravirtual Metal, its display kept awake for the job so no screensaver or sleep covers a test's window, with posted `NSEvent`s; iOS offscreen tests in the Simulator in both thread modes, spawned there, or run as an app where a spawned process gets no Metal; the minimal example bundled by `cogtool bundle ios --simulator`, installed in a Simulator device of its own and started there until cog's start line comes, and Pop, as `addBundle` makes it, until it has drawn; an example linked by Apple clang against both libraries, and with the iOS zips' README lines for the device's SDK and the Simulator's |
| macOS from Linux, after macOS, for a release | `ubuntu-latest` | none | The macOS link with the framework stubs, from the macOS job's zips |
| MSVC, after the zips, for a release | `windows-latest` and `windows-11-arm` | none | An example linked by MSVC against the DLL, and by `zig cc` against `libcog.a` and the DLL with the README's lines, from the Linux zips: x86_64's on `windows-latest`, and arm64's with MSVC's arm64 tools on `windows-11-arm` |

- CI runs once for a commit: for a pull request, for a push to `main`, and for a `v*` tag, and not for a push to another branch. Each job builds what it tests with the pinned Zig. Those the table marks for a release run for a `v*` tag, whose zips they build and link, and where the workflow is started by hand, so that no pull request waits for builds for other targets; before the tag `tests/suite.sh release` runs them, and the tests in the other modes, on Linux and on a Mac. The tests run in the mode games ship, ReleaseFast, and ReleaseSmall on the web; those of a release run in Debug, single-thread and ReleaseSmall too. x86_64 Linux's jobs run at once, so that none waits for another, and `linux`, the check a pull request needs of them, passes once all have. macOS's two are among a release's since GitHub often has no macOS runner for hours: until then `tests/suite.sh` on a Mac stands in for macOS's, and nothing for iOS's before `tests/suite.sh release`. Skipped, they pass a pull request's checks, as do MSVC's, which run with no step. A `v*` tag publishes the zips only once every job passes. The arm64 jobs test Linux and Windows on arm64.
- **Coverage:** the Linux coverage job runs the tests under kcov with `zig build test -Dkcov`, which merges every test program's report into `zig-out/kcov/`, and uploads to Codecov. kcov reads the tests' debug info, so it needs no instrumentation; Zig ships no runtime for clang's. It counts a line by the breakpoint it writes into the program's memory, which a fork copies and an exec drops, so a child started as the program anew would count for nothing. So under kcov, with `COG_TEST_FORK` set, the harness forks the children `SPAWN` runs: `tests/fork.c`'s forker, a process each test program forks before its tests, forks each child as it is asked for, with the environment of that moment, so a child starts as clean as one started anew, and its output and exit code, or its abort, reach the test alike. A kcov of each child's own would count them too, but a kcov cannot start inside a traced process, and would read the program's debug info again for each of some 700 children. What a test runs by `RUN_PROGRAM`, such as `cogtool` itself, is another program and is not counted. kcov measures each test program's own code alone, with `--skip-solibs`, not the shared libraries it and its children load: a program links cog statically, so its own code is all of cog it runs, and kcov keeps one table of breakpoints for every process it traces, so a library one child loads, which with ASLR off, as kcov runs them, lies where another process has other code, would have kcov write into that code. The dynamic library loaded by the game cogtool's tests bundle did so in test-cogtool's libc, crashing it. It passes each program's exit code through, so a failing test, in the program or in a child, still fails the job. kcov reads `src/`, `include/` and `tools/cogtool/` alone, without `src/decoder/web/`, whose readers of headers the decoders' tests run on every system, and `codecov.yml` leaves out what never runs there, `vendor/`, `tests/`, `examples/` and the other systems' per-OS directories, so the figure is of the code that job runs. Without `-Dtest-filter`, `tests/build/coverage.c` then checks the merged report: it holds no file of those, and counts lines only children run, `cog_run`'s loop and the out-of-memory error that aborts one. A failed upload fails the job, but for a `v*` tag, so that an outage of Codecov's never holds a release. On a pull request Codecov's `project` status fails where the coverage falls more than 1% below the base commit's, and `patch`, that of the changed lines, only informs, since they may be code another system runs.

Before each release:

- `tests/suite.sh release` runs the tests in Debug, single-thread and ReleaseSmall, on Linux and on a Mac, there in the Simulator too, and builds and checks every target's zips, Apple's on the Mac.
- The full suite runs natively on the owner's machines, where nothing skips for want of a GPU or focus: `zig build test` on macOS, Windows and Linux, the offscreen tests on an Android phone through `adb shell`, and a test app on an iPhone once the owner tests on one, after v0.1.0, which is released without it.
- The checklist runs the web in Chrome, Edge and Firefox on Windows, in Chrome, Firefox and Safari on macOS, in Chrome on Android and in Safari on iOS, and the page's message without WebGPU in Firefox and Chrome on Linux.
- `docs/checklist.md` lists what tests cannot judge. Its exact items are written with the release game, and each release copies it into its issue and ticks it there, per platform, but for its notarized macOS section, which needs a paid Apple Developer Program membership, for a Developer ID and Apple's notary service, and is copied only once the owner has one, and its iPhone section, which runs after v0.1.0, once the owner tests on an iPhone. Safari on the iPhone runs in v0.1.0's. It covers:
  - each example and the release game running, and on the phones Pop, the example in Zig;
  - every input the platform has, on-screen keyboards and gamepads included;
  - the release game's menus by mouse, touch, gamepad and keyboard, and the focused look;
  - an IME's composition drawn in a field, with candidates beside it and no second composition drawn by the system, in Japanese and in Korean, leaving a field mid-syllable;
  - a field kept clear of the on-screen keyboard on the phones;
  - Pinyin and Japanese offered to a field on the iPhone;
  - sound heard without clicks, and following an unplugged headset;
  - Opus streamed in Safari, on the Mac and on the iPhone, and there WebP and ASTC images, and Opus and Vorbis decoded and streamed, too;
  - loading from a pack;
  - going to the background and back, on phones and in a hidden tab;
  - closing, minimizing and fullscreen on desktop;
  - rotation and the safe area on phones;
  - a device loss from the release game's debug key;
  - a game on Steam, on app 480: with Steam closed, the overlay, an unlock's popup, a link, the store page, starting again through Steam, and Steam's keyboard on a Steam Deck or in Big Picture;
  - the network example's request and its WebSocket on each system, and on a phone after going to the background and back;
  - the localization example's texts, numbers and fonts as its language and its count change;
  - the prefabs example's turrets, bullets and tower;
  - the characters example's figure, chest and crowd, and on the Android phone the crowd of 100 with profiling on, at 60 frames a second;
  - frame pacing on phones.

## Roadmap

Where the design is headed, by release. Everything above is the current release unless placed later here.

- **v0.1.0**: core, math, platform, gfx and audio as designed; scene with nodes, cameras, lights, meshes, materials and the forward pipeline without shadows; sprites, flipbooks and text from atlases and fonts; debug drawing. It is released once all six platforms pass: CI builds every zip and runs its tests, the full test suite runs natively, and the examples and the release game run through a written checklist on native hardware: macOS, Windows, Linux under X11 and Wayland, the web in the supported browsers, Safari on a real iPhone among them, and a real Android phone. The iPhone's own runs, its test apps and its checklist section, follow v0.1.0, as notarization does, once the owner tests on an iPhone.
- **v0.2.0**: scene as a simple ECS. The ecs module; scene over a world, its node API removed at once; the examples and the release game on it; and its proof, a benchmark measuring a frame's calls and time against v0.1.0's, from C and from one binding. Then UI: the ui module on scene's tree, with Go's layout, the pointer, scroll areas, focus and text fields, an IME's composition drawn in the game and candidates placed beside the field; the `ui` example, the release game's menus, and a benchmark of its own. Then tween: timed overrides on the game's own model, named by string paths, with sequences, easings and markers on timelines the game steps; the `tween` example. Then storefront: a plugin of several apis with a lifetime of its own, files, the language, links and text input in apis of their own, files a plugin carries and `cogtool` ships, `cog.storefront` with standalone and Steam's plugin, and the `storefront` example. Then rich text: icons and font runs among a text's letters, by markers in its string. Then network: `cog.network`, HTTPS requests and WebSockets over each system's own client, always offline on headless, and the `network` example. Then MCP: a plugin a game registers itself, through which an agent pauses and steps a running game, plays it through input, sees its frame, finds its ui's elements and lists its voices, with tools of the game's own; shown by the release game built with `-Dmcp`, with a guide, `docs/mcp.md`. Then a game in Zig: the binding over the translated headers, cog as a package a game's build takes from source, `addGame` and `addBundle`, and Pop, the example. Then formats: images and sounds in much smaller files, WebP and Opus the preferred, read by decoders a game registers, the browser's on the web, whose build carries none; BC and ASTC uploaded as they are from KTX2, prebaked atlases, and resource sets for each build's own files; shown by the release game's web build. Then localization: `cog.localization`, string tables a game loads, values, numbers and plural forms put in as each language wants them, and the closest language the game has, in the scripts cog lays out left to right with no shaping; the `localization` example. Then profiling: metrics, a frame's time by its parts, its draws, its writes and its memory, cog's and the game's own in one list, off until one call turns it on; the GPU's time of a whole frame, natively; the metrics as text on the screen, shown by the `debug` example, and to an agent by one tool; named threads and kept function names for desktop profilers; with a guide, `docs/profiling.md`. It is released as v0.1.0 is, on all six platforms.
- **v0.3.0**: 3D, so that a small 3D game can ship on cog, and prefabs, which 2D games use too. Each is a map of its own, and [spec-v0.3.0.md](spec-v0.3.0.md) frames them:
  - Prefabs: components' fields described, sets of entities kept as a value, copied many at once and read from a file of their own, and JSON read and written by one reader and one writer: [cog: prefabs, a set of entities kept as a value and put into a world as often as a game asks](https://github.com/dvoyni/cog/issues/2116).
  - Models: the loader of glTF files, `.glb` and `.gltf`, each a prefab, with its materials, images, lights and what an artist wrote for the game, by its own call, `cog_plugin_register_builtins_3d`; with what `lit` gains for them, a loader's work in pieces and a copy's own colour: [cog: glTF models, a file's meshes, materials and nodes loaded and put into a world](https://github.com/dvoyni/cog/issues/2115).
  - Saves: a world, or some of its entities with all below them, written as JSON beside a game's own data and read back into a world, by two plain functions over the components described: [ecs: a world saved and loaded](https://github.com/dvoyni/cog/issues/2150).
  - An agent's tools over a world: its entities found by the tree or by their components, their values read and changed, entities created from components or a prefab and destroyed, over the same descriptions, in any game with MCP: [mcp: an agent's tools over a world, its entities and components read and changed](https://github.com/dvoyni/cog/issues/2151).
  - Skeletal animation: a model's skins and clips, played, faded, mixed in step and on parts of the body, on characters of another file too; a joint's place asked, things hung on joints and joints turned by the game; chests' lids and other plain nodes that clips move; meshes bent in `lit`, `unlit` and a game's own shader; and hooks, by which one plugin calls others at a moment of its work: [cog: skeletal animation, a model's skins and clips played, blended and asked for a joint's place](https://github.com/dvoyni/cog/issues/2117).
  - Terrain: large landscapes of square pieces with no seam between them, simpler with distance, with holes, painted with up to 8 blended grounds each, changed in play, and asked where the ground is; cut by `cogtool` from what other tools write. With it what any 3D game gains: a material's file, `*.material.json`, with its vars and features, variants for every shader, texture arrays and cubemaps from image files, and one measure and one control of detail: [cog: terrain, a large landscape in seamless chunks, simpler with distance and painted with blended materials](https://github.com/dvoyni/cog/issues/2332).
  - Morph targets: a mesh's shape changed by weights, a face's smile or a body's size, given once by name for all of a character's meshes or moved by its clips, a face over a body among them; moved by the GPU once a frame, in `lit`, `unlit` and a game's own shader, in models and in meshes made in code: [cog: morph targets, a mesh's shape moved between the ones its model holds](https://github.com/dvoyni/cog/issues/2118).
  - Light: [cog: shadows in the forward pipeline, from the sun and from spot lights](https://github.com/dvoyni/cog/issues/2119), a `depth` pass from each shadow-casting light into a shadow map array before the color passes, with the shadow maps, a comparison sampler and per-light shadow data in group 2, declared with a shadow lookup function by `#include cog:wgsl/forward`, for directional lights, with cascades, and spot lights; and [cog: environment light, a scene lit and reflected from an image of its surroundings](https://github.com/dvoyni/cog/issues/2121).
  - The picture: [cog: HDR and multisampling, a 3D picture bright beyond white, brought to the screen with smooth edges](https://github.com/dvoyni/cog/issues/2120), and [cog: fog, a scene fading into a colour with distance](https://github.com/dvoyni/cog/issues/2122).
  - Materials, as many of these as fit: [glass that shows what is behind it blurred and coloured](https://github.com/dvoyni/cog/issues/2258), its cost measured first, [a clear coat](https://github.com/dvoyni/cog/issues/2259), [iridescence](https://github.com/dvoyni/cog/issues/2260), [the highlight's strength and colour](https://github.com/dvoyni/cog/issues/2263), [sheen](https://github.com/dvoyni/cog/issues/2265), [highlights stretched along a grain](https://github.com/dvoyni/cog/issues/2266) and [light through leaves, skin and wax](https://github.com/dvoyni/cog/issues/2267); and in models, [anisotropic filtering](https://github.com/dvoyni/cog/issues/2261), [a second set of UVs](https://github.com/dvoyni/cog/issues/2262) and [a node's many copies](https://github.com/dvoyni/cog/issues/2264).
  - What is drawn: [cog: levels of detail, a mesh drawn simpler the smaller it stands on the screen](https://github.com/dvoyni/cog/issues/2123), [cog: decals, a picture laid on the surfaces of a 3D world](https://github.com/dvoyni/cog/issues/2124), and [cog: particles, thousands of short-lived sprites from an emitter, in 2D and in 3D](https://github.com/dvoyni/cog/issues/2125).
  - The GPU's time for each pass, in profiling: a 2D frame is often one pass, and passes have no names yet.
  - Its proof: [cog: v0.3.0 proved, a small 3D game and a 3D benchmark](https://github.com/dvoyni/cog/issues/2126).
- **v0.4.0**: gameplay and workflow:
  - Physics and collision, an optional module, 2D first.
  - Hot reload.
  - Save data and preferences.
  - Triangle-precise picking.
  - Audio: effects on buses, starting voices at an exact time, loop points, sounds from raw samples.
- **v0.5.0**: shipping and reach:
  - A threaded web build.
  - Files: packs read in place, memory-mapped natively and through HTTP range requests on web, without loading the whole pack.
  - Shipping: Android App Bundles and store uploads, notarizing from Linux or Windows, Authenticode signing, AppImage and Flatpak, and adaptive Android icons.
  - Robustness: decoders hardened against malformed and crafted files, for mods and downloaded content.
- **Later**, when a game asks:
  - Quality: one place for a game's graphics quality, which holds every value where graphics are reduced, such as the distances at which a terrain's colour picture takes its grounds' place, fixed until then; noted in [cog: levels of detail, a mesh drawn simpler the smaller it stands on the screen](https://github.com/dvoyni/cog/issues/2123).
  - Rendering: the deferred pipeline, or clustered lights in the forward one, point-light and soft shadows, post-processing, occlusion queries.
  - 2D and text: inline colors, sizes and styles in a text's markup, MSDF, color emoji, BMFont and image fonts, an Aseprite loader, ping-pong flipbooks, billboarding, more debug shapes.
  - Platform: window icon and position, custom image cursors, choosing a display.
  - Profiling: a trace, begin and end marks on every thread, with its file in Chrome's trace format and the systems' own hooks, as one feature.
- **With no release:** right-to-left text and complex shaping, when a game needs them.
- **Ruled out for skeletal animation,** by its map: inverse kinematics, ragdolls, retargeting between joints of other names and an animation state machine, which are a game's code over cog's calls; additive clips, root motion and events in a clip; clips that move a colour, a light or visibility, `KHR_animation_pointer`; characters far away animated less often; and 2D skeletons from tools such as Spine or DragonBones.
- **Ruled out for morph targets,** by their map: cloth and other simulation of vertices; targets that move UVs or colours; targets driven by a joint's angle, lip sync from a sound and face capture, which are a game's code over cog's weights; a target's vertices changed while the game runs; whole animations baked into vertices; and sprites and UI bent out of shape.
- **Ruled out for terrain,** by its map: land made of volumes, with caves and overhangs in itself, dug in any direction; streaming, since a game makes and destroys terrains as it does any object, and loading a world by pieces is to come later for all objects at once; grass, trees and stones scattered over it, a map of their own; water and roads; an editor, brushes and a generator of noise or erosion; and physics, which is v0.4.0's.
