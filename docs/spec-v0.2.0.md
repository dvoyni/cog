# cog v0.2.0 spec

What v0.2.0 builds, framed for implementation.
- Behaviour is in [architecture.md](architecture.md): its [ECS](architecture.md#ecs) and [Scene](architecture.md#scene) sections above all.
- The public contract is [api.md](api.md). It changes with the headers, ticket by ticket, as the build lands. Until a ticket lands, the [API surface](#the-api-surface) below says what api.md will hold.
- Every decision of the map [cog after v0.1.0: scene as a simple ECS, the game's components beside scene's, walked by chunks across the library's border](https://github.com/dvoyni/cog/issues/1677) is written into architecture.md.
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

## Solution

cog v0.2.0: scene as a simple ECS.

- **A world of entities and components.** The game registers its own components beside scene's, keeps its state in the world, and walks queries over both.
- **Walked by chunks.** A query hands out every matching chunk in one call: a block, its row count and each component's offset. A walk costs one call into cog whatever the number of entities, so a binding pays little for the border.
- **Changed in batches.** Structural changes go through command buffers, recorded by array calls, from any thread, and drained where the game says.
- **Changes observed per chunk.** A walk stamps what it may have written; queries watch for changed and removed components at their own pace.
- **Scene draws a world.** It is an object over one. `cog_scene_update` derives what drawing needs, and only below what changed. The GPU mirrors the chunks and copies only the stamped ones, so a still entity costs nothing after its first frame.
- **The node API removed at once,** with no compatibility layer. Every example and the release game move to the world.
- **The proof:** a benchmark of many moving sprites, from C and from one binding, against v0.1.0's node API. The target is about ten calls a frame.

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
11. As a binding author, I want scene's built-in components to be public structs at fixed sizes, offsets and ids, so that I can mirror them in C#, Go or Rust and check them once.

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
44. As a game developer, I want to call `cog_scene_update` when I choose, typically at the end of my update, so that I decide when transforms and derived data are computed.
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

## Implementation Decisions

architecture.md holds every decision. The list below frames the build and says where to read.

- **The contract:**
  - [api.md](api.md) is `cog.h`, `cog_math.h` and `cog_test.h`. Each ticket changes api.md, `cog.h` and the stubs together, for the functions it adds, implements or removes, as AGENTS.md requires and `zig build check-headers` checks.
  - [architecture.md](architecture.md) is the behaviour each function's tests check.
- **Modules:** core, math, platform, gfx, audio, **ecs** and scene, as [Modules](architecture.md#modules) lists them. ecs knows nothing of drawing and has no GPU. ecs names no scene, no tree and no component of scene's. Scene registers its components at fixed ids before any of the game's, and keeps the tree; `cog_node` is scene's, in its part of `cog.h` with the rest.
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

### The API surface

Each ticket that lands changes api.md and `cog.h` for its part. Together they reach this:

- **Removed:**
  - every `cog_node_*` setter, getter and helper of v0.1.0;
  - `cog_scene_get_root` and `cog_scene_prepare`;
  - the `cog_node` handle, whose name becomes the tree's component;
  - `COG_SPRITE_INSTANCE_SIZE` and `COG_TEXT_INSTANCE_SIZE`;
  - the material desc's `instance_size`.
- **ecs:**
  - **Worlds:** `cog_world`; `cog_world_create(void)`, `cog_world_destroy`, `cog_world_shrink`.
  - **Entities:** `cog_entity` (32-bit index and 32-bit generation, `{0}` none); `cog_entity_is_alive`.
  - **Components:**
    - `cog_component`, a dense id, 0 none;
    - `cog_component_register(name, size)` and `cog_component_info`;
    - built-in ids under fixed constants, `COG_TRANSFORM` first.
  - **Queries:**
    - `cog_query`; `cog_query_create(world, terms, count)` and `cog_query_destroy`;
    - terms of a component and flags, `COG_TERM_OPTIONAL`, `COG_TERM_WITHOUT`, `COG_TERM_READONLY`, `COG_TERM_CHANGED` and `COG_TERM_REMOVED`;
    - `cog_query_chunks(query, &count)`, returning `cog_chunk *`, since the game sets each chunk's `unchanged`;
    - `cog_chunk { void *base; uint32_t count; const uint32_t *offsets; uint8_t unchanged; }`, the ids' offset first, then each term's;
    - `COG_NO_COLUMN`, and the inline `cog_chunk_column(chunk, term)`.
  - **One entity:** `cog_entity_read` and `cog_entity_write`.
  - **Command buffers:**
    - `cog_command_buffer`; `cog_world_get_command_buffer` and `cog_command_buffer_discard`;
    - `cog_command_buffer_create_entities`, `_destroy_entities`, `_add`, `_remove`, `_set` and `_set_or_add`, each over arrays;
    - `cog_world_submit`;
    - `cog_world_drain_buffers`, returning the number of commands dropped.
  - **The tree:**
    - `cog_node_set_parent(world, node, parent)` and `cog_node_set_parent_after(world, node, parent, after)`;
    - `cog_node_destroy_subtree(world, buffer, node)`;
    - `cog_node_get_parent`, `_first_child`, `_last_child`, `_next_sibling` and `_prev_sibling`;
    - `cog_world_first_root` and `cog_world_last_root`.
- **gfx:** `cog_gfx_text`, with `cog_gfx_text_create(res, font, string, style)`, `cog_gfx_text_update`, `cog_gfx_text_destroy` and `cog_gfx_text_get_state`, all thread-safe and queued.
- **scene:**
  - **The scene object:**
    - `cog_scene_create(world)`, `cog_scene_destroy` and `cog_scene_update`;
    - `cog_scene_set_listener(scene, entity)`;
    - `cog_entity_world_transform`.
  - **Game-written components:**
    - `cog_transform`, `cog_node`, `cog_visibility`;
    - `COG_MESH` and `COG_MATERIAL`, a handle each;
    - `cog_camera` and `cog_light`, as on v0.1.0;
    - `cog_sprite { cog_gfx_sprite sprite; cog_vec2 size; cog_color color; }`;
    - `cog_text { cog_gfx_text text; cog_color color; cog_color outline_color; float outline_width; }`;
    - `cog_sound_emitter { cog_voice voice; }`;
    - `cog_animation_state`, laid out as WGSL reads it.
  - **Derived components:** `cog_world_transform` with `shown`, `cog_bounds`, `cog_sprite_data` and `cog_text_data`.
  - **Calls on entities:**
    - `cog_camera_get_ray(scene, camera, pixel, &ray)` and `cog_camera_get_target_pixel`;
    - `cog_animation_play(scene, entity, animation, loop, fade)`, `cog_animation_stop`, `cog_animation_set_speed` and `cog_animation_get_time`;
    - `cog_scene_get_cameras` and `cog_scene_get_visible_lights`, returning entities;
    - `cog_scene_pass.camera` and `cog_scene_hit.entity`, both entities.
  - **Materials:** the material desc's `instance_component`.
  - **Static asserts** in `cog.h` lock every built-in struct's size and offsets.

Exact signatures are settled by the ticket that adds each function, in api.md's style, within the decisions above.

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

### The proof

The proof is a benchmark in `bench/` ([Repository](architecture.md#repository)), run by `zig build bench-<name>`, outside the suite.

- **Scenario:** many moving sprites, spawned and despawned in waves.
- **What it measures:** a frame's calls into cog and its time, on the world and on v0.1.0's node API at its tag.
- **Where it runs:** from C, and from one binding, Go through cgo or C# through P/Invoke, chosen by its ticket.
- **Target:** about ten calls a frame whatever the count.
- **Result:** printed, then recorded in its ticket and the release notes. It gates nothing in CI.

## Testing Decisions

As [Testing](architecture.md#testing), and as decided in [Testing and migration](https://github.com/dvoyni/cog/issues/1691).

- **A good test** checks what a game would see. It drives cog through `cog.h`, one frame at a time through `cog_test.h`. It checks pixels at probe points and draws through the inspection hook, and it fails on any error it did not declare. A lower seam is used only where the higher one cannot see.
- **The seams**, highest first:
  1. **`cog.h` driven by `cog_test.h`:** worlds, queries, buffers, the tree, and scene drawing a world, natively and on the web, the phones and the Simulator.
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
- **Threads:** command buffers recorded and submitted from several threads at once are tested natively. In single-thread mode the same tests run inline. The web build is single-threaded, so those tests skip there and say why.
- **CI** runs as on v0.1.0, with `tests/ecs/` in every job that runs unit tests.
- **Before the release:** the full suite runs natively on the owner's machines, and `docs/checklist.md` runs per platform, as on v0.1.0.
- **Prior art:**
  - the Go engine's ecs tests at `6986f91c`;
  - v0.1.0's scene tests, whose assertions carry over;
  - Unity's Entities, for chunk versions.

## Out of Scope

- **Systems and a scheduler:** the game walks its queries from its update.
- **Saves, prefabs, networking and tools on the world:** prefabs are v0.4.0's, and the rest later.
- **A compatibility layer for the node API:** the shim of stage 2 is removed before the release.
- **Sparse-set storage and per-row change ticks**, decided against in [Storage](https://github.com/dvoyni/cog/issues/1682) and [Observing changes](https://github.com/dvoyni/cog/issues/1684).
- **Thread safety for world calls** beyond submitting buffers and draining, and any guard against misuse.
- **Changing v0.1.0,** which shipped the node API as it is.
- Everything the [Roadmap](architecture.md#roadmap) places in v0.3.0 or later:
  - UI, localization, MCP and profiling;
  - the model helper, glTF, skeletal animation, the deferred pipeline and particles;
  - shadows and the rest.

## Further Notes

- **Landing:**
  - These docs land on the branch `v0.2.0`, made from `main` at the v0.1.0 release.
  - Implementation branches from `v0.2.0`, and each ticket merges back into it.
  - The release merges `v0.2.0` into `main`, deletes the branch, and tags `v0.2.0` on `main`, as v0.1.0 did.
- **Prior art:**
  - the Go engine's ecs at `6986f91c`, `plugins/ecs/docs/design.md`;
  - Unity's Entities, whose chunk model and change versions cog follows;
  - Flecs.NET, whose one call per table is the binding shape cog's one call per query improves on.
- **The map stays open** as the umbrella the implementation tickets hang from. Its Decisions-so-far is the design.
