# Prefabs, measured

`bench.c` puts copies of a prefab into a world with a scene, 1000 of 50 entities and one of 5000, and times recording and draining them, scene's first update after, which derives all they need, and the update after that. It runs by hand, outside the suite, and passes or fails nothing. What it is held to, and what it gave, is in [architecture.md](../../docs/architecture.md#prefabs), Prefabs.

`saves.c`, in the same program, times a world's save after them, of 1000 and of 10 000 entities as a game has them, some with a text the game made and some that name others: writing it as JSON, reading that into a command buffer of a new world, and draining the buffer. What it gave is in the same doc, [A world's save](../../docs/architecture.md#a-worlds-save).

Platform and gfx are headless, so no device is timed, and the desktop needs no display.

- **Natively,** in ReleaseFast: `zig build bench-prefabs`.
- **On the web,** in ReleaseSmall, as a web game ships: `zig build bench-prefabs -Dtarget=wasm32-wasi`. It runs in Playwright's Chromium, as the web's test programs do, so it needs node, with Playwright where `NODE_PATH` points, and on Linux a display: put `xvfb-run` before it. The page is served isolated from other origins, since a page's clock steps by 100 µs otherwise and by 5 so.

Each of the first rows is one of the two, in a new world, or `again`, once the copies there were destroyed, where ecs and scene have their memory already. Each of the last is a save, with its text's size in MB. Each column is the least and the median of 60 rounds, 40 for a save, in milliseconds. What else the machine does only adds to a time, so compare the least, and to compare two builds run them by turns, several times each.
