# cog v0.2.0 spec

What v0.2.0 builds, framed for implementation.
- Behaviour is in [architecture.md](architecture.md): its [ECS](architecture.md#ecs), [Graphics](architecture.md#graphics-gfx), [Scene](architecture.md#scene), [UI](architecture.md#ui), [Tween](architecture.md#tween), [Storefront](architecture.md#storefront), [Network](architecture.md#network), [Localization](architecture.md#localization), [MCP](architecture.md#mcp), [Profiling](architecture.md#profiling), [A game in Zig](architecture.md#a-game-in-zig), [Decoders](architecture.md#decoders), [Headless](architecture.md#headless) and [Plugins](architecture.md#plugins) sections above all.
- The public contract is [api.md](api.md). It changes with the headers, ticket by ticket, as the build lands. Until a ticket lands, the [API surface](#the-api-surface) below says what api.md will hold.
- Every decision of the map [cog after v0.1.0: scene as a simple ECS, the game's components beside scene's, walked by chunks across the library's border](https://github.com/dvoyni/cog/issues/1677) is written into architecture.md, and so is every decision of the map [cog v0.2.0: UI in C on scene's tree](https://github.com/dvoyni/cog/issues/1723), which adds UI to v0.2.0, and so is every decision of the map [cog: tweens on the game's own model, named by string paths, its values read back through the game's callbacks](https://github.com/dvoyni/cog/issues/1795), which adds tween, and so is every decision of the map [cog: plugins, each module's API a versioned struct of functions got from a plugin storage, wrappable by later plugins](https://github.com/dvoyni/cog/issues/1806), which makes each module a plugin, and so is every decision of the map [cog: implementations, each api's plugins side by side in src/<module>/<impl>/, builtin the first, and plugin headers under include/cog/plugins/](https://github.com/dvoyni/cog/issues/1845), which lays each api's implementations side by side, the builtin the first, and so is every decision of the map [cog: headless platform, gfx and audio, beside the builtins, and cog's logic tests composed on them](https://github.com/dvoyni/cog/issues/1850), which adds the second, and so is every decision of the map [cog: storefront, what a game tells the store it is sold on and asks of it, Steam's plugin the first](https://github.com/dvoyni/cog/issues/1895), which gives a plugin several apis and a lifetime, moves files, the language, links and text input out of platform's api, and adds storefront, and so is every decision of the map [cog: rich text, pictures and other fonts inside a text, wrapped and measured with it](https://github.com/dvoyni/cog/issues/1897), which adds icons and font runs to a text, and so is every decision of the map [cog: network, HTTPS requests and a WebSocket from a game, native and on the web](https://github.com/dvoyni/cog/issues/1902), which adds network, and so is every decision of the map [cog: MCP in C, an agent looking at a running game and driving it](https://github.com/dvoyni/cog/issues/1904), which adds MCP, and so is every decision of the map [cog: a game in Zig, its headers translated and checked, and cog a package its build asks for](https://github.com/dvoyni/cog/issues/1906), which lets a game be written in Zig, and so is every decision of the map [cog: smaller image and sound formats, on the web above all](https://github.com/dvoyni/cog/issues/1901), which adds formats, and so is every decision of the map [cog: localization, a game's strings in the player's language, and the scripts they are written in](https://github.com/dvoyni/cog/issues/2054), which adds localization, and so is every decision of the map [cog: profiling, where a game's frame goes, in time, draws and memory](https://github.com/dvoyni/cog/issues/2062), which adds profiling. The first is built and merged; this spec now frames the others, and keeps the first's parts as the record of what was built.
- This spec restates none of it. It adds:
  - the user stories;
  - the API surface api.md is built to;
  - the build order and the seams the tests use;
  - the gate.

  For everything else it points into architecture.md.
- If this spec and the docs disagree, the docs win, and this spec is corrected.

## Problem Statement

On v0.1.0, a game keeps its own state and mirrors what should be seen into scene's nodes, one call per node and property: `cog_node_set_position`, `cog_node_set_material_instance_data` and the rest.
- Each call checks its handle and its thread. A thousand moving sprites cost thousands of calls a frame.
- Through the dynamic library, and more so from a binding in Go (about 35 ns a call through cgo) or C# (9 to 18 ns through P/Invoke), those calls are the frame.
- The game's state and scene's are two copies of one world, kept in step by hand.
- Scene keeps each attachment kind in a packed table of its own already, close to an ECS, but the game cannot reach it except one node at a time.

Once scene is a world, a game still has no interface: no layout, no buttons, no menus a gamepad can drive, no text fields.
- Every game lays out its menus by hand from sprites and texts, hit-tests its own clicks, and keeps its own focus.
- cog's text input gives committed text only. A Japanese or Chinese player composes in a window away from the game's field, and on iOS most input methods are not offered at all.
- The Go engine had a full UI, which its games relied on; v0.1.0's Roadmap planned one as a separate library with elements of its own, beside a world it could not share.

A game whose state changes in steps, a turn-based or a strategy game, still smooths what it shows by hand.
- A unit walks a tile over a second, a health bar drains, a dead unit fades. Written by hand, that smoothing lives in the game's state: positions between tiles, fade timers, "is animating" flags. The state stops being the truth: the AI cannot be handed it mid-animation, and a save taken during a walk records a unit between tiles.
- Each animation is its own code, so "walk, then attack, then drain the health" becomes a tangle of timers.
- The Go engine's mux solved it, but through reflection over the game's structs, typed generic paths and the runtime's own map access, none of which C has, and a binding could not cross into it cheaply.

`cog.h` is one flat API of some 1900 lines, and the modules behind it reach into each other's private headers.
- A game cannot swap or wrap a part of cog: a silent audio for a server, a recording gfx for a test, an allocator of its own, a logger, each needs a seam cog built for that one purpose (`cog_set_allocator`, ui's swappable text calls) or none exists.
- A game's own renderer cannot do what scene does, since scene uses gfx through private calls no game has.
- Every module is linked into every game, whatever it uses: the modules call each other directly, and `cog_run` calls audio and gfx by name.
- The Go engine had plugins, composed by the game, each binding what it offered; cog lost them in the port to C.
- Each api has one implementation, named after its module, `cog_gfx_plugin`, with its code spread through `src/gfx/` and its header beside the registry's: there is no place for a second, a headless gfx for servers and tests or a store's own, to sit beside it.
- A server or a tool has to bring up a window, a GPU and a sound card it never uses, or do without scene's meshes, picks and sounds. And cog's own tests of logic, scene's, ui's and the release game's, need a display server and a GPU driver to run, so CI fails on the compositors, focus and drivers rather than on the logic, and a load lands on another step each run.

A game sold on Steam cannot ship on cog.
- Nothing unlocks an achievement, sets a stat, reads the player's name or opens the store's page, and Steam's overlay and on-screen keyboard have no way in. The Go engine had all of it, and its game, feuds, is to be written again on cog.
- What a store does better than the system, the language the player picked, a link over the game, a keyboard on a Steam Deck, is inside platform's one api, so a store's plugin would have to stand in for all of platform to change a part.
- A plugin has no start, frame or end of its own, so one that must be called each frame cannot be written, and audio's and gfx's are calls in their apis that the loop makes by name.
- A plugin cannot bring a file. Steam's library may not be in cog's repository or zips, and nothing says where a game puts it, how it is found while the game is developed, or how `cogtool` ships and signs it.

A text is one font and one colour, so a sentence cannot hold a picture.
- A price with its coin, or a tutorial's sentence naming the gamepad's button, is laid out by hand from several texts and sprites, in each language apart, and no longer wraps as a sentence.
- A Japanese player's name inside a Chinese sentence shows Chinese forms, since the first font of the chain that has a character gives it.
- [feuds-26](https://github.com/dvoyni/feuds-26), to be written again on cog, has icons in 22 of its 487 English strings, in each of 12 languages, and in every price its code writes. The Go engine had both, by markup in the string.

A game that talks to a server has nothing in cog to do it with.
- feuds, to be written again on cog, keeps one WebSocket open for its whole session, and posts its logs, some of them as the player quits. On cog each game would bring its own client for each of six systems, a TLS library and its certificates among them.
- In a browser a page has no sockets, so there it could be done only in JavaScript of the game's own.
- Quitting ends the process under a request in flight, and nothing lets the game ask for a moment more.

An agent, a person's AI assistant or a script, that works on a game cannot see it run.
- It builds the game and reads its log, and a person has to look at the window, press the keys and tell it what happened.
- What a game shows moves on while an agent thinks, and nothing stops a game's time or moves it by an update.
- A trailer or a check that plays a real game is a program written against that game. The Go engine had MCP; cog lost it in the port to C.

A game written in Zig cannot be built on cog without working around it.
- [feuds-26](https://github.com/dvoyni/feuds-26) is to be written again in Zig on cog. One loop in cog's headers stops Zig's translation of them whole, so no Zig game compiles until it patches a copy.
- The translation alone reads badly: every call through an api unwraps a pointer that is never null, a chunk's column is cast by three builtins at each use, and an empty list from cog panics in a debug build.
- cog as a Zig package stops while configuring, at folders the package does not carry. Past that it gives no module, no static library and no `cog.js`, and each target's link is the game's to work out.
- Zig's own start code, panic and log ask the web for WASI, which cog's games may not import.

A game's images and sounds are far larger than they need be, above all on the web, where the player waits for them.
- cog takes PNG, JPEG, Ogg Vorbis, MP3 and WAV alone. A real game's images are 14.0 MB, which as lossy WebP are 2.8 to 4.3, and its music 61.8 MB, which as Opus is 27.2.
- The browser decodes all of these and more, yet every web game with sound carries three sound decoders, 56 of the minimal example's 338 KB in gzip, whatever formats it plays.
- Every image takes its full RGBA8 on the GPU, four to sixteen times what a compressed texture takes, and compressed colour art comes out too bright, having no sRGB form.
- A game that wants another format has nowhere to put its decoder, and one that wants smaller files for one build has to rename them in its code.

A game shown in more than one language brings everything for it but the language's name.
- `locale_api->get_language` says what the player reads, and nothing in cog holds a string in it: each game writes its own tables, its own reader of their files, and its own search for the nearest language it has.
- A sentence put together in code keeps English's order of words, and a count of coins needs a rule for each language: Russian has three wordings for whole numbers where English has two.
- A number is written `1,234.5` in one language and `1.234,5` in another, and the space some use is missing from a font cut down for a game, which shows a box in its place.

A game that runs slowly does not say why.
- No api tells what a frame cost. `core_api->get_time` is a clock, and a game that wants more wraps `core_api`'s allocation, gfx's draws and its own callbacks by itself, each game anew.
- What it cannot reach so is what it most needs: whether the frame waited for the display or worked, what scene and ui took of the update and the render, how long the GPU worked, and how much of its memory is the GPU's.
- An agent that makes a game faster has nothing to compare before and after, and on a phone or in a browser, where the slow machines are, there is nothing to look at at all.
- A desktop profiler shows a cog game's threads without names and its release libraries as addresses.

## Solution

cog v0.2.0: scene as a simple ECS.

- **A world of entities and components.** The game registers its own components beside scene's, keeps its state in the world, and walks queries over both.
- **Walked by chunks.** A query hands out every matching chunk in one call: a block, its row count and each component's offset. A walk costs one call into cog whatever the number of entities, so a binding pays little for the border.
- **Changed in batches.** Structural changes go through command buffers, recorded by array calls, from any thread, and drained where the game says.
- **Changes observed per chunk.** A walk stamps what it may have written; queries watch for changed and removed components at their own pace.
- **Scene draws a world.** It is an object over one. `scene_api->update` derives what drawing needs, and only below what changed. The GPU mirrors the chunks and copies only the stamped ones, so a still entity costs nothing after its first frame.
- **The node API removed at once,** with no compatibility layer. Every example and the release game move to the world.
- **The proof:** a benchmark of many moving sprites, from C and from one binding, against v0.1.0's node API. The target is about ten calls a frame.
- **UI on scene's tree.** An element is an entity, a `cog_ui_element` beside a `cog_node`, made through the game's own command buffers. The ui module lays the tree out each update and derives what scene draws, writing only what changed, so a still screen costs a few calls whatever its elements, and uploads nothing.
- **What the Go engine's UI had,** in C: Go's layout rules, clips, looks for states, the pointer and touch, scroll areas, focus driven by a gamepad and the keyboard, dialogs, and text fields, with an IME's composition drawn in the field and its candidates placed beside it.
- **Scene and platform grow for it,** in ways any game uses: clips, a draw order, materials free of atlases; an ordered list of input events, the composition, the on-screen keyboard's area, kinds of text input.
- **Shown** by a `ui` example and the release game's menus, and measured by a benchmark of its own.
- **Tweens on the game's own model.** The game keeps its true state as it likes and changes it at once; the tween module holds timed overrides on it, tweens, holds, sequences and markers on timelines the game steps, named by string paths cog only hashes. A view hands each value in and gets the shown one back, so cog never reads the model and calls back into the game for nothing but its own easings.
- **Plugins.** Each module but math publishes one api, a versioned struct of functions, held in a registry. The game composes its plugins first in `main()`, cog's builtins and its own; a plugin constructor is handed what is there and wraps it, keeps it or replaces it. A game calls `scene_api->sprite_component(world)` through the struct it got. Modules reach each other only through the registry and only by what is public, so a game's plugin can do what a builtin does, and a module a game leaves out is not linked.
- **Implementations side by side.** Each api's implementations share the api alone: each module's code is its builtin's own, in `src/<module>/builtin/`, ready for `headless/` and a store's beside it, each filling its api's struct from its own code and registered under the api's one name. The apis' headers sit in `include/cog/plugins/`, but core's, which sits in `include/cog/`. `cog_run` and `cog_test_run` run the registered platform's loop.
- **Headless platform, gfx and audio,** registered in the builtins' place: a virtual window, resources loaded with no GPU, voices that move on the loop's time with no sound card. A server or a tool runs scene, ui and the rest unchanged over them, and so do cog's tests of logic. In every test loads take the same steps each run.
- **Storefront.** A game unlocks achievements, sets stats, reads the player's name and opens the store page through `cog.storefront`, and runs the same on no store, on standalone, which the builtins include. Steam's plugin is one line more, `cog_storefront_steam_register(480)`, and also puts Steam's language, overlay and keyboard in the place of platform's. Without Steam the game runs on.
- **A plugin is a function** the game calls, with its own parameters. It registers one or more apis, and a lifetime where it needs one, which the main loop runs.
- **Files, the language, links and text input are apis of their own,** `cog.fs`, `cog.locale`, `cog.browser` and `cog.text_input`, which platform's plugin implements and another may take over one by one.
- **A plugin's files** sit in a folder the game registers by a plain path and hands to `cogtool bundle`: libraries loaded by name, other files read like any of the game's.
- **Rich text.** A text whose style asks for `markup` shows icons among its letters, `\i{food}`, and runs of letters in another font, `\l{ja}…\l{}`, each named by one call. It is laid out, wrapped, measured and drawn as one text, in scene and in ui, and in one draw.

- **Network.** A game sends HTTPS requests and holds WebSockets open through `cog.network`, by handles it polls as it polls a file, on every system over that system's own client: WinHTTP, `NSURLSession`, Android's Java classes, libcurl loaded at run time, `fetch` and the browser's `WebSocket`. No TLS library is in cog, and a game that uses none of it pays nothing at run time. A request may ask quitting and suspending to wait for it. On headless it is always offline.
- **MCP.** A game registers one plugin more, in the builds it wants it in, and an agent on the same machine attaches to it while it runs: it pauses the game and steps it by updates, sends it input, sees its frame, finds its ui's elements and hears of its voices, and calls the tools the game adds in a table and a function each. A game that does not register it carries none of it.
- **A game in Zig.** A Zig game names cog in its `build.zig.zon`, calls `cog.addGame` in its `build.zig`, and gets a program that runs on each of cog's targets, with cog built from source beside it. It imports one module, `cog`: `cog.h` translated whole, under its C names, and a small file over it for what the translation cannot say. `cog.addBundle` makes what it ships. cog itself stays C.
- **Smaller images and sounds.** WebP and Opus beside the formats there were, each read by a decoder the game registers, one by one or all, so a build links only what it uses, and the web's none, since there each is the browser's. BC and ASTC go to the GPU as they are, from KTX2 files. A game may add a decoder of its own, and read files through them itself.
- **Localization.** A game loads its strings, chooses a language and gets each by a key through `cog.localization`, and `format` puts names, numbers and counts in as that language wants them, by CLDR's rules for every language it has. The closest of the game's languages to the player's comes from one call. scene and ui take the finished strings, in the scripts cog lays out today, and a game that leaves localization out carries none of it.
- **Profiling.** One call in `main()` turns it on, and from then on every frame has its metrics, named numbers in one list in core: its time by its parts, scene's and ui's share, draws, passes, writes, entities, allocations and memory, the GPU's time where the system tells it, and whatever the game adds of its own. A game reads them, draws them as a few lines of text or logs them, the same on all six platforms, and an agent gets them by one tool. Without the call nothing is counted, and a static game carries none of what counts.

## User Stories

Worlds and entities:

1. As a game developer, I want to create a world and destroy it with everything it holds, so that a level's state goes in one call.
2. As a game developer, I want several worlds, such as the game's and the UI's, so that each can be drawn, cleared and walked apart.
3. As a game developer, I want an entity to be an id with a generation, so that a destroyed entity's id goes stale rather than naming its successor.
4. As a game developer, I want to ask whether an entity is alive, so that I can check an id I stored in a component before following it.
5. As a game developer, I want calls with a stale entity to do nothing, as with every other handle in cog, so that a late reference never crashes the game.

Components:

6. As a game developer, I want to register my own components by name and size, so that my game state lives in the world beside scene's.
7. As a game developer, I want tag components of size 0, so that I can mark entities, such as enemies or the player, at no storage cost.
8. As a game developer, I want component ids to be the same on every run that registers them in the same order, so that my ids can be constants after start.
9. As a game developer, I want my components' arrays aligned to 64 bytes, so that I can store SIMD types and doubles without declaring an alignment.
10. As a game developer, I want a component's name and size by its id, so that tools and logs can name what they show.
11. As a binding author, I want scene's built-in components to be public structs at fixed sizes and offsets, their ids given by functions, so that I can mirror them in C#, Go or Rust and check them once.

Storage:

12. As a game developer, I want entities with the same components stored together in fixed-size chunks, so that a walk reads contiguous memory.
13. As a game developer, I want a component's offset in a chunk to be the same in every chunk of a table, so that my inner loop is a pointer and a stride.
14. As a game developer, I want emptied chunks kept for reuse, so that spawning and despawning waves allocate nothing.
15. As a game developer, I want to free the kept chunks and the empty tables when I choose, such as after a level, so that memory returns without moving anything live.
16. As a game developer, I want no limit on components per entity or per process, so that my design is not bent around a bitmask.

Queries:

17. As a game developer, I want to declare a query once from its terms and keep it, so that walking it never searches the world.
18. As a game developer, I want terms that require, make optional, or exclude a component, so that I can say exactly which entities a walk takes.
19. As a game developer, I want one call to hand me every matching chunk, so that a walk of ten thousand entities is one call.
20. As a binding author, I want each chunk to give its block, its row count and its offsets, so that my binding walks it with no call back into cog.
21. As a game developer, I want an inline helper giving a column's address in a chunk, so that a C walk reads plainly.
22. As a game developer, I want to split a query's chunks across job items, so that a large walk uses every core.
23. As a game developer, I want to read and write one entity's component directly, so that code about the player or a camera needs no query.
24. As a game developer, I want a pointer from a query to stay valid until the world's next structural point, so that I know exactly when it goes stale.

Changes:

25. As a game developer, I want a walk to mark only what it may have written, with read-only terms marking nothing, so that observers see real changes and walks stay cheap.
26. As a game developer, I want to tell cog that I left a chunk unchanged, so that a walk that wrote nothing costs observers nothing.
27. As a game developer, I want a query that hands out only chunks whose components changed since it last ran, so that my sync code handles changes alone.
28. As a game developer, I want each observing query to read at its own pace, so that there is no frame window for me to place.
29. As a game developer, I want a query that hands out rows that lost a component, with their last values, so that I can release what they held, such as a physics body, after they are gone.
30. As a game developer, I want several queries to watch one component, so that independent systems of mine each see its removals.

Command buffers:

31. As a game developer, I want every structural change to go through a command buffer, so that no walk sees a table move under it.
32. As a game developer, I want buffer calls to take arrays, so that a thousand sprites spawn in one call.
33. As a game developer, I want a created entity's real id at once, so that I can store it in my data or another entity's component before the buffer is drained.
34. As a game developer, I want a buffer per thread from a pool, so that job items and loaders each record their own without locks.
35. As a game developer, I want to submit buffers from any thread and drain them where I choose, so that background loaders add to the world safely and my frame stays deterministic.
36. As a game developer, I want to discard a buffer unapplied, so that a cancelled load leaves nothing behind.
37. As a game developer, I want a drain to count the commands it dropped for dead entities, so that I notice bugs without a crash.

The tree:

38. As a game developer, I want parents, children and sibling order as a component cog keeps, so that transforms and visibility follow a hierarchy.
39. As a game developer, I want every parentless node to be a root, with no root entity, so that a world needs no special entity.
40. As a game developer, I want to reparent and reorder a node at once, placing it last, first or after a given sibling, so that draw order and UI order are mine to set.
41. As a game developer, I want to walk children and siblings both ways, and the roots in order, so that I can traverse the forest without a query.
42. As a game developer, I want destroying an entity to orphan its children as roots, and destroying a node to take its subtree, so that I choose what goes.

Scene over a world:

43. As a game developer, I want to create a scene over my world, so that the same entities are my game state and what is drawn.
44. As a game developer, I want to call `scene_api->update` when I choose, typically at the end of my update, so that I decide when transforms and derived data are computed.
45. As a game developer, I want world transforms, shown, and bounds recomputed only below what changed, so that a still level costs nothing per frame.
46. As a game developer, I want one entity's current world transform composed on request, so that I can aim at something between updates.
47. As a game developer, I want an entity without a visibility component to be visible on layer 1, so that the common case needs no component.
48. As a game developer, I want sprites and texts as components that scene turns into a mesh, a material and derived data, so that I set one value and the entity draws.
49. As a game developer, I want a material to name one of my components as its instance data, so that a dissolve amount or a tint lives in my component and still batches.
50. As a game developer, I want cameras and lights as components, so that they move with the tree like anything else.
51. As a game developer, I want picking to return entities, so that a hit is directly my game object.
52. As a game developer, I want animation played on an entity through scene, with its state a public component, so that shaders and my code read the same values.
53. As a game developer, I want sound emitters as components that follow their entities, and one listener entity across all scenes, so that 3D sound needs no code of mine.
54. As a game developer, I want entities on the same mesh and material drawn as one instanced draw in tree order where depth ties, so that sprites at one z layer as I order them.
55. As a game developer, I want the GPU to copy only chunks that changed, so that upload cost follows what moves, not what exists.
56. As a render pipeline author, I want the scene's cameras and visible lights as entities, so that I plan my passes from the same world.
57. As a game developer, I want laid-out text as a gfx resource, `cog_gfx_text`, shared by any number of entities, so that one label shown many times builds one glyph mesh.
58. As a UI library author, I want `cog_gfx_text` usable without scene, so that v0.3.0's UI can hold texts directly.

Crossing the border:

59. As a binding author, I want a frame of many moving sprites to cost about ten calls into cog, so that Go and C# games run as fast as C ones.
60. As a binding author, I want no callbacks from cog into my code during a walk, so that I never pay the reverse crossing.
61. As cog's owner, I want a benchmark measuring a frame's calls and time against v0.1.0's node API, from C and from one binding, so that the design's promise is shown, not claimed.

Migration:

62. As a game developer moving from v0.1.0, I want every example rewritten on the world, so that each shows the new way for its area.
63. As a game developer moving from v0.1.0, I want the `sprites` example to show a frame shaped for a binding, with many moving sprites walked by one query and spawned and despawned through one buffer, so that I copy the right pattern.
64. As cog's owner, I want the release game, `wickwalk`, rewritten on the world with its gameplay kept, so that the release is proven on a real game.
65. As a game developer, I want v0.2.0's release notes to say that the node API is gone, so that I know an upgrade is a rewrite of my scene code.

The interface, laid out:

66. As a game developer, I want an element to be an entity beside its node, made through my command buffers, so that my interface lives in the same world as everything else and costs me no new object model.
67. As a game developer, I want ui to lay out the whole tree each update and write only what changed, so that I change an element by writing its component and never call an update of my own.
68. As a game developer, I want a click handled and shown in the same update, so that my interface never lags a frame behind the player.
69. As a game developer, I want a screen under an orthographic camera to fill that camera's viewport, inside the safe area, so that a HUD needs no size of mine.
70. As a game developer, I want a panel in the 3D world, sized in layout's units and scaled by its transform, so that a health bar or a terminal in the level is ordinary UI.
71. As a game developer, I want layout's units to be the camera's world units, on whole pixels under an orthographic camera, so that I pick pixels, points or a screen that grows with the window by the camera alone.
72. As a game developer moving from the Go engine, I want Go's sizing, shares, edges, stretch, shrink, wrapping and grid rules, so that my layouts behave as they did.
73. As a game developer, I want a zeroed size to be zero, and a flag to size by content, so that nothing is sized by a rule I did not ask for.
74. As a game developer, I want an exact value added to its share, so that "the parent less 40" is one element.
75. As a game developer, I want two opposite edges to decide the size, so that a stretched panel never fights its own width.
76. As a game developer, I want a label as large as its text, and a text that wraps at the width layout gives it, so that I never measure text myself.
77. As a game developer, I want a wrapping text to choose a width by a ratio, so that a tooltip's paragraph is neither one long line nor a tall column.
78. As a game developer, I want a word too wide for its box broken between characters, so that nothing sticks out of a narrow box.
79. As a game developer, I want an element hidden through `cog_visibility` to take no room, so that opening a dialog is one write.
80. As a game developer, I want a mistake in an element, such as a negative size, to count as zero and be logged once, so that a bug never stops the game.

Drawn:

81. As a game developer, I want every element to clip what is inside it, so that scrolled content and long labels stay in their box.
82. As a game developer, I want clips that are scene's own, in an entity's local space, so that a panel turned in 3D clips right and my world sprites can clip too.
83. As a game developer, I want a draw order before depth and the tree, so that a tooltip or an isometric tile draws where I say.
84. As a game developer, I want hovered, pressed, focused and editing derived for me, and my own disabled, active and custom states beside them, so that looks follow without code of mine.
85. As a game developer, I want a look per state, a sprite and a colour, so that a button's hover needs no write of mine each update.
86. As a game developer, I want a material and a tint over a subtree, so that a whole window fades, dissolves or grays out at once.
87. As a game developer, I want a custom sprite material to serve sprites of any atlas, so that one effect works on everything.
88. As a game developer, I want a colour panel with no image of mine, and a sprite that stretches, fits inside or covers its box, so that common panels need no art.

The pointer and touch:

89. As a game developer, I want every interaction of an update in one list, in the order it happened, so that reading my interface is one call whatever its size.
90. As a game developer, I want presses, releases, clicks, double clicks, long presses, drags and drops, enter and leave, cancels and dwells, so that I build any control from them.
91. As a game developer, I want a button's label to give its press to the button, so that a click on the text is a click on the button.
92. As a game developer, I want what draws on top to take the pointer, and content scrolled out of sight to take nothing, so that hits match what the player sees.
93. As a game developer, I want a panel in the 3D world to take clicks by a ray, so that diegetic UI works.
94. As a game developer, I want to know when the pointer is over my interface or held by it, so that a click on a button never also fires my weapon.
95. As a mobile player, I want a tap to leave nothing hovered, so that buttons don't stay lit after I lift my finger.
96. As a game developer, I want a cursor shape per element, inherited down, so that links, resize handles and fields show the right cursor.
97. As a game developer, I want two clicks within one slow frame to count as two, so that a stutter never loses a press.

Scrolling:

98. As a player, I want lists to scroll by the wheel, a touchpad, a drag or a scrollbar, gliding and coasting as on Go's, so that scrolling feels native.
99. As a game developer, I want an area's position on its entity, which I write to jump, so that "scroll to the end" is one write.
100. As a game developer, I want to bring an element into view, so that a selected row or a new message shows.
101. As a game developer, I want scrollbars as my own entities, which ui sizes and places, so that they look like my game.
102. As a game developer, I want scrolling to upload only the rows that move into sight or cross the edges, so that a long list scrolls cheaply.

Focus, the gamepad and the keyboard:

103. As a gamepad player, I want to move between controls with the d-pad or the stick and press them with the south button, so that menus work without a mouse.
104. As a keyboard player, I want arrows, Enter, Escape, Tab and the page keys to drive the same menus, so that I never reach for the mouse.
105. As a game developer, I want dialogs that keep focus inside, give it back when they close and stack, so that navigation never wanders behind them.
106. As an Android player, I want Back to dismiss the dialog on top, and close the game only when none is, so that Back behaves as on every app.
107. As a game developer, I want sliders to take the directions themselves, so that they adjust in place.
108. As a game developer, I want to name a control's neighbours where the geometry misleads, so that navigation goes where I mean.
109. As a game developer, I want to rebind navigation at any time, so that a settings screen can change it.
110. As a game developer, I want to know when ui used this update's buttons, so that the press that closes my menu does not also jump in play.
111. As a player using a mouse, I want the focused look hidden until I use the keyboard or a gamepad, so that the screen shows no stray highlight.
112. As a gamepad player, I want the right stick and the page buttons to scroll what is around the focus, so that long lists are reachable.

Text fields:

113. As a player, I want to type in single-line and multi-line fields with a caret and a selection, by keyboard and pointer, following my system's habits, so that editing feels native.
114. As a game developer, I want the field's string to be my own `cog_gfx_text`, edited in place and told to me, so that my data is the truth and typing costs me no calls.
115. As a game developer, I want length limits, a filter of characters and password masking, so that forms behave, and a password never reaches the log.
116. As a game developer, I want to set the caret and the selection by writing a component, so that a field opens where I want.
117. As a game developer, I want to drive a field from buttons of my own, so that a gamepad player can type on my on-screen keyboard.
118. As a game developer, I want the caret and the selection drawn by my own entities, so that they look like my game.
119. As a mobile player, I want the system's keyboard of the right kind, numbers, email or a password, and my field kept clear of it, so that I see what I type.
120. As a Japanese, Chinese or Korean player, I want my composition drawn in the field, underlined, with candidates beside it, so that typing my language works as everywhere else.
121. As a Korean player, I want leaving a field to keep the syllable I was typing, so that no character is lost.
122. As a game developer, I want keys an input method takes kept from me, so that the Enter that ends a composition never submits my form.
123. As an iPhone player, I want every keyboard and language offered in a field, so that I can type in my own.

Proved and shown:

124. As a game developer, I want to click an element from a test and fail if something covers it, so that my screens' regressions are caught.
125. As cog's owner, I want a still screen proved to allocate, stamp and upload nothing, so that UI costs nothing at rest.
126. As cog's owner, I want a benchmark of a screen's calls and layout time, from C and from Go, against Go's own numbers, so that ui is shown fast, not claimed.
127. As a game developer, I want a `ui` example with every feature and the helpers I copy, so that I start from working code.
128. As a player of the release game, I want a title screen, a pause menu and settings driven by mouse, touch, gamepad and keyboard, so that the release is proven on a real game.

Tweens:

129. As a game developer, I want to keep my game's state wherever I like, plain structs or my own components, with nothing of tween's in it, so that it stays the truth I hand to the AI, a save or the network mid-animation.
130. As a game developer, I want to change my model at once and schedule what shows the change, so that the true state and its presentation never disagree about what happened.
131. As a game developer, I want to name a value by a string such as `"units[].position"`, with holes for a unit's index or id, so that I write no accessor and register nothing.
132. As a binding author, I want a path hashed once into a number I keep, and holes passed as a pointer and a count, so that no call copies a string or crosses as a variadic call.
133. As a game developer, I want to read a shown value by handing in my model's own, so that cog never reaches into my memory and a removed unit is mine to know.
134. As a binding author, I want no callback into my language on a read or a step, so that drawing a thousand units costs a thousand cheap calls and nothing more.
135. As a game developer, I want floats, vectors, colours and quaternions to tween with nothing registered, a colour in linear space and a rotation the shorter way round, so that the common cases are free and look right.
136. As a game developer, I want to show integer health as a float draining from 3 to 2, so that a bar drains smoothly while my model keeps an integer.
137. As a game developer, I want to schedule a tween from one value to another over a length, with an easing, at a start I choose, in the past or the future, so that a whole turn's animation is laid out up front.
138. As a game developer, I want to hold a value over a span, so that the old health stays shown until the hit lands and a new unit stays hidden until its entrance.
139. As a game developer, I want to cancel every override on an address, so that a plan that changed stops showing.
140. As a game developer, I want to ask when an address is next free, so that another move queues after the one playing.
141. As a game developer, I want to ask whether something is active, pending or absent on an address, so that I can draw a unit otherwise while it moves or waits.
142. As a game developer, I want a quick second move to blend into the first, so that a unit never jumps, and a lone override shown exactly as it is, so that blending never dilutes it.
143. As a game developer, I want the standard easing curves by number, Linear as 0, and my own registered at a number I choose, so that most tweens need nothing and a curve of mine is one function.
144. As a game developer, I want a sequence that places tweens one after another, alongside each other and after waits, so that "walk, then attack while turning, then drain the health" reads as it plays.
145. As a game developer, I want a marker of my own number at a moment of the timeline, drained after the step in time order, each exactly once, with when it was due, so that a dead unit is purged when its fade ends, even when a skip jumps past it, and a sound a skip passed is not played late.
146. As a game developer, I want several timelines, each stepped by my update with the seconds I choose, so that the game's animations pause while the menu's play and a test or a replay repeats exactly.
147. As a game developer, I want to pause, resume, speed up and skip a timeline, so that the AI's turn plays four times faster and "skip animations" finishes everything at once.
148. As a game developer, I want to ask whether a timeline is idle and when everything on it ends, so that input or the AI's turn waits until a move has been shown, and a second move queues behind the first.
149. As a game developer, I want reads to run on several jobs at once between writes, so that a view over many units splits across threads.
150. As cog's owner, I want a step, its reads and its drain shown to allocate nothing once the stores have grown, so that tweens cost nothing on the frame's path.
151. As a game developer, I want a `tween` example of units moving by sequences, blending and fading out, so that I start from working code.

Plugins:

152. As a game developer, I want to compose cog's plugins at the top of `main()` with one call, so that a game that wants everything writes one line.
153. As a game developer, I want to register only the builtins I use, so that a server leaves gfx and audio out and runs headless, and its binary holds neither.
154. As a game developer, I want to wrap one of cog's apis with a plugin of my own that is handed the one it wraps, so that I log, record or change a few calls and pass the rest on.
155. As a game developer, I want to replace one of cog's apis whole, so that a silent audio or a platform of my own takes its place with nothing of the builtin left.
156. As a game developer, I want to replace cog's allocator by wrapping core's api, so that every allocation of cog's and of its C libraries goes through mine.
157. As a game developer, I want to see every log line by wrapping one function, so that my logger misses nothing, cog's or mine.
158. As a game developer, I want to publish apis of my own in the same registry, so that my game's plugins find each other the way cog's do.
159. As a game developer, I want to get an api by a typed getter that answers NULL when it is missing, so that an optional plugin is a check, not a crash.
160. As a game developer, I want an api's version to tell me whether the struct I compiled against fits the one registered, so that a mismatch is a NULL, never a call past a struct's end.
161. As a game developer, I want to call cog through structs I got once, so that my code names what it uses and a wrapper registered first sees it.
162. As a game developer writing my own renderer, I want gfx to give me what scene uses of it, so that my renderer does what scene does.
163. As a game developer, I want one header per api, so that a file includes only what it uses.
164. As a binding author, I want a struct of functions with a fixed layout and a version, so that C#'s function pointers, LuaJIT's FFI and Zig's import call it directly and cgo needs one trampoline a function.
165. As a game developer, I want to fake cog's apis in my tests by registering a plugin, so that a test swaps a clock or a gfx through the seam my game uses.
166. As a game developer, I want my file types' loaders registered by the plugins that make them, so that leaving a module out leaves its loaders out.
167. As cog's owner, I want every reach between modules to go through the registry and only by what is public, so that a builtin is replaceable and cog can later ship as several libraries.
168. As cog's owner, I want per-entity reads to stay inline, so that going through structs costs the frame nothing measurable.
169. As cog's owner, I want a build step to prove that a module left out is not linked, so that the composition's promise is checked, not claimed.

Implementations:

170. As a game developer, I want each builtin's constructor named for its implementation, `cog_gfx_builtin_plugin`, so that a headless or a store's implementation registered in its place is named beside it.
171. As a game developer, I want every api's header but core's in `cog/plugins/`, and in `cog/` what every plugin is built on and what is no api, so that I see at once which headers are plugins'.
172. As a game developer, I want one header per api declaring every implementation's constructor, with no SDK's type in it, so that I include it whatever implementation I register.
173. As a game developer, I want `cog.h` to include every header still, and `#include "cog/plugins/gfx.h"` to work alone, so that my includes change only by the folder.
174. As a game developer, I want `cog_run` and `cog_test_run` to run the loop of whichever platform I registered, so that a headless platform, or my own, runs my game with no other call.
175. As a game developer, I want `cog_run` and `cog_test_run` to say why and stop when no core or no platform is registered, so that a composition's mistake is never a crash.
176. As a game developer, I want to wrap platform's `run` and `test_run` like any other field, so that my plugin sees the loop start and end.
177. As cog's owner, I want each module's code in its builtin's folder, beside nothing but its api's header, so that a second implementation is a folder beside it and shares nothing with it but the api.
178. As cog's owner, I want every module the same shape, an `api.h` and a `builtin/` with its constructor in `api.c`, so that a reader finds any module's parts where they find another's.
179. As cog's owner, I want a module's tests that read its builtin's private header apart from those through the api alone, so that the api-only ones are ready for another implementation to pass.
180. As cog's owner, I want each module moved alone, green on every target, its build, includes, tests and docs with it, so that a move that breaks is found and undone alone.

Headless:

181. As a game developer, I want to register a headless platform, gfx and audio in the builtins' place, so that my server runs my game's code with no window, GPU or sound card.
182. As a game developer, I want each headless implementation to stand alone, so that a tool renders offscreen on a real GPU with no window, or a game runs silent.
183. As a server's developer, I want one update a frame, paced to wall time that never feeds the clock, so that the simulation's steps are the same however late a frame comes.
184. As a server's developer, I want Ctrl+C, a service's stop and the console's close to ask my game to close as its window would, so that its saves finish.
185. As a server's developer, I want the real machine's info and real files, so that the server logs where it runs and keeps its data.
186. As a server's developer, I want meshes to load with no GPU, so that bounds and picks work.
187. As a server's developer, I want voices to start and end on the loop's time, so that what waits for a sound's end goes on.
188. As a server's developer, I want none of the GPU's, the mixer's or the window systems' code in my static binary, so that it is small and needs no driver.
189. As a game developer, I want a bad draw, a corrupt file and a WGSL include that is missing to fail on headless with builtin's error, so that a test there finds them.
190. As a game developer, I want a virtual window that resizes, goes fullscreen and loses focus as a real one, so that my code for them runs in tests.
191. As a game developer, I want a readback on headless to fail through its handle, so that code that polls it goes on.
192. As a game developer, I want to lose the device on headless, so that I test my reloads with no GPU.
193. As a game developer, I want a load in a test to take the same steps every run, so that my tests never flake on worker threads.
194. As a game developer, I want a short recipe for testing my game on headless, so that my own tests need no display.
195. As a game developer, I want the headless ones on all six targets, so that my tests run where my game does.
196. As cog's owner, I want a builtin's code that reaches no device in one folder that never calls the rest, so that headless and builtin share it and cannot drift apart.
197. As cog's owner, I want cog's tests of logic to need no display, GPU driver or compositor, so that they fail only on the logic.
198. As cog's owner, I want ui's tests to choose the system whose shortcuts they check, so that macOS's are tested on every machine.
199. As cog's owner, I want CI's compositors to run only the tests that open a window, so that nothing else can fail there.
200. As cog's owner, I want a build step to prove that a headless program holds no device code, so that the promise is checked, not claimed.

Storefront:

201. As a game developer, I want to unlock an achievement and set a stat by its name in one call each, so that my game tells the store what its own records say.
202. As a game developer, I want the store's uploads timed, retried and finished at quitting by its plugin, so that I schedule nothing and an unlock in the last update is not lost.
203. As a game developer, I want my game to run the same on no store, so that I write no check for one.
204. As a game developer, I want the player's name and the language they picked in the store, before `cog_run` too, so that my first screen is right.
205. As a game developer, I want to open my store page, or another game's, and to know whether there is one, so that my demo's button leads to the full game and hides where it would lead nowhere.
206. As a game developer, I want to call storefront from any thread, so that my update unlocks where it happens.
207. As a game developer, I want a name the store refuses logged with the name, so that I find a typo at its first use.
208. As a game developer, I want to put my game on Steam with one call and my app id, so that nothing else in my game changes.
209. As a player, I want a game I started outside Steam to start again through it, so that my achievements and the overlay work.
210. As a player, I want the game to run with Steam closed or missing, so that Steam never keeps me from playing.
211. As a player, I want web links and the store page to open in Steam's overlay, so that I do not leave the game.
212. As a game developer, I want to force the system's browser for a link, so that a sign-in page opens where the player is signed in.
213. As a player on a Steam Deck, I want Steam's keyboard to come with a text field and to come back when I press the field again, so that I can type with no keyboard.
214. As a developer without Steam's library, I want steps that say where to get it, where to put it and how to see that it worked, so that I need not learn it from Steam's own docs.

Plugins' lifetimes and files:

215. As a plugin's author, I want one plugin to implement several apis, so that Steam's language, overlay and keyboard come with its achievements.
216. As a plugin's author, I want a start, a frame, a suspend, a resume and an end of my own, so that my plugin drives itself and the game calls nothing.
217. As a game developer, I want a plugin's settings to be its function's parameters, so that the compiler tells me what it needs.
218. As a game developer writing in any language, I want a plugin's calls to take plain values, so that my language needs no macro of C's.
219. As a game developer, I want to take the place of files, the language, links or text input alone, so that I leave the rest of platform as it is.
220. As a game developer writing my own platform, I want to run the plugins' lifetimes with one call per phase, so that every plugin works on it.
221. As a game developer, I want to register a folder of files by its relative path and read what is in it at once, so that nothing is copied while I develop.
222. As a plugin's author, I want to load a library by its plain file name, so that my code is the same while the game is developed and once it is bundled.
223. As a game developer, I want `cogtool` to put a plugin's libraries and files where each system wants them, so that I write no script.
224. As a game developer, I want `cogtool` to stop where my game uses Steam's plugin and its library is missing, so that I never ship without it.
225. As a game developer for macOS, I want the libraries signed before the app, and Valve's entitlements where Steam's plugin is used, so that the app starts with the overlay.
226. As cog's owner, I want nothing of Valve's in cog's repository or zips, so that cog keeps to its licence.

Rich text:

227. As a game developer, I want to name a picture with one call and show it in a text by `\i{food}`, so that a price or a tutorial's sentence holds its icon in one string.
228. As a translator, I want an icon's name in the string, ended by its brace whatever letter follows, so that I place it where my language needs it, with no space after it.
229. As a game developer, I want an icon to be as tall as its line and as wide as its picture's shape, so that it fits beside the letters at any size with nothing to give.
230. As a player, I want a number and its icon never parted by a line's end, so that a price reads as one.
231. As a game developer, I want `\_` for a space no line breaks at, so that whoever edits the string sees it.
232. As a player, I want icons in their own colours, fading with their text and never outlined, so that they look as they were drawn.
233. As a game developer, I want a text with icons to stay one draw, so that a list of a hundred priced rows draws as many times as without them.
234. As a game developer, I want to register a name again and see every text showing it change, so that the button's picture follows the gamepad in use.
235. As a game developer, I want a text to lay itself out again when its icon's shape arrives, so that I load pictures in any order and ui's rows fit.
236. As a player, I want a text to show only once its icons and glyphs are all there, so that I never see half a sentence.
237. As a game developer, I want a run of a text in another font, `\l{ja}名前\l{}`, so that a Japanese name shows Japanese forms inside a Chinese sentence.
238. As a game developer, I want a character a run's font lacks taken from the text's own font, so that a name with a symbol in it shows whole.
239. As a game developer, I want markers read only where a text's style asks, so that no text I forgot turns a player's typing into icons.
240. As a game developer, I want a player's own words safe in a string with markup once their backslashes are doubled, so that a name never shows an icon.
241. As a game developer, I want a marker that cannot be shown to show as written, with one error logged, so that a mistake is seen and the rest of the text still reads.
242. As a game developer writing a text shader, I want one function that gives a fragment's colour from the right atlas, so that my gradient text shows icons too.
243. As a game developer, I want the string I read back to be the one I wrote, markers included, so that my tests and an agent see which icon a label shows.
244. As a game developer, I want carets to step over an icon as one character, with offsets in my own string, so that a point on a text maps back to what I wrote.
245. As cog's owner, I want a text without markup to cost what it did, so that only what uses icons pays for them.

Network:

246. As a game developer, I want to send an HTTPS request with a method, headers and a body of my own, and poll it by its handle, so that no update waits for a server.
247. As a game developer, I want the same calls to do the same on desktop, on phones and in the browser, so that I write my game's network code once.
248. As a game developer, I want a mistake in a request refused at the call on every system alike, a header browsers forbid among them, so that I find on my desktop what the web would refuse.
249. As a game developer, I want any answer, a 404 too, told apart from none at all, so that I know whether the server spoke.
250. As a game developer, I want why a request failed in the log, so that I can tell a wrong address from a bad certificate.
251. As a game developer, I want a limit on an answer's size and on a request's time, with defaults, so that no server can run my game out of memory or keep it waiting for ever.
252. As a game developer, I want to cancel a request, so that a screen the player left asks for nothing.
253. As a game developer, I want a request sent as the player quits or leaves the app to arrive, by asking for a few seconds, so that the last log or save is not lost.
254. As a player, I want the game's window gone and its sound silent at once when I quit, so that I never wait for its network.
255. As a game developer, I want a WebSocket that takes and gives whole messages, text or binary, from any thread, so that I write no framing.
256. As a game developer, I want what a server said just before it closed to be read after the close, with its code, so that I can tell the player why.
257. As a game developer, I want a limit on the messages waiting and on those unsent, so that a flood or a slow line cannot run my game out of memory.
258. As a game developer, I want the docs to show how to notice a dead link and dial again, so that I copy a pattern that works on the web too.
259. As a player on a phone, I want a game back from the background to connect again, so that I go on playing.
260. As a game developer, I want the docs to say what each system asks of me, a permission, a manifest's or an `Info.plist`'s key, CORS, so that a refusal is no riddle.
261. As a player, I want certificates checked by my system, its fixes included, so that my game is as safe as my browser.
262. As a player behind a proxy, I want the game on Windows to use my system's settings, so that it connects at all.
263. As a game developer, I want a game that uses no network to load, start and allocate nothing for it, and to be able to leave it out of my build, so that I pay for none of it.
264. As a game developer, I want headless network always offline and the same each run, so that no test of mine reaches a server.
265. As a developer of a dedicated server, I want the real network beside headless platform, gfx and audio, so that my server calls other services.
266. As cog's owner, I want one set of tests against one server on localhost for every system, so that the clients cannot drift apart and CI depends on no server outside but one.
267. As cog's owner, I want no TLS library in cog, so that a flaw in one is never a cog release.

MCP:

268. As an agent, I want to send keys, text, the mouse, touch and gamepads as a list of steps with waits counted in updates, so that I play the game as a player does and the same list plays the same.
269. As an agent, I want to pause the game, step it by a number of updates and resume it, so that nothing moves while I think.
270. As an agent, I want the finished frame as a picture, in the answer or in a file, so that I see what a player sees.
271. As an agent, I want that picture while my own window covers the game's, so that nobody has to arrange windows for me.
272. As an agent, I want ui's elements by name or by text, each with its rectangle and whether a click reaches it, so that I click a button without guessing from a picture.
273. As an agent, I want to wait for an element to appear, so that I do not ask again and again while a screen loads.
274. As an agent, I want what plays and what ended lately, so that I can tell whether a sound was played though I hear none.
275. As an agent, I want the update's number in every answer, so that I know which answers describe one moment.
276. As an agent, I want a wrong argument refused in words that say what is right, so that my next call is good.
277. As an agent, I want a game restarted on its port to answer my next call, so that I rebuild it and go on.
278. As a game developer, I want to add MCP in two lines under a flag of my own, so that it is in my builds and never in my players'.
279. As a game developer, I want to offer a tool by a table of parameters and one function, so that an agent asks my game in its own words.
280. As a game developer, I want a tool to run while no update does, so that it reads and changes the game with no lock.
281. As a game developer, I want a tool to take several frames, so that it can wait for what the game is doing.
282. As a game developer, I want to write my tools in my own language and hand over finished JSON, so that I need nothing of C's.
283. As a game developer, I want to name an element for an agent, at the cost of a pointer, so that my scripts work in every language the game speaks.
284. As a game developer, I want to pause and step the loop from my own code, so that I can study a moment without an agent, and close the game's window meanwhile.
285. As a game developer, I want my game's own screenshot in one call from anywhere on the main thread, so that I need no render callback for it.
286. As a game developer, I want two games, or two copies of one, on ports of their own, and a taken port to stop nothing, so that I run them side by side.
287. As a game developer, I want an agent to reach my game on an Android device or in the Simulator, so that it checks what a phone shows.
288. As a game developer, I want a guide to connecting my agent, so that I read no protocol.
289. As a player, I want nothing on my machine to listen for anyone, so that a game is only a game.
290. As a game developer, I want web pages refused, so that no site I visit plays my game while I work on it.
291. As cog's owner, I want MCP to name no other module, and each to offer its own tools, so that a module left out takes its tools with it.
292. As cog's owner, I want MCP tested by a client written into its test program, so that the suite needs no agent and no server outside.

A game in Zig:

293. As a game developer in Zig, I want to name cog by a tag or by a local folder, so that my build fetches or finds it and builds it with my game.
294. As a game developer in Zig, I want a few lines of my `build.zig` to give a program on every target, so that I learn no target's link.
295. As a game developer in Zig, I want one module with cog's own names in it, so that its docs and its C examples read the same for me.
296. As a game developer in Zig, I want to call an api's functions without unwrapping a pointer, and a panic naming an api I left out, so that my code reads as Zig and a mistake in my composition is plain.
297. As a game developer in Zig, I want a list, a chunk's column and its ids as slices, an empty list among them, so that I loop over them as over any other.
298. As a game developer in Zig, I want to make an entity from its components and their values together, so that no two arrays have to be kept in step.
299. As a game developer in Zig, I want my callbacks to take my own type, so that my state need not be global.
300. As a game developer in Zig, I want a panic and `std.log` to go to cog's log on every target, so that I read them where I read cog's.
301. As a game developer in Zig, I want my files copied and my data packed as the game is built, so that it runs from one folder on a desktop and is served from it on the web.
302. As a game developer in Zig, I want to bundle my game from my build with `cogtool`'s own flags, so that I learn one set of names.
303. As a game developer in Zig, I want one APK of both CPUs from one build, so that I ship one file.
304. As a game developer in Zig, I want to add imports to my game's module, so that I use other packages beside cog.
305. As a game developer in Zig, I want to be told at once that my Zig is not cog's, so that I do not read errors from inside the build.
306. As a game developer in Zig, I want a guide on one page and an example that builds as my game does, so that I start from something that works.
307. As a game developer in Zig, I want the docs to say what cannot be called and what to use instead, so that I do not find it by an error.
308. As a player of a web game in Zig, I want it to load as any of cog's does, so that its language is no matter of mine.
309. As cog's owner, I want a new function or struct to need no change in the binding, so that it never lags behind the headers.
310. As cog's owner, I want a header that Zig cannot translate to fail in the commit that writes it, so that no Zig game finds it first.
311. As cog's owner, I want the package built from its own files alone, so that a missing one is found here and not by a game.
312. As cog's owner, I want one Zig example run wherever the C ones are, so that each target is known to work.

Formats:

313. As a player of a web game, I want its images and music in the smallest files my browser reads, so that I wait less before I play.
314. As a game developer, I want WebP and Opus in every build, so that one set of files serves them all.
315. As a game developer, I want one call that registers every decoder, so that I start without choosing.
316. As a game developer, I want to register decoders one by one, so that my game carries only those it uses.
317. As a game developer, I want my web build to carry no decoder, with the same `main()`, so that the browser's work costs my players no download.
318. As a game developer, I want a file's bytes to tell its format, so that each build ships another format under the name my code asks for.
319. As a game developer, I want a file whose decoder I forgot to fail naming the call to add, so that I need not search the docs.
320. As a game developer, I want a broken file told from one of another format, with the reason, so that I know what to mend.
321. As a game developer, I want to register a decoder of my own, tried before cog's, so that a format cog refused is mine to add.
322. As a game developer, I want to read an image or a sound through the same calls cog uses, so that my tool or my own renderer needs no decoder library.
323. As a game developer, I want compressed textures loaded from a file as a PNG is, mips included, so that phones and desktops hold more art in the same memory.
324. As a game developer, I want to ask which compressed formats a device has and mount the pack that fits, so that no player gets a texture their GPU cannot read.
325. As a game developer, I want colour art in a compressed texture to look as its PNG does, so that I can change the format and nothing else.
326. As a game developer, I want sprites from a sheet my own tool packed, compressed or not, so that 2D art saves memory too.
327. As a game developer, I want music on the web to loop with no gap and to go on through a long frame, so that it plays as on my desktop.
328. As a game developer, I want long sounds streamed and short ones decoded by their length, so that a small file never costs tens of megabytes.
329. As a game developer, I want the docs to say what each format costs, whether it loops exactly and which to prefer, so that I choose without measuring.
330. As a game developer, I want the docs to say how to cut a font down, so that a Chinese font is not most of my download.
331. As cog's owner, I want each decoder in a file of its own that only its register call names, checked by the build, so that no game pays for one it does not use.

Localization:

332. As a player, I want the game's text in my language, so that I understand it.
333. As a player, I want the game to start in the closest language it has to mine, so that I need not look for a menu I cannot read.
334. As a player of `zh-TW`, I want a game's simplified Chinese where it has no traditional, so that I read something near rather than English.
335. As a game developer, I want each string found by a key of my own, so that rewording the English breaks no translation.
336. As a game developer, I want to load a file of translations with one call, in the background, so that loading them is as loading anything.
337. As a game developer, I want one file for each language or one for all, so that a web player downloads only what they read, or I keep a single file.
338. As a game developer, I want to decide which files load and when, so that cog never loads or drops one behind my back.
339. As a mod's or a DLC's author, I want a file loaded after the game's to add to its strings and replace some, so that I touch none of its files.
340. As a game developer with CSV, PO or a format of my own, I want a loader of mine to put its strings in the same table, so that I need not convert them.
341. As a game developer, I want to make a table in code, so that a test or a tool needs no file.
342. As a game developer, I want a missing translation to show its key and be logged once, so that I see which string is missing and where.
343. As a translator, I want values numbered in the text, so that my sentence orders, repeats or drops them as my language needs.
344. As a translator, I want a wording for each plural form my language has, and one for an exact count such as none, so that no sentence is worded around its number.
345. As a player, I want numbers written as my language writes them, so that `1.234` never reads as one and a bit.
346. As a game developer, I want to say in the text which values are numbers, so that a year or an id gets no separators.
347. As a game developer writing in any language, I want values as an array of strings and a count, so that I need no varargs of C's.
348. As a game developer, I want `format` on any text, a table's or not, so that a game with tables of its own has the same rules.
349. As a game developer, I want a translated string with no allocation and no copy, and a formatted one from the thread's arena, so that a screen of texts costs little.
350. As a game developer, I want a wrong translation to show as written, logged once, so that a translator's slip never stops the game.
351. As a player whose name is `{0}` or holds a backslash, I want it shown as I typed it, so that the game does not garble me.
352. As a player, I want to change the language while the game runs, so that I need not start it again.
353. As a game developer, I want the docs to say in which order the language, the fonts and the texts change, so that Japanese shows Japanese forms at once.
354. As a game developer, I want U+00A0 and `\_` drawn from a font's own space where it lacks them, so that a font cut down needs no more.
355. As a game developer, I want the docs to name the scripts cog supports and those it does not, so that I promise my players no language it cannot show.
356. As a game developer, I want to wrap or replace localization, so that a build of mine shows stretched text to test my screens.
357. As a game developer in one language, I want a build with no localization in it, so that I pay for none of it.
358. As cog's owner, I want the plural rules and number styles generated from CLDR and checked against its own samples, so that a new release of it is a script run again.

Profiling:

359. As a game developer, I want to see how long my frames are and how long the worst was, so that I know whether my game is slow.
360. As a game developer, I want a frame's time told by its parts, the wait, the uploads, the update, the render and the present, so that I know what to make faster.
361. As a game developer, I want the wait for the display to mean the same on every platform, so that a frame that waits is not taken for one that works.
362. As a game developer, I want scene's and ui's time apart from my own, so that I know whether my code is the slow one.
363. As a game developer, I want to time a system of my own and see it beside cog's, so that I need no second list.
364. As a game developer, I want how many draws, passes, writes, entities and allocations a frame has, so that I see what there is too much of.
365. As a game developer, I want what my game holds in cog's memory, on the GPU and as a whole process, so that I see a leak as it grows and whose it is.
366. As a game developer, I want the GPU's time of a frame where the system tells it, and nothing where it does not, so that I never read an idle GPU where none was measured.
367. As a game developer, I want profiling turned on by one call under a flag of my own, so that players' builds are the same library with nothing counted.
368. As a game developer, I want my own metrics' code to run unchanged while profiling is off, so that I need no flag around it.
369. As a game developer, I want the numbers as text I draw where I like, so that I see them on a phone and in a browser.
370. As a game developer, I want to read every metric of each frame, so that my benchmark or my CI writes the file it needs.
371. As an agent, I want one tool that watches the next frames and gives each metric's mean, highest value and value in the longest frame, so that I compare a change with what was before it.
372. As a plugin's author, I want to name metrics of my own, and to add to a builtin's in its place, so that whoever shows the list shows mine.
373. As a game developer on a desktop, I want cog's threads and functions named in `perf`, Instruments and Windows' analyzer, so that I find the slow function.
374. As a game developer, I want a guide that says what each metric means and what to do about it, so that a number leads to a change.
375. As a player, I want a game without profiling to be no slower for it, and larger only by [the few kilobytes](architecture.md#what-it-costs) of the places where cog would count, so that I pay next to nothing for a tool of its developer's.
376. As cog's owner, I want each module to count its own by one shared way, so that no module knows another's metrics.

## Implementation Decisions

architecture.md holds every decision. The list below frames the build and says where to read.

- **The contract:**
  - [api.md](api.md) is the headers under `include/cog/`, a section each. Each ticket changes api.md, the headers and the stubs together, for the functions it adds, implements or removes, as AGENTS.md requires and `zig build check-headers` checks.
  - [architecture.md](architecture.md) is the behaviour each function's tests check.
- **Modules:** core, math, platform, gfx, audio, **ecs** and scene, as [Modules](architecture.md#modules) lists them. ecs knows nothing of drawing and has no GPU. ecs names no scene, no tree and no component of scene's. Scene registers its components at the first `scene_api->create`, their ids given by functions such as `scene_api->node_component()`, and keeps the tree; `cog_node` is scene's, in `cog/scene.h` with the rest.
- **The ECS** is [ECS](architecture.md#ecs), from:
  - [Worlds and components](https://github.com/dvoyni/cog/issues/1681);
  - [Storage](https://github.com/dvoyni/cog/issues/1682);
  - [Queries](https://github.com/dvoyni/cog/issues/1683);
  - [Observing changes](https://github.com/dvoyni/cog/issues/1684);
  - [Command buffers](https://github.com/dvoyni/cog/issues/1685);
  - [The tree](https://github.com/dvoyni/cog/issues/1686).

  It uses Unity's Entities' model: archetype tables of 16 KiB chunks, columns at 64-byte-aligned offsets fixed per table, and versions stamped per chunk, with no shadow copies. The research behind it is [ECS research: storage](https://github.com/dvoyni/cog/issues/1679) and [ECS research: change detection](https://github.com/dvoyni/cog/issues/1680).
- **Scene** is [Scene](architecture.md#scene), from [The tree](https://github.com/dvoyni/cog/issues/1686) and [Rendering from the world](https://github.com/dvoyni/cog/issues/1687). Its v0.1.0 machinery stays wherever the docs keep it:
  - render pipelines and passes;
  - materials, meshes, animations, flipbooks and the WGSL include contract;
  - debug drawing;
  - culling, sorting and batching.

  What changes is where scene reads its data, and that the GPU's per-entity data is a mirror of the chunks with per-draw indices.
- **The border** is [The API across the border](https://github.com/dvoyni/cog/issues/1688):
  - Every per-node setter, getter and helper goes; one entity is read and written through its struct.
  - Calls with logic stay per entity: animation, picking and camera rays.
  - Stale handles behave as on v0.1.0.
- **The release and migration:** [The release](https://github.com/dvoyni/cog/issues/1690) and [Testing and migration](https://github.com/dvoyni/cog/issues/1691).
  - v0.2.0 is this work alone.
  - The node API is removed before the release, with no compatibility layer in it.
  - Every scene example and `wickwalk` are rewritten. `files` and `minimal` do not change.

- **UI** is [UI](architecture.md#ui), with what it needs of the modules below in their own sections, from the map [cog v0.2.0: UI in C on scene's tree](https://github.com/dvoyni/cog/issues/1723):
  - [The element](https://github.com/dvoyni/cog/issues/1728) and the [prototype](https://github.com/dvoyni/cog/issues/1729) of a changing screen;
  - [Layout's rules](https://github.com/dvoyni/cog/issues/1730);
  - [Text in layout](https://github.com/dvoyni/cog/issues/1731);
  - [Drawing](https://github.com/dvoyni/cog/issues/1732), whose atlas is bound in group 3, as corrected at the handover;
  - [Pointer and touch](https://github.com/dvoyni/cog/issues/1733);
  - [Scroll areas](https://github.com/dvoyni/cog/issues/1734);
  - [Focus](https://github.com/dvoyni/cog/issues/1735);
  - [Text fields](https://github.com/dvoyni/cog/issues/1736);
  - [IME composition and the on-screen keyboard](https://github.com/dvoyni/cog/issues/1737);
  - [Testing, the example, wickwalk's menus and the benchmark](https://github.com/dvoyni/cog/issues/1738).

  The research behind it is [the port's](https://github.com/dvoyni/cog/issues/1726) and [the IME's](https://github.com/dvoyni/cog/issues/1727), the latter in `docs/research/ime-composition.md` on `research/ime-composition`.
- **ui is a module,** `src/ui/`, after scene, calling scene, gfx and platform directly. It has no elements of its own, no strings, no clipboard and no undo. Scene, gfx and platform know nothing of it: what they gain, clips, draw order, atlas-free materials, the text's measures and carets, ordered input, the composition and the keyboard's area, is general and tested on its own.
- **Go's rules** carry over where the tickets say so, as `plugins/ui/docs/design.md` at `6986f91c` has them, with entities for its IDs.

- **Tween** is [Tween](architecture.md#tween), from the map [cog: tweens on the game's own model, named by string paths, its values read back through the game's callbacks](https://github.com/dvoyni/cog/issues/1795), whose one decision ticket is [the module's shape](https://github.com/dvoyni/cog/issues/1796).
- **tween is a module,** `src/tween/`, depending on core alone. It names no world, scene or ui, and none of them knows of it, so a game on scene time passes the scene's delta to its step. It holds overrides alone, never the model, and reads the model through nothing: the view hands each value in.
- **Go's mux** is its prior art, not its source: its words, its blending, its easings and its sequence's placement carry over where architecture.md says so, as `plugins/mux/docs/specs/mux.md` at `6986f91c` has them. Its reflection, typed paths, map access, callbacks, cues and saving do not.

- **Plugins** are [Plugins](architecture.md#plugins), from the map [cog: plugins, each module's API a versioned struct of functions got from a plugin storage, wrappable by later plugins](https://github.com/dvoyni/cog/issues/1806):
  - [the registry's life](https://github.com/dvoyni/cog/issues/1809): a plugin is only functions; one registry of cog's; plugin constructors run at once, overriding never an error; the game composes first;
  - [how a game calls an api](https://github.com/dvoyni/cog/issues/1810): through the struct it got, one header per api;
  - [what stays plain C](https://github.com/dvoyni/cog/issues/1811): the plain exports, types, math, inline readers, callbacks; core an api, `cog_set_allocator` gone;
  - [versions](https://github.com/dvoyni/cog/issues/1813);
  - [what modules reach of each other](https://github.com/dvoyni/cog/issues/1814): no privileged reaches, what goes public module by module, `cog_run`'s requirements, loaders through the registry;
  - [tests](https://github.com/dvoyni/cog/issues/1815);
  - [api.md, check-headers, exports and stubs](https://github.com/dvoyni/cog/issues/1816);
  - [migration](https://github.com/dvoyni/cog/issues/1817).

  The research behind it is [how C api registries version, match and wrap](https://github.com/dvoyni/cog/issues/1808), in `docs/research/plugin-registries.md` on `research/plugin-registries`, and [the cost of a call through an api's pointer](https://github.com/dvoyni/cog/issues/1812), on `prototype/plugin-call-cost`. The words are [CONTEXT.md](../CONTEXT.md)'s.
- **Each module moves whole:** the ticket that makes a module an api removes its flat names, switches every caller, the other modules, the tests, the examples and `bench/`, and renames its functions in architecture.md and api.md to its api's fields, so main is green between modules and never carries both forms. Until a module moves, the docs keep its flat names.

- **Implementations** are from the map [cog: implementations, each api's plugins side by side in src/<module>/<impl>/, builtin the first, and plugin headers under include/cog/plugins/](https://github.com/dvoyni/cog/issues/1845), whose words, implementation, builtin and headless, are [CONTEXT.md](../CONTEXT.md)'s:
  - [each module's files](https://github.com/dvoyni/cog/issues/1846), the research, in `docs/research/plugin-layout.md` on `research/plugin-layout`;
  - [the headers](https://github.com/dvoyni/cog/issues/1848): core, platform, gfx, audio, ecs, scene, ui and tween in `include/cog/plugins/<name>.h`, `plugin.h`, `math.h` and `test.h` staying in `include/cog/` (core's [moved back](https://github.com/dvoyni/cog/issues/2051) later); one header per api declaring every implementation's constructor, never an SDK's type; includes relative to the including header; `cog.h` including all; api.md's sections in their order;
  - [no seam](https://github.com/dvoyni/cog/issues/1856): the api is the one thing implementations share; everything of a module but `api.h` is its builtin's own, OS folders and the window-free ones included, and another implementation fills its api's struct from its own code;
  - [what is left at each module's top](https://github.com/dvoyni/cog/issues/1847): `api.h` in every module, ui's and tween's new; the registry and `promises.h` at `src/core/`; the registry, platform and scene reaching core's builtin by name through `core/builtin/core.h`; private headers keeping their names under `builtin/`;
  - [the build and the checks](https://github.com/dvoyni/cog/issues/1849): `sources` one flat list with `builtin/` folders, `OsDir` unchanged; a `stubs.c` per implementation; `cog.js` reading every `web` folder; `tests/<module>/builtin/`, one test program per module;
  - [`cog_run` and `cog_test_run`](https://github.com/dvoyni/cog/issues/1857): fields `run` and `test_run` of platform's api, called by the two exports in `src/platform/run.c`, which check the composition; the entry points builtin platform's.
- **A pure move:** each builtin moves whole, its files unsplit and unchanged but for paths. The only behaviour added is `cog_run`'s and `cog_test_run`'s through platform's api.

- **Headless** is from the map [cog: headless platform, gfx and audio, beside the builtins, and cog's logic tests composed on them](https://github.com/dvoyni/cog/issues/1850), whose words, headless and base, are [CONTEXT.md](../CONTEXT.md)'s:
  - [what exists, and what the tests need of a device](https://github.com/dvoyni/cog/issues/1851), the research, in `docs/research/headless.md` on `research/headless`;
  - [platform](https://github.com/dvoyni/cog/issues/1852): builtin's device-free code in `src/platform/builtin/base/`; a virtual window rendering into gfx's offscreen target; one update a frame, paced to wall time that never feeds the clock; signals that ask to close; input only by injection; the real machine's info and files;
  - [gfx](https://github.com/dvoyni/cog/issues/1853): the wgpu-free code in `src/gfx/builtin/base/`, reaching its implementation through `cog_gfx_hooks`; draws checked, then dropped; resources ready with no window and no copy kept; shaders ready once preprocessed and reflected; readbacks that end failed;
  - [audio](https://github.com/dvoyni/cog/issues/1854): voices, buses, sounds and decoders in `src/audio/builtin/base/`, reaching the mixer through `cog_audio_hooks`; voices moved by the loop's time; miniaudio compiled in two parts, its decoders and the rest;
  - [tests with worker threads](https://github.com/dvoyni/cog/issues/1858): in every `cog_test_run`, on builtin too, background jobs run inside the step on the main thread, and on the web a step waits for the browser's requests and decodes;
  - [which tests compose on headless](https://github.com/dvoyni/cog/issues/1855): all that run the engine but those checking pixels, the mix, a real window or input, or a GPU's error; each child for itself, by `test_register_headless()`.
- **`base/` narrows "no seam":** implementations share the api and a builtin's `base/`, where the implementations map had them share the api alone. Moving code there changes no behaviour, and the hooks are private: no api gains a field.

- **Storefront** is [Storefront](architecture.md#storefront), with [Plugins](architecture.md#plugins), [Files](architecture.md#files), [Libraries loaded at run time](architecture.md#libraries-loaded-at-run-time) and [Shipping](architecture.md#shipping), from the map [cog: storefront, what a game tells the store it is sold on and asks of it, Steam's plugin the first](https://github.com/dvoyni/cog/issues/1895), whose words are [CONTEXT.md](../CONTEXT.md)'s:
  - [the apis](https://github.com/dvoyni/cog/issues/1909): `cog.storefront`, and `cog.locale` and `cog.browser` moved out of platform's; no store is `standalone`; nothing returned, scheduled or read back;
  - [a plugin and its lifetime](https://github.com/dvoyni/cog/issues/1941): a function the game calls, registering each api through a constructor and a lifetime the main loop runs;
  - [Steam's plugin](https://github.com/dvoyni/cog/issues/1910): its library loaded at run time from the game's folder, Steam opened inside the register call, the restart, Steam missing, and uploads;
  - [Steam's keyboard and links](https://github.com/dvoyni/cog/issues/1911): `cog.text_input` moved out of platform's and wrapped, ui asking again at a press, and what the overlay takes;
  - [files a plugin carries](https://github.com/dvoyni/cog/issues/1942): registered folders, `cog.fs` moved out of platform's, `library_load`, and `cogtool bundle --plugin-files`;
  - [its tests and release](https://github.com/dvoyni/cog/issues/1912).

  The research behind it is [Steam's library](https://github.com/dvoyni/cog/issues/1907), in `docs/research/storefront.md` on `research/storefront`, and [the overlay over cog's window](https://github.com/dvoyni/cog/issues/1908), on `prototype/steam-overlay`.
- **It takes back three decisions of the plugins map:** that a plugin is only functions and the registry runs nothing, that a module has one api, and the names `cog_plugin_register`, `cog_plugin_get` and `cog_<module>_<implementation>_plugin`. Where the parts above and below say so, they are the record of what was built before it.
- **What moves moves whole,** and is not copied: the ticket that moves a part of platform's api removes it there and switches every caller, in the modules, the tests, the examples and `bench/`. Its behaviour is unchanged, and its code stays under `src/platform/`.
- **Rich text** is Fonts' Markup in [Graphics](architecture.md#graphics-gfx), and Text and Materials in [Scene](architecture.md#scene), from the map [cog: rich text, pictures and other fonts inside a text, wrapped and measured with it](https://github.com/dvoyni/cog/issues/1897), whose words, icon, font run, marker and markup, are [CONTEXT.md](../CONTEXT.md)'s:
  - [how much, and when](https://github.com/dvoyni/cog/issues/1914): icons and font runs, in v0.2.0;
  - [names and markers](https://github.com/dvoyni/cog/issues/1915): the style's `markup`; one list of icons and one of fonts, live when registered again; `\i{food}`, `\l{ja}…\l{}` and `\\`; a mistake shown as written;
  - [a picture in the layout](https://github.com/dvoyni/cog/issues/1916): its size, its place, breaking as a Latin letter, square until its picture loads; `\_`;
  - [one text from several atlases](https://github.com/dvoyni/cog/issues/1917): one draw from the font's atlas and one of icons; what an icon takes of the text's colour; when a text shows; where a run's missing characters come from;
  - [carets, masks, compositions and ui's fields](https://github.com/dvoyni/cog/issues/1918).

  The research behind it is [what takes one font and one atlas today, and how other engines do it](https://github.com/dvoyni/cog/issues/1913), in `docs/research/rich-text.md` on `research/rich-text`.
- **gfx reads the markers and lays icons and runs out,** in `src/gfx/builtin/base/`, so headless gfx has it all; scene draws them. ui gains nothing: it reads a text's measures as before.

- **Network** is [Network](architecture.md#network), with [Headless network](architecture.md#headless-network) and [Window events and lifecycle](architecture.md#window-events-and-lifecycle), from the map [cog: network, HTTPS requests and a WebSocket from a game, native and on the web](https://github.com/dvoyni/cog/issues/1902), whose words are [CONTEXT.md](../CONTEXT.md)'s:
  - [which client, on which system](https://github.com/dvoyni/cog/issues/1920): one api and one builtin over each system's own client, no fallback on Linux, no TLS library, only what every system can do, nothing at run time until the first call;
  - [requests](https://github.com/dvoyni/cog/issues/1921): polled as a file read is, a whole answer under a limit, the reason of a failure only logged, `linger`, and the window hidden first at a quit;
  - [WebSockets](https://github.com/dvoyni/cog/issues/1922): whole messages in a queue under a limit, a dead link and dialling again the game's, left alone at a suspend, closed at a quit;
  - [tests, headless and the example](https://github.com/dvoyni/cog/issues/1923).

  The research behind it is [each system's own client, and what a TLS library adds](https://github.com/dvoyni/cog/issues/1919), in `docs/research/network.md` on `research/network`, with what was measured and tried beside it.
- **network is a module,** `src/network/`, registered after gfx and before audio, with a `builtin/`, its `base/`, and a `headless/`. No builtin calls it. Its waits are in its plugin's lifetime, so the main loop gains only the hiding of the window on desktop.
- **What only a build can find out** is left to its ticket, and the docs say it once it is known: whether Apple sends the `Authorization` it is given and holds a program with no bundle to App Transport Security, whether Android sends a POST again by itself, whether WinHTTP's receive timeout holds after a WebSocket's upgrade, and what network adds to a game's size.
- **A game in Zig** is [A game in Zig](architecture.md#a-game-in-zig), with [Build](architecture.md#build) and [Testing](architecture.md#testing), from the map [cog: a game in Zig, its headers translated and checked, and cog a package its build asks for](https://github.com/dvoyni/cog/issues/1906), whose word, binding, is [CONTEXT.md](../CONTEXT.md)'s:
  - [the binding and the headers](https://github.com/dvoyni/cog/issues/1938): `bindings/zig/cog.zig` over the whole translated header, only what every Zig game needs and the translation cannot give; one loop in the headers changed; three functions Zig cannot call;
  - [cog as a package](https://github.com/dvoyni/cog/issues/1939): from source alone, static, exactly cog's Zig; `addGame` and `addBundle`, public functions of cog's `build.zig`;
  - [what keeps it working](https://github.com/dvoyni/cog/issues/1940): `check-headers`' translation, `check-zig`, the binding's tests, one example and a guide.

  Where the first says that no inline function declares a variable inside a `for`, it was too wide: only a `for` with neither a condition nor a step loses its variable, so the rule is that an inline function translates, which `check-headers` checks. The research behind it is [how C libraries become Zig packages](https://github.com/dvoyni/cog/issues/1936), in `docs/research/zig-package.md` on `research/zig-package`, and [a small game in Zig](https://github.com/dvoyni/cog/issues/1937), on `prototype/zig-game`.
- **No api changes for it.** One inline function's loop is written another way, its behaviour the same, and api.md says on each of the three functions that Zig cannot call it. The binding's and the build functions' names are in architecture.md.
- **What only a build could find out** is known: a Zig game runs on macOS, in the iOS Simulator and on the Android emulator, the headers translate for iOS on a Mac with the SDK's own headers, and architecture.md says what a Zig game weighs on each system.

- **MCP** is [MCP](architecture.md#mcp), with [Main loop](architecture.md#main-loop), [Input](architecture.md#input) and [Plugins](architecture.md#plugins), from the map [cog: MCP in C, an agent looking at a running game and driving it](https://github.com/dvoyni/cog/issues/1904), whose words are [CONTEXT.md](../CONTEXT.md)'s:
  - [which tools, and when](https://github.com/dvoyni/cog/issues/1925): input, time, a picture, ui's elements and voices, with a game's own, in v0.2.0 after network;
  - [the plugin and its server](https://github.com/dvoyni/cog/issues/1926): registered by the game alone, HTTP on 127.0.0.1 from the main thread, both eras of the protocol, no token, nothing in a game without it;
  - [a tool](https://github.com/dvoyni/cog/issues/1927): a desc with a table of parameters and one function, run between updates, called again next frame until it answers, in JSON;
  - [input and time](https://github.com/dvoyni/cog/issues/1928): the loop itself pauses, steps and resumes, sound held; input through the calls tests have;
  - [what an agent sees](https://github.com/dvoyni/cog/issues/1929): `gfx_capture`, `ui_elements` and `audio_voices`;
  - [tests, the example and the guide](https://github.com/dvoyni/cog/issues/1930).

  The research behind it is [the smallest server the protocol allows, and what Go's tools gave](https://github.com/dvoyni/cog/issues/1924), in `docs/research/mcp.md` on `research/mcp`.
- **mcp is a module,** `src/mcp/`, with a `builtin/` alone, which requires core alone. Each module's tools are its own, in `src/<module>/mcp.c`, over its public api, linked only where the game registers them.
- **What only a build can find out** is left to its ticket, and the docs say it once it is known: whether VS Code or Cursor sends an `Origin`.

- **Formats** are [Decoders](architecture.md#decoders), with [Graphics](architecture.md#graphics-gfx), [Audio](architecture.md#audio) and [Resources](architecture.md#resources), from the map [cog: smaller image and sound formats, on the web above all](https://github.com/dvoyni/cog/issues/1901), whose words are [CONTEXT.md](../CONTEXT.md)'s:
  - [one id for a file whose format differs by build](https://github.com/dvoyni/cog/issues/1935): resource sets, the id and its extension kept, the bytes telling the format, and the game's own step encoding;
  - [decoders a game attaches](https://github.com/dvoyni/cog/issues/2032): `cog_decoder_*`, a family beside plugins; a call for each format or one for all; four answers; public reads; the browser's on the web, and what it refuses fails;
  - [which image formats](https://github.com/dvoyni/cog/issues/1933): PNG, JPEG and WebP; BC1, BC4, BC5, BC7 and three of ASTC in KTX2; the call saying sRGB or linear; compressed sprites through a prebaked atlas;
  - [which sound formats](https://github.com/dvoyni/cog/issues/1934): Opus, Vorbis, MP3 and WAV; WebCodecs for the web's streams, asked ahead; what is longer than 10 seconds streamed;
  - [no compressed fonts](https://github.com/dvoyni/cog/issues/2036): a game cuts its own down.

  The research behind it is [what each browser decodes and what each decoder costs](https://github.com/dvoyni/cog/issues/1931) and [the GPU's own formats](https://github.com/dvoyni/cog/issues/2033), in `docs/research/formats.md` on `research/formats`, and [what each format saved on a real game's files](https://github.com/dvoyni/cog/issues/1932).
- **The decoders are in `src/decoder/`,** no module, since they have no api and nothing takes their place whole: `decoder.c` with the list and the reads, a file for each decoder in `native/` and in `web/`, `ktx2.c` for both, and `builtins.c`. They are plain exports: gfx and audio, builtin and headless, call them directly, and a game changes what they do by registering a decoder, not by wrapping.
- **Two libraries come in,** libwebp and libopus, their decoders' files alone, vendored as the others are. Each is several files, which internal linkage cannot hide, so they are built under names of cog's own, as Wayland's protocols are. miniaudio's two decoders and `stb_image`'s two are each compiled in a file of its own with the others switched off.
- **Resource sets and prebaked atlases** are [`cogtool`'s](https://github.com/dvoyni/cog/issues/2031) and [gfx's](https://github.com/dvoyni/cog/issues/2035), each written into architecture.md by its own ticket and needing no decoder: a set ships a build's own version of a file under the original's name, and a prebaked atlas draws rectangles of one image as sprites.
- **What only a build can find out** is left to its ticket, and the docs say it once it is known: how late a stream starts on the web, whether an iPhone's WebCodecs takes Vorbis, which the Simulator's refused, what each decoder adds to a program of cog's own, and what the map took off the web's games.

- **Localization** is [Localization](architecture.md#localization), with Fonts in [Graphics](architecture.md#graphics-gfx), and [Plugins](architecture.md#plugins) and [Resources](architecture.md#resources) for the loaders, from the map [cog: localization, a game's strings in the player's language, and the scripts they are written in](https://github.com/dvoyni/cog/issues/2054), whose words are [CONTEXT.md](../CONTEXT.md)'s:
  - [how much of it comes now](https://github.com/dvoyni/cog/issues/2057): tables, values, plural forms for whole numbers, numbers, and the closest language, for every language in CLDR; no right-to-left text or shaping, and nothing made ready for them; the scripts named;
  - [where it lives](https://github.com/dvoyni/cog/issues/2058): a module of its own with one api and one builtin, on core alone, which scene and ui know nothing of;
  - [the strings' file](https://github.com/dvoyni/cog/issues/2059): a base that knows no format, filled by a loader; cog's own for flat JSON; one explicit call to load a file; no fallback to another language;
  - [values in a string](https://github.com/dvoyni/cog/issues/2060): `get` and `format`, values as numbered strings in a subset of ICU's syntax, the rules in cog, and a wrong translation shown as written;
  - [the language in use](https://github.com/dvoyni/cog/issues/2061): `set_language`, `get_language` and `find_closest`, and what is left to the game.

  The research behind it is [the formats, plural rules, number styles and language matching, with what each adds to a build](https://github.com/dvoyni/cog/issues/2055), in `docs/research/localization-tables.md` on `research/localization-tables`, and [what shaping and right-to-left text take](https://github.com/dvoyni/cog/issues/2056), in `docs/research/localization-shaping.md` on `research/localization-shaping`.
- **localization is a module,** `src/localization/`, with a `builtin/` alone, which requires core alone and which `cog_plugin_register_builtins` registers last.
- **Loaders leave the registry for core's api,** since what they make is core's resources, which takes back the plugins map's "loaders through the registry" and the export `cog_plugin_register_loader`, no old name kept. So gfx, audio and localization, which register loaders as they are composed, come after core. One ticket moves it whole, through the sources, the tests, the examples and api.md, with no other change of behaviour.
- **CLDR's tables** are generated by a script kept in the repository and run by hand, its output committed with the release it came from, so that cog's build needs nothing new. Unicode's notice joins `NOTICES.txt`.
- **What only a build can find out** is left to its ticket, and the docs say it once it is known: what numbers, plural forms and the whole module add to `game.wasm`, beside the estimate of 4.7 KB in gzip.

- **Profiling** is [Profiling](architecture.md#profiling), with [Main loop](architecture.md#main-loop), [Plugins](architecture.md#plugins) and [MCP](architecture.md#mcp), from the map [cog: profiling, where a game's frame goes, in time, draws and memory](https://github.com/dvoyni/cog/issues/2062), whose word, metric, is [CONTEXT.md](../CONTEXT.md)'s:
  - [how much of it comes now](https://github.com/dvoyni/cog/issues/2065): plain numbers for each frame, times as totals, the update's and the render's apart, the GPU's for the whole frame, natively; help for desktop profilers; no trace;
  - [who gathers them](https://github.com/dvoyni/cog/issues/2066): one list of metrics in core, each with a unit and standing or not, read for the last finished frame, whole, from any thread;
  - [which there are](https://github.com/dvoyni/cog/issues/2067): the frame's parts, scene's and ui's times, nine counts, and no chunk counts;
  - [memory, and off by default](https://github.com/dvoyni/cog/issues/2068): all of it off until one call in `main()`, in place of the first's numbers always counted; bytes by asking the allocator, the GPU's by cog's own reckoning, the process's once a second;
  - [the GPU's time](https://github.com/dvoyni/cog/issues/2196): `cog.gpu`, with the rest of profiling, a frame or more late, and not in the list where there is none;
  - [how they are seen](https://github.com/dvoyni/cog/issues/2069): one tool and one call that gives a second's text, for which core gathers a second's means, where the third had it gather none.

  The research behind it is [what cog's frame can tell and what counting costs](https://github.com/dvoyni/cog/issues/2064), in `docs/research/profiling-in-cog.md` on `research/profiling-in-cog`, and [the profilers there are, and GPU timestamps](https://github.com/dvoyni/cog/issues/2063), in `docs/research/profiling-tools.md` on `research/profiling-tools`.
- **It is core's,** no module and no api of its own: its functions are at the end of core's struct, so nobody has to ask whether they are there. `cog_core_metrics_register` registers a core with them filled over the one that has them do nothing, so what counts is linked only by the call.
- **What several tickets share is settled there:** how a module names, keeps and tests its metrics, in `src/core/api.h`; that the loop, and nothing else, ends a frame; and what gathers a stretch of frames for the text and the tool, in `src/core/metrics_stretch.c`, under [How cog's modules count](architecture.md#how-cogs-modules-count).
- **What only a build can find out** is left to its ticket, and the docs say it once it is known: what profiling costs a frame and adds to a build, off and on, natively and on the web, which [What it costs](architecture.md#what-it-costs) now tells; what measuring the GPU costs on a phone, which the checklist asks; and what each system calls the process's memory, as built.

### The API surface

Each ticket that lands changes api.md and `cog.h` for its part. Together they reach this, each call named by the api that holds it since plugins:

- **Removed:**
  - every `cog_node_*` setter, getter and helper of v0.1.0;
  - `cog_scene_get_root` and `cog_scene_prepare`;
  - the `cog_node` handle, whose name becomes the tree's component;
  - `COG_SPRITE_INSTANCE_SIZE` and `COG_TEXT_INSTANCE_SIZE`;
  - the material desc's `instance_size`.
- **ecs:**
  - **Worlds:** `cog_world`; `ecs_api->world_create(void)`, `ecs_api->world_destroy`, `ecs_api->world_shrink`.
  - **Entities:** `cog_entity` (32-bit index and 32-bit generation, `{0}` none); `ecs_api->entity_is_alive`.
  - **Components:**
    - `cog_component`, a dense id, 0 none;
    - `ecs_api->component_register(name, size)` and `ecs_api->component_info`;
    - scene's ids given by functions, `scene_api->transform_component()` and the rest, 0 before the first `scene_api->create`.
  - **Queries:**
    - `cog_query`; `ecs_api->query_create(world, terms, count)` and `ecs_api->query_destroy`;
    - terms of a component and flags, `COG_TERM_OPTIONAL`, `COG_TERM_WITHOUT`, `COG_TERM_READONLY`, `COG_TERM_CHANGED` and `COG_TERM_REMOVED`;
    - `ecs_api->query_chunks(query, &count)`, returning `cog_chunk *`, since the game sets each chunk's `unchanged`;
    - `cog_chunk { void *base; uint32_t count; const uint32_t *offsets; uint8_t unchanged; }`, the ids' offset first, then each term's;
    - `COG_NO_COLUMN`, and the inline `cog_chunk_column(chunk, term)`.
  - **One entity:** `ecs_api->entity_read` and `ecs_api->entity_write`.
  - **Command buffers:**
    - `cog_command_buffer`; `ecs_api->world_get_command_buffer` and `ecs_api->command_buffer_discard`;
    - `ecs_api->command_buffer_create_entities`, `_destroy_entities`, `_add`, `_remove`, `_set` and `_set_or_add`, each over arrays;
    - `ecs_api->world_submit`;
    - `ecs_api->world_drain_buffers`, returning the number of commands dropped.
  - **The tree,** scene's since:
    - `scene_api->node_set_parent(world, node, parent)` and `scene_api->node_set_parent_after(world, node, parent, after)`;
    - `scene_api->node_destroy_subtree(world, buffer, node)`;
    - `scene_api->node_get_parent`, `_first_child`, `_last_child`, `_next_sibling` and `_prev_sibling`;
    - `scene_api->world_first_root` and `scene_api->world_last_root`.
- **gfx:** `cog_gfx_text`, with `gfx_api->text_create(res, font, string, style)`, `gfx_api->text_update`, `gfx_api->text_destroy` and `gfx_api->text_get_state`, all thread-safe and queued.
- **scene:**
  - **The scene object:**
    - `scene_api->create(world)`, `scene_api->destroy` and `scene_api->update`;
    - `scene_api->set_listener(scene, entity)`;
    - `scene_api->entity_world_transform`.
  - **Game-written components:**
    - `cog_transform`, `cog_node`, `cog_visibility`;
    - `cog_mesh` and `cog_material`, a handle each;
    - `cog_camera` and `cog_light`, as on v0.1.0;
    - `cog_sprite { cog_gfx_sprite sprite; cog_vec2 size; cog_color color; }`;
    - `cog_text { cog_gfx_text text; cog_color color; cog_color outline_color; float outline_width; }`;
    - `cog_sound_emitter { cog_voice voice; }`;
    - `cog_animation_state`, laid out as WGSL reads it.
  - **Derived components:** `cog_world_transform` with `shown`, `cog_bounds`, `cog_sprite_data` and `cog_text_data`.
  - **Calls on entities:**
    - `scene_api->camera_get_ray(scene, camera, pixel, &ray)` and `scene_api->camera_get_target_pixel`;
    - `scene_api->animation_play(scene, entity, animation, loop, fade)`, `scene_api->animation_stop`, `scene_api->animation_set_speed` and `scene_api->animation_get_time`;
    - `scene_api->get_cameras` and `scene_api->get_visible_lights`, returning entities;
    - `cog_scene_pass.camera` and `cog_scene_hit.entity`, both entities.
  - **Materials:** the material desc's `instance_component`.
  - **Static asserts** in `cog.h` lock every built-in struct's size and offsets.


UI adds, in the same way:

- **platform:**
  - `platform_api->get_input_events(&count)`, the update's input in the order it happened: pointer presses, releases, moves and cancels, the wheel with its `precise` flag, key presses and repeats with their modifiers, typed text, and the composition;
  - `platform_api->get_text_composition()`: its text and its caret or range in UTF-8 bytes;
  - `platform_api->set_text_input(cog_text_input kind)`, in place of `cog_set_text_input_enabled`: `COG_TEXT_INPUT_OFF`, `_TEXT`, `_NUMBER`, `_DECIMAL`, `_EMAIL`, `_URL`, `_PASSWORD`;
  - `platform_api->set_text_input_area(cog_rect area, float caret_x)`;
  - `platform_api->get_window_keyboard_area()`;
  - `platform_api->get_cursor()`, and the cursor shapes move and the two diagonal resizes.
- **gfx:**
  - `cog_gfx_text_info` and `gfx_api->text_get_info`: font, style, size, unwrapped size, widest word, baseline, revision and string;
  - `gfx_api->text_update` taking a `NULL` string or style;
  - `gfx_api->text_get_caret`, `gfx_api->text_get_offset_at` and `gfx_api->text_get_line`;
  - `gfx_api->text_set_composition`;
  - the style's `mask`;
  - removed: `cog_gfx_font_measure_text`.
- **scene:**
  - `cog_clip { cog_rect rect; }` and `cog_draw_order { int32_t order; }`;
  - `cog_atlas` and `cog_atlas_sampler` in group 3, and `cog_sprite_sample(instance, uv)`; the material desc's atlas goes;
  - the built-in sprite `cog:sprites/white`.
- **ui:**
  - `cog_ui`; `ui_api->create(scene)`, `ui_api->destroy`, `ui_api->input`, `ui_api->update`, and its settings;
  - game-written: `cog_ui_element` with its `COG_UI_*` flags, `cog_ui_looks`, `cog_ui_neighbours`, `cog_ui_field`;
  - derived: `cog_ui_box`, `cog_ui_state`; derived and written by the game: `cog_ui_scroll`, `cog_ui_selection`;
  - `cog_ui_interaction`, its kinds, and `ui_api->get_interactions`;
  - `ui_api->is_pointer_taken`, `ui_api->is_navigation_taken`, `ui_api->is_focus_shown`;
  - `ui_api->get_window_rect` and `ui_api->get_target_at`;
  - `ui_api->scroll_into_view`;
  - `ui_api->focus`, `ui_api->get_focus`, `ui_api->dismiss`, `cog_ui_bindings` with `ui_api->get_bindings` and `ui_api->set_bindings`;
  - `ui_api->start_editing`, `ui_api->stop_editing`, `ui_api->get_editing`, `ui_api->insert_text`, `ui_api->delete_backward`.
- **Tests:** `ui_api->test_click`, `platform_api->test_composition` and `platform_api->test_window_keyboard_area`.

Tween adds, in the same way:

- **tween:**
  - **Timelines:** `cog_timeline`; `tween_api->timeline_create(void)`, `tween_api->timeline_destroy`, `tween_api->timeline_step(timeline, seconds)`, `tween_api->timeline_pause`, `tween_api->timeline_resume`, `tween_api->timeline_set_speed`, `tween_api->timeline_skip`, `tween_api->timeline_get_now`, `tween_api->timeline_get_last_end`, `tween_api->timeline_is_idle`.
  - **Paths:** `tween_api->path(string)`, returning a `uint64_t`, pure and thread-safe; holes as `const uint64_t *holes, uint32_t count` in every call naming an address.
  - **Overrides:** `tween_api->f32`, `vec2`, `vec3`, `vec4`, `color` and `quat`, each `(timeline, path, holes, count, from, to, start, length, easing)`; `tween_api->cancel`; `tween_api->get_end`; `tween_api->get_state`, answering `COG_TWEEN_NONE`, `COG_TWEEN_PENDING` or `COG_TWEEN_ACTIVE`.
  - **Reads:** `tween_api->get_float`, `_vec2`, `_vec3`, `_vec4`, `_color` and `_quat`, each `(timeline, path, holes, count, model_value)`.
  - **Easings:** `COG_EASE_LINEAR` = 0 and the 30 other Penner curves through 30; `tween_api->register_easing(number, easing)`, from 256.
  - **Sequences:** `cog_tween_sequence`, a plain struct; `tween_api->sequence_make(timeline, start)`; `tween_api->sequence_<type>` and `sequence_with_<type>` for the six types, each `(&sequence, path, holes, count, from, to, length, easing)`; `tween_api->sequence_wait`; `tween_api->sequence_mark`, answering the marker's id.
  - **Markers:** `tween_api->mark(timeline, at, value)`, answering an id; `tween_api->unmark(timeline, id)`; `tween_api->timeline_next_marker(timeline, &value, &due)`.

Exact signatures are settled by the ticket that adds each function, in api.md's style, within the decisions above.

Plugins change the surface's form, not what it does:

- **Added, plain exports:** `cog_plugin_register(name, constructor)`, `cog_plugin_register_builtins(void)`, `cog_plugin_get(name, version)` and `cog_plugin_register_loader(pattern, read_file, fn, payload)`, in `cog/plugin.h`; the type `cog_plugin_constructor`; each builtin's `cog_core_plugin`, `cog_platform_plugin`, `cog_gfx_plugin`, `cog_audio_plugin`, `cog_ecs_plugin`, `cog_scene_plugin`, `cog_ui_plugin` and `cog_tween_plugin`. `cog_run` and `cog_test_run` stay plain exports.
- **Per api:** the struct `cog_<module>_api`, its name `COG_<MODULE>_API`, its version `COG_<MODULE>_API_VERSION` at 1.0.0, and `cog_<module>_api_get()`. Every other function becomes a field of its module's api, named without `cog_` and the module's prefix.
- **Made public by the move,** in their apis: core's error reporting, handle tables and resource types; ecs's chunk, record and table readers, stamps, removals and apply-now, and `cog_entity_equal`; gfx's renderer calls and readers; platform's queue, loop time and frames, clock, window size, size check, events, path check and system log; scene's world, tree, settle, viewport and material description; `log`'s `vlog`; what `cog_run` calls in gfx, audio and scene. Their exact names and signatures are the moving ticket's.
- **Moved:** the update's and render's callbacks, quitting and the update rate into platform's api, `platform_api->on_update`, `on_render`, `quit` and `set_update_rate`; `cog/test.h`'s step, device loss and injected events into platform's, rendering audio into audio's, `audio_api->test_render`, and a click into ui's, `ui_api->test_click`.
- **Removed:** `cog_set_allocator`, for wrapping core's api; `cog_on_resource_request`, for `cog_plugin_register_loader`; the flat names, module by module.
- **Headers:** `cog.h` includes `include/cog/`'s `plugin.h`, `core.h`, `platform.h`, `gfx.h`, `audio.h`, `ecs.h`, `scene.h`, `ui.h`, `tween.h`, `math.h` and `test.h`, which replace `cog_math.h` and `cog_test.h`.

Implementations change the surface's names and paths:

- **Renamed:** each builtin's constructor, `cog_<module>_plugin` to `cog_<module>_builtin_plugin`.
- **Moved:** `core.h`, `platform.h`, `gfx.h`, `audio.h`, `ecs.h`, `scene.h`, `ui.h` and `tween.h` to `include/cog/plugins/`; `plugin.h`, `math.h` and `test.h` stay. `core.h` later moved back to `include/cog/`.
- **Added:** platform's `run` and `test_run`, appended to its api, a minor version.

Headless adds three plain exports, each in its api's header beside the builtin's: `cog_platform_headless_plugin`, `cog_gfx_headless_plugin` and `cog_audio_headless_plugin`. No api's struct changes. What changes for every test is when background jobs run, which api.md's Tests says.

Storefront changes the surface's names, splits platform's api and adds storefront's. The structs below are the proposed surface, whole, so that each ticket builds to settled names; a ticket that must differ changes this section with its headers and api.md. A comment is there where the name does not say it all.

**`cog/plugin.h`,** in place of `cog_plugin_constructor`, `cog_plugin_register` and `cog_plugin_get`; `cog_plugin_register_loader` and `cog_plugin_register_builtins` stay as they are:

```c
// Given its payload and the api registered under the name, or NULL, with its version in *out_version, 0 for none,
// returns what takes its place, setting *out_version to the version of what it returns.
typedef void *(*cog_api_constructor)(void *payload, const void *current, uint32_t *out_version);
// Runs constructor at once and registers what it returns. main()'s thread, before cog_run or cog_test_run.
COG_API void cog_api_register(const char *name, cog_api_constructor constructor, void *payload);
COG_API COG_THREADSAFE const void *cog_api_get(const char *name, uint32_t version);

// A plugin's own, never an api's. All on the main thread; a NULL field is not called.
typedef struct cog_plugin_lifetime {
    void (*init)(void *payload);       // as the loop starts, before the first window
    void (*frame)(void *payload);      // once each frame, after the queued work; not while suspended
    void (*suspend)(void *payload);    // after the suspend's last update and its writes
    void (*resume)(void *payload);
    void (*shutdown)(void *payload);   // after the last update and its writes; never on iOS
} cog_plugin_lifetime;
// The struct is copied. main()'s thread, before cog_run or cog_test_run.
COG_API void cog_plugin_register_lifetime(const cog_plugin_lifetime *lifetime, void *payload);

typedef enum cog_plugin_phase {
    COG_PLUGIN_INIT, COG_PLUGIN_FRAME, COG_PLUGIN_SUSPEND, COG_PLUGIN_RESUME, COG_PLUGIN_SHUTDOWN
} cog_plugin_phase;
// Runs the phase of every lifetime registered: suspend and shutdown in reverse. A platform's loop calls this; a game does not.
COG_API void cog_plugin_run_phase(cog_plugin_phase phase);

// Registers a folder of files, relative to the current folder: all/, <os>/ and <os>-<cpu>/, each with lib/ and res/.
// Before any plugin that opens a library as it registers. main()'s thread, before cog_run or cog_test_run.
COG_API void cog_plugin_register_files(const char *folder);
// The full path of the index-th folder registered, or NULL past the last. What implements cog.fs and cog.platform
// calls this; a game does not.
COG_API COG_THREADSAFE const char *cog_plugin_get_files(uint32_t index);
```

**Each plugin a function,** in its module's header, in place of its `cog_<module>_<implementation>_plugin`: `cog_core_builtin_register(void)`, and so for platform, gfx, audio, ecs, scene, ui and tween; `cog_platform_headless_register(void)`, `cog_gfx_headless_register(void)` and `cog_audio_headless_register(void)`; and, new in `storefront.h`, `cog_storefront_standalone_register(void)` and `cog_storefront_steam_register(uint32_t app_id)`.

**`cog.storefront`,** `storefront.h`:

```c
typedef struct cog_storefront_api {
    COG_THREADSAFE void (*unlock_achievement)(const char *name);
    COG_THREADSAFE void (*set_stat)(const char *name, int32_t value);   // absolute, never added to
    COG_THREADSAFE const char *(*get_player_name)(void);   // "" for none; valid until the process ends
    COG_THREADSAFE bool (*has_store_page)(void);           // false on no store
    COG_THREADSAFE void (*open_store_page)(const char *id);   // the store's id of a game; NULL: this game's own page
} cog_storefront_api;

#define COG_STOREFRONT_API         "cog.storefront"
#define COG_STOREFRONT_API_VERSION COG_VERSION_NUM(1, 0, 0)
```

**`cog.locale`,** `locale.h`, **`cog.browser`,** `browser.h`, and **`cog.text_input`,** `text_input.h`, to which the types `cog_text_input` and `cog_text_composition` move from `platform.h`:

```c
typedef struct cog_locale_api {
    COG_THREADSAFE const char *(*get_language)(void);   // a tag such as "pt-BR", "" for none; valid until the process ends
} cog_locale_api;

#define COG_LOCALE_API         "cog.locale"
#define COG_LOCALE_API_VERSION COG_VERSION_NUM(1, 0, 0)

#define COG_BROWSER_EXTERNAL (1u << 0)   // the system's browser, where a store's would open

typedef struct cog_browser_api {
    COG_THREADSAFE void (*open_url)(const char *url, uint32_t flags);   // url with its scheme; flags 0 or COG_BROWSER_*
} cog_browser_api;

#define COG_BROWSER_API         "cog.browser"
#define COG_BROWSER_API_VERSION COG_VERSION_NUM(1, 0, 0)

typedef struct cog_text_input_api {
    COG_THREADSAFE void (*set_text_input)(cog_text_input kind);   // default off; the kind it has asks for the on-screen keyboard again
    COG_THREADSAFE void (*set_text_input_area)(cog_rect area, float caret_x);   // window pixels: the field's line, the caret in from its left
    COG_THREADSAFE const char *(*get_text_input)(void);   // typed since the previous update; valid until the update returns
    COG_THREADSAFE cog_text_composition (*get_text_composition)(void);
    COG_THREADSAFE cog_rect (*get_keyboard_area)(void);   // pixels the on-screen keyboard covers; empty where none shows
} cog_text_input_api;

#define COG_TEXT_INPUT_API         "cog.text_input"
#define COG_TEXT_INPUT_API_VERSION COG_VERSION_NUM(1, 0, 0)
```

**`cog.fs`,** `fs.h`, to which platform's file types move as they are, and its calls with `fs_` and `file_` dropped:

```c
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
    COG_THREADSAFE cog_fs (*create_pack)(const char *path);   // a pack read through the file space on its first operation, past every pack file system, then held in memory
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

    // One file space made of all mounts. Paths include mount paths, e.g. "saves/slot1.bin".
    COG_THREADSAFE cog_file (*read)(const char *path);   // first mount that has the file
    COG_THREADSAFE cog_file (*stat)(const char *path);   // first mount that has the path
    COG_THREADSAFE cog_file (*list)(const char *path);   // merged from all matching mounts
    COG_THREADSAFE cog_file (*write)(const char *path, cog_bytes data);   // data is copied; first matching read-write mount
    COG_THREADSAFE cog_file (*remove)(const char *path);   // first matching read-write mount
    // A path that is absolute or contains .. makes any of them return 0, with the reason in core_api->get_last_error.
    // Paths are UTF-8. On Windows, a disk file system fails a path holding \ or :, logging why.

    COG_THREADSAFE cog_file_state (*poll)(cog_file file);   // file 0 reads COG_FILE_FAILED

    // Inside a loader: reads a file through the file space for res's id. fn runs as a background job item, as the loader
    // does, and gets the bytes, valid during the call, or the NOT_FOUND or FAILED state, and does the rest; the reads it
    // starts and the ids it gets count for the id too. Unloading the id while the read is pending closes it, and fn is
    // not called. Outside res's id's loader and read callbacks, or with a path that is absolute or contains .., it does
    // nothing and sets the last error.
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
```

Two names could not only lose their prefix: `file_path_problem` and `file_path_ok` would have no verb, so they are `get_path_problem` and `check_path`. `resource_read` had no prefix, and keeps its name.

**`cog.platform` 2.0.0** loses every call above, and `cog_platform_info` its `locale`. Its test calls stay, those that inject text, a composition and the keyboard's area among them. It gains:

```c
    // A library by its plain file name, from where cogtool puts it, then from the registered folders' lib/; NULL, with
    // every path tried logged, where it is not found, and always on the web and iOS. Never unloaded.
    COG_THREADSAFE void *(*library_load)(const char *name);
    COG_THREADSAFE void *(*library_get_symbol)(void *library, const char *name);   // NULL, logging nothing, where it has none

    bool (*is_test_without_audio)(void);   // whether cog_test_run's desc asked for no_audio; false under cog_run
```

**`cog.audio` 2.0.0** loses `start`, `stop`, `suspend` and `resume`, and **`cog.gfx` 2.0.0** `wait_for_gpu`, to their plugins' lifetimes. A field gone is a new major (see [Versions](architecture.md#versions)).

Rich text adds, each with the ticket that builds it:

- **gfx:**
  - the text style's `markup`, a bool, false by default;
  - `gfx_api->icon_register(name, sprite)`, sprite 0 removing the name;
  - `gfx_api->font_register(name, font)`, font 0 removing the name;
  - no new call to measure, find carets or escape: `gfx_api->text_get_info`, its `revision` moving for what a text's markers name too, the caret calls and `gfx_api->font_layout_text` answer for icons and runs.
- **scene:** in group 3, a text's icons' atlas and its sampler beside `cog_atlas` and `cog_atlas_sampler`, declared by `cog:wgsl/text`, and that include's one function that samples the right atlas and gives the colour.

Network adds one api, in `cog/plugins/network.h`. The struct below is the proposed surface, whole, so that each ticket builds to settled names; a ticket that must differ changes this section with its header and api.md. A comment is there where the name does not say it all.

**`cog.network`,** `network.h`, with `cog_network_builtin_register(void)` and `cog_network_headless_register(void)`:

```c
typedef struct cog_request   { uint64_t id; } cog_request;
typedef struct cog_websocket { uint64_t id; } cog_websocket;

typedef enum cog_request_state { COG_REQUEST_PENDING, COG_REQUEST_READY, COG_REQUEST_FAILED } cog_request_state;
typedef enum cog_websocket_state { COG_WEBSOCKET_CONNECTING, COG_WEBSOCKET_OPEN, COG_WEBSOCKET_CLOSED } cog_websocket_state;

typedef struct cog_request_header { const char *name, *value; } cog_request_header;

typedef struct cog_request_desc {   // strings and bytes are copied at the call
    const char               *url;            // https://, or http:// where the system allows it
    const char               *method;         // NULL = "GET"
    const cog_request_header *headers;
    uint32_t                  header_count;
    cog_bytes                 body;           // none with a GET or a HEAD
    float                     timeout;        // seconds for the whole request, from the call; 0 = 30
    size_t                    max_answer;     // bytes of the answer's body; 0 = 16 MB
    float                     linger;         // seconds quitting and suspending wait for it; 0 = none
} cog_request_desc;

typedef struct cog_websocket_desc {
    const char *url;          // wss://, or ws:// where the system allows it
    float       timeout;      // seconds to connect in; 0 = 30
    size_t      max_unread;   // bytes of messages waiting for the game, so the largest one too; 0 = 16 MB
} cog_websocket_desc;

typedef struct cog_websocket_message {
    cog_bytes data;           // valid until the next receive on the WebSocket
    bool      is_text;
} cog_websocket_message;

typedef struct cog_network_api {
    COG_THREADSAFE cog_request (*request_send)(const cog_request_desc *desc);
    COG_THREADSAFE cog_request_state (*request_get_state)(cog_request request);   // request 0 reads FAILED
    COG_THREADSAFE int (*request_get_status)(cog_request request);                // once READY, such as 200 or 404
    COG_THREADSAFE cog_bytes (*request_get_body)(cog_request request);            // once READY; valid until request_close
    COG_THREADSAFE void (*request_close)(cog_request request);                    // cancels one in flight

    COG_THREADSAFE cog_websocket (*websocket_open)(const cog_websocket_desc *desc);
    COG_THREADSAFE cog_websocket_state (*websocket_get_state)(cog_websocket websocket);   // WebSocket 0 reads CLOSED
    COG_THREADSAFE bool (*websocket_receive)(cog_websocket websocket, cog_websocket_message *out_message);   // the oldest; false for none
    COG_THREADSAFE bool (*websocket_send)(cog_websocket websocket, cog_bytes data, bool is_text);   // copied; false once CLOSED, or past 16 MB unsent, or for text that is not UTF-8
    COG_THREADSAFE size_t (*websocket_get_unsent)(cog_websocket websocket);       // bytes
    COG_THREADSAFE int (*websocket_get_close_code)(cog_websocket websocket);      // the server's, or 1006; 0 until CLOSED
    COG_THREADSAFE void (*websocket_close)(cog_websocket websocket);              // sends what is queued, then closes with 1000
} cog_network_api;

#define COG_NETWORK_API         "cog.network"
#define COG_NETWORK_API_VERSION COG_VERSION_NUM(1, 0, 0)
```

MCP adds one api, in `cog/plugins/mcp.h`, a field to a plugin's lifetime, and calls to platform's, gfx's, audio's and ui's apis. The structs below are the proposed surface, whole, so that each ticket builds to settled names; a ticket that must differ changes this section with its header and api.md. A comment is there where the name does not say it all.

**The registry,** `cog/plugin.h`:

```c
    // cog_plugin_lifetime, after frame: once each frame in which no update is running, after the render.
    // updates: how many the game has run.
    void (*between_updates)(void *payload, uint64_t updates);

// cog_plugin_phase gains COG_PLUGIN_BETWEEN_UPDATES; the call gains updates, which that phase alone reads.
COG_API void cog_plugin_run_phase(cog_plugin_phase phase, uint64_t updates);

// Registers the tools of each of cog's modules the game registered. After the composition and MCP.
COG_API void cog_plugin_register_builtin_mcp_tools(void);
```

**`cog.mcp`,** `mcp.h`. All of it is for the main thread:

```c
// A call an agent made of a tool, or one item of a list among its arguments, which is read the same way.
typedef struct cog_mcp_call { uint32_t id, arguments; } cog_mcp_call;

typedef enum cog_mcp_type { COG_MCP_NUMBER, COG_MCP_STRING, COG_MCP_BOOL, COG_MCP_CHOICE, COG_MCP_LIST } cog_mcp_type;

typedef struct cog_mcp_parameter {   // a table of them, and what it points at, outlives the tool
    const char                     *name;
    cog_mcp_type                    type;
    const char                     *description;
    bool                            is_required;
    const char *const              *choices;           // COG_MCP_CHOICE's names
    uint32_t                        choice_count;
    const struct cog_mcp_parameter *parameters;        // COG_MCP_LIST's, those of each of its objects; 8 such lists deep at most
    uint32_t                        parameter_count;
} cog_mcp_parameter;

typedef struct cog_mcp_tool_desc {   // copied at the call, its name and description too, but not its parameters
    const char              *name;            // its plugin's first, such as "ui_elements"
    const char              *description;     // what an agent reads to choose it
    const cog_mcp_parameter *parameters;
    uint32_t                 parameter_count;
    bool (*call)(void *payload, void *state, cog_mcp_call call);   // true: answered; false: again next frame
    void (*cancel)(void *payload, void *state);                    // once, where the call is given up; may be NULL
    void                    *payload;
    size_t                   state_size;      // bytes kept for each call, zeroed as it begins; 0 = none, state NULL
    bool                     is_read_only;    // changes nothing, so an agent may repeat it
} cog_mcp_tool_desc;

typedef struct cog_mcp_api {
    void (*tool_register)(const cog_mcp_tool_desc *desc);   // before cog_run; the same name again replaces it

    // Arguments, by name; the default where the agent gave none.
    bool (*call_has_argument)(cog_mcp_call call, const char *name);
    double (*call_get_number)(cog_mcp_call call, const char *name, double default_value);
    const char *(*call_get_string)(cog_mcp_call call, const char *name, const char *default_value);   // valid until the call ends
    bool (*call_get_bool)(cog_mcp_call call, const char *name, bool default_value);
    uint32_t (*call_get_choice)(cog_mcp_call call, const char *name, uint32_t default_index);   // its place in choices
    uint32_t (*call_get_count)(cog_mcp_call call, const char *name);                            // a list's items
    cog_mcp_call (*call_get_item)(cog_mcp_call call, const char *name, uint32_t index);

    // The answer, an object already open. name is NULL inside a list.
    void (*call_write_number)(cog_mcp_call call, const char *name, double value);
    void (*call_write_string)(cog_mcp_call call, const char *name, const char *value);
    void (*call_write_bool)(cog_mcp_call call, const char *name, bool value);
    void (*call_begin_object)(cog_mcp_call call, const char *name);
    void (*call_end_object)(cog_mcp_call call);
    void (*call_begin_list)(cog_mcp_call call, const char *name);
    void (*call_end_list)(cog_mcp_call call);
    void (*call_write_json)(cog_mcp_call call, const char *name, const char *json);   // name NULL in an object: an object whose fields join its own
    void (*call_write_picture)(cog_mcp_call call, cog_bytes png);                     // copied; beside the object
    bool (*call_fail)(cog_mcp_call call, const char *text);                           // the tool's error; returns true, to return at once

    uint64_t (*call_get_update)(cog_mcp_call call);   // how many updates have run
    void (*call_keep_update)(cog_mcp_call call);      // the answer's "update" is the number now, not at its end
} cog_mcp_api;

#define COG_MCP_API         "cog.mcp"
#define COG_MCP_API_VERSION COG_VERSION_NUM(1, 0, 0)

// port: 0 = 7654. name: which game answers. instructions: what the game is, for an agent; may be NULL. Both are copied.
COG_API void cog_mcp_builtin_register(uint16_t port, const char *name, const char *instructions);
```

**`cog.platform`** gains these, its `test_*` calls that inject input work under `cog_run` on the main thread, and `platform.h` declares `cog_platform_mcp_register(void)`:

```c
    COG_THREADSAFE void (*loop_pause)(void);
    COG_THREADSAFE void (*loop_step)(uint32_t updates);      // one a frame drawn, then paused; pauses a loop that runs
    COG_THREADSAFE void (*loop_resume)(void);
    COG_THREADSAFE bool (*is_loop_paused)(void);             // true while a step runs too
    COG_THREADSAFE uint32_t (*loop_get_steps_left)(void);    // updates of a step still to run
    COG_THREADSAFE bool (*has_update_callback)(void);        // with none no update runs, so none is waited for
    uint32_t (*test_gamepad_connect_free_slot)(cog_gamepad_family family);   // injected into the first slot without a pad: it, or COG_GAMEPAD_COUNT
```

**`cog.gfx`** gains these, and `gfx.h` declares `cog_gfx_mcp_register(void)`:

```c
    cog_gfx_readback (*read_frame)(void);   // the window's next finished frame, from anywhere on the main thread
    cog_gfx_texture (*acquire_unseen)(void);   // cog_run's: a minimised window's target, offscreen, 0 unless a frame was asked for
    COG_THREADSAFE cog_size (*readback_get_size)(cog_gfx_readback readback);   // {0, 0} until drawn
```

**`cog.audio`** 2.1.0 gains these at its end, and `audio.h` declares `cog_audio_mcp_register(void)`:

```c
typedef struct cog_voice_info {
    cog_sound sound;
    cog_bus   bus;
    float     place;    // seconds into the sound
    float     volume;   // the voice's own
    bool      is_playing, is_looping, is_paused;
} cog_voice_info;

    COG_THREADSAFE uint32_t (*get_voices)(cog_voice *out_voices, uint32_t capacity);   // fills up to capacity; returns how many there are
    COG_THREADSAFE bool (*voice_get_info)(cog_voice voice, cog_voice_info *out_info);  // false for a voice that is gone
    COG_THREADSAFE bool (*has_output)(void);                                           // whether there is a device to play on
```

**`cog.ui`** gains these, and `ui.h` declares `cog_ui_mcp_register(void)`:

```c
typedef struct cog_ui_name { const char *name; } cog_ui_name;   // the game's own text, which outlives the element

    cog_component (*name_component)(void);
    const cog_ui *(*get_uis)(uint32_t *count);   // in the order made; valid until the next create or destroy
    cog_scene (*get_scene)(cog_ui ui);
```

**`platform_input`'s steps,** each an object whose `kind` is one of: `key_down`, `key_up`, `key_tap`, `mouse_down`, `mouse_up`, `mouse_move`, `click`, `wheel`, `text`, `composition`, `touch_down`, `touch_move`, `touch_up`, `gamepad_button_down`, `gamepad_button_up`, `gamepad_axis`, `gamepad_disconnect` and `wait`. A key is named as its constant without `COG_KEY_`, in `key`; a mouse button in `button`, the left one where left out; a position is `x` and `y`, and a wait's updates `updates`. A wheel's turn is `notches_up` and, 0 where left out, `notches_right`; a text and a composition are `text`, a composition's selection `selection_start` and `selection_end`, in bytes, its end where left out; a finger is `finger`, 0 to 9, 0 where left out; a gamepad's button is `gamepad_button`, named as its constant without `COG_GAMEPAD_` in small letters, and its axis `axis`, named likewise, with `value`. A step without a field its kind needs, or with one it does not take, is wrong.

Formats add a family of plain exports, in `cog/decoder.h`, which `cog.h` includes after `cog/plugins/audio.h` and api.md has a section for in the same place. They are no api, so nothing is got from the registry and nothing is versioned. The declarations below are the proposed surface, whole, so that each ticket builds to settled names; a ticket that must differ changes this section with its header and api.md, and each ticket adds to the header only what it builds. [One ticket](https://github.com/dvoyni/cog/issues/2038) builds the images' part, and [another](https://github.com/dvoyni/cog/issues/2043) the sounds'.

**`cog/decoder.h`,** which includes `plugin.h` and, for `cog_gfx_format`, `plugins/gfx.h`:

```c
typedef enum cog_decoder_answer {
    COG_DECODER_NOT_MINE,   // the bytes are another format's: the next decoder is asked
    COG_DECODER_BROKEN,     // its format, but it cannot be read: why holds the reason
    COG_DECODER_WORKING,    // not yet: the same call is made again later, with the same arguments
    COG_DECODER_DONE
} cog_decoder_answer;

#define COG_DECODER_WHY_SIZE 256

// What a read of an image gives. All zero before the first call.
typedef struct cog_decoded_image {
    cog_size       size;            // the top mip's
    cog_gfx_format format;          // RGBA8, straight alpha, rows from the top; or a compressed one, never an sRGB form
    uint32_t       mip_count;       // 1 for RGBA8; what the file holds for a compressed one
    uint8_t       *data;            // the mips one after another, the largest first, tightly packed, from core_api->alloc;
                                    // NULL while the browser keeps the image
    size_t         data_size;
    uint32_t       browser_image;   // on the web, cog.js's number of the image the browser keeps; else 0. cog's alone sets it
    void          *state;           // the decoder's own, from its first call to its release
    const void    *decoder;         // cog's: which decoder reads it
    char           why[COG_DECODER_WHY_SIZE];   // a phrase, for any answer but WORKING and DONE
} cog_decoded_image;

// A decoder of images, a game's own. Its functions are called from any thread, for several files at once.
typedef struct cog_image_decoder {
    const char *name;               // the format's, "AVIF"
    void       *payload;
    COG_THREADSAFE cog_decoder_answer (*read)(void *payload, cog_bytes file, cog_decoded_image *image);
    COG_THREADSAFE void (*release)(void *payload, cog_decoded_image *image);   // lets state go, once; NULL where it keeps none
} cog_image_decoder;

// What a read of a whole sound gives. All zero before the first call.
typedef struct cog_decoded_sound {
    uint32_t    channels;           // 1 or 2
    uint32_t    sample_rate;        // the file's; 48000 for Opus
    uint64_t    frame_count;        // exact, at sample_rate
    float      *samples;            // interleaved, from core_api->alloc; NULL while the browser keeps the sound
    uint32_t    browser_sound;      // on the web, cog.js's number of its AudioBuffer; else 0
    void       *state;              // cog's, while it reads
    char        why[COG_DECODER_WHY_SIZE];
} cog_decoded_sound;

// A sound open to be read on. All zero before the first call, but for a frame_count already known, which is taken as it
// is, so that a second stream of a file does not look for its length again.
typedef struct cog_sound_stream {
    uint32_t    channels, sample_rate;
    uint64_t    frame_count;
    void       *state;              // the decoder's own, from its open to its close
    const void *decoder;            // cog's
    char        why[COG_DECODER_WHY_SIZE];
} cog_sound_stream;

// A decoder of sounds, a game's own. A whole sound is read through the same four functions.
typedef struct cog_sound_decoder {
    const char *name;
    void       *payload;
    COG_THREADSAFE cog_decoder_answer (*open)(void *payload, cog_bytes file, cog_sound_stream *stream);
    COG_THREADSAFE cog_decoder_answer (*read)(void *payload, cog_sound_stream *stream, float *out, uint32_t frames, uint32_t *out_frames);
    COG_THREADSAFE bool (*rewind)(void *payload, cog_sound_stream *stream);   // false, with why, where it cannot
    COG_THREADSAFE void (*close)(void *payload, cog_sound_stream *stream);    // lets state go, once; NULL where it keeps none
} cog_sound_decoder;

// Registering: on main()'s thread, before cog_run or cog_test_run. A game's struct is copied.
COG_API void cog_decoder_register_builtins(void);
COG_API void cog_decoder_register_png(void);   // and _jpeg, _webp, _ktx2, _opus, _vorbis, _mp3, _wav
COG_API void cog_decoder_register_image(const cog_image_decoder *decoder);
COG_API void cog_decoder_register_sound(const cog_sound_decoder *decoder);

// file stays valid until the answer is not WORKING. NOT_MINE: no registered decoder takes it.
COG_API COG_THREADSAFE cog_decoder_answer cog_decoder_read_image(cog_bytes file, cog_decoded_image *image);
COG_API COG_THREADSAFE bool cog_decoder_take_pixels(cog_decoded_image *image);   // from the browser into data; false, with why
COG_API COG_THREADSAFE void cog_decoder_release_image(cog_decoded_image *image);

COG_API COG_THREADSAFE cog_decoder_answer cog_decoder_read_sound(cog_bytes file, cog_decoded_sound *sound);
COG_API COG_THREADSAFE bool cog_decoder_take_samples(cog_decoded_sound *sound);  // from the browser into samples
COG_API COG_THREADSAFE void cog_decoder_release_sound(cog_decoded_sound *sound);

// file stays valid until the stream is closed.
COG_API COG_THREADSAFE cog_decoder_answer cog_decoder_open_sound(cog_bytes file, cog_sound_stream *stream);
COG_API COG_THREADSAFE cog_decoder_answer cog_decoder_read_stream(cog_sound_stream *stream, float *out, uint32_t frames, uint32_t *out_frames);
COG_API COG_THREADSAFE bool cog_decoder_rewind_stream(cog_sound_stream *stream);
COG_API COG_THREADSAFE void cog_decoder_close_stream(cog_sound_stream *stream);
```

What the declarations do not say, settled here since the map's answers left it open:

- **Who frees what:**
  - An answer of NOT_MINE or BROKEN from a read or an open leaves nothing to release but `why`: cog has called the decoder's `release` or `close` itself, but after NOT_MINE, for which a decoder leaves the struct as it was.
  - A decoder that answers BROKEN with an empty `why` is given one, `the AVIF does not decode`. One that answers NOT_MINE after WORKING is taken as BROKEN.
  - After WORKING or DONE the caller releases or closes, once, and may do so while it is WORKING, to give the read up. `data` and `samples` go with the release; a caller that keeps them sets the field NULL first and frees them with `core_api->free`.
  - Releasing a struct that is all zero does nothing, and a release leaves it so.
- **An empty file** is NOT_MINE, `the file is empty`, and no decoder is asked, so one need not check for it.
- **Taking the pixels** of an image that is still WORKING, or that holds none, is false, with why. Once they are taken the browser's image is let go.
- **One struct is one thread's at a time;** different ones are read at once. The list of decoders is the system's `malloc`'s, as the registry's entries are, so registering works before core is registered, and its errors go through core's builtin by name, as the registry's do. Reading needs core.
- **An image's mips** are of the sizes WebGPU gives them, each side halved and rounded down, at least 1, and of whole blocks, so their places in `data` follow from `size`, `format` and `mip_count`. The blocks are copied out of the file, which may go once the read is done.
- **A stream's read** gives DONE with 1 to `frames` frames, or with 0 at the end; WORKING with 0; and BROKEN, midway, with those it had before the fault, after which the stream is only closed. `out` holds `frames` × `channels` floats.
- **A stream's length** is a promise: cog reads no frame past `frame_count`, and one that ends short of it is filled with silence, as audio does today. A whole read that ends short has the `frame_count` that came.
- **A rewind** may itself take time, in the browser: it returns at once, and the reads after it are WORKING until its first frames come.
- **More than 2 channels** is checked in one place, by `cog_decoder_read_sound` and `cog_decoder_open_sound`, for cog's decoders and a game's alike: BROKEN, `it has 6 channels: a sound has 1 or 2`. A decoder reports the file's channels as they are and mixes nothing.
- **The browser's own part** is not in the two public structs: a decoder of the web's is registered through `src/decoder/decoder.h` with what it needs beside them, taking pixels or samples back and decoding a sound whole. So a whole read on the web is the header by cog, the channels' check, then `decodeAudioData`; the `sample_rate` and `frame_count` are the file's until `cog_decoder_take_samples`, which sets them to 48000 and to the frames the browser gave.
- **On the web a stream opens at once,** DONE or BROKEN, since cog reads the header, and only its reads are WORKING. A read asks the browser for at least the frames it was asked for. One stream is one `AudioDecoder`, closed with it.
- **What each of cog's takes,** by the file's first bytes:

  | Decoder | First bytes |
  |---|---|
  | PNG | `89 50 4E 47 0D 0A 1A 0A` |
  | JPEG | `FF D8 FF` |
  | WebP | `RIFF`, 4 bytes of size, `WEBP` |
  | KTX2 | `AB 4B 54 58 20 32 30 BB 0D 0A 1A 0A` |
  | Ogg Opus, Ogg Vorbis | `OggS`, and at 28 `OpusHead`, or `01` and `vorbis` |
  | MP3 | `ID3`, or 11 bits set and then a layer that is not 0 |
  | WAV | `RIFF`, 4 bytes of size, `WAVE`; and what miniaudio's decoder takes under that name today: `RIFX`, `RF64`, Wave64 and AIFF |

  `decoder.c` knows these to name the call to add, and names no decoder: each ticket adds a format with its decoder. An MP3 with other bytes before its first frame, which miniaudio's decoder skips today, is taken no more.
- **KTX2:** `vkFormat` 131 to 134 are BC1, 139 BC4, 141 BC5, 145 and 146 BC7, 157 and 158 ASTC 4×4, 165 and 166 6×6, 171 and 172 8×8, each pair's sRGB one read as the linear. 131 and 132, BC1 without alpha, go up as BC1 with 1 bit of it, WebGPU's only form. `supercompressionScheme` is 0, `layerCount` 0 or 1, `faceCount` 1 and `pixelDepth` 0. A `levelCount` of 0, which asks a loader to make the mips, reads as 1. More mips than a full chain is refused. Refusals are BROKEN, each with its reason.

**`cog.gfx`** changes its enum of formats, and so a type its functions take: a new major, by [Versions](architecture.md#versions).

```c
    COG_GFX_FORMAT_BC1, COG_GFX_FORMAT_BC1_SRGB, COG_GFX_FORMAT_BC4, COG_GFX_FORMAT_BC5,       // desktop
    COG_GFX_FORMAT_BC7, COG_GFX_FORMAT_BC7_SRGB,
    COG_GFX_FORMAT_ASTC_4X4, COG_GFX_FORMAT_ASTC_4X4_SRGB, COG_GFX_FORMAT_ASTC_6X6,            // mobile
    COG_GFX_FORMAT_ASTC_6X6_SRGB, COG_GFX_FORMAT_ASTC_8X8, COG_GFX_FORMAT_ASTC_8X8_SRGB,
```

`BC3` and the two of `ETC2` are gone. `texture_create_image`, `atlas_insert_image`, `atlas_insert_image_transformed` and `image_get_design_size` keep their signatures. The calls of a prebaked atlas are appended, by [their own ticket](https://github.com/dvoyni/cog/issues/2035). gfx registers `*.webp` and `*.ktx2` beside `*.png` and `*.jpg`.

**`cog.audio`** keeps every call. `COG_SOUND_STREAM_SIZE` gives way to `COG_SOUND_STREAM_SECONDS`, `10.0f`, and audio registers `*.opus`. Its loader opens the file as a stream for its length, closes it, and passes `stream` to `audio_api->sound_create`. It cannot wait, so a sound whose decoder is still working there is streamed, and one that does not open is created decoded, which fails with the reason.

Localization adds one api, in `cog/plugins/localization.h`, which `cog.h` includes after `cog/plugins/network.h` and api.md has a section for in the same place, and moves the loaders into core's. The declarations below are the proposed surface, whole, so that each ticket builds to settled names; a ticket that must differ changes this section with its header and api.md. Each ticket adds to the struct only what it builds, in this order, the version staying 1.0.0, since no release has it yet. A comment is there where the name does not say it all.

**`cog.localization`,** `localization.h`, which includes `../core.h`, with `cog_localization_builtin_register(void)`:

```c
// One string key's text in one language.
typedef struct cog_translation { const char *key, *text; } cog_translation;

typedef struct cog_localization_api {
    // Loads a file's translations in the background, as core_api->resources_load does: counted, let go by core_api->resources_unload.
    COG_THREADSAFE void (*load_translations)(const char *file);

    // Puts keys and texts of one language into the table in res, copied: a loader's own res, or core_api->new_resource_id's.
    // The first makes the table, one of no entries too; each later one extends it, for the same language or another.
    // Into a file's table, only its loader inserts.
    COG_THREADSAFE void (*table_insert)(cog_resource res, const char *language, const cog_translation *entries, uint32_t count);
    COG_THREADSAFE void (*table_destroy)(cog_resource res);   // one the game made itself; a file's goes with core_api->resources_unload

    COG_THREADSAFE void (*set_language)(const char *language);   // a tag such as "pt-BR", its case ignored; "": none
    COG_THREADSAFE const char *(*get_language)(void);            // as it was set, "" until then; valid until the next set_language
    // The one of languages closest to wanted, or NULL: the same language in any script or region, never another.
    COG_THREADSAFE const char *(*find_closest)(const char *wanted, const char *const *languages, uint32_t count);

    // The key's text in the chosen language, valid until its file is unloaded or its table destroyed; the key itself where there is none.
    COG_THREADSAFE const char *(*get)(const char *key);
    // text with values put in at {0}, {0, number} and {0, plural, one {...} other {...}}. Valid until the update or the
    // job item returns, so never called in the render callback, where nothing releases it.
    COG_THREADSAFE const char *(*format)(const char *text, const char *const *values, uint32_t count);
} cog_localization_api;

#define COG_LOCALIZATION_API         "cog.localization"
#define COG_LOCALIZATION_API_VERSION COG_VERSION_NUM(1, 0, 0)
```

**`cog.core` 1.1.0** gains the loaders at its end, and `core.h` takes `cog_bytes`, `cog_resource` and `cog_resource_loader_fn` back from `plugin.h`, which loses `cog_plugin_register_loader` and names no type of core's:

```c
    // The rules are cog_plugin_register_loader's as they were: the most specific pattern wins, the same one replaces, NULL fn removes.
    COG_THREADSAFE void (*loader_register)(const char *pattern, bool read_file, cog_resource_loader_fn fn, void *payload);
```

**`cog.gfx`** gains no call: U+00A0 from a font that lacks it is drawn as that font's own space.

Profiling is these, in `core.h`; every other header stays as it is. First its types, before the struct:

```c
// A metric: a named number a running game tells about its own work, one value for each frame. Dense, in the order named; 0 = none.
typedef uint32_t cog_metric;

typedef enum cog_metric_unit {
    COG_METRIC_COUNT,     // how many
    COG_METRIC_BYTES,
    COG_METRIC_SECONDS,
} cog_metric_unit;

typedef struct cog_metric_value {   // one metric in the last finished frame
    const char     *name;    // valid until the process ends
    cog_metric_unit unit;
    bool            stands;  // kept from frame to frame, as metric_get was given it
    double          value;   // in its unit
} cog_metric_value;
```

**`cog.core` 1.2.0** gains five functions at its end, after `loader_register`, and **1.3.0** the sixth, with the text:

```c
    // Metrics (cog_core_metrics_register). While profiling is off each does nothing, whatever it is given: no error, no
    // log, no clock read, and 0, or "" for the text.

    // The metric of that name, made the first time; asked for once and kept. "cog." is reserved for cog's names; the
    // part before the last '.' is the group it is shown in. stands: its value is kept as a frame ends, such as units
    // alive, where another's starts each frame at 0. The name is copied and never removed. The same name with another
    // unit or stands, a NULL or empty name and a unit that is none give 0 and set the last error.
    // Ask through the core got after cog_core_metrics_register: one got before gives 0 always.
    COG_THREADSAFE cog_metric (*metric_get)(const char *name, cog_metric_unit unit, bool stands);
    // Adds value, which may be negative, to the frame's, or to what stands. Metric 0 does nothing; a value that is not
    // finite does nothing and sets the last error. An atomic add: a loop over many rows adds its total once, at its end.
    COG_THREADSAFE void (*metric_add)(cog_metric metric, double value);
    // In the last finished frame: 0 for metric 0, for one named since, and before the first frame ends.
    COG_THREADSAFE double (*metric_read)(cog_metric metric);
    // Every metric in the last finished frame, all of one frame, in the order named: fills up to capacity, and returns
    // how many there are; 0 before the first frame ends, and while profiling is off. A metric keeps its place, new ones
    // at the end. out_values may be NULL where capacity is 0, and otherwise gives 0 and sets the last error.
    // out_frame, when given, gets the frame's number, 1 for the first, 0 for none yet.
    COG_THREADSAFE uint32_t (*metrics_read)(cog_metric_value *out_values, uint32_t capacity, uint64_t *out_frame);
    // Ends the frame: what was added is what a read gives from now on. cog_run calls this, and cog_test_run each step, on
    // the main thread, once the render is over or skipped and before the plugins' between_updates; a game does not.
    // A platform of a game's own calls it, having added the frame's time to "cog.frame", in seconds, not standing.
    void (*metrics_end_frame)(void);

    // 1.3.0. The mean and the highest value of each metric over the last whole second of frames, as a few short lines,
    // times in milliseconds, bytes in KB or MB; changes once a second. "" until the first second is over, and while
    // profiling is off. What does not fit in size bytes, the ending zero among them, is left out, a metric at a time. A
    // NULL text or a size of 0 does nothing.
    COG_THREADSAFE void (*metrics_format)(char *text, size_t size);
```

And its two plain exports, at the header's end, after `cog_core_builtin_register`:

```c
// Turns profiling on, for good: from here on cog counts its metrics, and core_api's metric calls work. Off until called,
// when nothing is counted. Called in main() right after the builtins, before MCP's registering and Steam's and before
// the game gets core_api, since it registers a core over the one there is, and whoever got core before it keeps one that
// counts nothing. Once the loop has started, or with no core at this header's version registered, it does nothing and
// sets the last error; a second call does nothing. Where the game has already replaced core's allocation,
// cog.core.allocated_bytes and cog.core.allocations are not counted.
COG_API void cog_core_metrics_register(void);

// Registers core's tool for an agent, core_metrics: what the next frames cost. It does not turn profiling on. Called
// before cog_run, after cog_mcp_builtin_register. cog_plugin_register_builtin_mcp_tools calls it too.
COG_API void cog_core_mcp_register(void);
```

### Build order

The order is [Testing and migration](https://github.com/dvoyni/cog/issues/1691)'s three stages. The tickets' blocking edges follow it.

1. **ecs with its tests.** These need no window and no GPU, so they run headless on every runner, the web and the phones included. The module and its whole public section come first, as stubs; then storage, command buffers, queries, stamps, removal queries and the tree.
2. **Scene over the world, expand then contract.** `cog_node` names a v0.1.0 handle, which every example and test uses, so the swap cannot land in one green step:
   1. A prefactor renames v0.1.0's node handle and its calls, mechanically, in every example and test, so that the tree's component and node functions can take their names. It lands in stage 1, before the tree.
   2. Scene moves onto a world, keeping the node API working over it until the end of stage 3.
   3. Scene's components, its update, the GPU mirror, and sprites, text, cameras, lights, picking, animation and sound as entities land beside the old API, each tested from entities.
   4. `cog_gfx_text` lands in gfx at any point in stages 1 and 2.
3. **The examples, the proof and the release game:**
   1. `sprites` comes first, grown into many moving sprites, the frame shaped for a binding.
   2. The proof follows it.
   3. Then `text`, `meshes`, `debug`, `sound`, `input`, `lifecycle` and `slice`.
   4. `wickwalk` comes last, with its tests.
   5. Then the node API, `cog_scene_prepare` and the instance-size macros are removed, with every v0.1.0 node test.
   6. The release follows.

The shim over the world is never released, so v0.2.0 has no compatibility layer.

UI's order, a fourth stage, built on `main` once the first three were merged:

1. **What the modules below give,** each tested on its own, in any order: scene's clips, draw order and atlas-free materials, with the `sprites` example's dissolve moved to group 3; gfx's text info, carets, mask and composition, with words broken inside; platform's ordered events, cursors, the wheel's flag and text input's kinds.
2. **ui's skeleton:** the module, its object, the element, roots under cameras, and layout with Go's tests at its private seam.
3. **Drawing:** derived sprites and texts, clips, states and looks, materials and tint, colour panels and fit.
4. **Interaction:** pointer and touch, then scroll areas, then focus and bindings.
5. **Text fields,** then the composition and the on-screen keyboard, platform by platform; iOS's hidden `UITextField` is the largest piece.
6. **Shown:** the `ui` example, `bench-ui`, and `wickwalk`'s menus with their tests.
7. **The docs' last pass** and `checklist.md`.

Tween's order, beside UI's, on `main`, needing nothing of UI's:

1. **The module and its timelines:** `src/tween/`, its section of `cog.h` and api.md, a timeline's time, step, pause, speed and now, and one float tween read back, Linear.
2. **The values and overrides:** the other types, colours in linear space and quaternions by slerp; easings, built in and registered; blending; cancel, end and state; the allocation counter.
3. **Markers, idle, last end and skip,** then **sequences** over tweens, waits and markers.
4. **Shown:** the `tween` example, on scene's sprites.

Plugins' order, on `main`, after tween's and UI's, which are merged, as [migration](https://github.com/dvoyni/cog/issues/1817) decided:

1. **The registry and the frame,** with no module moved: `cog/plugin.h` and the registry's calls and tests, the headers under `include/cog/` with `cog.h` including them, api.md's sections one per header and the diff per header, `cog_plugin_register_loader` in `cog_on_resource_request`'s place, and the harness composing.
2. **tween,** which needs core alone and has the fewest callers, proving the pattern.
3. **core, platform, gfx, audio, ecs, scene and ui,** in that order, each moving whole with the reaches [what modules reach of each other](https://github.com/dvoyni/cog/issues/1814) made public in it, its inline readers, its loaders and a wrapping test per boundary it is called across.
4. **Last:** `cog_run` and `cog_test_run` reaching the modules only through the registry and running headless without gfx, `cog/test.h`'s calls in their modules, `cog_plugin_register_builtins` in an object file of its own, and `zig build check-plugins`.
5. **The benchmarks re-run** and their figures recorded, and the docs' last pass.

Implementations' order, on `main`, after plugins', each move green on every target and carrying its `build.zig`, includes, tests and its lines of `AGENTS.md` and architecture.md:

1. **The headers** to `include/cog/plugins/` and the constructors renamed `cog_<module>_builtin_plugin`.
2. **core,** with the registry and `promises.h` staying, and `cog.js` reading every `web` folder.
3. **platform,** every OS folder under `builtin/`.
4. **`cog_run` and `cog_test_run`** through platform's api, beside the moves after platform's.
5. **gfx, audio, ecs, scene, ui and tween,** in that order, ui and tween with their new `api.h`.

Headless's order, on `main`, after implementations', whose layout it needs. The docs come first; then the lines below run side by side until the checks and the tests, which need all three implementations:

1. **Tests' determinism:** background jobs inside the step, then the web's waits.
2. **platform:** `base/`'s disks and machine info, then its loop, events, input, files and window records, which wait for the web's waits too; then headless under `cog_test_run`, then under `cog_run`.
3. **gfx:** `base/` and its hooks; then the draws' checks split from their encoding and, beside it, headless's resources and shaders; then its frames, draws, readback and loss.
4. **audio:** `base/`, its hooks and miniaudio's split; then headless.
5. **`check-plugins`** over a headless program.
6. **The tests onto headless:** the harness's helper with scene's and core's, then ui's and wickwalk's.
7. **CI's compositors** running platform's and gfx's tests alone, at any time after the docs.

Storefront's order, on `main`, after headless's. The docs come first; then two lines side by side, cog's and `cogtool`'s:

1. **The registry's names:** `cog_api_register` with its payload, `cog_api_get`, and each plugin a register function, through all of cog in one step.
2. **The lifetime,** gfx's wait for the GPU the first; then audio's start, stop, suspend and resume.
3. **Out of platform's api,** beside the lifetime: `cog.locale` and `cog.browser`; `cog.text_input`, then ui asking for the keyboard again; `cog.fs`, then registered folders and their `res`, then `library_load`. The first to land takes platform to 2.0.0, and the rest change it within that.
4. **`cog.storefront` and standalone,** beside those.
5. **Steam's plugin,** once the lifetime, `cog.locale`, `cog.browser`, `library_load` and standalone are there: opening, restarting and running without Steam; then achievements and stats, links and store pages, and the keyboard, in any order.
6. **`cogtool`,** needing the docs alone: `--plugin-files` for Windows, Linux and the web, then for macOS, Android and iOS; then, with Steam's plugin there, the game that uses it known, its library required and its entitlements written.
7. **Shown:** the `storefront` example with its README's steps, and the checklist's Steam section; then the short pass by hand, with the owner.

Rich text's order, on `main`, needing nothing of storefront's or network's, each step on the one before but where it says:

1. **The docs.**
2. **Markers read** where a text's style asks: `\\`, `\_`, and what cannot be shown as written, with no name to register yet.
3. **`icon_register`,** and an icon laid out, measured and broken as a letter.
4. **Icons drawn** with their text, from two atlases in one draw, in the `text` example too.
5. **A text following its icons,** loading, failed, destroyed or registered again, which needs step 3 alone, so it may run beside step 4.
6. **`font_register`** and font runs, after step 5, following as icons do.

Network's order, on `main`, after storefront's, on whose lifetimes and register functions it stands. The docs come first; then:

1. **Requests in the api and on headless,** the builtin's sending stubbed on every system.
2. **Requests on Linux,** with the tests' server and the tests every system runs.
3. **`linger`,** with the window hidden at a quit.
4. **Requests on Windows, on Apple's systems and on Android,** once Linux's are there, and **on the web,** once `linger` is there too, in any order.
5. **WebSockets in the api and on headless,** any time after requests are; then **on Linux,** with cog's framing in `base/`; then their limits and what a quit does to them.
6. **WebSockets on Windows, on Apple's systems, on Android and on the web,** each once the limits and that system's requests are there, in any order.
7. **Shown:** the `network` example and the checklist's item, and what network adds to a game's size measured on each system.

MCP's order, on `main`, after network's. The docs come first; then, each step once those it names are there:

1. **With the docs alone,** in any order: the lifetime's `between_updates`; the loop paused, stepped and resumed; the plugin and its server; and `gfx_api->read_frame`.
2. **An agent connects,** in both eras, once the server is there; then **tools** registered and called, which need `between_updates` too; then a tool that waits, and a call given up.
3. **Audio's sound held** while the loop is paused, once it can be.
4. **The tools,** once a tool can wait: time's, which bring `cog_plugin_register_builtin_mcp_tools` and need the paused loop; then keys and the mouse; then text, the wheel, touch and gamepads. Beside them `gfx_capture`, once `read_frame` is there, `ui_elements` and `audio_voices`.
5. **A covered or a minimised window's frame,** once `read_frame` is there.
6. **Shown:** `wickwalk` with `-Dmcp`, its first level played through MCP, once keys and the mouse, `gfx_capture` and `ui_elements` are there; then, last of all, the guide, real agents playing, and what MCP adds to a game's size measured.

The order of a game in Zig, on `main`, needing nothing but what v0.2.0 has by then. The docs come first; then:

1. **The headers translate,** and `check-headers` keeps them so; beside it, **cog builds from its package's files alone,** with `check-zig`.
2. **The binding** with its tests, once the headers translate.
3. **`addGame` on Linux and Windows,** with Pop, once both lines are there.
4. **`addGame` for the web.**
5. **`addBundle`** for Linux, Windows and the web.
6. **Android,** and beside it **macOS, then iOS,** each its program, its bundle and Pop running there.
7. **The guide,** written from what works by then, the checklist's item, and Pop's size on each system.

Formats' order, on `main`, after a game in Zig's. The docs come first; then, each step once those it names are there:

1. **With the docs alone,** in any order: `cogtool`'s resource sets; the prebaked atlas; the images' decoders, PNG and JPEG, read by a game itself; and gfx's compressed formats, BC4, ASTC 6×6 and 8×8 and the sRGB forms in, BC3 and ETC2 out.
2. **gfx through the decoders,** once the images' are there, every example, the harness, the benchmarks and Pop registering them.
3. **WebP,** once gfx reads through the decoders; and **KTX2,** once the compressed formats and the prebaked atlas are there too.
4. **The sounds' decoders,** Vorbis, MP3 and WAV, once the images' are there, cog's own still behind them on the web; then **audio through them,** with its loader going by length.
5. **The web's sounds,** each after the one before: decoded ones by the browser alone; Vorbis streamed by WebCodecs; MP3 and WAV streamed, when cog's sound decoders leave every web build.
6. **Opus,** once Vorbis streams on the web.
7. **Shown,** last of all: `wickwalk`'s web build with its music as Opus through a resource set, the sizes measured on what was built, and the checklist's iPhone items.

Localization's order, on `main`, after formats'. The docs come first; then, each step once those it names are there:

1. **With the docs alone,** in any order: loaders through core's api; U+00A0 from a font that lacks it; and the module, its string tables, the chosen language and a translation by its key.
2. **Files,** `load_translations` and the loader of `*.strings.json`, once the loaders and the module are there.
3. **`format`,** once the module is there; then **numbers,** with the script that makes CLDR's tables; then **plural forms,** by the same script.
4. **`find_closest`,** once the module is there, beside those.
5. **Shown,** last of all: the `localization` example, the checklist's items, and what the whole module adds to `game.wasm` measured.

Profiling's order, on `main`, after localization's. The docs come first; then, each step once those it names are there:

1. **With the docs alone,** side by side: **metrics in core,** the one call, `core_api` 1.2.0 with its five functions, the shared way to count in `src/core/api.h`, `cog.frame` with the loop ending each frame, `tests/metrics.h`, and `check-plugins`' part; and **named threads with `-Dkeep-function-names`.**
2. **Once metrics are there,** in any order: the frame's parts, in the loop; gfx's counts and the GPU's bytes; ecs's, scene's and ui's; bytes held and allocations; the process's bytes; `cog.gpu`; and `metrics_format`, `core_api` 1.3.0, with `src/core/metrics_stretch.c` and the `debug` example. The frame's parts and the process's bytes both add to the loop's end of a frame, each its own lines.
3. **`core_metrics`,** with `wickwalk`'s `-Dprofiling`, once the text is there, whose stretch it shares.
4. **Shown,** last of all: the cost measured by `bench/sprites` as it is, before, off and on, and what profiling adds to a build's size; the guide, `docs/profiling.md`; and the checklist's item on the Android phone.

### The proof

The proof is a benchmark in `bench/` ([Repository](architecture.md#repository)), run by `zig build bench-<name>`, outside the suite.

- **Scenario:** many moving sprites, spawned and despawned in waves.
- **What it measures:** a frame's calls into cog and its time, on the world and on v0.1.0's node API at its tag.
- **Where it runs:** from C, and from one binding, Go through cgo or C# through P/Invoke, chosen by its ticket.
- **Target:** about ten calls a frame whatever the count.
- **Result:** printed, then recorded in its ticket and the release notes. It gates nothing in CI.

UI's proof is `bench/ui`, run by `zig build bench-ui`, as the first is:

- **Scenario:** a still screen; Go's screen of 408 elements; a list of 1000 rows of three elements, laid out each update; a scroll of that list.
- **What it measures:** the calls into cog a frame, layout's time, and what a scroll uploads.
- **Where it runs:** from C, and from Go through cgo.
- **Target:** about five calls a frame for a still screen whatever its elements, and layout no slower than Go's 56 µs for its 408.

Plugins re-ran both on the finished tree, their Go through trampolines, against the tree before the first move, recorded in [the benchmarks re-run](https://github.com/dvoyni/cog/issues/1836):

- **Calls a frame:** unchanged, 3.1 on the world and 5 for every UI scenario, from C and Go.
- **bench-sprites:** the update within noise of before, C's from 2% slower to 5% faster and Go's from 11% faster to 10% slower, their ranges overlapping, as the v0.1.0 control, one binary both times, moves by up to 7%; the frame within 1%.
- **bench-ui:** `ui_api->update` 6–11% faster and the frame 2–7% faster; layout within 2%, and its least with each text's measures stood in 2.5–3% slower, the stand-in now a gfx wrapper called through gfx's pointer.
- **What still crosses a pointer per entity:** core's `resource_object`, about four a sprite a frame, as [Plugins](architecture.md#plugins) says; audio's `voice_set_position` per moved emitter, which neither benchmark has.

## Testing Decisions

As [Testing](architecture.md#testing), and as decided in [Testing and migration](https://github.com/dvoyni/cog/issues/1691).

- **A good test** checks what a game would see. It drives cog through `cog.h`, one frame at a time through `cog/test.h`. It checks pixels at probe points and draws through the inspection hook, and it fails on any error it did not declare. A lower seam is used only where the higher one cannot see.
- **The seams**, highest first:
  1. **`cog.h` driven by `cog/test.h`:** worlds, queries, buffers, the tree, and scene drawing a world, natively and on the web, the phones and the Simulator.
  2. **ecs's private header:** tables, chunks, column offsets, the pool, and each chunk's versions. These are what stamps, removal buffers, draining and shrinking change where the public calls cannot see.
  3. **Scene's private inspection hook:** draws, batches, instance counts and order, now naming entities. Each frame's uploads to the mirror, per column in entities and bytes, show that a still entity uploads nothing after its first frame.
  4. **The examples' smoke runs and `wickwalk`'s tests:**
     - every example runs in `run-<name>`, `test-web` and `test-apk`;
     - `tests/wickwalk/` drives the release game offscreen.
  5. **The proof's benchmark:** measured, not asserted.
- **ecs's tests**, new in `tests/ecs/`:
  - storage: tables, 16 KiB chunks, fixed offsets, the pool and shrink;
  - queries: terms and flags, one call per walk, pointer lifetime;
  - stamps: deferred to the next world call, `unchanged`, `CHANGED` per query, rows arriving and leaving;
  - `REMOVED` queries and their last values;
  - command buffers: array commands, real ids, dropped commands counted, discard, submit and drain from several threads;
  - the node functions and both destroys.
- **Scene's tests:**
  - `node_tests`, `tree_tests`, `transform_tests` and `prepare_tests` become update tests and the tree's checks: derivations, and world transforms and shown below what changed.
  - The rest keep their assertions, pixels and inspected draws, and build their scenes from entities: draw, batch, pass, pick, sprite, text, light, camera, animation, sound and the others.
  - New: the GPU mirror, a still entity uploading nothing after its first frame.
- **ui's tests,** new in `tests/ui/`:
  - Go's 306 layout tests at ui's private seam, its header `src/ui/ui.h`: the layout function over its flat array, measuring text with Go's stand-in, each character 10 wide and 20 high, with their numbers, +Y down, but where the rules changed;
  - a smaller set through `cog.h` offscreen, with a real font: boxes, wrapping, and what is drawn through scene's inspection hook;
  - Go's 404 interaction tests, and its focus, scrolling and text field tests, on entities, driven by injected events, `ui_api->test_click` among them;
  - a still screen, after its first frame, allocating nothing in ui by a counter in its private header, stamping nothing by ecs's versions, and uploading nothing by the mirror's per-column counts; a scroll uploading only the rows in sight and at the edges.
- **tween's tests,** new in `tests/tween/`, need no window, no device and no engine: each creates a timeline, schedules, steps it by its own seconds and reads values back through `cog.h`, deterministic on every runner, the web, the phones and the Simulator included. They check each type's lerp, Go's blending, every easing at its ends and a registered one, sequences' placement, markers' order, exactly-once draining and skips, pause, speed, idle and the last end, and every logged refusal. Through tween's private header, `src/tween/tween.h`, they read its allocation counter: a step, its reads and its drain allocate nothing once the stores have grown. `examples/tween` runs in `run-tween`, `test-web` and `test-apk`; no test drives it further, and tween has no benchmark.
- **What ui needs of the modules below** is tested in theirs first: scene's clips, order and atlas-free materials; gfx's text info, carets, mask logging nothing, and composition; platform's ordered events, cancels, cursors, wheel, text input's kinds, composition and keyboard area on every platform.
- **The composition** is tested at each system's seam: Chromium's real composition through DevTools' `Input.imeSetComposition` in `tests/web/runner.js`'s session; the IBus stand-in sending the preedit and recording the area; Wayland's listener calls and recorded requests; macOS's client methods; a replaceable IMM32 reader on Windows; Android's C side. The checklist takes Japanese, for clauses, and Korean, for leaving a field, by hand, with candidates beside the field and no second composition drawn.
- **Shown:** `examples/ui` runs in `run-ui`, `test-web` and `test-apk`, and a test drives it offscreen; `tests/wickwalk/` drives the menus with `ui_api->test_click` and gamepad presses.
- **Threads:** command buffers recorded and submitted from several threads at once are tested natively. In single-thread mode the same tests run inline. The web build is single-threaded, so those tests skip there and say why.
- **Plugins' seams,** highest first, as [tests](https://github.com/dvoyni/cog/issues/1815) and the handover settled:
  1. **The suite as it is,** every module's tests calling through `<module>_api`, which the harness fills: a module's move is green when its tests pass as before.
  2. **The registry's own tests** in `tests/core/`, each in a `SPAWN`ed child: register, get, override and drop, versions and `out_version`, a miss, growth, loaders by pattern, gets from jobs after `cog_test_run`.
  3. **A wrapping test per boundary,** landed with the module's move: a child wraps the api a builtin calls and sees its calls arrive, a wrapped audio seeing scene's emitters move voices, a wrapped core seeing the vendored libraries allocate.
  4. **check-headers:** the diff per header, every api's fields filled and its version the header's, and exports exactly the plain exports and the entry points.
  5. **`zig build check-plugins`,** a step of its own: a program composed without audio, linked against `libcog.a`, holds none of audio's or miniaudio's symbols.
  6. **The smoke runs and the benchmarks,** as now; the benchmarks measured, not asserted.
- **CI** runs as on v0.1.0, with `tests/ecs/` in every job that runs unit tests.
- **Implementations' seams,** highest first:
  1. **The suite as it is,** unchanged: a move is green when every test passes as before on every target, the host, the web, Android, the Simulator, and every zip and its README's lines, since it moves where OS folders build.
  2. **The checks** reading the new paths: `check-headers`, `check-zip` with `include/cog/plugins/`, `check-plugins` as it is; `bench-sprites` and `bench-ui` still building, since `bench/ui` reads moved private headers.
  3. **New tests only where behaviour is new,** for `cog_run` and `cog_test_run`: a child composing no platform, which they stop saying why, and a child wrapping platform's `test_run`, which sees `cog_test_run` arrive.
- **Headless's seams,** highest first, none of them new:
  1. **The suite as it is,** for every move into `base/`: green when each test passes as before on every target. `bench-sprites` runs before and after the draws' split, since a draw gains an indirect call.
  2. **`cog_test_run` through the public apis,** for the headless ones: scene's, ui's and wickwalk's tests of logic composed on them, and one short file each for platform, gfx and audio that runs on both implementations and checks that they agree.
  3. **`tests/<module>/headless/`,** for what headless does its own way: the virtual window, the pacing, closing by a signal, readbacks that fail, voices that end on time. None takes a time limit.
  4. **`zig build check-plugins`,** a headless program that holds no symbol of the builtins' files outside `base/`, and runs with no display.
- **Storefront's seams,** highest first, none of them new:
  1. **The suite as it is,** for every rename and move: green when each test passes as before on every target.
  2. **The registry's own tests,** each in a child: a constructor's payload, lifetimes' order, phases and copied struct, and folders registered.
  3. **A wrapping test per api that moved:** a plugin of the test's own takes the place of `cog.fs`, `cog.locale`, `cog.browser` or `cog.text_input`, sees the calls arrive and hands them on.
  4. **`cog_test_run` on headless,** for a lifetime's phases, registered folders' `res`, and ui asking for the keyboard again; a library built for the test, for `library_load`.
  5. **standalone's program,** `tests/storefront/`, and `check-plugins`, whose programs that leave storefront out hold none of it.
  6. **`tests/cogtool/`,** for `--plugin-files`: where each file goes, each refusal, and a game that uses Steam's plugin, with a stand-in file by the library's name, never Valve's.
  - Steam's plugin itself has no automatic test, and no stand-in for its library: it is tested by hand, with `examples/storefront`, by the checklist's "Steam" section.
- **Rich text's seams,** highest first, none of them new:
  1. **The suite as it is,** for texts without `markup`: they lay out, measure, answer their carets and batch as before, on a string full of backslashes and braces too.
  2. **gfx's text tests** through the api, on headless where no pixel is read: each marker, measures, breaks, carets, what shows as written and its one error a string, and a text following a name registered again, a sprite whose size arrives, one that fails and one destroyed.
  3. **Scene's tests:** pixels read back for an icon's colours, alpha and missing outline in SDF, bitmap and pixel fonts, a clip, a custom text shader with the new function and one without, and a device loss; draws counted through the inspection hook.
  4. **ui's tests:** a row laid out again around an icon whose shape arrives, with no call from the game.
  5. **The `text` example** shows icons, a run in a second font and a custom material over icons, which `checklist.md`'s text item says to look at.
- **Network's seams,** highest first, the server alone new:
  1. **`tests/network/`,** one program through `cog.network` against `tests/network/server.js` on localhost, the same tests on every system: a system's ticket is done when they pass there. What the server received tells what a quit and a suspend did.
  2. **`cog_test_run` on headless,** for headless network's own: refusals at the call, and every request and WebSocket failing at the next frame.
  3. **`check-plugins`,** for a program that leaves network out, and a headless one that holds none of its builtin outside `base/`.
  4. **The `network` example's smoke runs,** which press no button, and its item in the checklist, by hand.
  - `https://api.github.com` is the one server outside, for a WebSocket's handshake over TLS through libcurl.
- **MCP's seams,** highest first, the client alone new:
  1. **`tests/mcp/`,** one program that calls the game over localhost with a client of its own and steps it by `cog_test_run`, on headless: the protocol as agents really send it, a table of requests, and the tools along one played scenario.
  2. **Each module's own program,** for what it gains whoever calls it: the registry's for `between_updates`, platform's for the paused loop and injected input, gfx's for `read_frame`, audio's for the held sound and its voices, ui's for names and the list of uis.
  3. **wickwalk's program,** whose first level is played through MCP alone, on headless.
  4. **`check-plugins`,** whose programs register no MCP and hold none of it, nor of any module's tools.
  - Real agents are tried by hand, by whoever builds it, and none runs in the suite. No test waits for a time to pass.
- **The seams of a game in Zig,** highest first:
  1. **Pop,** built as any game is, with cog a package, and run wherever the C examples run: the desktop hosts, Chromium, the Android emulator and the iOS Simulator.
  2. **`zig build check-zig`,** new, which builds and bundles Pop from a copy holding the package's files alone, for each of the ten targets.
  3. **The binding's tests,** one Zig file over the headless implementations, with no window, and a program of its own for `exportMain`.
  4. **`check-headers`,** which translates `cog.h` and compiles every declaration of cog's and every function of the binding.
  - The changed loop is covered by gfx's text tests as they are.
- **Formats' seams,** highest first, the decoders' program alone new:
  1. **The suite as it is,** for gfx and audio reading through the decoders: images draw and sounds play as before, but for a sound of more than 2 channels, whose tests turn to its failure.
  2. **`tests/decoder/`,** `zig build test-decoder`, over `cog_decoder_*` alone, natively and in Chromium: pixels, samples and lengths against known ones, each answer, the order, a decoder not registered, broken files, and decoders of the test's own, one still working for some calls.
  3. **gfx's and audio's programs** for what they do with it: a texture's mips from its file, an sRGB block beside an uncompressed one where the GPU has the format, a voice silent while its decoder works, a loop's seam in the rendered mix, and the loader's choice either side of 10 seconds.
  4. **`check-plugins`,** a program for each decoder that holds no other, programs that register none and hold none, and no decoder library in any web program.
  5. **`wickwalk`** in `test-web`, playing its Opus music from its web build's pack.
  - The offline mix waits for the browser through JSPI and takes no time limit. How late a stream starts is measured by hand in each browser, and no test checks it.
- **Localization's seams,** highest first, none of them new:
  1. **`tests/localization/`,** one program through `cog.localization`, with no window, natively and on the web: tables in code, files through `cog_test_run` on headless, wrong files and wrong translations, a loader of the test's own, and what each player's language finds.
  2. **CLDR's own data,** in the same program: every whole number among its plural samples and every number style, for every language, each in one test under a second.
  3. **The suite as it is,** for the loaders' move, with a wrapped core seeing registrations arrive; and gfx's text tests for U+00A0.
  4. **`check-plugins`,** whose program that leaves localization out holds none of it.
  5. **The `localization` example's smoke runs,** with no error logged but the missing key's, and its items in the checklist, by hand.
- **Profiling's seams,** highest first, none of them new:
  1. **`core_api`'s list,** read as a game reads it, for every metric of every module, each in its module's own program, in a child that turns profiling on, under `cog_test_run` on headless where no device is needed, and on the builtin for what only a GPU has.
  2. **`tests/core/`,** for the list itself, by frames the test ends: names, units, what stands, adds from jobs at once, a whole frame, each call while profiling is off, and the text's mean and highest over seconds the test adds, none waited for.
  3. **`tests/mcp/`,** for `core_metrics`, by its client: a stretch, a paused game, a call given up, a metric that joins midway, and its refusal while profiling is off.
  4. **`check-plugins`,** whose programs that do not make the call hold none of what counts.
  5. **The `debug` example's smoke runs,** with profiling on, and `wickwalk`'s with `-Dprofiling`.
  - No test checks a time against a limit; that a frame's parts add up to it is the one check of times. The cost is measured by hand with `bench/sprites`, and the profilers and the phone are looked at by hand.
- **Before the release:** the full suite runs natively on the owner's machines, and `docs/checklist.md` runs per platform, as on v0.1.0.
- **Prior art:**
  - the Go engine's ecs tests at `6986f91c`;
  - v0.1.0's scene tests, whose assertions carry over;
  - Unity's Entities, for chunk versions.

## Out of Scope

- **Systems and a scheduler:** the game walks its queries from its update.
- **Saves, prefabs, replication and tools on the world:** prefabs are v0.3.0's, and the rest later.
- **A compatibility layer for the node API:** the shim of stage 2 is removed before the release.
- **Sparse-set storage and per-row change ticks**, decided against in [Storage](https://github.com/dvoyni/cog/issues/1682) and [Observing changes](https://github.com/dvoyni/cog/issues/1684).
- **Thread safety for world calls** beyond submitting buffers and draining, and any guard against misuse.
- **Changing v0.1.0,** which shipped the node API as it is.
- Everything the [Roadmap](architecture.md#roadmap) places in v0.3.0 or later:
  - the model helper, glTF, skeletal animation, the deferred pipeline and particles;
  - shadows and the rest.

- **For UI,** as the map [cog v0.2.0: UI in C on scene's tree](https://github.com/dvoyni/cog/issues/1723) rules out:
  - the clipboard, undo, and a placeholder of ui's own;
  - ready-made widgets, a default theme, tweens and transitions, virtualised lists, and focus per player;
  - groups sorting a subtree as one, and an order on the element;
  - right-to-left layout and shaping (see localization, below);
  - matching nodes to a tree declared anew each update; tweens of elements are a game's, through tween (below).

- **For tween,** as the map [cog: tweens on the game's own model, named by string paths, its values read back through the game's callbacks](https://github.com/dvoyni/cog/issues/1795) rules out:
  - saving a timeline, with its paths by string;
  - tweens of ui elements as a feature of ui's: a game tweens an element's values through tween;
  - holds on other types than the six, and interpolators of the game's;
  - reading the model by reflection or through callbacks, Go's cues, and callbacks at a moment;
  - a benchmark of its own.

- **For plugins,** as the map [cog: plugins, each module's API a versioned struct of functions got from a plugin storage, wrappable by later plugins](https://github.com/dvoyni/cog/issues/1806) rules out:
  - sockets, Go's typed connection points between plugins;
  - more than one api per module, which storefront's map took back;
  - language bindings, which come later with their own glue, Zig's by a map of its own (below);
  - cog as several libraries, core with the apis and then one per module, which the registry keeps open;
  - a lifecycle the registry runs, which storefront's map took back as a plugin's own lifetime, serving two majors of an api at once, and a reset of the registry.

- **For implementations,** as the map [cog: implementations, each api's plugins side by side in src/<module>/<impl>/, builtin the first, and plugin headers under include/cog/plugins/](https://github.com/dvoyni/cog/issues/1845) rules out:
  - any second implementation: the headless ones are the map's [cog: headless platform, gfx and audio, beside the builtins, and cog's logic tests composed on them](https://github.com/dvoyni/cog/issues/1850), and the stores' a map of their own;
  - a seam under an api, code shared between implementations, and splitting a builtin's files;
  - checking another implementation's struct, or that a composition links no other implementation's code, which come with that implementation.

- **For headless,** as the map [cog: headless platform, gfx and audio, beside the builtins, and cog's logic tests composed on them](https://github.com/dvoyni/cog/issues/1850) rules out:
  - a headless scene, ui, ecs or tween, which reach no device themselves;
  - storefront and its implementations, a map of their own (below);
  - pixels, the mix, and the errors only a GPU finds, on headless;
  - a setting to run flat out, a public call that registers the headless ones together, and a way to read a voice's place.

- **For storefront,** as the map [cog: storefront, what a game tells the store it is sold on and asks of it, Steam's plugin the first](https://github.com/dvoyni/cog/issues/1895) rules out:
  - other stores, Google Play first by name: whoever writes the second sees whether the api fits;
  - cloud saves, which Steam Auto-Cloud syncs with no code;
  - float stats, progress towards an achievement, reading anything back, batches, and a reset of a tester's stats;
  - telling the game that the overlay opened;
  - reading Steam's callbacks, so an upload that fails after Steam accepted it is not reported;
  - `bin/` in a carried folder, reading a file in pieces, unloading a library, and loading one on the web and iOS;
  - a Mac app signed with a Developer ID and run from Steam, until the owner has one: the two entitlements are written and unproven.
- **For rich text,** as the map [cog: rich text, pictures and other fonts inside a text, wrapped and measured with it](https://github.com/dvoyni/cog/issues/1897) rules out:
  - inline colours, sizes and styles, which the [Roadmap](architecture.md#roadmap) keeps for later;
  - colour emoji typed as ordinary text, which a game registers as icons instead;
  - a size, an offset or a tint for an icon, a second form of a marker, and a call that escapes a string;
  - icons of several atlases in one text;
  - markers in a text field, in `gfx_api->font_preload` and in debug text;
  - right-to-left text and shaping (see localization, below).

- **For network,** as the map [cog: network, HTTPS requests and a WebSocket from a game, native and on the web](https://github.com/dvoyni/cog/issues/1902) rules out:
  - listening for connections, UDP, peer to peer and WebRTC;
  - replicating a world, lobbies and matchmaking;
  - a TLS library or a certificate list of cog's, and a fallback where Linux has no libcurl;
  - an answer in pieces, its headers, an upload's progress, cookies, a cache and a compressor;
  - error codes, and why something failed on the web;
  - a WebSocket's subprotocols, headers on its handshake, pings of the game's, and cog dialling again by itself;
  - transfers that go on while iOS has the app suspended;
  - scripted answers on headless.

- **For MCP,** as the map [cog: MCP in C, an agent looking at a running game and driving it](https://github.com/dvoyni/cog/issues/1904) rules out:
  - an agent editing a game's files or assets;
  - a game in a browser, where a page cannot listen;
  - tools that read and write a world, which need components serialized, [a ticket of its own](https://github.com/dvoyni/cog/issues/1995);
  - sprites and texts drawn in the world, which a game's own tools tell of in its words;
  - stdio, a bridge, sessions, streams, a token, and a search for a free port;
  - a JPEG or a scaled picture, and a list of ended voices kept by audio;
  - a real iPhone, which is not checked.
- **For a game in Zig,** as the map [cog: a game in Zig, its headers translated and checked, and cog a package its build asks for](https://github.com/dvoyni/cog/issues/1906) rules out:
  - bindings for other languages;
  - writing any of cog in Zig;
  - hot reload, which the [Roadmap](architecture.md#roadmap) keeps for later, and other habits of Zig's own, which a real game may turn up as tickets of their own;
  - taking cog from a release's zip, linking it dynamically, and an option that leaves a module out;
  - counterparts for the macros, small constructors and an allocator in the binding, and a form of the three functions that Zig can call.
- **For formats,** as the map [cog: smaller image and sound formats, on the web above all](https://github.com/dvoyni/cog/issues/1901) rules out:
  - compressing a pack as a whole, and zstd or zlib inside a KTX2: a server's compression does both;
  - AVIF, JPEG XL, AAC, FLAC, and Opus in WebM or MP4, for which a game may register a decoder of its own;
  - ETC2, BC2, BC3 and every HDR format; a file that suits every GPU, whose transcoder is larger than a small game; and cog looking for another file where the GPU lacks a format;
  - an encoder in `cogtool`, cog padding an image to whole blocks, and mips generated for compressed textures;
  - atlases cog packs of compressed images;
  - a compressed font format;
  - working round a browser's bugs in `decodeAudioData`, decoding ahead as a streamed sound loads, and a sound of more than 2 channels mixed down;
  - removing a decoder once registered, and registering one while the loop runs.
- **For localization,** as the map [cog: localization, a game's strings in the player's language, and the scripts they are written in](https://github.com/dvoyni/cog/issues/2054) rules out:
  - right-to-left text and complex shaping, and with them editing such text, ui's screens mirrored, cut-down fonts that keep `GSUB`, and line breaking in Thai: the [Roadmap](architecture.md#roadmap) keeps them with no release, until a game needs them;
  - plural forms for decimals, ordinals, and forms chosen by gender or anything else, until a game needs them; and percent, currencies and dates;
  - a fallback to another language, and cog listing, loading or dropping a game's files by itself;
  - a `cogtool` command that checks the strings' files or lists their characters;
  - translating the strings, and a service or an editor for translators;
  - recorded speech for each language, and images for each beyond the resource sets a build has.
- **For profiling,** as the map [cog: profiling, where a game's frame goes, in time, draws and memory](https://github.com/dvoyni/cog/issues/2062) rules out:
  - making anything faster: what the metrics show gets tickets of its own;
  - a trace, begin and end marks on every thread, with its file and the systems' own hooks, and the GPU's time for each pass, which the [Roadmap](architecture.md#roadmap) keeps for later;
  - the GPU's time on the web, whose code every web game would carry;
  - turning profiling on or off while the game runs, and a build option for it;
  - an overlay, a window or a file of cog's own, and a history of frames;
  - chunks walked and stamped, the time of job items, and a time for ecs, tween, audio and network;
  - memory split by module or by resource, the size of a game's own allocator's blocks, and a report at the quit;
  - Tracy and Perfetto's SDK, for their C++ runtime, and Android's `profileable` line;
  - sending numbers from players' machines, which is a game's own work over `cog.network`.

## Further Notes

- **Prior art:**
  - the Go engine's ecs at `6986f91c`, `plugins/ecs/docs/design.md`;
  - Unity's Entities, whose chunk model and change versions cog follows;
  - Flecs.NET, whose one call per table is the binding shape cog's one call per query improves on;
  - the Go engine's UI at `6986f91c`, `libs/ui/` and `plugins/ui/`, whose rules and tests UI ports;
  - the Go engine's mux at `6986f91c`, `plugins/mux/`, whose words, blending, easings and sequences tween takes;
  - the Go engine's kernel at `6986f91c`, `kernel/plugin.go` and its ADRs 0006–0008, whose composition and chained bindings plugins take, without sockets;
  - the Go engine's storefront at `6986f91c`, `plugins/storefront/` and `plugins/steamworkshop/`, whose rules and Steam's quirks storefront takes, and its `libs/plugin/`, whose folders' layout carried files take;
  - the Go engine's MCP at `6986f91c`, `plugins/mcp/`, whose tools and hard-won rules MCP takes, without its reflection.
- **The UI map stays open** as the umbrella its implementation tickets hang from, and its Decisions-so-far is the design. The scene map, built, is closed. **The tween map stays open** the same way, and so do **the plugins map**, **the implementations map**, **the headless map**, **the storefront map**, **the rich text map**, **the network map**, **the MCP map**, **the map of a game in Zig**, **the formats map**, **the localization map** and **the profiling map**.
