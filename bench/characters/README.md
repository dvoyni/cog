# Skeletal animation, measured

`bench.c` times what `skeletal_anim` does in a frame, for a scene of characters, of windmills or of chests, and a motion's first play, where its box is made. `models.c` makes what stands in them, in code: a character of 50 joints, its 16 motions of 1.4 seconds, each turning every joint at 30 keys a second, and a thing of one joint. It runs by hand, outside the suite, and has no limit of its own: it fails only where a scene bends other meshes than it should, or where one that stands still is written, or one that turns is not. What it is held to, and what it gave, is in [architecture.md](../../docs/architecture.md#what-skeletal-animation-costs), What skeletal animation costs.

Platform and gfx are headless, so no device is timed, and the desktop needs no display. The library is in single-thread mode, on the desktop too, so all of it is one thread's time.

- **Natively,** in ReleaseFast: `zig build bench-characters`.
- **On the web,** in ReleaseSmall, as a web game ships: `zig build bench-characters -Dtarget=wasm32-wasi`. It runs in Playwright's Chromium, as the web's test programs do, so it needs node, with Playwright where `NODE_PATH` points, and on Linux a display: put `xvfb-run` before it. The page is served isolated from other origins, since a page's clock steps by 100 µs otherwise and by 5 so: a 0 there is less than 5 µs.

Each row is a scene, with how many characters or things it has:

| Row | What it is |
|---|---|
| in view, playing | each character loops one motion, from a moment of its own |
| in view, everything at once | one motion fades into another, two more come in over them from the chest up, and the game turns the chest: the load the research timed |
| out of view, playing | the first, where no camera sees it |
| in view, standing still | each holds the end of its motion, so no pose is made, and the frame's matrices are |
| in view, each with a sword | the first, with an entity hung on a hand, so the update makes the poses |
| windmills | one joint each, an entity of its own, turning, and no skin |
| shut chests | the same, opened and shut again: nothing is written |
| a motion's first play | one character given a motion that nobody has played yet |

Each column is the least and the median of 200 frames, in milliseconds: all of `skeletal_anim`'s time in the frame, then its two parts, the update's, what hangs on joints and the boxes, and the draw's, the poses and the joints' matrices. The least of the first column need not be the sum of the others'. What scene, ecs and gfx do beside it is not in them. What else the machine does only adds to a time, so compare the least, and to compare two builds run them by turns, several times each.
