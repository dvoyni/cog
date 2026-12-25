# Profilers, GPU timestamps, and what other engines show

Research for [#2063](https://github.com/dvoyni/cog/issues/2063), under the map [#2062](https://github.com/dvoyni/cog/issues/2062). It gives facts and trade-offs and decides nothing; a line that recommends says so. cog's own code is [#2064](https://github.com/dvoyni/cog/issues/2064)'s; it is read here only where a profiler's view depends on it. Written 2026-12-25 on `1420a582`.

A claim marked **measured** was run on one Linux machine (Ryzen 9 7950X3D, GeForce RTX 4070 SUPER with driver 620.73.04, and the CPU's own Radeon under RADV); the commands are at the end. Source versions are listed under [Sources](#sources).

## Summary

1. **With nothing added, a profiler shows a cog game's threads and functions, not a frame's parts.** cog names no thread, gives no GPU object or pass a label, and its release libraries are stripped of local names. So sampled time falls on addresses, and GPU passes have no names in any tool.
2. **The systems' own hooks are C, need nothing shipped, and cost a check while no one listens:** `os_signpost` on Apple, `ATrace` on Android, ETW on Windows, `console.timeStamp` or `performance.measure` in a browser. Desktop Linux has no equivalent that profilers read as named spans.
3. **Tracy and Perfetto have C apis over C++ libraries.** On Linux in ReleaseFast Tracy adds 266 KB cut down and 590 KB whole, Perfetto 1.14 MB. Neither is for the web: Tracy does not compile for `wasm32-wasi`.
4. **Tracy built the default way keeps every zone in memory until a profiler connects.** `TRACY_ON_DEMAND` stops that, and a zone then costs 1.5 to 4 ns with none connected.
5. **A Chrome trace file is the cheapest thing to write:** 18 lines of C, 1.6 KB natively, 0.4 KB on the web where `snprintf` is already linked. Perfetto's page opens it, and Tracy imports it.
6. **wgpu-native has pass timestamps on all four of its backends**, and finer ones on all but Apple's GPUs. Asking for the feature showed no cost above noise, nor did writing and reading 8 passes a frame. Results came one frame later without a stall.
7. **Browsers coarsen differently, and Safari is about to be much coarser:** Chrome to 65.5 µs, Firefox 162 not at all, and WebKit since 2026-12-15 to 1 ms.
8. **On phones only whole passes can be timed, and passes overlap,** so their times do not add up to the frame's.
9. **GPU memory cannot be read through the wgpu-native cog pins.** Its C api counts objects, not bytes. Metal alone tells it, through the device pointer our fork exposes. Browsers tell nothing. Counting what cog itself creates is the only number for every platform.
10. **Engines agree on the numbers and not on the averaging.** All show frame time, draws and memory. Unity and Unreal leave most of it out of a shipped game, Godot returns 0 for part of it, and sokol always counts.

**What would trip a design up:** wgpu-native's Debug flag, the only way to get pass names into Vulkan tools, also makes DX12's FXC compiler skip optimisation. It must not be set for profiling on Windows.

## 1. The profilers on each platform

### With nothing added

What stands between a profiler and a readable cog game today:

- **Function names.** `build.zig` sets `.strip = !debug` for cog's libraries, and its `check-vendor` step notes that "only Debug's unstripped library keeps local names". A release library keeps only its external symbols. A game's own functions keep their names if the game's build keeps them.
- **Thread names.** Nothing under `src/` calls `pthread_setname_np` or `SetThreadDescription`, so job threads are shown by number or by the program's name.
- **GPU names.** No WebGPU descriptor cog fills in C sets `label`, and it opens no debug group. `src/gfx/builtin/web/webgpu.js` does pass labels on.

| Tool | Platform | Shows with nothing added | Needs for a frame's parts by name |
|---|---|---|---|
| [`perf`](https://perfwiki.github.io/main/), and viewers such as [samply](https://github.com/mstange/samply) | Linux | Sampled functions by thread | No hook for named spans; a file or Tracy or Perfetto beside it |
| [Tracy](https://github.com/wolfpld/tracy) | Windows, Linux, Android, macOS, iOS | Nothing: its client must be in the game | Zones |
| [Perfetto](https://perfetto.dev) | Android; Linux with its own daemon | Android: scheduling, CPU frequency, the system's frame events, GPU counters where the vendor supplies them | `ATrace`, or its SDK |
| [Instruments](https://developer.apple.com/documentation/xcode/analyzing-the-performance-of-your-metal-app) | macOS, iOS | Game Performance template: threads, system calls and Metal's trace | `os_signpost`, and labels on Metal's encoders |
| [Windows Performance Analyzer](https://learn.microsoft.com/en-us/windows-hardware/test/wpt/windows-performance-analyzer) | Windows | Any ETW recording: the kernel's scheduling and samples | An ETW provider |
| [PIX timing captures](https://devblogs.microsoft.com/pix/timing-captures-new/) | Windows, DX12 | CPU samples, context switches, file access, GPU timings; function names need the PDB | PIX events, and labels on passes |
| [Android GPU Inspector](https://developer.android.com/agi/sys-trace/system-profiler) | Android | Scheduling, GPU counters, Vulkan calls; built on Perfetto | `ATrace` |
| Chrome's Performance panel | Web | Sampled wasm functions, frames and GPU activity | `performance.measure` or `console.timeStamp` |
| Firefox Profiler | Web | The same, plus its own markers | `performance.measure` |
| [Safari's Timelines](https://webkit.org/web-inspector/timelines-tab/) | Web | Sampled call trees | `console.timeStamp`, drawn as a line in the overview |

On Android a release game must also allow it: `<profileable android:shell="true"/>` in the manifest. Without it `simpleperf`, Perfetto's profilers and, up to Android 11, `Trace` work only on a debuggable app, which Android says is not useful for accurate timing. The element is "designed to be usable in release" ([profileable](https://developer.android.com/guide/topics/manifest/profileable-element)). Nothing under `tools/` or Android's sources here mentions it.

### Each hook

| Hook | Api | Licence | With no profiler attached | Adds to a build |
|---|---|---|---|---|
| `os_signpost` | C, `<os/signpost.h>`, macOS 10.14 and iOS 12 | The system's | [`os_signpost_enabled`](https://developer.apple.com/documentation/os/os_signpost_enabled) tells whether anyone listens; not timed here | Nothing shipped |
| `ATrace_*` | C, `<android/trace.h>`; sections from [API 23](https://developer.android.com/ndk/reference/group/tracing), async sections and counters from 29 | The system's | `ATrace_isEnabled`; not timed here | Nothing shipped |
| ETW | C: `EventRegister`, `EventEnabled`, `EventWrite` | The system's | [Written only if a consumer listens](https://learn.microsoft.com/en-us/windows/win32/api/traceloggingprovider/nf-traceloggingprovider-traceloggingwrite) | **Measured:** the test program's file did not grow |
| PIX events | C++ macros in `pix3.h`; the DLL exports C functions for GPU events | MIT | Checks whether a tool enabled its ETW provider | `WinPixEventRuntime.dll`: 58 KB beside the game (x64) |
| Tracy | C, `TracyC.h`, over a C++11 client | 3-clause BSD | On demand: 1.5 to 4.1 ns a zone. By default it records | 266 KB cut down, 590 KB whole |
| Perfetto SDK | C, `perfetto_c.h`, or C++17 | Apache 2.0 | Below 0.2 ns a slice, too little to measure well | 1.14 MB |
| `console.timeStamp` | JavaScript | The browser's | 40 to 45 ns in Chrome, 2.1 µs in Firefox | 40 bytes gzipped of wasm for two imports, plus the JavaScript |
| `performance.measure` | JavaScript | The browser's | 0.4 µs in both; 1.1 to 1.2 µs with DevTools' `detail`. Entries pile up until cleared | The same |

Numbers without a link are **measured**.

**What the C++ ones need.**

- **Tracy.** `TracyClient.cpp`, cut down and compiled with `-fno-exceptions -fno-rtti`, still needs `operator delete`, `std::mutex`, `std::condition_variable`, `std::chrono`, `std::thread` and `__cxa_thread_atexit`. So a game that turns it on links libc++, libstdc++ or MSVC's runtime. The sizes above include libc++, linked statically.
- **Perfetto.** The C SDK is one header of 359 KB and one C++ file of 12.5 MB, whose object needs 85 C++ runtime symbols. Its in-process mode records inside the game; the system mode needs the `traced` daemon, which Android has had since 9 ([SDK docs](https://github.com/google/perfetto/blob/v60.0/docs/instrumentation/tracing-sdk.md)). For Android alone, Perfetto advises `ATrace` where it suffices.
- **PIX.** The published DLL exports plain C functions for command lists, `PIXBeginEventOnCommandList` and its like, which C can load and call without `pix3.h`. The CPU's own, `PIXBeginEventOnThread`, is in the repository's newer `.def` files but not in the NuGet package of 2024-03-08, so CPU spans from C need either a DLL built from source or ETW. SDL takes the same road: its debug groups on Direct3D 12 [need `WinPixEventRuntime.dll`](https://github.com/libsdl-org/SDL/blob/40b2577e68fef72d3b5f6d0ae6c60811c10897c7/include/SDL3/SDL_gpu.h#L3958).

**Tracy's default is a trap for a shipped game.** It listens on every network interface and announces itself by broadcast, and starts recording before `main`. Its manual says events are "stored in the system memory until a server connection is made", up to "a couple of gigabytes". **Measured:** 10 million zones with nobody connected took 1.26 GB and 54 ns each. `TRACY_ON_DEMAND`, `TRACY_ONLY_LOCALHOST` and `TRACY_NO_BROADCAST` are the switches ([manual](https://github.com/wolfpld/tracy/blob/v0.15.1/manual/tracy.tex)).

**Tracy already reads wgpu-native's timestamps.** `TracyWebGPU.hpp` supports Dawn and wgpu-native at pass granularity. It is C++. From C, `TracyC.h` has the low-level calls, `___tracy_emit_gpu_zone_begin_alloc` and `___tracy_emit_gpu_time`, and the caller does the queries.

**In a browser** both calls take explicit start and end times, so spans can be recorded in wasm and handed over in one call a frame. Chrome draws them on a track of their own when `performance.measure`'s `detail.devtools` names one, and calls `console.timeStamp` suitable for "hot paths and production builds" ([Chrome](https://developer.chrome.com/docs/devtools/performance/extension)). Firefox's 2.1 µs for the latter argues against calling it per part there.

### Names on GPU passes

What wgpu-native does with a pass's `label` and with debug groups, read from its source:

| Backend | Label reaches a tool | Condition |
|---|---|---|
| Metal | Yes, `setLabel` and `pushDebugGroup` | None |
| DX12 | Yes, `BeginEvent` and `SetName`, which PIX and RenderDoc read | None |
| GL | Yes, `glPushDebugGroup` | Where the driver supports it and is not a Mali |
| Vulkan | Yes, through `VK_EXT_debug_utils` | Only with `WGPUInstanceFlag_Debug` |

cog creates its instance with no extras, or on Android with extras whose `flags` are 0. A release wgpu-native then has the flag off, so labels alone would name passes everywhere but Vulkan.

The flag does more than names. On DX12, FXC gets `D3DCOMPILE_SKIP_OPTIMIZATION` (`dx12/shader_compilation.rs`), so shaders run slower than the game's. On Vulkan it adds debug info to SPIR-V and a message callback; **measured** on NVIDIA, a frame's CPU time did not change.

Firefox drops labels before the driver unless `dom.webgpu.hal-labels` is set.

## 2. Files a profiler opens

| Format | Opened by | To write one |
|---|---|---|
| [Chrome trace events](https://docs.google.com/document/d/1CvAClvFfyA5R-PhYUmn5OOQtYMH4h6I0nSsKchNAySU/preview), JSON | Perfetto's page, `chrome://tracing`, Tracy through `tracy-import-chrome` | Text, one object an event |
| [Perfetto's own](https://github.com/google/perfetto/blob/v60.0/docs/reference/synthetic-track-event.md), protobuf | Perfetto's page | A varint writer and nested messages; smaller files; not written here |
| [Firefox Profiler](https://github.com/google/perfetto/blob/v60.0/docs/getting-started/other-formats.md), JSON | Firefox Profiler and Perfetto's page | Tables of strings and stacks; more than the first |
| Tracy's own | Tracy | Tied to its version; written by its tools |

A Chrome trace is an array of objects with `ph` (the kind), `pid`, `tid`, `ts` in microseconds and `name`. Four kinds cover a frame: `X` a span with `dur`, `C` a counter, `M` a thread's name, `i` an instant. Perfetto requires spans on one thread to nest, and moves those that overlap to a track of their own ([other formats](https://github.com/google/perfetto/blob/v60.0/docs/getting-started/other-formats.md)). GPU passes that overlap would hit that; giving them a `tid` of their own keeps them off the CPU's tracks.

**Measured**, a writer of 18 dense lines, with spans, thread names, a fixed buffer claimed by an atomic counter, and a write at the end:

| | Size added |
|---|---|
| x86_64 Linux, ReleaseFast's `-O3`, over a program that already uses `snprintf` | 1.6 KB |
| `wasm32-wasi`, ReleaseSmall's `-Os`, over one that uses `snprintf` | 441 bytes, 272 gzipped |
| The same, where nothing else uses `snprintf` | 19.8 KB, 8.7 KB gzipped, almost all of it `snprintf` with floats |

A game that formats no floats would want its own number formatting. The web cannot write the file itself: the page has to offer it as a download, or MCP's answer has to carry it.

A span switched off, two relaxed atomic loads, cost 0.3 ns. A recorded one cost 110 to 120 ns, two clock reads and a 32-byte write, including the first touch of its memory.

The names in this writer are not escaped. A real one must escape quotes, backslashes and control characters.

**The web's clock is coarse for this.** `performance.now()` steps by 100 µs, or 5 µs on a cross-origin isolated page ([MDN](https://developer.mozilla.org/en-US/docs/Web/API/Performance/now)). **Measured:** Chrome 159 gave 100 and 5 µs, Firefox 162 gave 1 ms and 20 µs. So a part shorter than that has no time in one frame; only sums over many frames say anything. The host page decides isolation, through two headers.

## 3. GPU timestamps

### wgpu-native, at `v29.0.1.1-cog.4`

The standard way is `timestampWrites` on a pass, with the feature `WGPUFeatureName_TimestampQuery`. Two native features go further: `TimestampQueryInsideEncoders`, between passes, and `TimestampQueryInsidePasses`, between draws.

| Backend | Pass boundaries | Between draws | Condition, from the source |
|---|---|---|---|
| Vulkan | Yes | Yes | The queue's `timestampValidBits` is 36 or more |
| DX12 | Yes | Yes | None: always offered |
| Metal | Yes | Not on Apple's GPUs | macOS 11 or iOS 14, and `supportsCounterSampling(atStageBoundary)` |
| GL | Yes | Yes | `GL_ARB_timer_query`, so desktop GL and not GLES |

**Measured** on this machine: all three features on NVIDIA Vulkan, Radeon Vulkan, llvmpipe Vulkan and NVIDIA GL. Metal and DX12 were read, not run.

- **Units.** Values are ticks. Multiply a difference by `wgpuQueueGetTimestampPeriod`: 1.0 on NVIDIA, 10.0 on the Radeon. On Metal it is not asked of the device but assumed: 83.333 for Intel's GPUs, 1.0 for the rest. The flag `WGPUInstanceFlag_AutomaticTimestampNormalization` converts on the GPU instead, with a compute shader; multiplying on the CPU avoids it.
- **What a pass's time holds.** On Vulkan both ends are written at `BOTTOM_OF_PIPE`, so the start is when everything before the pass has finished. On Metal it runs from the start of the vertex stage to the end of the fragment stage.
- **Odd values.** The WebGPU spec calls values implementation-defined, says counters may reset, and that a negative difference is to be thrown away ([timestamps](https://www.w3.org/TR/webgpu/#timestamp)). A reader needs that check.

### Browsers

| Browser | Has it | Step | Source |
|---|---|---|---|
| Chrome | ChromeOS, macOS and Windows from 121; Linux from 144 on Intel Gen12 and later | 65.536 µs: the low 16 bits are cleared. Its docs say "100 microseconds" | [compat data](https://github.com/mdn/browser-compat-data/blob/main/api/GPUSupportedFeatures.json), Dawn's `kTimestampQuantizationMask`, [Chrome](https://developer.chrome.com/docs/web-platform/webgpu/developer-features) |
| Chrome with `chrome://flags/#enable-webgpu-developer-features` | Yes | Not coarsened | Chromium's `webgpu_decoder_impl.cc` |
| Firefox | Yes in 162, though compat data still says no. WebGPU itself is on by default on Windows and Apple silicon | Not coarsened: **measured**, differences in steps of 32 ns | `dom/webgpu/Adapter.cpp` |
| Safari | From 26, macOS and iOS | 1 ms, with a random offset for each device, since [e994fceec](https://github.com/WebKit/WebKit/commit/e994fceec) of 2026-12-15; before it, none was found | WebKit's `Device.h`, `Device.mm` |

- The spec asks every browser to coarsen, and isolating the page does not lift it on the GPU's timeline.
- At 1 ms Safari's passes will mostly read 0 or 1 ms in one frame. An average over many frames still approaches the truth, since real start times drift against the step. That is reasoning, not a test.
- Which Safari release first carries the change is not known.
- Chrome on Android: Dawn's Vulkan code offers the feature wherever `timestampComputeAndGraphics` is set, but compat data's note does not list Android. Treat it as unknown.
- Browsers have pass boundaries only. Chrome has an experimental feature for more, behind its unsafe flags.

### Tile-based phones

A tiler runs all of a pass's vertices, then its tiles, and overlaps one pass's vertices with an earlier pass's tiles.

- **Inside a pass, timestamps mean little.** Khronos' own text: comparing them "may not be meaningful, likely either resulting in the elapsed time for a single tile or a near zero value" ([VK_QCOM_elapsed_timer_query](https://docs.vulkan.org/features/latest/features/proposals/VK_QCOM_elapsed_timer_query.html)). wgpu says the feature is "generally not available on tile-based rasterization GPUs". Its Vulkan backend still offers it wherever the queue has timestamps, so a phone may accept it and give wrong numbers.
- **Apple's GPUs refuse it,** sampling only at stage boundaries, since they process fragments after all of a pass's primitives ([Apple](https://developer.apple.com/documentation/metal/sampling-gpu-data-into-counter-sample-buffers)).
- **Whole passes work but overlap.** Their sum can exceed the frame. Unity warns that on such GPUs the reported GPU time "might be larger than the reported frame time", since gaps between phases are counted ([Unity](https://docs.unity3d.com/6000.3/Documentation/Manual/frame-timing-manager.html)). First start to last end is the safer number for a frame.

No phone was measured.

### Reading back without a stall

The path is `timestampWrites`, then `wgpuCommandEncoderResolveQuerySet` into a buffer at an offset that is a multiple of 256, a copy into a mappable buffer, and `wgpuBufferMapAsync`. A buffer cannot be used by the GPU while mapped, so a few take turns. A frame that finds none free skips its measurement instead of waiting.

- **Measured** with four buffers and frames 4 ms apart: results came 1 frame later on all four adapters, 399 reads, none skipped. Unity reads its GPU times three frames late and reports four.
- On GL without query buffers, wgpu-native's resolve reads each query with `glGetQueryObject`, which waits for the GPU inside the submit. cog asks for Vulkan alone on Android, so only a desktop can end up on GL.
- A query set holds at most 4096 timestamps, so 2048 passes.

### What asking for it costs

- **On a native device, nothing in wgpu-native's code** depends on the feature but the checks that allow its calls. The normaliser's shader is built only with its flag.
- **Measured**, 8 passes of 200 draws a frame, 400 frames, CPU time of recording and submitting on NVIDIA Vulkan, medians of three runs:

| | Run 1 | Run 2 | Run 3 |
|---|---|---|---|
| Feature not asked for | 157 µs | 157 µs | 132 µs |
| Asked for, unused | 156 µs | 121 µs | 138 µs |
| 16 timestamps written and read back | 172 µs | 131 µs | 138 µs |

The runs differ from each other by more than the rows do. The GPU's own cost was not measured. On a tiler, splitting work into more passes only to time it would cost real bandwidth.

- **In a browser** the feature adds a compute pass to each resolve, in Chrome to convert and coarsen and in Safari to coarsen.
- **It can only be asked for as the device is made.** Turning it on later means a new device, or asking always where the adapter has it.
- **On the web cog's own `webgpu.js` needs more code:** it has no query sets, resolve or `timestampWrites`, and those bytes are every web game's unless they are left out by some means.

## 4. GPU memory

| Source | What it tells | Reachable from cog |
|---|---|---|
| `wgpuGenerateReport` | How many objects of each kind are alive, and the size of wgpu's own record of one. No GPU bytes | Yes |
| wgpu-core's allocator report: allocated and reserved bytes, each allocation's name | Vulkan and DX12 only | No: wgpu-native exports no function for it |
| wgpu-core's counters: buffer and texture memory | Reads 0 unless compiled with its `counters` feature | No: neither compiled in nor exported |
| [`MTLDevice.currentAllocatedSize`](https://developer.apple.com/documentation/metal/mtldevice/currentallocatedsize) | Bytes the device uses for all its resources | Yes, through `wgpuDeviceGetNativeMetalDevice` |
| [`IDXGIAdapter3::QueryVideoMemoryInfo`](https://learn.microsoft.com/en-us/windows/win32/api/dxgi1_4/nf-dxgi1_4-idxgiadapter3-queryvideomemoryinfo) | The process's usage and budget | Without wgpu-native, by finding the same adapter through DXGI |
| `VK_EXT_memory_budget` | Usage and budget of each heap | No: wgpu uses it inside, and exports no Vulkan handle |
| Browsers | Nothing in WebGPU. Chrome's developer flag adds the heaps' sizes, not their use | No |

- **The allocator report is the short road to real bytes on Vulkan and DX12:** `device_generate_allocator_report` exists in the wgpu-core our fork builds on, so exporting it is an addition to the fork's C api alone. Metal and GL give none.
- **Counting cog's own buffers and textures** from their descriptors works on every platform. It misses padding, the window's textures and what wgpu keeps for uploads.
- **The game's own memory on the web** is its wasm memory's size, which cog can always read. `performance.measureUserAgentSpecificMemory` needs an isolated page and is experimental ([MDN](https://developer.mozilla.org/en-US/docs/Web/API/Performance/measureUserAgentSpecificMemory)); `performance.memory` is not a standard and was present in Chrome alone.

## 5. What other engines show

| | Numbers | Averaged | Shown | In a shipped game |
|---|---|---|---|---|
| **Unity** | [Statistics window](https://docs.unity3d.com/6000.3/Documentation/Manual/RenderingStatistics.html): FPS, main and render thread's time, batches, saved by batching, SetPass calls, triangles, vertices. `FrameTimingManager`: CPU and GPU time a frame | The timing api gives raw frames, four late | An editor window; the profiler; an api | [Timings only with a player setting](https://docs.unity3d.com/6000.3/Documentation/Manual/frame-timing-manager-get-timing-data.html). [Markers compile out](https://docs.unity3d.com/6000.3/Documentation/Manual/profiler-adding-information-code-intro.html) |
| **Godot** | 60 monitors: FPS, process and physics time, static memory, objects, draws, primitives, video, texture and buffer memory | FPS is frames in the last second. Process times are **the worst in that second** | The editor's debugger; `Performance.get_monitor`; `--print-fps` | Some monitors [return 0 in release](https://github.com/godotengine/godot/blob/1d0a6fe97e8e19781f4915dafa6f745f795ce73e/doc/classes/Performance.xml#L9) |
| **Unreal** | [`stat unit`](https://dev.epicgames.com/documentation/en-us/unreal-engine/stat-commands-in-unreal-engine): Frame, Game, Draw, GPU, RHIT, DynRes. Many groups beside it | Filtered; `stat raw` shows it unfiltered | Over the picture; Unreal Insights; CSV files | [Shipping strips stats and profiling tools](https://dev.epicgames.com/documentation/en-us/unreal-engine/build-configurations-reference-for-unreal-engine), and Test keeps some |
| **Bevy** | Frame time, FPS, frame count, entities, CPU and memory of the system; GPU time a pass | Keeps a history for a mean, and an exponential average for display | A plugin that logs, an FPS overlay redrawn every 100 ms, Tracy, Chrome trace | What the game adds; spans only with the cargo feature `trace` |
| **sokol** | Passes, draws, pipelines, bindings, uniforms and their bytes, resources made and destroyed, and each backend's own calls. No GPU time | Not averaged: this frame and the last. Frame time apart, an exponential average with α 0.025 that resets on a jump over 4 ms | `sokol_gfx_imgui.h`'s window | Always compiled in, on by default, behind one `if` a count |
| **SDL** | Nothing of its own in the GPU api: debug groups and labels, no timestamps, no stats | | | |

Details worth carrying over:

- **Godot shows the worst, not the mean.** A mean of 60 frames hides one frame of 50 ms among good ones; the maximum shows it.
- **Bevy takes pass times as cog would.** Its render diagnostics write timestamps in its passes, copy to a mappable buffer, map it asynchronously and reuse buffers that came back, through wgpu as here.
- **Godot's GPU times are asked for,** a viewport at a time, with `viewport_set_measure_render_time`, and read 0 until then. It also warns that a GPU held back by a frame cap lowers its clock, so its times grow.
- **sokol is the nearest in kind,** a C library with no build system of its own. Its answer to cost is a flag, not a build option.

## What this suggests to the later tickets

Recommendations, for the owner to take or leave:

1. The smallest useful set is a frame's CPU time with its worst beside its mean, draws, passes, and the bytes of what cog created. Every platform has it and it needs no profiler.
2. For timed parts, one pair of begin and end calls whose target is chosen outside cog's core fits the facts best. Every hook in section 1 takes a name at the start and an end, and none suits all six platforms. A Chrome trace file works on all of them with the least code.
3. Tracy and Perfetto fit better as something a game connects than as something cog's libraries carry, for their size and their C++ runtime.
4. GPU time by pass is feasible everywhere, with an answer of "not available" for the devices without it, and with the web's step told beside the number.
5. Labels on passes and names on threads are cheap and useful to every tool above, whatever else is chosen.

## Not verified

- Nothing was run on Windows, macOS, iOS or Android. What is said of Metal, DX12, phones and those systems' hooks comes from source and documentation.
- Chrome's timestamps were read from source, not run: no adapter was given to it on this machine, headless or in a virtual display. Safari was not run.
- The cost of `os_signpost` and `ATrace` with no one listening is not stated by their documentation, and was not measured.
- `perf` was not tried on a cog game: this machine forbids it to users (`perf_event_paranoid` is 4). What a release build shows by name was read from `build.zig`.
- The test's trace file was loaded with Perfetto v60.0's `trace_processor`, the reader behind its page, which found its thread and 10 spans. The page itself and Tracy's import were not tried.
- Unreal's source needs an account, so its row rests on its documentation.

## How it was measured

Zig 0.17.1. ReleaseFast is `-O3 -fvisibility=hidden -s`, for `x86_64-linux-gnu.2.28`; ReleaseSmall is `-Os -s` for `wasm32-wasi` with `-mexec-model=reactor`. Sizes are a program's file with the hook less the same program without it.

```sh
X="zig cc -target x86_64-linux-gnu.2.28 -O3 -fvisibility=hidden -s -Wl,--gc-sections -ffunction-sections -fdata-sections -std=c23"
CXX="zig c++ -target x86_64-linux-gnu.2.28 -O3 -fvisibility=hidden"
CUT="-DTRACY_ENABLE -DTRACY_ON_DEMAND -DTRACY_NO_CALLSTACK -DTRACY_NO_SYSTEM_TRACING -DTRACY_NO_SAMPLING \
 -DTRACY_NO_CONTEXT_SWITCH -DTRACY_NO_CRASH_HANDLER -DTRACY_NO_FRAME_IMAGE -DTRACY_NO_CODE_TRANSFER \
 -DTRACY_NO_VSYNC_CAPTURE -DTRACY_ONLY_LOCALHOST -DTRACY_NO_BROADCAST"

$X base.c -o base                                                      # 3 536 bytes; with snprintf and a thread, 4 080
$CXX -std=c++11 -DTRACY_ENABLE -Itracy/public -c tracy/public/TracyClient.cpp -o whole.o
$X -DTRACY_ENABLE -Itracy/public main.c whole.o -lc++ -lpthread -ldl   # 593 736
$CXX -std=c++11 $CUT -ffunction-sections -fdata-sections -Itracy/public -c tracy/public/TracyClient.cpp -o cut.o
$X $CUT -Itracy/public main.c cut.o -lc++ -lpthread -ldl               # 269 656
$CXX -std=c++17 -ffunction-sections -fdata-sections -Isdk -c sdk/perfetto_c.cc -o perfetto.o
$X -Isdk main.c perfetto.o -lc++ -lpthread -ldl                        # 1 143 016
$X trace.c main.c                                                      # 5 680

zig cc -target wasm32-wasi -mexec-model=reactor -std=c23 -Os -s trace_web.c  # 19 922; with snprintf alone 19 481, with neither 133
zig cc -target x86_64-windows-gnu -O3 -std=c23 -s etw.c -ladvapi32           # 73 216, with and without the provider
```

The timings of zones and slices are the least of five loops of 2 million begin and end pairs, less the empty loop. The browsers' are the least of four loops of 100 000 calls, with DevTools closed, in Chrome 159 and Firefox 162, both headless.

The GPU test linked the `libwgpu_native.so` that `build.zig.zon` pins, drew into a 1920 by 1080 texture, and slept to 4 ms a frame.

The trace writer:

```c
typedef struct { const char *name; uint64_t begin, end; uint32_t thread; } span;
static span spans[1 << 16];
static atomic_uint used;

void prof_span(const char *name, uint64_t begin, uint32_t thread) {
    unsigned i = atomic_fetch_add(&used, 1);
    if (i < 1 << 16) spans[i] = (span){name, begin, prof_now(), thread};
}

// For each thread, then for each span, with commas between:
"{\"ph\":\"M\",\"pid\":1,\"tid\":%u,\"name\":\"thread_name\",\"args\":{\"name\":\"%s\"}}"
"{\"ph\":\"X\",\"pid\":1,\"tid\":%u,\"name\":\"%s\",\"ts\":%llu.%03u,\"dur\":%llu.%03u}"
```

## Sources

- wgpu-native: our fork at `v29.0.1.1-cog.4` ([cf995f6f](https://github.com/dvoyni/wgpu-native/tree/cf995f6fe08fdb8c99e0d55d2b9af78d4f0cf3e7)), over wgpu at [d9ee670f](https://github.com/dvoyni/wgpu-rs/tree/d9ee670fa2cf2ef29ff992e577d70a39b14edc0c). Features: `wgpu-hal/src/{vulkan,dx12,metal,gles}/adapter.rs`. Writes and resolves: `command.rs` beside each, and `gles/queue.rs`. Labels: the same, with `vulkan/instance.rs`. Memory: `wgpu-types/src/counters.rs`, `wgpu-hal/src/{vulkan,dx12}/device.rs`, and `src/lib.rs` and `ffi/wgpu.h` of wgpu-native.
- WebGPU's spec: `gpuweb/gpuweb` at 865201d6.
- Browsers, each on its main branch of 2026-12-25: Dawn 7f718442, Chromium d18db7ae, WebKit 68717c46, Firefox 5ddebe99, compat data c160a33c.
- Tracy v0.15.1, Perfetto v60.0, PixEvents b0caa735, and WinPixEventRuntime's NuGet package of 2024-03-08.
- Godot 1d0a6fe9 (`main/main.cpp`, `doc/classes/Performance.xml`, `doc/classes/RenderingServer.xml`), Bevy b3bdd75b (`bevy_diagnostic`, `bevy_dev_tools`, `bevy_render/src/diagnostic`, `docs/profiling.md`), sokol 5dbd803c (`sokol_gfx.h`, `sokol_app.h`), SDL 40b2577e.
