# steamcheck plugin

`cmd/steamcheck`' own plugin, listed after storefront and host. Its
`Init` opens Steam on app 480 with `steamworkshop.NewBackend` and binds the
backend, answering `steamworkshop.ErrRelaunching` when Steam starts the app
again, and binds platform's on-screen keyboard, which nothing binds on the
desktop, and URL opener, which host, listed before it, binds, with
`steamworkshop.NewOnScreenKeyboard` and `steamworkshop.NewURLOpener`. Once
host has opened the window, it prints the language and the player's
name, and on each update beat it does what the buttons pressed ask: unlock
`ACH_WIN_ONE_GAME`, set `NumGames`, show Steam's keyboard and hide it through
platform's `OnScreenKeyboard`, show Portal 2's store page, and open a web page
through platform's `URLOpener`, a keyboard pressing them through the keyboard
gamepad. It clears the window each frame, so that Steam's overlay
has frames to draw over, and quits the supervisor when the player asks to close
the window.

```go
configs := map[kernel.PluginName]any{
	plugin.PluginName: &plugin.Config{Supervisor: supervisor, ResetStats: true},
}
```

## Kernel surface

- **Resources it installs:**
  - `Handlers`: `Begin`, `Update`, `PrintText`, `Clear` and `Quit`, to order
    handlers around.
  - a private resource of the check: the window, and the stat's value set
    last.
- **Resources it reads from other plugins:** `platform.Tasks`, `input.Tasks`
  and `storefront.Tasks`, in its `Init`; `*input.State`, for read;
  `storefront.Storefront`, for read and for write; `input.KeyboardGamepad`,
  `input.EditedTextFields` and `platform.OnScreenKeyboard`, for write;
  `platform.URLOpener`, for read; and render's `Frame` parameter.
- **Events it publishes:** none.
- **Events it subscribes to:**
  - `platform.WindowOpenedEvent` (`Handlers.Begin`): it notes the window, maps
    the keys onto the keyboard gamepad, and prints the language, the player's
    name and what each button does.
  - `metronome.UpdateEvent` (`Handlers.Update`): it runs platform's pump and
    `ProcessInput`, does what the buttons pressed ask, and runs storefront's
    `Pump`.
  - `input.TextEvent` (`Handlers.PrintText`): it prints what was typed.
  - `render.FrameEvent` (`Handlers.Clear`): it clears the window.
  - `platform.CloseRequestedEvent` (`Handlers.Quit`): it quits
    `Config.Supervisor`, whose kernel closes the window as it stops.
- **Sockets it declares:** none.
- **Sockets it binds,** each by `BindSocket`: `storefront.BackendSocket`,
  with `kernel.Fill` of the backend `steamworkshop.NewBackend` answers;
  `platform.OnScreenKeyboardSocket`, with
  `steamworkshop.NewOnScreenKeyboard`, in place of what was bound before;
  and `platform.URLSocket`, with `steamworkshop.NewURLOpener`, wrapping
  host's, listed before it, which it hands what the overlay does not take.
