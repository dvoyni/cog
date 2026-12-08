# androidtest's test game plugin

The test game's own plugin, listed after input. It prints a line for each
event platform and input publish, `event` followed by its type and fields, so
androidtest's checks read them from logcat. On each `metronome.UpdateEvent`
it runs platform's pump and input's `ProcessInput`, and then acts on the keys
pressed, printing a line `game` saying what it did: `KeyE` edits a text field
and shows the on-screen keyboard, `KeyU` opens an https URL and `KeyN` one of
a scheme no app takes, and `KeyQ` closes the window and terminates the game.
It has no `Config`.

## Kernel surface

- **Resources it installs:**
  - `Handlers`: `Update`, to order handlers around.
- **Resources it reads from other plugins:** `platform.Tasks` and
  `input.Tasks`, in its `Init`; `*input.State` and `platform.URLOpener`, for
  read; `*platform.WindowManager`, `input.EditedTextFields` and
  `platform.OnScreenKeyboard`, for write.
- **Events it publishes:** none.
- **Events it subscribes to:** `metronome.UpdateEvent` (`Handlers.Update`);
  to print them, platform's `WindowOpenedEvent`, `NativeHandleEvent`,
  `WindowClosedEvent`, `CloseRequestedEvent`, `ResizeEvent`, `SafeAreaEvent`,
  `OrientationEvent`, `ApplicationSuspendedEvent`, `ApplicationResumedEvent`,
  `LowMemoryEvent` and `FocusEvent`, and input's `KeyEvent`, `TextEvent`,
  `LayoutChangedEvent`, `PointerEnterEvent` and `PointerLeaveEvent`.
- **Sockets it declares:** none.
- **Sockets it binds:** none.
