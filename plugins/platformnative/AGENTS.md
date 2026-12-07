# platformnative

The plugin that implements platform's window and URL seams and input's keyboard and mouse seam on Windows, Linux (X11 and Wayland) and macOS, in Go against each system's own API, with no cgo and nothing shipped. Its bindings are its own `internal/` packages: `win32`, `appkit`, `x11`, `wayland`, `xkb` and `dbus`. Its spec is `docs/design.md`, and each system's calls and measurements are in the research it links. Its guide, listing it, configuring it and what a player's system needs, is `docs/README.md`.

Read and follow `AGENT-RULES.md`, beside this file: this folder's rules.
