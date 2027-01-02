# Levels of detail, measured

`bench.c` draws a field of props and a crowd of characters, offscreen at 1920 × 1080 on the machine's GPU, under one sun, with a camera's view and three of depth alone for the sun's shadows, and times whole frames, what choosing levels takes and what loading does. `program.c` runs the parts, `turns.c` tells how long frames take, `stage.c` holds the scenes, `models.c` the props and the characters, `loading.c` the files that are loaded, and `internals.c` what only cog's private headers tell. All of it is made in code: nothing is downloaded and nothing is written. It runs by hand, outside the suite, and fails only where a scene does not come to draw what it should, or a model does not load. What it is held to, and what it gave, is in [architecture.md](../../docs/architecture.md#what-levels-cost), What levels cost.

- **Natively,** in ReleaseFast: `zig build bench-lods`. No window opens. It takes about two minutes, most of it the search. It is two programs, one after the other: what choosing takes is held to one thread, so the second has cog in single-thread mode and times that alone.
- **On the web,** in ReleaseSmall, as a web game ships: `zig build bench-lods -Dtarget=wasm32-wasi`. It runs in Playwright's Chromium, as the web's test programs do but on the machine's GPU, so it needs node, with Playwright where `NODE_PATH` points, and on Linux a display: put `xvfb-run` before it.
- **On an Android phone,** in ReleaseFast: `zig build bench-lods -Dtarget=aarch64-linux-android`, below.
- **Some parts alone:** `-Dlods-parts=props,choosing`, apart by commas, of those in the table below.

The first line names the GPU. The limits are for the small Radeon inside a Ryzen 9 7950X3D. Where Linux has several GPUs, name the one to use by its driver's file: put `env VK_DRIVER_FILES=/usr/share/vulkan/icd.d/radeon_icd.json` before the command. For Chromium under Xvfb name lavapipe's too, `radeon_icd.json:/usr/share/vulkan/icd.d/lvp_icd.json`, since Chromium shows its own window through a driver that Xvfb can show, and hangs with the Radeon's alone. Chromium gives no more of a GPU's name than its maker's.

## On a phone

1. On the phone, turn on USB debugging: in Settings, About phone, tap Build number seven times, then turn on USB debugging in Developer options.
2. Connect it by USB, unlock it, and allow the computer when the phone asks. `adb devices` should list it, and where it lists others too, an emulator say, put `ANDROID_SERIAL=<the phone's>` before the command below.
3. Let it cool, close other apps, and keep its screen on: a hot phone, or one whose screen is off, is slower.
4. Run, with `ANDROID_NDK_HOME` naming the NDK:

   ```sh
   zig build bench-lods -Dtarget=aarch64-linux-android
   ```

The phone's screen shows nothing of it. The rows come in the terminal, a table at a time, and all that is left on the phone is an empty folder, `/data/local/tmp/cog`. It takes about seven minutes, two of them the search, or two without it, `-Dlods-parts=props,crowd,first-fade,choosing`. What matters most is the GPU's time in the first table: the row `by a phone's settings, all three` beside `no levels`, and whether a whole frame takes 16.7 ms or less, which is 60 frames a second. Tell how warm it was before and after: `adb shell dumpsys battery` gives the temperature in tenths of a degree, and `adb shell dumpsys thermalservice` a status, 0 where nothing is slowed.

## How to read it

Every pair of numbers is the least and the median, in milliseconds. A table's rows take turns, 9 times each, so a GPU whose clock changes, or another program, touches all alike. What else the machine does only adds to a time: a median far above its least says so, and then run it again. Two speeds of the small Radeon may change a run's times by more than that.

| Part, for `-Dlods-parts` | What it is |
|---|---|
| `props` | 10,000 props from 4 to 800 m away; on the web and a phone 2000 to 400 m |
| `crowd` | 1000 characters from 3 to 100 m; on the web and a phone 100 to 32 m. Each holds a pose, so no posing is in the processor's time |
| `order` | opaque things drawn front to back, as cog draws them, and each mesh's together instead, for the props and for 300 near ones. cog itself has no such setting: the benchmark's own library does |
| `copies` | the levels over one copy of the vertices, as cog makes them, and over a copy for each level |
| `search` | how many props hold 60 frames a second, found by halving, so it is right to about a thirtieth |
| `first-fade` | the longest frame as a material's first thing begins to fade, when the variant of its shader that fades is made, and in which frame after that the last was asked for |
| `loading` | a model of 100,000 triangles, in one mesh, in 12 and in 100, and a face with targets, loaded with levels made of them and without |
| `choosing` | what scene takes on one thread for its update and the four views, a thing more in each row |

A row of frames has:

| Column | What it is |
|---|---|
| a whole frame | the clock's time for a turn's frames drawn as fast as they go, until the GPU has done the last of them, over how many they were. It is the GPU's time where the GPU is the slower, and the processor's where that is |
| the GPU's count | `cog.gpu`, from the start of a frame's first pass to the end of its last. Dashes where the system does not tell it, as on the web and on some phones: there the whole frame is at least as long as what the GPU took, and stands in for it |
| the processor's | from a frame's start to its return on the main thread, with what cog gives its workers and the calls into the driver. In Chromium it is the page's thread, and the GPU's process is not in it |
| draws, 1000 triang. | of all four views |
| its camera's things | how many the camera's view draws, how many of them fade from a level into the next, each drawn twice, and how many it draws only since what gets under a pixel fades out |

| Row | What it is |
|---|---|
| levels, by every default | a fade of 0.2, and what is under a pixel not drawn |
| no fade | levels that switch at once |
| a detail of 0.5 | `detail` alone, in `cog_detail_settings` |
| shadows by the simplest level | each thing's simplest level in the three views of depth, and nothing else changed |
| by a phone's settings, all three | no fade and those two, what architecture.md says a game sets there |
| no levels | the same things with their full meshes alone |

- **Choosing is the second row less the first.** In the second each thing has as many levels as in the third, but every one is its full mesh, so as much is drawn as with none. What the rows after it add is the draws and the rows that levels and their fade bring.
- **cog's own lines** about a model whose simpler levels would lose much of its surface belong to `loading`: a made model is as some real ones are.
- **Loading** is from a file in memory. A test's clock stands still, so here a model loads in as few frames as it can, and "the longest frame" has most of the work in it. In a game the background has 4 ms a frame, and "later in a game" is what the levels add spread so, at 60 frames a second. There a mesh is the least that one frame does, so the longest frame is the first row's.

## What the models are like

What levels save hangs on how many triangles models have and how well those simplify. So the made ones are after real ones, those of the research that the limits were set by: 124 props of one material, 100 after free packs', with the triangles of 100 real ones, 240 at the middle and 567 on average, and 24 dense ones, of 5000 to 20,000, 9095 on average. A fifth of the props are dense. They are 0.6 to 8 m large.

- **A pack's prop** is posts, cones and balls of a few sides stood about a body, mostly with flat faces. **A dense one** is 8 to 32 bumpy balls grown together.
- **They simplify as real ones do.** Of a field of packs' props alone the levels cog makes draw 33 % of the triangles, and of dense ones 10 %, where real ones gave 36 and 10 %.
- **The four characters** have 836, 5288, 8900 and 14,318 triangles and 50 joints, four to a vertex, as the research's had.
- **They are lit** by `cog:shaders/lit`, one texture each. Nothing reads the three views of depth, which that shader's pass `depth` draws: what cog's own shadows cost is `bench/shadows/`'s, which draws these props too.
