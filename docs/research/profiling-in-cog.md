# What cog's own frame can tell, where it would be counted, and what counting costs

Research for [#2064](https://github.com/dvoyni/cog/issues/2064), under the map [#2062](https://github.com/dvoyni/cog/issues/2062). It gives facts and trade-offs and decides nothing; a line that recommends says so. Profilers, GPU timestamps and other engines are [#2063](https://github.com/dvoyni/cog/issues/2063)'s. Written 2026-12-25 on `1420a582`; line numbers are that commit's, and paths without a folder are under `src/`.

A claim marked **measured** was run on one Linux machine, a Ryzen 9 7950X3D, with patched copies of this tree that are not committed. [How it was measured](#how-it-was-measured) has the commands, the machine and what was left out.

## Summary

1. **An update never overlaps the render of a frame.** Updates start after present, and nothing is drawn until they end. So a drawn frame's CPU time is update plus render plus waiting, not the longer of the two. `docs/architecture.md:153` reads otherwise: it says updates run while the main thread presents and waits for the display.
2. **The loop counts frames that draw nothing.** While an update runs it goes round and leaves the last picture. Frame time therefore has to be taken from present to present, not from `loop.frames`.
3. **The wait for the display has no single place.** It falls in `acquire_window`, in `present_window`, or in the driver's own wait outside the frame, by platform and backend. On the web it is never inside cog's code.
4. **Counting is too cheap to see in a frame.** At 10 000 sprites a frame takes 2.02 ms on one thread. Every counter below, 11 clock reads, and an atomic add for each chunk, entity and row moved it by less than 2 % either way, which is the spread between runs.
5. **Clock reads belong round phases, not inside loops.** One costs 18 ns natively and 113 ns in Chromium. One a row over 10 000 rows turns 4 µs into 182 µs, and 17 µs into 1.13 ms on the web.
6. **An atomic add costs 1.4 ns alone, 41 ns with 8 threads on one word, 429 ns with 32.** On a line of its own for each thread it stays at 1.5 ns.
7. **The browser's clock steps by 100 µs, or 5 µs on a cross-origin isolated page.** Safari and Firefox step by 1 ms on an ordinary page, by their sources. One short phase of one frame cannot be read there; its mean over many frames can.
8. **Many numbers are already kept, in private headers, for tests:** gfx's buffers made, bind groups, uniform blocks and glyphs, and scene's uploads by column. Draws, passes, bytes and living entities are not kept.
9. **A game can already measure a good deal by wrapping an api:** allocations, jobs, draws, passes, and acquire and present. It cannot see what happens inside a builtin: chunks stamped, batches, culling, bind groups, pipeline compiles or the audio mix.
10. **An api would replace one file of the benches,** `bench/ui/uploads.c`, and their frame time. Their count of calls into cog is their own.

## 1. The frame as it runs today

### In order

`cog_loop_frame`, `platform/builtin/base/loop.c:531-545`, is the whole frame on every platform:

| Step | Where | What |
|---|---|---|
| 1 | 535 | Window events and gamepads |
| 2 | 536, `apply_queue` | GPU work other threads queued: uploads, objects made |
| 3 | 537 | Every plugin's `frame` |
| 4 | 538 | Background job items, on the main thread only where there are no workers; budget 4 ms, `core/builtin/job.c:45` |
| 5 | 540 | **If an update still runs, the frame ends here** and nothing is drawn |
| 6 | 541, 508-521 | Acquire (510-513), the render callback (519), submit and present (520) |
| 7 | 542 | Every plugin's `between_updates` |
| 8 | 543, 347-355 | Starts the updates that are due, all in one job, back to back (264-283) |

Then the platform's driver waits:

| Platform | Between frames |
|---|---|
| Linux, Windows | Sleeps until the next update is due, only when present returned false: `platform/builtin/linux/run.c:131-132`, `windows/run.c:86-87`, `base/native/sleep.c:8-12` |
| macOS | Waits for the display link's tick, `macos/run.m:275-281` |
| iOS | Is called by `CADisplayLink`, `ios/run.m:105-116` |
| Android | Waits for the choreographer's tick, `android/run.c:440-464` |
| Web | Returns to the browser until the next animation frame, `web/platform.js:74-86` |

### What overlaps

Natively, with threads:

| Runs at the same time as | Update | Render, acquire, present |
|---|---|---|
| The main thread's events, uploads, plugins' `frame`, sleep | yes | no, same thread |
| **Update** | – | **never** |
| Background jobs, on workers | yes | yes |
| High-priority jobs a callback started | yes | yes |
| The audio device's thread | yes | yes |
| The GPU, and the driver's threads | yes | yes |

**Measured** from outside, on Xvfb with a software GPU, an update of 5 ms and a render of 3 ms at 60 updates a second:

```
frame 100 at 0.00: acquire 0.00-0.01  render -3.03  present 3.03-3.35  between_updates 3.35
          update on a worker 3.36-8.36
frame 101 at 3.81: nothing drawn
frame 102 at 8.37: draws
```

42 of 180 frames drew nothing. With an update of 25 ms, longer than its interval, 172 of 180 did, and three updates ran back to back in one job. Under a compositor paced at 60 Hz, an update of 12 ms and a render of 6 ms gave 22.9 ms from present to present. Run side by side the two would fit in 16.7 ms.

**On one thread,** as on the web, the update runs inline at step 8 (`loop.c:337-340`), and so do high-priority items (`job.c:487-489`) and background ones (`job.c:491-493`). Nothing of cog's overlaps. The GPU, which in a browser is another process, and the browser's audio thread still do.

### Where the wait for the display is

- **wgpu-native** waits in `acquire` on DX12, on the swapchain's waitable object, and on Metal, in `nextDrawable()`. On Vulkan it waits in `acquire` for a fence, and the driver may block in present as well. Read in wgpu 29.0.1: `wgpu-hal/src/dx12/mod.rs:1285-1300, 1564`, `metal/surface.rs:162`, `vulkan/swapchain/native.rs:423-473, 581`. cog asks for FIFO, `gfx/builtin/native/device.c:382`.
- **Measured** with Mesa's software Vulkan under a headless Wayland compositor, the wait came in **present**, up to 5.2 ms, with acquire at 0.03 ms or less. On Xvfb nothing waited anywhere.
- **`present_window`'s result does not say whether it waited.** It is true when the present succeeded (`native/device.c:519-530`): on Xvfb it was true with nothing waiting, and the loop ran about 1000 times a second. On the web it is always false (`web/device.c:349-357`).
- **A minimised window** renders into an unseen texture (`loop.c:60-64, 510-511`), so there is no display to wait for.

### Where the clock would be read

Eight points separate work from waiting:

| Point | Gives |
|---|---|
| Start of the frame, `loop.c:533` | The driver's wait: this less the last frame's end |
| After `apply_queue`, 536 | Events and uploads |
| After background work, 538 | Plugins, and jobs on the main thread |
| Round `cog_hooks.acquire`, 513 | Waiting, on DX12 and Metal and at times on Vulkan |
| After the render callback, 519 | The game's and scene's render work |
| After `cog_hooks.present`, 520 | Submit, and on some drivers waiting |
| Start and end of `run_updates`, 264-283 | Update, on the worker's thread |
| Between submit and present, `native/device.c:521-530` | Submit's work told from present's wait |

Only the last is inside gfx, and only gfx can take it: without it, submit's work and present's wait are one number. Acquire holds a little work too, 0.4 to 0.8 µs natively. On the web it also takes the device's answers (`web/device.c:317-325`), 12 to 460 µs **measured**.

- **Frames that drew nothing:** each still spends time on steps 1 to 4. Either it is added to the next frame that draws, or it is told apart.
- **The clock has to be `core_api->get_time`.** `platform_api->clock` is the steps' time under `cog_test_run` (`include/cog/plugins/platform.h:309`) and moves by one step a frame in headless (`docs/architecture.md:1827`).
- **Workers:** `run_item`, `core/builtin/job.c:223-241`, is where an item's time would be taken, and `park`, 182-194, where a worker's idle time would. A thread waiting for a job runs other items meanwhile (366-404), so an item's time can hold another's.

## 2. The numbers each module has, or could count

"Kept" means a variable holds it today; none of these is in an api unless said. "Could" names the line where one add would do.

### gfx

| Number | State | Where, under `gfx/builtin/` |
|---|---|---|
| Draws, and instances and vertices | could | `base/draw.c:511-533`; indirect draws 539-562, whose instances only the GPU knows |
| Draws and dispatches really encoded | could | `gpu_draw.c:85-116, 119-132`. A draw refused, or whose pipeline is not ready, does not reach it |
| Dispatches | could | `base/draw.c:584-610` |
| Passes | could | `base/pass.c:303-318` |
| Pipelines created, and compiled on the device | could | `base/pipeline.c:271-288`; `gpu_pipeline.c:211-248` |
| Pipelines and shaders the device has yet to answer for | kept | `cog_gfx_unread_answer_count`, `gpu.h:94` |
| Buffers made and released | kept | `gpu_objects.c:15, 122, 127` |
| Bytes of buffers | could | `gpu_objects.c:112-128`, by `cog_gfx_buffer_size_get` |
| Textures, and their bytes | could | made `gpu_objects.c:172`, grown 324, released 274; bytes from size, layers, mips and samples |
| Bytes written | could | buffers `gpu_objects.c:316`, textures 303, uniforms `gpu_uniforms.c:79` |
| Uniform blocks, 64 KiB each | kept | `gpu_uniforms.c:29` |
| Bind groups cached | kept | `gpu_groups.c:29`; made, on a miss, at 89 |
| Staging buffers for readback | kept | `gpu_readback.c:41` |
| Layers whose mips were made; glyphs rasterised | kept | `base/upload.c:134`; `base/font.c:34` |
| Text layouts made | **public** | `gfx_api->text_layouts_made`, `include/cog/plugins/gfx.h:747` |
| Device losses | kept | `base/loss.c:21`; `gfx_api->lost_since` tells of a new one |
| An atlas's pages | kept | `base/atlas.c:83`, `base/base.h:742-746`; its sprites `atlas.c:85` |
| An atlas's room | on demand | Summing each shelf's items not taken, `base/base.h:687-696`, under the atlases' lock |

- **Bytes are cog's own reckoning.** What the driver pads or reserves is not in them, nor is the window's swapchain.
- **Headless:** what is counted in `base/` counts there too; what is counted in the `gpu_*.c` files does not, since headless calls none of them.
- **The device's lists for a loss** (`base/loss.c:15, 46`) hold the living objects, so bytes could also be summed on demand rather than kept.

### ecs

| Number | State | Where, under `ecs/builtin/` |
|---|---|---|
| Chunks walked | computed, then dropped | `total`, `query.c:374-375` |
| Chunks handed out | kept by query | `query.c:395` |
| Chunks stamped | could | `query_land`, `query.c:328-339`; `entity_write`'s apart, 419-431 |
| Command buffers drained, commands, rows | could | `command.c:321-336`, 306-319, 261-303 |
| Tables, pooled chunks | kept by world | `ecs.h:206, 210` |
| Entities alive | **not kept** | A counter at `world.c:92`, where one is placed, and where one is freed; or each chunk's count summed on demand. `next_index`, `world.c:81`, is only the most there have been |

"Walked" here means matched by a query. The game's own loop over a chunk's rows goes through inline readers, and cog does not see it.

### scene, ui, audio

| Number | State | Where |
|---|---|---|
| Entities and bytes uploaded, by column | kept for each frame | `scene/builtin/mirror.c:243-250, 316-317`; private `scene_uploads`, `render.c:214` |
| Batches, and entities culled, by camera | kept while it draws | `scene/builtin/render.c:133-141, 570-602` |
| Entities prepared, lights | kept while it draws | `scene/builtin/render.c:570-619` |
| Frames prepared, uploads of the frame's group | kept | `scene/builtin/render.c:168` |
| Draws by scene's own | could | `draw_all`, `scene/builtin/render.c:704-745` |
| ui's elements laid out, and roots | kept | `count` and `root_count`, `ui/builtin/ui.h:472-475`; set in `ui.c:802-854` |
| Voices | **public** | `audio_api->get_voices` returns how many, `include/cog/plugins/audio.h:85` |
| Mixing time, native | could | Two clock reads round `render`, `audio/builtin/miniaudio.c:245-262`, on the device's thread; against the buffer's length it is the mix's load |
| Mixing time, web | cannot | The browser mixes. cog's part, `audio/builtin/web/mix.c:329-354`, only sets it up, on the main thread |

`scene_inspect`, `scene/builtin/render.c:749-811`, already records the batches of a draw when asked. It allocates, and is for tests.

### core

| Number | State | Where, under `core/builtin/` |
|---|---|---|
| Job items run, and their time | could | `job.c:223-241`; the count sits under the jobs' lock already, so needs no atomic |
| Allocations a frame | could | `memory.c:30-40`; under any thread, so atomic |
| Bytes live, and the most | **needs more** | `core_free`, `memory.c:42-44`, is given no size |
| Arenas' blocks and bytes | could | `chain`, `arena.c:68-87` |
| Handles in a table | slots kept, living ones not | `handle.c:39-47` |
| Resources loading | kept | `resource.c:110`; the progress callback gives a fraction |

Bytes live have two ways, each with a price:

- **Ask the allocator for the block's size:** `malloc_usable_size`, `_msize` or `malloc_size`. 1.7 ns a call **measured** on glibc, 2.0 in Chromium, and the size is the block's, a little above what was asked.
- **A header before each block:** exact, with room for a tag for the module, but it adds memory to every block, 16 bytes with its alignment, and every `free` then has to go through cog. That already holds for memory from `core_api->alloc`.

Outside `core_api->alloc` altogether, so counted by neither: the registry's own entries (`core/plugin.c:4`), the decoders' list (`decoder/decoder.c:114`), wgpu-native, the driver and the system's libraries.

## 3. What counting costs

### One operation

**Measured**, median of 7 repeats, in ns. The minimum and maximum were within 5 % of it but where a range is given. On the web the build is ReleaseSmall, in Chromium 160.

| Operation | Linux, ReleaseFast | Web |
|---|---|---|
| `core_api->get_time` | **17.9** (19.5 in an earlier run) | **113** |
| A plain add to memory | 1.0 to 1.2 | 0.7 |
| A relaxed atomic add, inline | **1.4** | 0.7, as there is one thread |
| `core_api->atomic_add` | 1.4 | 8.1 |
| `mutex_lock` and `mutex_unlock`, uncontended | 3.1 | 7.9 |
| `alloc` and `free` of 64 bytes | 6.8 | 14 to 20 |
| The same, wrapped, counting blocks and bytes | 9.0 | 17 to 20 |
| The thread's CPU time, `CLOCK_THREAD_CPUTIME_ID` | 451 | none |

**Contended**, every thread adding at once, ns an add:

| Threads | 1 | 2 | 4 | 8 | 16 | 32 |
|---|---|---|---|---|---|---|
| One shared word | 1.5 | 8.2 | 18.7 | 40.7 | 129 | 429 |
| The same, earlier run | 1.5 | 11.3 | 21.9 | 40.5 | 133 | 438 |
| A cache line for each thread | 1.5 | 1.5 | 1.5 | 1.5 | 1.5 | 1.7 |
| One mutex | 3.4 | 20 | 40 | 106 | 221 | 487 |

The step at 16 is where threads reach the processor's second group of cores.

**Inside a hot loop**, 10 000 rows in chunks of 200, µs for the whole loop. The loop was kept from vectorising; one that does vectorise would lose that too to a count for each row.

| Added | Linux | Web |
|---|---|---|
| Nothing | 4.1 | 16.5 |
| A plain or atomic add a chunk | 4.1 | 16.3 |
| `core_api->atomic_add` a chunk | 4.0 | 19.7 |
| A clock read a chunk | 4.4 | 22.4 |
| A plain add a row | 4.2 | 17.9 |
| An atomic add a row | 21.3 | 17.8 |
| **A clock read a row** | **182** | **1133** |

### The clocks

| Platform | What `core_api->get_time` reads | Step | Cost |
|---|---|---|---|
| Linux | `CLOCK_MONOTONIC`, `core/builtin/posix/time.c:16`, with no system call | 10 to 30 ns, the read itself | 18 to 20 ns, **measured** |
| Web, Chromium | `performance.now()`, `core/builtin/web/core.js:50-52` | **100 µs; 5 µs isolated, measured** | 113 ns, **measured** |
| Web, Firefox | the same | 1 ms by the [preference's](https://github.com/mozilla-firefox/firefox/blob/main/modules/libpref/init/StaticPrefList.yaml) default; [20 µs](https://github.com/mozilla-firefox/firefox/blob/main/toolkit/components/resistfingerprinting/nsRFPService.cpp) isolated; not run | not measured |
| Web, Safari | the same | 1 ms; 20 µs isolated ([source](https://github.com/WebKit/WebKit/blob/main/Source/WebCore/page/Performance.cpp)); not run | not measured |
| Windows | `QueryPerformanceCounter`, `core/builtin/windows/time.c:16-20` | 100 ns where the counter runs at 10 MHz, as newer Windows fixes it ([Microsoft](https://learn.microsoft.com/en-us/windows/win32/sysinfo/acquiring-high-resolution-time-stamps)) | Tens to hundreds of cycles over the processor's own counter; 0.8 to 1 µs on a machine without a usable one; not measured |
| macOS, iOS | `CLOCK_UPTIME_RAW`, as Apple's `CLOCK_MONOTONIC` steps by microseconds, `posix/time.c:11-14` | Tens of ns, by that comment | not measured |
| Android | `CLOCK_MONOTONIC`, through the vDSO where the kernel has it ([bionic](https://android.googlesource.com/platform/bionic/+/refs/heads/main/libc/bionic/vdso.cpp)) | not measured | not measured |

The [specification](https://www.w3.org/TR/hr-time-3/) sets the browsers' floor, 100 µs or 5 µs isolated, "or a higher implementation-defined value". cog's web build does not need an isolated page, so a game cannot count on the finer step.

A coarse clock still gives a right mean: a phase of 10 µs reads 0 most times and 100 µs one time in ten. It gives no usable least, most or single frame.

### Against a frame of `bench/sprites`

`bench/sprites`' scenario in four builds of the same tree. **A** counts nothing. **B** keeps the counters of section 2: draws, passes, bindings, uploads, bytes, chunks, commands, rows, allocations and their bytes, job items and batches. **C** is B with 11 clock reads a frame. **D** is C with an atomic add for each chunk, entity and row in the hot loops, 22 295 a frame at 10 000 sprites, and a clock pair round each draw.

Median frame time, ms: least / median / most over 4 runs of 600 frames, the builds taking turns.

| Build | Sprites | A | B | C | D |
|---|---|---|---|---|---|
| Linux, one thread, one core | 100 | .059/.060/.061 | .058/.060/.067 | .057/.059/.061 | .060/.061/.063 |
| | 1000 | .232/.233/.238 | .230/.238/.243 | .227/.230/.241 | .233/.234/.236 |
| | 10 000 | **2.01/2.02/2.04** | **2.01/2.03/2.14** | **1.99/1.99/2.01** | **2.02/2.03/2.04** |
| Linux, threads, any core | 10 000 | 2.07/2.16/2.24 | 2.09/2.26/2.90 | 2.24/2.34/2.87 | 2.13/2.21/2.36 |
| Web, isolated page | 100 | .135/.138/.145 | .140/.140/.145 | .135/.140/.140 | .135/.140/.140 |
| | 1000 | .53/.54/.58 | .55/.76/.86 | .54/.68/.83 | .54/.55/.56 |
| | 10 000 | 4.58/6.15/7.08 | 4.68/5.57/6.86 | 4.63/4.67/4.69 | 4.59/5.03/6.44 |

- **On one core the cost is within the spread:** the medians lie between 1.4 % under A's and 0.4 % over it. An earlier set of 5 runs said the same: 2.028, 2.035, 2.006 and 2.034 ms.
- **By sums,** B at 10 000 sprites is 4 to 5 µs, 0.2 % of the frame, most of it allocations and stamps. C adds 0.2 µs. On the web 11 reads are 1.2 µs, against a frame of 4.6 ms.
- **With threads, and on the web, runs differ more than builds.** Those rows show no cost and cannot rule out one of a few per cent. The builds' fastest single frames on the web agree, 3.2 to 3.3 ms in all four.
- **D's 22 295 atomic adds are uncontended.** From many job threads on one word they would cost what the contended table says: split over 8 threads, about 0.11 ms of each thread's time, where one thread alone takes 0.03 ms for all of them.

What those frames hold, from B and C:

| A frame of | 100 | 1000 | 10 000 |
|---|---|---|---|
| Draws, passes, batches | 1, 1, 1 | 1, 1, 1 | 1, 1, 1 |
| Buffer writes, KiB | 3, 8 | 24, 70 | 236, 688 |
| Chunks walked, stamped | 19, 13 | 139, 94 | 1370, 925 |
| Commands, rows | 4, 8 | 34, 75 | 334, 750 |
| Allocations, KiB | 14, 9 | 56, 73 | 480, 1182 |
| Update, µs | 10 | 73 | 700 |
| Render callback, µs | 30 | 137 | 1303 |
| Submit and present, offscreen, µs | 30 | 35 | 62 |
| Uploads' queue, µs | 1.2 | 1.4 | 1.6 |

Counts are means over the frames, rounded; times are the one-thread build's.

**Size on the web:** the bench's `game.wasm` is 825 KB. B adds 1.7 KB, the bench's own printing among it, C 0.2 KB more, and D 1.3 KB more.

### Ways to keep them always

Facts, for the tickets that decide:

- **Main thread only,** as gfx's encoding, scene's and ui's are: a plain variable.
- **Any thread, seldom,** a few hundred a frame, as allocations, commands and job items are: one relaxed atomic. At 480 allocations a frame it is under 1 µs.
- **Any thread, inside parallel loops:** a count for each chunk or item, added once at its end; or a word for each thread, summed on reading. Recommended over a shared word for each row, which no count here needs: every total in section 2 is known by the chunk or the call.
- **Counted on demand:** an atlas's room, living entities, GPU bytes. Nothing in a frame, and a walk when read, which has to happen while no update changes them.

## 4. What the benches count today

Both print a table and check nothing.

| Number | `bench/sprites` | `bench/ui` | Would an api replace it? |
|---|---|---|---|
| Calls into cog an update, mean and most | `CALL` round every call, `bench.h:18-20` | the same, `bench.c:52-53` | No. They are the bench's own call sites, and are compared with Go's through cgo |
| Update's time | `timespec_get` round it, `bench.c:53-60` | `ui_api->update` alone, `bench.c:88-95` | The whole update's, yes; `ui_api->update`'s only if ui times itself |
| A frame's time | A run of `test_step`, over 240 frames, `bench.c:81-87` | the same, less its own probing, `bench.c:223-232` | Yes, if frames under `cog_test_run` are measured too, by the real clock |
| Layout alone | – | `layout.c`, through ui's private header, with a stand-in for gfx's text measures | No, unless ui times its layout; never the stood-in part |
| Entities and bytes uploaded | – | `uploads.c:11-30`, through scene's private header | **Yes,** and the bench would then need no private header of scene's |

- `bench/sprites` also runs v0.1.0's library, which has no such api, so its harness has to keep a way that works on both.
- The clock is `timespec_get(TIME_UTC)`, the wall clock, which can be set while a bench runs. `core_api->get_time` cannot.
- Frames there are offscreen and unpaced, and one step waits for its updates, so the time is work alone, with the wake of a worker in it.

## 5. What a game can measure from outside

A game wraps an api by registering a constructor under its name, composed after the builtin it wraps. **Tested** for the rows marked so, with a program over the public headers alone.

| By wrapping | It gets | Tested |
|---|---|---|
| `core_api`'s `alloc`, `realloc`, `free` | Allocations, and live bytes by the allocator's block size; the arenas' blocks too. Composed right after core, so that none is missed | yes |
| `core_api->job_run` | Every item's time and thread, by wrapping its function; the update's too, since it is a job, and how long it waited to start: 0.01 ms with a worker ready | yes |
| `core_api->vlog` | Every line, `docs/architecture.md:120` | no |
| `gfx_api->acquire_window`, `present_window` | Their times, since the loop calls them through the registry, `loop.c:41-72` | yes |
| `gfx_api`'s draws, passes, creates and updates | Counts and bytes, scene's and ui's among them, which reach gfx the same way | draws and passes |
| `scene_api`, `ui_api`, `ecs_api` | Each call's time | no |
| `platform_api->on_update`, `on_render` | The callbacks' times, or simply inside its own | yes |
| A plugin's `frame` and `between_updates` | The frame's start, and the render's end | yes |

What it cannot get:

- **gfx:** draws refused or not ready told from those encoded; bind groups, uniform memory and mips; atlas pages and glyph uploads; when a pipeline's compile ends and how long it took; submit told from present.
- **ecs:** chunks walked and stamped; anything read through the inline readers, `docs/architecture.md:118`.
- **scene and ui:** batches, culling, the mirror's uploads, elements laid out.
- **audio:** the mix's time.
- **core and platform:** workers' idle time; the main thread's sleep, but by guessing from the gaps; an item's time apart from the items it ran while waiting.
- **Memory** outside `core_api->alloc`, wgpu-native's first.

And what it costs the game:

- **A wrapper is tied to the header it was built with.** It reports no higher a version than its own, so it hides newer functions from everyone after it, and it cannot wrap another major (`docs/architecture.md:110`).
- **It needs a function pointer in C.** From another language each wrapped call crosses the binding, on any thread.
- **On the web** each wrapped call is an indirect call more.

## How it was measured

- **Machine:** AMD Ryzen 9 7950X3D, 16 cores and 32 threads in two groups with 96 MB and 32 MB of cache; Linux 7.0.0-56, clock source `tsc`, governor `powersave`; GeForce RTX 4070 SUPER. Zig 0.17.1.
- **Load:** other agents built on it. The final set, 09:36 to 09:41, waited before each run until `vmstat` showed 95 % idle or more, and ran again where it was below 90 % after; that happened once. The load average was still 7 to 26, falling from builds before.
- **Builds:** `zig build -Doptimize=ReleaseFast`, the same with `-Dsingle-thread`, and `-Doptimize=ReleaseSmall -Dtarget=wasm32-wasi`, each of the four variants, in a copy from `git archive`. The programs: `zig cc -O3 -std=c23`, and `-Oz` for the web.
- **The bench** was `bench/sprites`' C scenario with its own `main`: 100, 1000 and 10 000 sprites, 600 frames each, offscreen under `cog_test_run`, the median taken for each run. The one-thread build ran under `taskset -c 4`.
- **The web:** Playwright's Chromium 160.0.8195.19, headed under Xvfb, with SwiftShader in place of a GPU, on a page served with the isolation headers; the 100 µs step was read on one without them.
- **Small operations:** loops of the one operation, 7 repeats, the empty loop's time given apart and not taken off. Contended adds: threads pinned, 5 repeats.
- **The timelines** of section 1: a program that wraps `core_api->job_run` and gfx's acquire and present, on Xvfb, and on mutter 46.2 with `--headless --virtual-monitor 1280x1024@60`, both with Mesa's lavapipe.

**Not measured:**

- Windows, macOS, iOS, Android, Firefox and Safari. Their rows above are from documents and sources.
- Where the wait for a real display falls on any driver. The monitor was a virtual one, and the GPU there a software one.
- A browser with a real GPU, whose acquire and submit will differ from SwiftShader's.
- Which adapter the offscreen bench took: it was not logged, and is assumed to be the GeForce. The four builds took the same one.
