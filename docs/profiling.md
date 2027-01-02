# What your game's frame costs

With profiling on, cog tells what each frame of your running game costs: its time by its parts, its draws, its memory, and whatever you add of your own. Each is a **metric**, a named number with one value for each frame. You read them as text on the screen, on all six platforms, or an agent reads them. This page goes from nothing to knowing what to make faster. How it all behaves is in [architecture.md](architecture.md#profiling), and each call in [api.md](api.md#metrics). The code here is C; a game in Zig makes the same calls.

## 1. Turn it on, under a flag of your own

In `main()`, right after the builtins, before Steam's and MCP's lines, and before you get `core_api`:

```c
cog_plugin_register_builtins();
#ifdef GAME_PROFILING
cog_core_metrics_register();
#endif
core_api = cog_core_api_get();
```

- **The flag** is yours, `-DGAME_PROFILING` to your compiler here. Leave it out of what players get: nothing is counted then, and a static game carries none of what counts.
- **The order matters:** whoever got core before the call keeps one that counts nothing.
- **It stays on** until the game ends. There is no call that turns it off, and one made after `cog_run` has started does nothing but set the last error.

Measure a release build. A Debug one is slow in other places than what you ship.

## 2. Put the text on the screen

cog writes the metrics as a few short lines, and you draw them where you like. In your update, before `scene_api->update`:

```c
char text[2048];
core_api->metrics_format(text, sizeof text);
scene_api->debug_text_2d(scene, (cog_vec2){16, 16}, text, white, 0);
```

`white` is a `cog_color` of yours, `{255, 255, 255, 255}`. It shows, for example:

```
cog: frame 16.7/18.1ms, wait 12.4/15.0ms, update 1.52/2.31ms,
  updates 1/1, render 1.80/2.44ms, present 0.61/0.95ms
cog.gfx: draws 120/124, passes 2/2, writes 9/14
game: ai 0.42/3.10ms
```

- **Two numbers each:** the mean over the last whole second, then the highest. A mean of 16.7 with a highest of 50 is a hitch.
- **It is empty** for the first second, and always while profiling is off, so the code needs no flag around it.
- **The groups** come in the order their first metric was named, so yours may be above cog's.
- **To log it instead,** give the same text to your log once a second. On the web it lands in the browser's console.
- **For a file,** as a benchmark writes, call `core_api->metrics_read` each frame: it gives every metric of the last finished frame.

To see it: `zig build run-debug`.

## 3. Find what is slow

Start from `cog.frame`, and look at which part of it is large. The parts add up to it, but for small leftovers.

| Metric | What it is | When it is large |
|---|---|---|
| `cog.frame` | The whole frame, from the end of the last one | At 60 frames a second it is 16.7 ms. Longer means you miss frames: read on |
| `cog.wait` | Nothing to do: waiting for the display, the GPU or the next update | Good, while `cog.frame` is on time: it is your room to spare. With `cog.frame` too long, add up the other parts: where they alone fit the frame, the GPU is the slow one, so see `cog.gpu` |
| `cog.update` | All of the frame's updates | Your game's logic, or scene's and ui's share: take `cog.scene.update` and `cog.ui.update` off it, and what is left is mostly yours |
| `cog.updates` | How many updates the frame ran | More than 1 where the update rate is above the frame rate, or frames come late. Lower the rate, or make the frame shorter |
| `cog.render` | Your render callback, or the default | Take `cog.scene.draw` off it: what is left is your own drawing. If scene's share is large, look at the draws |
| `cog.present` | Handing the frame to the GPU | Many draws and passes, or a driver that waits for the display here |
| `cog.uploads` | Textures, buffers and other GPU work your updates and loaders queued | Loading while the game is played. Load earlier, or less at a time |
| `cog.background` | Background jobs run on the main thread, as on the web | Make each job's items shorter, or start fewer at once |
| `cog.gpu` | The GPU's work on a frame | Fewer pixels drawn over each other, a smaller target, cheaper shaders, fewer passes |

Then cog's own share of the update and the render:

| Metric | What it is | When it is large |
|---|---|---|
| `cog.scene.update` | `scene_api->update` | Many entities that move or change each frame. Leave alone those that do not |
| `cog.scene.draw` | `scene_api->render_forward`, which the default render calls | Many draws or many entities drawn |
| `cog.mesh_anim.pose` | Characters posed, a part of the update or the render | Many characters in view, or many joints: see their counts below |
| `cog.terrain.draw` | Terrains' patches chosen and those out of view left out, a part of the render | Many terrains in view, or many views of them. Patches of 32 or 64 squares are fewer to choose |
| `cog.terrain.update` | Following what changed in terrains, and measuring one that is made or loaded, on whichever threads | Large areas changed in one frame: change smaller ones, or over several frames. While a terrain loads it is the load's, over several threads |
| `cog.ui.update` | `ui_api->input` and `ui_api->update` | Many elements, or many texts that change |

`cog.scene.draw` times `render_forward` alone. If you have a pipeline of your own over `scene_api->draw`, time that yourself, as in step 5.

**About `cog.gpu`:**

- It is not one of the parts, since the GPU works beside the processor, and it is of a frame or more ago.
- Compare it only at the same frame rate. A GPU with little to do slows its clock, and the same frame has read up to 5.5 times longer so.
- It is not in the list on the web, nor where the device cannot tell the time.

**In a browser** the clock moves by 0.1 ms or by 1 ms, so a short time means something only as a mean. Read the first of the two numbers.

## 4. Find what there is too much of

| Metric | What it is | What to do about it |
|---|---|---|
| `cog.gfx.draws` | Draws, scene's and ui's among them | Sprites draw together while they come one after another with one atlas and one material. Put them in one atlas, share a material, and order them so that they are not mixed |
| `cog.gfx.triangles` | Triangles of those draws, each times its instances, but for indirect draws', which are not known | Give meshes levels of detail, so that what stands small on the screen is drawn simpler |
| `cog.gfx.passes` | Render passes and compute dispatches | Each camera and each effect over the screen adds some. They cost most on phones |
| `cog.gfx.writes`, `cog.gfx.written_bytes` | Writes to the GPU, and their bytes | What changes each frame is sent each frame. Change less, or smaller things |
| `cog.gfx.pipelines_made` | Pipelines made in this frame | Each makes one long frame, the first time a material or a mesh's kind is drawn. Draw it once while you load |
| `cog.scene.drawn` | Entities drawn after culling, once for each camera | Hide what cannot be seen, and give a camera only the layers it needs |
| `cog.scene.shadow_maps`, `cog.scene.shadow_maps_kept` | Shadow maps drawn, and those kept since nothing in them changed | A map is drawn again while anything in it moves, fades between levels or has a shader of your own. Give such a thing a `cog_no_shadow`, or a layer the light does not share |
| `cog.ecs.entities` | Entities alive, in all worlds | Growing without end: something is made and never destroyed |
| `cog.ecs.commands` | Entities made, destroyed or given a component or a value by command buffers | A value that changes each frame is written in place, in a query's chunks, not by a command |
| `cog.mesh_anim.characters`, `cog.mesh_anim.joints` | Characters posed, and their joints | Only those in view that play are posed, and those you ask for a joint or hang a thing on, seen or not. Show fewer, or give those of a crowd fewer joints |
| `cog.mesh_anim.morphed_meshes`, `cog.mesh_anim.morphed_vertices` | Meshes whose shape morph targets moved, and their vertices | The GPU moves them, so their time is in `cog.gpu`. Only those in view with a weight that is not 0 are moved: set to 0 what is too far to be seen, or give those of a crowd fewer vertices |
| `cog.terrain.patches` | Terrains' patches drawn, summed over the views | Each is 512 triangles, more where the terrain's `patch_squares` is larger. Lower `detail` by `scene_api->set_detail_settings`, or show less far land |
| `cog.ui.elements` | Elements laid out, summed over the frame's updates | A long list: make elements only for the rows in sight |
| `cog.core.allocations` | Blocks asked of cog's allocator | Keep your buffers from frame to frame |

And memory, which stands from frame to frame:

| Metric | What it is | When it grows |
|---|---|---|
| `cog.core.allocated_bytes` | Held through `core_api->alloc`, cog's and yours | A leak, yours or of handles never released |
| `cog.gfx.texture_bytes`, `cog.gfx.buffer_bytes` | Textures and buffers on the GPU | Resources loaded and never released. Too large from the start: compressed or smaller textures |
| `cog.platform.process_bytes` | The whole process, read once a second | It alone holds the driver's and your own `malloc`'s. If it grows and the three above do not, look there |

- **A game with an allocator of its own** in cog's place does not get `cog.core`'s two metrics, since only that allocator knows its sizes.
- **`cog.platform.process_bytes`** is another number on each system, so compare it with itself alone. On the web it is the game's wasm memory, which never shrinks, and moves in larger steps than what you allocated, since the allocator there rounds a block up.
- **A metric that is not in the list** was never counted: a game without ui has no `cog.ui.update`. One that reads 0 was counted, but not in this frame.

## 5. Add your own

Name a metric once, and add to it as often as you like, from any thread:

```c
static cog_metric ai_time, enemies_seen;

// in main(), after core_api is got:
ai_time = core_api->metric_get("game.ai", COG_METRIC_SECONDS, false);
enemies_seen = core_api->metric_get("game.enemies_seen", COG_METRIC_COUNT, false);

// in the update:
double start = core_api->get_time();
run_ai();
core_api->metric_add(ai_time, core_api->get_time() - start);
```

- **The name:** the part before the last dot is the group it is shown in. `cog.` is cog's.
- **The unit** is a count, bytes or seconds. Give seconds, not milliseconds: whoever shows them converts.
- **The last argument** is whether it stands. With `false` it starts at 0 each frame. With `true` it keeps its value, and you add what changed: +1 as an enemy comes, -1 as it goes.
- **In a loop over many rows** count in a variable and add once at the end.
- **It needs no flag:** while profiling is off `metric_get` gives 0, and adding to 0 does nothing.

Name the systems of your game so, not each enemy: a name is never removed.

## 6. Let an agent look

An agent attached to your game, by [the other guide](mcp.md), has the tool `core_metrics`. It watches the next 120 frames, or as many as it is asked to, and tells each metric's mean, its highest value, and its value in the longest frame, which tells what made that frame long. Yours are among them.

To try it: `zig build run-wickwalk -Dmcp -Dprofiling`, then ask: "What makes this game's longest frames long?"

## 7. Did a change help?

1. Take the numbers in the same place of the game, for some seconds.
2. Change one thing.
3. Take them again in the same place, at the same frame rate. An agent calls its tool twice and compares.

With vsync on `cog.frame` stays at the display's rate whatever you save, so compare the parts, not the frame.

Profiling itself costs a little: on a fast desktop about 8 µs a frame, and 14 ns more for each draw. [What it costs](architecture.md#what-it-costs) has the numbers, and what it adds to a build.

## 8. Find the slow function

Metrics tell which system is slow. Which function is slow is told by a profiler that samples: `perf` on Linux, Instruments on a Mac, Windows Performance Analyzer. Profiling need not be on for it. cog's worker threads, which run your updates, are named `cog worker 1` and on in each.

cog's release libraries hold no function names, so cog's own functions would show as addresses. Build the libraries with the names kept, from a checkout of cog:

```sh
zig build -Doptimize=ReleaseFast -Dkeep-function-names
```

Link your game with `zig-out/lib/libcog.a`, and do not strip it. The code is the same, and the file larger: `libcog.so` is 22.9 MB beside 10.2. Then, on Linux:

```sh
perf record ./mygame
perf report --sort comm,symbol
```

`comm` is the thread. If `perf` refuses, the system does not let users sample: `sudo sysctl kernel.perf_event_paranoid=1` lets them until the next start.

## What is missing

- The GPU's time in a browser, and the time of each pass anywhere.
- A trace, with a begin and an end for each piece of work on each thread.
- Which module, or which texture, holds the memory. A heap profiler tells the first.
- Instruments and Windows Performance Analyzer were not tried with cog's names. `perf` was.
