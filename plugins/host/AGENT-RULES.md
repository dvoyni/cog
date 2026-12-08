# host rules

## Code

- A window, input or IME call runs on the thread its system requires, and only that requirement binds a thread: AppKit's calls on the main thread, a Win32 window's on the thread that made it. On the desktop, host makes every call in platform's `ProcessEvents`, input's `ProcessInput` and its own start and stop tasks, which are pinned, so each binding's memory is used from that one thread, with no lock. Where the system requires no thread of the kernel, as on Android, the calls run where the system makes or allows them: Android's callbacks on Java's main thread, the input queue on host's own input thread, the pump on the kernel's; what one thread hands another goes through a lock or a queue. (`docs/design.md`, *The main thread and the pump*, *Android: the window*, *Android: touch, back and keys*)
- A callback the system makes (the `WndProc`, an AppKit delegate or view method, a libwayland dispatcher, libdecor's callbacks) writes what it receives into the plugin's buffers and returns; `Pump` decodes and reports. The one exception is libdecor's configure callback, which also acknowledges the configure with `libdecor_frame_commit` before it returns, since libdecor frees the configure as the callback returns. (`docs/design.md`, *The main thread and the pump*, and *Linux: Wayland*)
- The pump and the input path allocate nothing: calls through `SyscallN` over a reused package-level argument array, every pointer handed to the system into package storage, selectors and classes cached at start, a float through a reused `NSInvocation` on macOS, never `objc.ID.Send` or `LazyProc.Call` there. An exception is one `docs/design.md`'s *Documented limits* names.
- A system library is loaded only where `docs/design.md` names it, and nothing is shipped: a library some systems lack has the fallback the design gives.
- The plugin and its `internal/` packages build without cgo for windows, linux and darwin on amd64 and arm64, and a change is checked with `go vet` for each of the six at `CGO_ENABLED=0`. They build for android/arm64 with cgo too, the NDK's `clang` and `clang++` with `--target=aarch64-linux-android29` as `CC` and `CXX`, and a change is checked with `go vet` there as well. cgo is in `_android` files alone; Go builds `_linux` files for Android, so a Linux file other than the evdev key table's takes `!android`.

## Tests

- The plugin is tested through `platform/platformtest`, the shared suite, by its `Driver` in this package's tests: a real system event where the system makes one unattended, otherwise an event shaped as the system's fed into the plugin's own decoder, never a change to the plugin's state. The `Driver`'s "make" methods allocate nothing.
- The keymap and Compose readers are tested against the keymaps and Compose files libxkbcommon was compared with, and the D-Bus client against a real session bus, skipping without one.

## Docs

- A limit goes in both `docs/design.md`'s *Documented limits* and the guide's *Limits*, `docs/README.md`.
- A change to `Config` or to the libraries the plugin loads updates the guide's *Configuring* or *What a player's system needs* in the same change.
- The guide's Go listing compiles verbatim as a `main` package in a scratch module of the repository, for windows, linux and darwin.
