# Morph targets, measured on the GPU

`bench.c` draws ten faces, a crowd of skinned bodies, and ten faces beside skinned bodies, sprites and texts, offscreen at 1920 × 1080 on the machine's GPU, under one sun, and prints what their morph targets add to a frame. `models.c` makes the faces and the bodies in code: nothing is downloaded and nothing is written. It runs by hand, outside the suite, and fails only where a scene moves or draws other meshes than it should. What it is held to, and what it gave, is in [architecture.md](../../docs/architecture.md#what-morph-targets-cost), What morph targets cost. What targets cost the processor is in `bench/characters/`.

- **Natively,** in ReleaseFast: `zig build bench-faces`. No window opens. It takes under a minute.
- **On the web,** in ReleaseSmall, as a web game ships: `zig build bench-faces -Dtarget=wasm32-wasi`. It runs in Playwright's Chromium, as the web's test programs do but on the machine's GPU, so it needs node, with Playwright where `NODE_PATH` points, and on Linux a display: put `xvfb-run` before it.
- **On an Android phone,** in ReleaseFast: `zig build bench-faces -Dtarget=aarch64-linux-android`, below.

The first line names the GPU. Two of the limits are for the small Radeon inside a Ryzen 9 7950X3D, and one for a GeForce RTX 4070 SUPER: each row says which. Where Linux has several GPUs, name the one to use by its driver's file: put `env VK_DRIVER_FILES=/usr/share/vulkan/icd.d/radeon_icd.json` before the command, or `nvidia_icd.json`. For Chromium under Xvfb name lavapipe's too, `radeon_icd.json:/usr/share/vulkan/icd.d/lvp_icd.json`, since Chromium shows its own window through a driver that Xvfb can show, and hangs with the Radeon's alone. Chromium gives no more of a GPU's name than its maker's.

## On a phone

1. On the phone, turn on USB debugging: in Settings, About phone, tap Build number seven times, then turn on USB debugging in Developer options.
2. Connect it by USB, unlock it, and allow the computer when the phone asks. `adb devices` should list it, and where it lists others too, an emulator say, put `ANDROID_SERIAL=<the phone's>` before the command below.
3. Let it cool, close other apps, and keep its screen on: a hot phone, or one whose screen is off, is slower.
4. Run, with `ANDROID_NDK_HOME` naming the NDK:

   ```sh
   zig build bench-faces -Dtarget=aarch64-linux-android
   ```

The phone's screen shows nothing of it. The rows come in the terminal, a scene at a time, in about two minutes, and all that is left on the phone is an empty folder, `/data/local/tmp/cog`. What matters most is the whole frame of the rows `30 of 52 on` and `2 of 8 on`, the ten faces' and the crowd's: 16.7 ms or less is 60 frames a second. The first row of each scene is the same frame with no targets: where that is over 16.7 already, targets are not what the phone lacks time for.

After the last row a Mali driver may print `FORTIFY: pthread_mutex_lock called on a destroyed mutex`: a thread of the driver's own, still at work as the program ends. The rows are whole.

## How to read it

Each scene is made anew for each of its rows, and the rows take turns, 15 times each, so a GPU whose clock changes, or another program, touches all alike. Times are in milliseconds.

| Column | What it is |
|---|---|
| a whole frame | the clock's time for a turn's frames drawn as fast as they go, until the GPU has done the last of them, over how many they were: the least and the median of the turns. It is the GPU's time where the GPU is the slower, and the processor's where that is, as on a large GPU |
| the GPU's count | `cog.gpu`, from the start of a frame's first pass to the end of its last, the dispatch that moves the vertices among them. Dashes where the system does not tell it, as on the web and on some phones |
| added | what the row adds to the scene's first, which has no targets: the median of the turns' differences. This is what the limits are for: by the GPU's count, and in Chromium by the whole frame |

| Row | What it is |
|---|---|
| no targets | the scene with the same meshes made without targets |
| every weight at 0 | with their targets and none on: no dispatch, and a number more read for each vertex |
| 30 of 52 on, 2 of 8 on | with those on, others for each face or body |
| the same, scattered | faces of targets that no real file has, below |
| 1000 skinned bodies | natively alone, for the large GPU; the small Radeon has no limit for it |
| 10 faces beside others | the faces with 100 skinned bodies, 1000 sprites and 100 texts, whose data are in the one buffer that the moved vertices go into. Where the faces add as much here as alone, sharing it costs nothing |

- **In Chromium each frame has a dispatch more,** the same in every row, that keeps the GPU busy for about 2.5 ms on the small Radeon. A browser tells no time of the GPU's, and with less to do the GPU might wait for the page, which would hide what targets take. So a whole frame there is longer than natively, and what is added is not: natively the same dispatch changed no difference by more than 0.03 ms. On a large GPU it is too short, and Chromium's rows there may be the page's time.
- **Every mesh with a weight on is moved,** however small it stands: what its targets take less than a pixel far is not moved in a game, so the benchmark raises `detail` in `cog_detail_settings`, which nothing else here goes by.
- **What else uses the GPU** adds to a time. A median far above its least says so: run it again. Differences under 0.03 ms mean nothing.

## What the faces are like

What a dispatch takes hangs on how many vertices a target moves, and on how those lie among the mesh's, since it skips 32 of them at once where the target moves none. So the made faces are after real ones. Of the four heads that the limits were set by, with the first 30 of their targets that move anything:

| | Vertices | Moved by a target | Blocks of 32 it touches |
|---|---|---|---|
| Face Cap | 2694 | 16% | 27% |
| Avatar SDK | 7267 | 18% | 37% |
| MPFB | 11 779 | 11% | 21% |
| Rocketbox | 4803 | 4% | 10% |
| here, all 52 | 7056 | 17% | 34% |

- **A target moves one round region,** as a smile or a blink does, from 5 to 30% of the face and a sixth on average. The vertices go row by row, so a region is some 40 runs of them, where a real head's median is 18 to 165.
- **The scattered ones** move as many vertices, in runs of 9 from all over the face. No artist's target does. They are there to show what the order of a file's vertices may cost at worst, and have no limit.
- **The bodies'** 8 targets each move every vertex, as an outfit's or a build's do, the dearest a body gets. A body has 3025 vertices and 50 joints, four to a vertex.
