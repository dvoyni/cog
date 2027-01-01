# Shadows, measured

`bench.c` draws the props of [`bench/lods/`](../lods/README.md), offscreen at 1920 × 1080 on the machine's GPU, by scene's own pipeline, under a sun and two spot lights that cast shadows, and times whole frames, with them and without; then, with no limit, each setting alone, eight lamps whose maps are kept, 200 lamps, and a phone's own scene. `first_light.c` times how long a frame stops as the first light of a scene asks. The props, how frames are timed and how a part is named are `bench/lods/`'s files. All of it is made in code: nothing is downloaded and nothing is written. It runs by hand, outside the suite, and fails only where a scene does not come to draw what it should, or a shadow never comes. What it is held to, and what it gave, is in [architecture.md](../../docs/architecture.md#what-shadows-cost), What shadows cost.

- **Natively,** in ReleaseFast: `zig build bench-shadows`. No window opens. It takes about two minutes.
- **On the web,** in ReleaseSmall, as a web game ships: `zig build bench-shadows -Dtarget=wasm32-wasi`. It runs in Playwright's Chromium, as the web's test programs do but on the machine's GPU, so it needs node, with Playwright where `NODE_PATH` points, and on Linux a display: put `xvfb-run` before it.
- **On an Android phone,** in ReleaseFast: `zig build bench-shadows -Dtarget=aarch64-linux-android`, below.
- **Some parts alone:** `-Dshadows-parts=props,lamps`, apart by commas, of those in the table below.

The first line names the GPU. The limits are for the small Radeon inside a Ryzen 9 7950X3D. Where Linux has several GPUs, name the one to use by its driver's file: put `env VK_DRIVER_FILES=/usr/share/vulkan/icd.d/radeon_icd.json` before the command. For Chromium under Xvfb name lavapipe's too, `radeon_icd.json:/usr/share/vulkan/icd.d/lvp_icd.json`, since Chromium shows its own window through a driver that Xvfb can show, and hangs with the Radeon's alone. Chromium gives no more of a GPU's name than its maker's.

**The processor's times want a quiet machine.** The GPU's held to 2 % while 20 programs ran, and the processor's then rose by a half.

## On a phone

1. On the phone, turn on USB debugging: in Settings, About phone, tap Build number seven times, then turn on USB debugging in Developer options.
2. Connect it by USB, unlock it, and allow the computer when the phone asks. `adb devices` should list it, and where it lists others too, an emulator say, put `ANDROID_SERIAL=<the phone's>` before the commands below.
3. Let it cool, close other apps, and keep its screen on: a hot phone, or one whose screen is off, is slower.
4. Run, with `ANDROID_NDK_HOME` naming the NDK, one at a time:

   ```sh
   zig build bench-shadows -Dtarget=aarch64-linux-android -Dshadows-parts=phone
   zig build bench-shadows -Dtarget=aarch64-linux-android -Dshadows-parts=phone-settings
   zig build bench-shadows -Dtarget=aarch64-linux-android -Dshadows-parts=first-light
   ```

With no part named it runs those three, one after another; the rest, by their names, take the phone long and tell little. The phone's screen shows nothing of it. Each table comes whole, once it is measured: the first in half a minute, and the other two in some two minutes each. All that is left on the phone is an empty folder, `/data/local/tmp/cog`. What matters most is the second row of the first table, `a phone's settings` at 1230 × 540: a whole frame of 16.6 ms or less is 60 frames a second. Tell how warm it was before and after: `adb shell dumpsys battery` gives the temperature in tenths of a degree, and `adb shell dumpsys thermalservice` a status, 0 where nothing is slowed.

## How to read it

Every pair of numbers is the least and the median, in milliseconds. A table's rows take turns, 9 times each, so a GPU whose clock changes, or another program, touches all alike. What else the machine does only adds to a time: a median far above its least says so, and then run it again.

**The camera walks,** 2.5 cm a frame, which is 1.5 m a second at 60 frames, but in the rows that say it stands still. So the sun's maps are drawn in every frame, as in a game, where a still camera would keep them all.

| Part, for `-Dshadows-parts` | What it is |
|---|---|
| `props` | the load with limits: 10,000 props from 4 to 800 m away, or 2000 to 400 m on the web and a phone, under a sun and two spot lights of 80 m over the near ones |
| `faces` | the same with both faces of each thing casting, as cog has it, and with those alone that its material shows. cog itself has no such setting: the benchmark's own library does |
| `settings` | the same by the defaults, with each setting that saves alone, by a phone's settings, all four, and by a dearer edge |
| `lamps` | the props under eight lamps, each over 40 m, and a sun that casts none, still and walking, maps kept and always drawn again; then in how many of a hundred frames of the walk as many of the eight maps were drawn again |
| `lights` | the same under 200 lamps, 40 on a phone, none of which asks for shadows, all of which do while none may cast, and while eight do |
| `phone` | 300 things of few triangles on plain ground to 120 m, under a sun and a spot light, in a picture of 1230 × 540, 1640 × 720 and 820 × 360, with no shadow, by a phone's settings and by the defaults. Left out but on a phone, unless named |
| `phone-settings` | that scene at 1230 × 540 by the defaults, with each setting alone, and by a phone's. Left out but on a phone, unless named |
| `first-light` | the longest frame as a scene's first light asks, for each kind of material alone and for ten materials at once |

A row of frames has:

| Column | What it is |
|---|---|
| a whole frame | the clock's time for a turn's frames drawn as fast as they go, until the GPU has done the last of them, over how many they were. It is the GPU's time where the GPU is the slower, and the processor's where that is |
| the GPU's count | `cog.gpu`, from the start of a frame's first pass to the end of its last. Dashes where the system does not tell it, as on the web: there the whole frame is at least as long as what the GPU took, and stands in for it |
| the processor's | from a frame's start to its return on the main thread, with what cog gives its workers and the calls into the driver. In Chromium it is the page's thread, and the GPU's process is not in it |
| of it scene's | `update` and `render_forward` alone |
| maps | how many a frame drew, and how many it kept |

- **What reading shadows takes** is the last row of `props` less the one above it: every map is kept, so nothing is drawn but the picture. What drawing the maps takes is the rest.
- **What looking for changes takes** is a row with maps kept less the one always drawn again, where as many are drawn in both: a lamp's map in which something fades between two levels changes as the camera comes nearer.
- **In `first-light`** "a frame before" is the usual one, "the longest" the one that stopped, and "until it shows" the time from the light's asking until every thing in the picture is drawn by the variant that reads shadows. Each material there has a shader no driver has seen, since a driver keeps what it once compiled, so these are a player's first start. Ten materials are ten different shaders; materials that differ by their colours and pictures alone share one.
- **A phone's settings** are what architecture.md says a game sets there: one cascade, edges of 1 sample, maps of 1024 and the simplest level.
