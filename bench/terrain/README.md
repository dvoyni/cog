# Terrain, measured

`bench.c` draws 4 × 4 km of land with a height every metre, offscreen at 1920 × 1080 on the machine's GPU, under one sun, and times whole frames and terrain's own work in them, then the calls a game makes and what loading takes. `fog.c` times what a camera's fog adds to a frame, over the land and over sprites, and `fog_start.c` how long a frame stops as fog comes on. `land.c` makes the land and how it is painted, the land the research timed, and `grounds.c` its 12 grounds, a colour, a normal and a metallic-roughness map of 1024 × 1024 each, as PNG and KTX2 files in memory: nothing is downloaded and nothing is written. It runs by hand, outside the suite, and fails only where the land or an image does not load, where fog does not come in half a minute, or where no part has the name given. What it is held to, and what it gave, is in [architecture.md](../../docs/architecture.md#what-terrain-costs), What terrain costs, and for fog in [What fog costs](../../docs/architecture.md#what-fog-costs).

- **Natively,** in ReleaseFast: `zig build bench-terrain`. No window opens. It takes about four minutes.
- **On the web,** in ReleaseSmall, as a web game ships: `zig build bench-terrain -Dtarget=wasm32-wasi`. It runs in Playwright's Chromium, as the web's test programs do but on the machine's GPU, so it needs node, with Playwright where `NODE_PATH` points, and on Linux a display: put `xvfb-run` before it.
- **On an Android phone,** in ReleaseFast: `zig build bench-terrain -Dtarget=aarch64-linux-android`, below.
- **Some parts alone:** `-Dterrain-parts=fog-land,fog-sprites`, apart by commas, of `land`, all that is not fog's, `fog-start`, `fog-land` and `fog-sprites`.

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

For fog alone, one at a time, each in under three minutes:

```sh
zig build bench-terrain -Dtarget=aarch64-linux-android -Dterrain-parts=fog-land
zig build bench-terrain -Dtarget=aarch64-linux-android -Dterrain-parts=fog-sprites
zig build bench-terrain -Dtarget=aarch64-linux-android -Dterrain-parts=fog-start
```

There the land has no textures, since with them it takes so long that fog is lost in it, and the sprites are 16. What matters is the last column, `it adds`, beside its `at most`; and of `fog-start` the rows `all five at once` and `all five, in a fog of 0 before`. Where `adb devices` lists an emulator too, put `ANDROID_SERIAL=<the phone's>` before each.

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

## How to read fog's

The rows of a table take turns, 15 times each, a few frames a turn, since two runs of the same thing may differ by more than fog adds. "It adds" is the median of what a turn took more than the turn with no fog in the same round: by the GPU's count, and where the system does not tell that, as on the web, by whole frames. It is at most, in milliseconds, 0.3 over the land with 4 grounds, by height 0.7 from the air and 0.5 from the ground, and 3 over the sprites; on a phone 2.5 and by height 3.5 over the land with no textures, and 4 over the sprites. What has no `at most` has no limit. It held to 0.02 ms while other programs kept the processor busy.

| Table | What it is |
|---|---|
| 4 grounds, no textures, `fog-land` | the land of the rows above, from the air and from the ground, in squared fog that half hides what is 1000 m away, and by height, full up to 200 m and halving every 40 m above, as the camera stands over it or in it. "The background kept clear" is that fog with `keep_clear_color`, so what is more without it is the background's |
| a sky first, `fog-land` | the same in front of a sky round the camera that takes no fog and is drawn first, by which the background is drawn over the whole viewport, and under the land too. A kept depth does the same. Told against the same sky with no fog |
| sprites over the whole screen, `fog-sprites` | 40, or 16 on Android, one behind another from 20 to 600 m away, each seen through. Its background in fog by height is drawn whole and under them all, which "the background kept clear" spares it |
| as fog comes on, `fog-start` | a small scene in which the camera is given fog: the usual frame before, the longest one after, and how long until everything is drawn in fog. Each of cog's shaders is timed alone, and all five at once. In "a fog of 0 before" the camera had that fog from the start, with a `most_cover` of 0, which is then raised, so there is nothing to wait for |

- **In `fog-start`** each material has a shader no driver has seen, since a driver keeps what it once compiled, so these are a player's first start. Materials that differ by their colours and pictures alone share one. These times are the processor's, so they want a quiet machine.
- **The background's own shader,** which fog by height has beside a material's, is made once in a program for what blends and once for what does not, so it is in the first round of `a sprite` and of `unlit` alone, and their medians are without it.
