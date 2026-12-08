# steamcheck plugin

`cmd/steamcheck`' own plugin, listed after storefront. It binds nothing:
the steamworkshop plugin, which `main` lists after host, opens Steam on app
480 and binds storefront's backend and platform's on-screen keyboard and URL
opener. Once host has opened the window, it prints the language and the player's
name, and on each update beat it does what the buttons pressed ask: unlock
`ACH_WIN_ONE_GAME`, set `NumGames`, show Steam's keyboard and hide it through
platform's `OnScreenKeyboard`, show Portal 2's store page, and open a web page
through platform's `URLOpener`, a keyboard pressing them through the keyboard
gamepad. It clears the window each frame, so that Steam's overlay
has frames to draw over, and terminates the supervisor when the player asks to close
the window.

```go
configs := map[kernel.PluginName]any{
	plugin.PluginName: &plugin.Config{Supervisor: supervisor},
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
  - `platform.CloseRequestedEvent` (`Handlers.Quit`): it terminates
    `Config.Supervisor`, whose kernel closes the window as it stops.
- **Sockets it declares:** none.
- **Sockets it binds:** none; the steamworkshop plugin binds
  `storefront.BackendSocket`, `platform.OnScreenKeyboardSocket` and
  `platform.URLSocket`.
