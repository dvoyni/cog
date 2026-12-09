# platform/headless

`github.com/dvoyni/cog/plugins/platform/headless` is the plugin that fills
[platform](../README.md)'s window, on-screen keyboard and operating system
seams without an operating system, for tests and a game with no window. Its
windows open and close as platform asks, with zero native handles, and take
the size, safe area, monitor and focus a test gives them; its keyboard always
opens, and covers the area a test sets; and it tells the operating system its
`Config` names, so a test pretends to be Android or iOS on the desktop, or
`platform.OperatingSystemUnknown` when it names none. A test takes the
windows and the keyboard through its `Config`:

```go
configs := map[kernel.PluginName]any{
	headless.PluginName: &headless.Config{
		TakeWindows:          func(taken *headless.Windows) { windows = taken },
		TakeOnScreenKeyboard: func(taken *headless.OnScreenKeyboard) { keyboard = taken },
		OperatingSystem:      platform.OperatingSystemAndroid,
	},
}
supervisor.Spawn(configs, 2, platform.NewPlugin(), headless.NewPlugin(), test)
```

## Kernel surface

- **Resources it installs:** none.
- **Resources it reads from other plugins:** none.
- **Events it publishes:** none; platform publishes what its windows report.
- **Events it subscribes to:** none.
- **Sockets it declares:** none.
- **Sockets it binds,** each by `BindSocket` with `kernel.Fill`, refusing one
  bound before: `platform.WindowsSocket`, with its `Windows`, made with
  `Config.Windows`, `platform.OnScreenKeyboardSocket`, with its
  `OnScreenKeyboard`, and `platform.OperatingSystemSocket`, answering
  `Config.OperatingSystem`, `OperatingSystemVersion`, `DeviceModel` and
  `DeviceManufacturer`. Listed beside another window system, such as host, the
  spawn fails, naming both.

It names no dependency: it fills platform's sockets wherever platform is
listed.

See [platform's design](../docs/design.md#the-headless-plugin).
