# Skeletal animation and morph targets, measured

`bench.c` times what `mesh_anim` does in a frame, for a scene of characters, of windmills or of chests, and a motion's first play, where its box is made, and what morph targets add to it. `models.c` makes what stands in them, in code: a character of 50 joints, its 16 motions of 1.4 seconds, each turning every joint at 30 keys a second, and a thing of one joint; `targets.c` the meshes with targets and the clips that move them; and `packing.c` a face of 60 targets, and times it packed. It runs by hand, outside the suite, and has no limit of its own: it fails only where a scene bends or moves other meshes than it should, where one that stands still is written, or one that turns or grows is not, and where the face does not load. What it is held to, and what it gave, is in architecture.md, [What skeletal animation costs](../../docs/architecture.md#what-skeletal-animation-costs) and [What morph targets cost](../../docs/architecture.md#what-morph-targets-cost).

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
| faces, each playing a clip | 10 characters that play a motion each, and over it a clip of 10 seconds with a track for each of their mesh's 52 targets, some 30 above 0 at a time |
| in view, 2 weights changing | the first, with a mesh of 20 targets, 2 of which the game gives each character another weight before every update |
| standing still, 2 weights on | the fourth, 1000 on the web too, with that mesh and 2 weights given once |
| a motion's first play | one character given a motion that nobody has played yet |
| the same, of a face's clip | one face given a clip that nobody has played yet |
| a face of 60 targets packed | one call of `morph_mesh_create`, for 7056 vertices with normals, a sixth of which each target moves at most |
| the longest frame as it loads | the same face from a model's file in memory, 10 MB |

Below each of the three with targets come the same scene without them, and what the targets add, the difference, which is what they are held to. For the weights that change there are also the game's calls that set them, which no other row has.

Each column is the least and the median of 200 frames, in milliseconds: all of `mesh_anim`'s time in the frame, then its two parts, the update's, what hangs on joints and the boxes, and the draw's, the poses, the joints' matrices, the weights of targets and the dispatch that moves vertices, prepared and recorded. The face packed is timed 20 times, and has one column, whole. The least of the first column need not be the sum of the others'. What scene, ecs and gfx do beside it is not in them. The first seven scenes run before any mesh with targets is made, as in a game without.

**That the draw's part of targets is timed** though there is no device: `mesh_anim` leaves it out while the dispatch's pipeline is not ready, and headless gfx makes it ready as a device does, within the 10 frames before those timed. Each frame timed is checked: every mesh with targets was given moved vertices, and they were then dispatched, which only happens past that point.

**The longest frame** is one piece of the loader's work, the packing, with little beside it. A test's clock stands still, so the background budget bounds no frame here; in a game it does, but interrupts no piece, so a frame there may be longer by the budget's 4 ms. A device's upload is not in it.

What else the machine does only adds to a time, so compare the least, and to compare two builds run them by turns, several times each.
