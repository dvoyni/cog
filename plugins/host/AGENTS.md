# host

The plugin that implements platform's window and URL seams and input's keyboard and mouse seam on Windows, Linux (X11 and Wayland) and macOS, in Go against each system's own API, with no cgo and nothing shipped. Its bindings are its own `internal/` packages: `win32`, `appkit`, `x11`, `wayland`, `xkb` and `dbus`. It builds for Android on arm64 with cgo, where it holds the APK's entry point and logcat redirect, in C, and the activity's one window, which draws, and its public subpackage `android` holds the activity's state, the APK's assets as an `fs.FS` and the data path, which platform's filesystems read there; the rest of Android, its lifecycle and input, is not built yet: `docs/spec-android.md` specifies it. Its spec is `docs/design.md`, and each system's calls and measurements are in the research it links. Its guide, listing it, configuring it and what a player's system needs, is `docs/README.md`.

Read and follow `AGENT-RULES.md`, beside this file: this folder's rules.
