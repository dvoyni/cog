# Terrain, measured

`bench.c` draws 4 × 4 km of land with a height every metre, offscreen at 1920 × 1080 on the machine's GPU, under one sun, and times whole frames and terrain's own work in them, then the calls a game makes and what loading takes. `land.c` makes the land and how it is painted, the land the research timed, and `grounds.c` its 12 grounds, a colour, a normal and a metallic-roughness map of 1024 × 1024 each, as PNG and KTX2 files in memory: nothing is downloaded and nothing is written. It runs by hand, outside the suite, and fails only where the land or an image does not load. What it is held to, and what it gave, is in [architecture.md](../../docs/architecture.md#what-terrain-costs), What terrain costs.

- **Natively,** in ReleaseFast: `zig build bench-terrain`. No window opens. It takes about a minute.
- **On the web,** in ReleaseSmall, as a web game ships: `zig build bench-terrain -Dtarget=wasm32-wasi`. It runs in Playwright's Chromium, as the web's test programs do but on the machine's GPU, so it needs node, with Playwright where `NODE_PATH` points, and on Linux a display: put `xvfb-run` before it.
- **On an Android phone,** in ReleaseFast: `zig build bench-terrain -Dtarget=aarch64-linux-android`, below.

The first line names the GPU. The limits are for the small Radeon inside a Ryzen 9 7950X3D. Where Linux has several GPUs, name the one to use by its driver's file: put `env VK_DRIVER_FILES=/usr/share/vulkan/icd.d/radeon_icd.json` before the command. For Chromium under Xvfb name lavapipe's too, `radeon_icd.json:/usr/share/vulkan/icd.d/lvp_icd.json`, since Chromium shows its own window through a driver that Xvfb can show, and hangs with the Radeon's alone. Chromium gives no more of a GPU's name than its maker's.

## On a phone

1. On the phone, turn on USB debugging: in Settings, About phone, tap Build number seven times, then turn on USB debugging in Developer options.
2. Connect it by USB, unlock it, and allow the computer when the phone asks. `adb devices` should list it.
3. Let it cool, close other apps, and keep its screen on: a hot phone, or one whose screen is off, is slower.
4. Run, with `ANDROID_NDK_HOME` naming the NDK:

   ```sh
   zig build bench-terrain -Dtarget=aarch64-linux-android
   ```

The phone's screen shows nothing of it. The rows come one by one in the terminal, in a few minutes, and nothing is left on the phone. What matters most is the two rows of `4 grounds`: a whole frame of 16.7 ms or less is 60 frames a second. Then come the two of `8 grounds`.

## How to read it

Every pair of numbers is the least and the median, in milliseconds; what is made once has one. What else the machine does only adds to a time, so compare the least, and to compare two builds run them by turns, several times each. A median far above its least says that something else was at work: run it again.

A row of frames has:

| Column | What it is |
|---|---|
| a whole frame | the clock's time for a round of frames drawn as fast as they go, until the GPU has done the last of them, over how many they were. It is the GPU's time where the GPU is the slower, and the processor's where that is, as on a large GPU |
| the GPU's count | `cog.gpu`, from the start of a frame's first pass to the end of its last. Dashes where the system does not tell it, as on the web and on some phones |
| terrain's own | all that terrain does on the main thread in the frame, in scene's update and as the view is drawn. Scene, ecs and gfx are not in it |
| patches | how many patches of land were drawn |

| Row | What it is |
|---|---|
| 4 grounds, 8 grounds | the land as one terrain, with one splat map or two, a point every 2 m, and no feature, seen from 180 m up and from 2 m up |
| 256 × 256 heights changed each frame | the first, with `write_heights` over as many points before each frame, all of them other heights; its call is not in terrain's own, but has a row below |
| a cliff that fills the screen | steep ground of 61° and more from 14 m, plain, with each feature and with both |
| 4 and 8 point lights | the plain cliff with lights before it, each reaching all that is seen, or none of it |
| 400 holes, a colour picture | the first two again, on land with 400 holes of 4 to 12 m, and on land with one picture for far away |
| 16 terrains, 256 terrains | the first two again, the same land cut into so many |
| holes in 16 of 256 | the 256 terrains, of which 16, spread over the land, were made with holes |

And below and above them:

| Row | What it is |
|---|---|
| 12 grounds from PNG, from KTX2 | the three arrays made from the files' bytes, until all may be drawn with. The files are in memory already, so no disk or network is in it |
| made and first drawn | a land from its heights' arrays to its first whole frame, its textures laid out and uploaded and its shader compiled |
| terrain's update as they come | the longest of terrain's part of scene's update meanwhile, where terrains that come together find each other |
| 256 × 256 heights written | the call alone |
| 1000 points, 1000 rays | `get_points` once for all, and a `raycast` for each, over the land with 8 grounds |

A test's clock stands still, so loading is not spread over frames here as the background budget of 4 ms spreads it in a game: these times are the work, and a game's loading screen is longer by the frames that it goes on over.

The small Radeon has two speeds: where textures happen to lie in its memory changes a frame's time by up to 1.4 times. Take the least of several runs there.
