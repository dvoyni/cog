# gamepad

The plugin that fills input's `GamepadSocket` with the machine's gamepads, over Ebitengine's gamepad layer vendored in `internal/`: XInput, DirectInput and Sony HID on Windows, evdev on Linux, GameController and IOKit on macOS, the Gamepad API in the browser, and none on Android, where it only builds. Its spec is `docs/design.md`.

- A change to the vendored code is listed in `internal/README.md`, *Changes from upstream*, and marked `Modified for cog` where it is made, so a refresh from upstream can repeat it.
- What only a real gamepad shows is a step of `docs/handcheck.md`, run with `cmd/printgamepads`, which prints what the machine's gamepads do with no window open.
