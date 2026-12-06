# sdl3

The plugin that implements platform's window seam and input's keyboard and mouse seam over SDL3 3.4.22, and platform's URL seam over `libs/desktop`, on Windows, Linux (X11 and Wayland) and macOS, called through purego with no cgo. Its binding is `internal/sdl`: the subset of SDL's functions it calls, written by hand against SDL's headers, which `internal/sdl/headers` holds, and `Load`, which opens the library the redist module's `sdl3` finds and checks its version. Its spec is `docs/design.md`, and its guide, shipping on each system included, `docs/README.md`.

Read and follow `AGENT-RULES.md`, beside this file: this folder's rules.
