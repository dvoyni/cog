# cog v0.1.0 spec

What v0.1.0 builds, framed for implementation.
- Behaviour is in [architecture.md](architecture.md), and the public contract in [api.md](api.md).
- Every decision of the map [cog v0.1.0: the C engine of the design docs, on desktop, mobile and the web](https://github.com/dvoyni/cog/issues/1426) is written into those two docs.
- This spec restates none of it. It adds the user stories, the build order, the seams the tests use and the gate, and points into the two docs for everything else.
- If this spec and the docs disagree, the docs win, and this spec is corrected.

## Problem Statement

A developer who wants to write a standalone game in C or C++, for desktop, mobile and the web, has no cog to use.
- v0.1.0 starts over from the Go engine on `main`, and the C engine that replaces it exists only as its design.
- There is no library to link, no header to include, and no test that runs. Nothing runs on any platform.
- cog's owner has no way to show that the design holds on Windows, Linux, macOS, iOS, Android and the web: not to a game, not to CI, not to real hardware.

## Solution

cog v0.1.0, as the two docs describe it.

- **Prebuilt libraries.** For each target and each of debug and release, CI publishes:
  - a zip with `cog.h`, `cog_math.h` and `cog_test.h`;
  - a static library, and on four platforms a dynamic one, holding cog, its vendored libraries and `wgpu-native`;
  - `cog.js` on the web and `classes.dex` on Android;
  - the notices.

  A game links these with its own toolchain and never installs Zig.
- **Six modules:**
  - core and math;
  - platform: our own code for each OS, with no window library;
  - gfx, over `webgpu.h`;
  - audio, over miniaudio natively and WebAudio on the web;
  - scene, with nodes, cameras, lights, meshes, materials, sprites, flipbooks, text, debug shapes and the forward pipeline.
- **`cogtool`**, which writes and lists packs, and bundles a built game for each platform.
- **`cog_test.h`**, which drives the engine one frame at a time for cog's own tests and a game's.
- **Proof:** one example per area, and one small game.
- **The release:** v0.1.0 ships once all six platforms pass CI, the full suite runs natively, and a checklist runs on the owner's hardware, real phones included: the Android phone, and Safari on the iPhone. The iPhone's own runs follow v0.1.0.

## User Stories

Getting cog and linking it:

1. As a game developer, I want a zip of prebuilt libraries and headers for each target, so that I build my game with my own toolchain and never install Zig.
2. As a game developer, I want both a static and a dynamic library where the platform allows, so that I choose between one self-contained binary and a shared library beside it.
3. As a game developer, I want debug and release builds of the libraries, so that I develop with cog's assertions on and ship optimized code.
4. As a game developer, I want one library holding cog, its vendored libraries and `wgpu-native`, so that I link one file and my system libraries.
5. As a game developer with my own `stb_image` or miniaudio, I want cog's copies hidden, so that the two never clash at link time.
6. As a game developer, I want the dynamic library to export cog's functions only, so that its symbols never shadow mine.
7. As a game developer, I want each zip's README to give the target's link line, so that I don't have to work out the system libraries and frameworks myself.
8. As a game developer on Windows, I want the DLL to work from MSVC through its import library, so that I keep Visual Studio.
9. As a game developer on Linux or Windows, I want to link my game for macOS with `zig cc` and the framework stubs in the macOS zip, so that I build a Mac version without owning a Mac.
10. As a C++ game developer, I want the headers to compile as C++, so that I include `cog.h` directly.
11. As a game developer, I want `COG_VERSION` in the header and `cog_get_version` from the library, so that I can check at compile time and at run time which cog I have.
12. As a game developer, I want to write a normal `main()` that sets my callbacks and calls `cog_run` on every platform, Android and the web included, so that one entry point serves them all.

The main loop:

13. As a game developer, I want update called at a rate I choose and render once per display frame, so that my logic and my drawing run at the rates they need.
14. As a game developer, I want every update to be one fixed step at the rate I chose, caught up when the game falls behind, up to a lag I set, so that my logic is deterministic and needs no `dt`.
15. As a game developer, I want to replace the update and render callbacks at any time, so that a menu and gameplay can each have their own.
16. As a game developer, I want a default render that draws every scene with the forward pipeline, so that a game with scenes draws without writing a render callback.
17. As a game developer, I want the engine to run windowless until I set a window property, so that a tool or a server build runs updates without a window.

The window and the lifecycle:

18. As a game developer, I want the window to appear on the first window setter, so that I never create or destroy a window myself.
19. As a game developer, I want window setters callable from any thread and applied at the next frame, so that update code changes the window without a main-thread call.
20. As a game developer, I want the title, size, minimum size, resizability and fullscreen on desktop and the web, so that my window behaves like a desktop game's.
21. As a game developer, I want to lock the orientation to landscape or portrait on phones, so that my layout holds.
22. As a game developer, I want the safe area in window pixels, so that my controls stay clear of notches, rounded corners and system bars.
23. As a game developer, I want to handle the user's close request myself, so that I can ask "save before quitting?".
24. As a game developer, I want resize and focus events and the minimized state and display scale, so that I can rebuild render targets, pause on focus loss and size my UI.
25. As a game developer, I want standard cursor shapes, hiding, and a locked cursor whose mouse delta keeps working, so that I can build mouse-look.
26. As a game developer, I want the display's size and refresh rate, so that I can choose settings for it.
27. As a mobile game developer, I want one last update with a suspend event before the app goes to the background, with pending file writes waited for, so that I save the player's progress.
28. As a mobile game developer, I want a resume event, and suspended time not caught up, so that nothing jumps on return.
29. As a game developer, I want a low-memory event, so that I can free caches before the OS kills the game.
30. As a player, I want the game to survive losing its surface in the background and losing its GPU device, without a restart, so that switching apps never costs my session.

Input:

31. As a game developer, I want keys named by physical position, so that WASD works on AZERTY and every other layout.
32. As a game developer, I want each key's label in the current layout, so that prompts such as "Press Z to jump" show the right letter.
33. As a game developer, I want typed text separate from keys, committed by the system's IME, so that a name field takes accented and CJK text.
34. As a game developer, I want enabling text input to show the on-screen keyboard where there is one, so that phones can type.
35. As a game developer, I want pressed and released to survive between updates, so that a tap shorter than an update is never lost.
36. As a player, I want every key and button released when the window loses focus, so that nothing stays stuck.
37. As a game developer, I want the mouse position, delta, wheel and five buttons, so that I support back and forward buttons and precise wheels.
38. As a mobile game developer, I want every touch with a stable id, and the first finger driving the mouse by default, so that a mouse-only game works on a phone.
39. As a game developer, I want four gamepad slots with one standard layout, named face buttons, raw axes, names, rumble and connect events, so that one control scheme covers every pad.
40. As a player, I want my Xbox, PlayStation or Switch Pro pad mapped correctly on every platform, so that I just plug it in.

Platform and device:

41. As a game developer, I want one struct describing the OS, device, CPU, GPU, RAM and the user's language, so that I can pick defaults and report bugs.
42. As a game developer, I want to open a URL in the system browser, so that I can link to my store page.
43. As a game developer, I want the screen kept awake while the game runs, with an opt-out, so that a gamepad-only game doesn't dim.
44. As a mobile game developer, I want phone haptics with a strength, so that hits can be felt.

Files:

45. As a game developer, I want file systems mounted at paths with priorities, so that base assets, patches, downloadable content and mods layer predictably.
46. As a game developer, I want every file operation asynchronous and polled, so that nothing blocks, on the web either.
47. As a game developer, I want "not found" told apart from a real failure, so that optional files are easy.
48. As a game developer, I want a read-only disk root where my files ship on each platform, so that the same path works in a folder, a bundle, an APK or on a web server.
49. As a game developer, I want a per-user save folder named after my app, kept in IndexedDB on the web, so that saves land where each OS and browser expects them.
50. As a game developer, I want packs read from memory or loaded on first use, with listing and exact sizes, so that my web game ships as a few files.
51. As a game developer, I want to provide my own file systems as callbacks, so that I can add encrypted packs or cloud saves.
52. As a game developer, I want paths with `..` or a leading `/` refused with a reason, so that a bad path never escapes a mount.
53. As a web game developer, I want loose files fetched over HTTP with no build step, so that simple games need no pack.
54. As a game developer, I want `cogtool pack` to write the same bytes for the same folder, so that my builds are reproducible.

Jobs, threads and core:

55. As a game developer, I want jobs split into items across worker threads, high priority for this update and background across frames, so that physics and loading use every core.
56. As a game developer, I want an item to return false and be called again later, so that it can wait for a file read without blocking a thread.
57. As a game developer, I want one background budget, so that loading never takes more main-thread time per frame than I allow.
58. As a game developer, I want single-thread mode natively, so that I can debug the web's job behaviour on my desktop.
59. As a game developer, I want atomics and a zero-initialised mutex, so that items can share data safely.
60. As a game developer, I want arenas and a per-thread arena reset after each unit of work, so that temporary memory costs nothing to free.
61. As a game developer, I want to replace cog's allocator with my own first thing in `main()`, so that cog's memory goes through my own tracking and budgets.
62. As a game developer, I want a monotonic clock and a seedable PCG32, so that timing and randomness behave the same everywhere.
63. As a game developer, I want logging with levels, a replaceable sink and a fatal level that aborts, so that logs reach my own console and crashes reach my debugger.

Errors:

64. As a game developer, I want a failing call to return 0 or false and set my thread's last error, so that I can check one thing and read why.
65. As a game developer, I want failures found later shown in the object's state, so that a texture that never decodes is detectable.
66. As a game developer, I want each distinct error logged at most once a second with a repeat count, so that a mistake in a loop doesn't flood the log.
67. As a game developer, I want handle 0 ignored and stale handles logged, so that one failed create doesn't cascade and a use-after-destroy is visible.

Resources:

68. As a game developer, I want resources loaded by id through loaders I register by pattern, each id naming one resource and a container's parts named by sub-ids, so that my code names assets and never manages their lifetime.
69. As a game developer, I want the most specific pattern to win, built-in loaders included, so that I can override loading for one folder or one file.
70. As a game developer, I want loaders to load their dependencies by id, shared and reference-counted, so that two models share one texture.
71. As a game developer, I want one progress event for everything in flight, so that my loading screen is one bar.
72. As a game developer, I want to get any resource by its id, loaded on first use and usable at once, so that I never wait for a load or store a handle myself.
73. As a game developer, I want embedded `cog:` resources always loaded, so that debug text, default materials and basic meshes work with nothing loaded.
74. As a game developer, I want managed resources reloaded after device loss with the same handles, so that the handles I stored stay valid.

Graphics:

75. As a game developer, I want buffers, textures, samplers, shaders and pipelines as handles, created from any thread and usable at once, so that loaders create GPU objects in the background.
76. As a game developer, I want WGSL with `#include`, `#define`, `#const` and `#if`, and errors pointing at the right file and line, so that I share and vary shaders without a build step.
77. As a game developer, I want to set bindings by slot, with small uniform data copied per draw, so that per-draw values need no buffers.
78. As a game developer, I want passes with up to four color targets and a depth target, mips, layers, cube faces and MSAA resolve, so that I can build my own render techniques.
79. As a game developer, I want compute dispatches and indirect draws, so that I can cull and simulate on the GPU.
80. As a game developer, I want to read textures and buffers back, polled, so that I can take screenshots and pick objects.
81. As a game developer, I want textures from PNG and JPEG with full mip chains, decoded in the background, so that images load without blocking.
82. As a game developer, I want render targets that follow the screen size and keep their handle, so that resizing never breaks my pipeline.
83. As a game developer, I want atlases whose sprites never bleed, can wrap, and can be 9-sliced, so that everything from one atlas draws in one batch.
84. As a game developer, I want SDF, bitmap and pixel fonts, so that text is sharp at any size, crisp at one, or pixel-perfect.
85. As a game developer, I want text layout and measuring exact at once on any thread, with each glyph's place and byte offset, so that I can build carets and selection.
86. As a game developer, I want fallback fonts that chain, so that CJK and symbols draw from the same text.
87. As a game developer, I want the screen to be sRGB and opaque everywhere, so that my colours and blending look the same on every platform.

Audio:

88. As a game developer, I want sounds either decoded up front or streamed while they play, so that effects start instantly and music stays small.
89. As a game developer, I want fire-and-forget voices with volume, pitch, pan, looping and fades, so that starting and stopping never click.
90. As a game developer, I want buses in a tree under the master, so that "music at 50%" or "pause all effects" is one call.
91. As a game developer, I want 3D sound whose falloff and pan are computed by cog the same way on every platform, so that a sound plays alike natively and on the web.
92. As a player, I want sound to follow my new output when I unplug headphones, and the game to run silent when there is no output, so that audio never stops the game.
93. As a web player, I want audio to start at my first click or key, so that browsers' autoplay rules never lose a sound.

Scene:

94. As a game developer, I want scenes of nodes in trees, with transforms, visibility, layers and a value of my own, so that what should be seen mirrors my game state and leads back to it.
95. As a game developer, I want meshes with any vertex layout and built-in quad, plane, cube and sphere meshes, so that simple geometry needs no files.
96. As a game developer, I want materials whose bindings I set by name, with built-in unlit and metallic-roughness lit shaders, so that I can draw without writing WGSL.
97. As a game developer, I want nodes sharing a mesh and a material drawn as one instanced draw, with per-node instance data, so that a thousand sprites cost one draw.
98. As a game developer, I want perspective and orthographic cameras, pixel-perfect 2D, viewports, render-to-texture and ordering, so that split screen, minimaps and UI layers are easy.
99. As a game developer, I want camera rays and raycasts against node bounds, so that I can pick what is under the mouse or a finger.
100. As a game developer, I want a world position's target pixel, mirrored back when behind the camera, so that I can anchor labels and off-screen markers.
101. As a game developer, I want directional, point and spot lights with layers, and an ambient colour, so that I can light a scene simply.
102. As a game developer, I want to write my own render pipeline from the same public calls as the forward one, so that I am never limited to it.
103. As a 2D game developer, I want sprite nodes with tint, 9-slice, wrapping and custom sprite materials that still batch, so that 2D stays fast and flexible.
104. As a 2D game developer, I want flipbooks that keep uneven frame timings, and the frame shown at a time, so that I can put hitboxes and footsteps on the right frame.
105. As a game developer, I want text nodes with colour and outline that appear only once every glyph is ready, so that text never pops in half drawn.
106. As a game developer, I want GPU-side animations with speed changes and fades, so that nothing costs CPU while they play.
107. As a game developer, I want sound emitters and the listener to follow their nodes, so that 3D sound follows the scene by itself.
108. As a game developer, I want debug lines, boxes, spheres and text from any thread, so that physics and AI can show what they see.

Testing:

109. As a game developer, I want `cog_test.h` to run my game one frame at a time on a fixed frame time, with injected input and window and app events, so that I can test my own code deterministically.
110. As a game developer, I want offscreen tests and pixel readback, so that my rendering tests run on CI without a window.
111. As a game developer, I want the audio mix rendered without a device, so that I can test sound on CI.
112. As a game developer, I want to lose the device on demand, in a test or from a debug key in the running game, so that I can test recovery.
113. As cog's owner, I want CI to run every test on every pull request, and to build every zip for a release, so that no change breaks what it tests unseen, and no zip ships unchecked.
114. As cog's owner, I want each system's input translation tested with real system events where the system can send them, so that key mapping bugs are caught by CI.
115. As cog's owner, I want coverage uploaded to Codecov, so that untested code is visible.

Shipping:

116. As a game developer, I want `cogtool bundle` to package my built game for each platform, so that I get an APK, a .app, a web folder or a desktop folder without learning each platform's packaging.
117. As a game developer, I want every icon a platform needs made from one PNG, so that I draw my icon once.
118. As a game developer, I want `NOTICES.txt` with every licence inside cog, copied into my bundle, so that I meet the licences without collecting them.
119. As a game developer, I want signing and notarizing on a Mac, and APK signing with a debug or release key, so that my builds install on real devices and stores accept them.

The release:

120. As cog's owner, I want v0.1.0 released only once all six platforms pass CI, the full suite runs natively, and the checklist passes on real hardware, so that the release is proven, not assumed.
121. As cog's owner, I want one example per area and one small game exercising the whole release, so that every feature has a working demonstration.

## Implementation Decisions

The two docs hold every decision. The list below frames the build and says where to read.

- **The contract:**
  - [api.md](api.md) is `cog.h`, `cog_math.h` and `cog_test.h`, written by hand in its order. No function is added to them, or changed, without changing api.md in the same change.
  - [architecture.md](architecture.md) is the behaviour each function's tests check.
- **Modules:** core, math, platform, gfx, audio and scene, as [Modules](architecture.md#modules) lists them.
  - What one module offers another is a private module header, never `cog.h`.
  - Each module's code for one OS sits apart from its shared code. Code shared by several OSes sits in the groups Repository names.
  - Each module's JavaScript is joined into one `cog.js` ([Repository](architecture.md#repository)).
- **Libraries, zips and the toolchain:**
  - Exactly Zig 0.17.1, C23 sources and C11 headers inside `extern "C"`.
  - Static and dynamic libraries, in debug and release, and the zips' contents.
  - The Apple SDK found with `xcrun`, the NDK's sysroot, and the macOS framework stubs.

  All of these are in [Build](architecture.md#build) and its [Libraries](architecture.md#libraries) and [Entry points](architecture.md#entry-points). Decided in [Repository layout and build.zig](https://github.com/dvoyni/cog/issues/1433).
- **Targets:** the [Targets](architecture.md#targets) table, decided in [Targets](https://github.com/dvoyni/cog/issues/1438). It covers:
  - Windows 10 on x86_64 and arm64, GNU ABI;
  - Linux on glibc 2.28, x86_64 and arm64;
  - macOS 13 on arm64;
  - iOS 15 on arm64, with its Simulator;
  - Android API 29 on arm64 and x86_64, Vulkan only;
  - browsers that ship WebGPU.
- **`wgpu-native`** is fetched lazily from our fork's release zips, statically linked, and always the release build. The fork gains two things, each a ticket of its own:
  - an `aarch64-pc-windows-gnullvm` build, which Windows arm64 needs;
  - notices for its Rust crates, which `NOTICES.txt` needs.
- **Platform code:**
  - The [Platform code](architecture.md#platform-code) table.
  - Objective-C `.m` files with ARC for what talks to AppKit and UIKit.
  - Android's `CogActivity`, with its committed `classes.dex`.
  - The Wayland-or-X11 rule.
  - Each system's gamepad API and IME path in [Input](architecture.md#input).

  Decided in [Platform code beyond C](https://github.com/dvoyni/cog/issues/1434) and [Per-system choices](https://github.com/dvoyni/cog/issues/1442).
- **The web:**
  - `cog.js` implements the part of `webgpu.h` gfx uses, about 81 functions. Handles are ids in JavaScript tables, structs are read at generated offsets, and every asynchronous result is delivered from `wgpuInstanceProcessEvents` in the frame, so nothing blocks.
  - `game.wasm` is a reactor that imports nothing from WASI.
  - The single-threaded build follows [Threads on web](architecture.md#threads-on-web).
  - Checked by the [web research](https://github.com/dvoyni/cog/issues/1428).
- **Errors:** 0 or false with a per-thread last error, failures found later in six state calls, rate-limited logging, fatal ends, as [Errors](architecture.md#errors). Every ticket's acceptance includes its calls' error cases.
- **gfx:**
  - The WGSL preprocessor is carried from the Go engine.
  - Reflection parses WGSL declarations in C and builds explicit bind group layouts per shader ([Graphics](architecture.md#graphics-gfx), [Per-system choices](https://github.com/dvoyni/cog/issues/1442)).
  - The screen is always sRGB, opaque and readable ([The screen format](https://github.com/dvoyni/cog/issues/1440)).
  - Fonts use `stb_truetype`, with SDFs from a 2× raster, glyphs kept by index, and JetBrains Mono as `cog:fonts/default` ([Fonts](https://github.com/dvoyni/cog/issues/1432)).
- **audio:** cog computes spatial gain and pan itself, with inverse clamped falloff. Decoded sounds use `decodeAudioData` on the web, and streamed sounds an `AudioWorklet` fed by the registered decoders, the browser's `AudioDecoder` but for WAV ([Audio](architecture.md#audio), [Sound alike](https://github.com/dvoyni/cog/issues/1439)).
- **scene:** as [Scene](architecture.md#scene). Target pixels are top-left with +Y down, and a position behind the camera is mirrored ([Camera pixels](https://github.com/dvoyni/cog/issues/1431)).
- **Files and packs:**
  - `cog_fs_create_pack` loads a pack on its first operation.
  - The web's read-only disk file system fetches each read and cannot list; its read-write one keeps a record per file in IndexedDB.
  - `cogtool pack` and `cogtool list` write and read reproducible, aligned packs.

  As [Files](architecture.md#files), decided in [Packs](https://github.com/dvoyni/cog/issues/1437).
- **Shipping:** `cogtool bundle <platform>`, icons from one PNG, and `NOTICES.txt` in every zip and bundle, as [Shipping](architecture.md#shipping), decided in [Shipping a game](https://github.com/dvoyni/cog/issues/1441).
- **Settled at the handover:** three gaps the docs had left open, now written into them:
  - `cog_set_allocator`, called first in `main()`, replaces the allocator the docs promised ([Errors](architecture.md#errors));
  - the web's read-write disk is an IndexedDB database named after the app ([Files](architecture.md#files));
  - `cog_test_lose_device` also works under `cog_run`, from any thread, for the release game's debug key ([Testing](architecture.md#testing)).
  - the questions the tickets' drafting raised, from `cog_color`'s encoding to the release's naming, each answered where it belongs in the two docs.
- **Build order:** from [Order and acceptance](https://github.com/dvoyni/cog/issues/1435). The tickets' blocking edges follow it.
  1. A walking skeleton: the build with its Zig check, the vendored code, the whole `cog.h` as stubs, and CI building and zipping all six targets.
  2. core and math, tested headless on every desktop runner.
  3. A thin slice through every module on macOS: a window, a clear, a sprite, text and a sound.
  4. Each module filled out on macOS. Single-thread builds run from here on.
  5. Windows and Linux; then the web; then iOS; then Android.

  Shipping's bundles land as their platforms do, and the release follows them all.

## Testing Decisions

As [Testing](architecture.md#testing) and api.md's [Tests](api.md#tests), decided in [Testing v0.1.0](https://github.com/dvoyni/cog/issues/1436).

- **A good test** checks what a game would see:
  - It drives the engine through `cog.h`, one frame at a time on a fixed frame time, with injected events.
  - It checks pixels at probe points, exactly where the format allows; reference images differ between adapters.
  - It checks sound in the rendered mix.
  - It fails on any error cog logs that it didn't declare as expected.
  - A test that needs what its machine lacks skips and says why. It never passes silently.
- **The seams**, highest first. A lower seam is used only where the higher one can't see.
  1. **`cog.h` driven by `cog_test.h`:** every module's behaviour, natively and on the web.
  2. **A module's private header:** parts with no GPU, such as the WGSL preprocessor and reflection, text layout, atlas packing, glyph rasters and SDFs, the pack format and the spatial gain and pan.
  3. **Scene's private inspection hook:** draws, batches, instance counts and order.
  4. **Real system events:** `SendInput` on Windows, XTest on X11, posted `NSEvent`s on macOS and dispatched DOM events on the web, observed through `cog.h`. Wayland and the phones are left to the checklist.
  5. **`cogtool`'s command line:**
     - packs are read back through `cog_fs_create_memory`;
     - bundles are checked by their files and by the platforms' own tools.
  6. **The zips:**
     - an example is linked by gcc, by MSVC against the DLL, by `zig cc` on Windows against `libcog.a`, by Apple clang, and by `zig cc` on Linux with the macOS stubs;
     - the dex is rebuilt and compared.
- **Which modules:**
  - core, math and platform's files, time, jobs and sync are unit tests.
  - Windows are engine tests under CI's display servers.
  - gfx and scene are checked by probe pixels and the inspection hook.
  - audio is checked from the rendered mix, including the silent run on miniaudio's null backend.
- **CI** runs the jobs in Testing's table on every pull request and every push to `main`, but for macOS's and those of the zips, which run for a `v*` tag or by hand. A `v*` tag publishes the zips only once every job passes. Coverage comes from kcov on Linux and goes to Codecov.
- **Before each release:**
  - the full suite runs natively on the owner's Mac, Windows box and Linux box, and on the Android phone through `adb shell`;
  - the iPhone runs a test app, once the owner tests on one, after v0.1.0, which is released without it;
  - `docs/checklist.md` runs per platform.
- **Prior art** in the Go engine on `main` at `6986f91c`:
  - render's `rendertest` harness, for pixel tests;
  - platform's `platformtest` suite, run on each system and on Android through `cogship -test`;
  - host's `androidtest`, for real events over `adb`;
  - the WGSL preprocessor and reflection libraries, whose test cases carry over.

## Out of Scope

- Everything the [Roadmap](architecture.md#roadmap) places in v0.2.0 or later:
  - the UI and localization libraries, MCP and profiling;
  - models, glTF, skeletal animation, the deferred pipeline, prefabs and particles;
  - shadows, post-processing, multisampling and HDR in scene, and environment lighting;
  - rich text, MSDF and emoji;
  - bus effects;
  - the threaded web build, hot reload, and packs read in place;
  - App Bundles and store uploads, Authenticode, AppImage and Flatpak;
  - hardened decoders.
- Decided against or left for later on the map:
  - Intel Macs and the x86_64 iOS Simulator;
  - MSVC-ABI static libraries;
  - 32-bit Android and GLES;
  - an HTTP index on the web;
  - games choosing the screen format;
  - transparent windows;
  - game-added gamepad mappings;
  - composition drawn in the game.

## Further Notes

- **Landing:** the two docs and this spec reach `v0.1.0` by merging the map's branch. Implementation branches from `v0.1.0` after that, so every ticket reads the written-back docs.
- **Prior art:** the Go engine on `main` at `6986f91c`.
  - Its WGSL preprocessor is carried over, adapted to the asynchronous file system.
  - Its `cogship` is the model for `cogtool bundle`.
  - Its host code on each system shows the mechanisms [Per-system choices](https://github.com/dvoyni/cog/issues/1442) names.
- **Real hardware:** the owner has a Mac, a Windows box, a Linux box, an iPhone and an Android phone, connected when needed. Runs on the phones wait for Shipping's signed bundles. The iPhone's runs, its test apps and its section of `docs/checklist.md`, follow v0.1.0, as notarization does, once the owner tests on an iPhone; Safari on the iPhone stays in v0.1.0's checklist, and the Simulator in its CI.
- **The release:** `v0.1.0` is merged into `main`, where the C engine replaces the Go engine, and the branch is deleted; then the tag `v0.1.0` is made on `main`, so a branch and a tag never share the name.
- **Order of taking tickets:** where a ticket of cog's own and one for the `wgpu-native` fork are both unblocked, cog's is taken first.
