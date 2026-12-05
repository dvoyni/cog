# gogpu: guide

How an application runs on the gogpu plugin. The design behind it is in
[`design.md`](design.md).

## Spawning

The application spawns its kernel from the main thread, with metronome,
platform and gfx listed before gogpu, and input beside them:

```go
func init() { runtime.LockOSThread() }

func main() {
	s := kernel.NewSupervisor(nil)
	config := map[kernel.PluginName]any{
		metronome.PluginName: &metronome.Config{Tracks: tracks},
		gogpu.PluginName:     &gogpu.Config{MainWindow: platform.WindowEntry{Title: "My game", Size: platform.Size{Width: 1280, Height: 720}}},
	}
	if _, err := s.Spawn(config, runtime.GOMAXPROCS(0), // on the main thread
		metronome.NewPlugin(),
		platform.NewPlugin(),
		input.NewPlugin(),
		gfx.NewPlugin(),
		gogpu.NewPlugin(),
		game,
	); err != nil {
		panic(err)
	}
	for s.WaitMainThread() {
		s.TickMainThread()
	}
}
```

- **Main thread.** gogpu starts its platform and adapter at gfx's first
  call, and requests its device at the next, both inside `Spawn`, and every
  window and frame call runs on the thread that started it, as does its stop
  at the kernel's teardown. Spawning from another goroutine is not checked
  and fails on macOS. On Android the fork's bootstrap runs `main.main` on a
  thread of its own, which is the main thread there.
- **Order.** gogpu reads `gfx.Tasks` in its `Init` to pin them, so it comes
  after gfx and platform. It binds input's keyboard and mouse, so input is
  listed too, anywhere before or after it.

## Configuring

The plugin's part of the kernel's config is a `*gogpu.Config`:

- **`Backend`:** leave it zero for gogpu's choice on each OS: Metal on macOS,
  Vulkan on Linux, Windows and Android. Set it to try DX12 on Windows, or in a test.
- **`MainWindow`:** the window opened at start, as a `platform.WindowEntry`.
  Zero opens none; the application opens its windows through
  `platform.WindowManager`.
- **`HardwareAdapterOnly`:** on a machine with no GPU, where `Backend` finds
  no hardware adapter, the plugin falls back to wgpu's software adapter,
  which draws on the CPU, many times slower, and whose `AdapterInfo` has
  `DeviceType` `gfx.DeviceTypeCPU`. Set it to fail `Spawn` there instead,
  with an error that `errors.Is` matches to `wgpu.ErrNoHardwareAdapter`.

The device is gfx's to configure: `gfx.Config`'s `PowerPreference`,
`RequiredFeatures` and `RequiredLimits` reach gogpu, and
`ForceFallbackAdapter` picks wgpu's software adapter, for pixels without a
GPU.

## Shaders

Preprocess WGSL through the device, from a task holding `kernel.Read[gfx.Device]`
and `kernel.Read[platform.FS]`, then create the module from the text:

```go
source, err := device.PreprocessShader(files.Get(), "shaders/lit.wgsl", defines)
```

A failed directive answers a `gfx.ErrShaderSource`, naming the file and line.

## Capturing a frame

`RequestCapture(window)` captures the first frame acquired after the
request, on every backend. `CapturedEvent` arrives a frame later, and
`ReadCapture` answers its `image.NRGBA`. Comparing it with anything is the
caller's work. The plugin draws a captured frame into a texture of its own,
made for that frame, then onto the window, so the window shows what was
captured. A capture is a one-off request: one a frame works, but makes and
frees a window-sized texture each time.

## Opening a URL

A game opens a URL through platform's `URLOpener`, as
[platform's guide](../../platform/docs/README.md#opening-a-url) shows. On
Windows, macOS and Linux the plugin opens it with the system's own command,
`rundll32`, `open` or `xdg-open`, in what the system has registered for its
scheme, the default browser for `https://`. Its error says only that the
command did not start. On Android it starts the browser or the app that takes
the URL, as a link in any other app does, and the game keeps running behind
it. Its error says that no app takes the URL, such as one of a scheme nothing
on the phone knows, or that no activity lives, while Android has destroyed
the game's activity and not yet created it again.

## The on-screen keyboard

A game shows and hides the on-screen keyboard through platform's
`OnScreenKeyboard`, as
[platform's guide](../../platform/docs/README.md#the-on-screen-keyboard) shows, and ui does it for
its text fields. On Android, under the fork's `org.gogpu.GoGPUActivity`,
`Show` opens Android's keyboard at the bottom of the screen and answers true;
what is typed on it arrives as the window's text, a rune at a time, and its
deletions as `KeyBackspace` presses, so a field that takes a physical
keyboard's typing takes it too. While it shows, `CoveredArea` answers the
window's width up from the bottom to the keyboard's top, and ui keeps the
field being edited above it. The area arrives once the keyboard has opened,
a few frames after `Show`. Under a plain `NativeActivity`, and on
Windows, macOS and Linux, which have none, `Show` answers false, as it always
has on the desktop, and `CoveredArea` is empty.

## The safe area

On Android, platform's `WindowManager.SafeArea` is the window less the
display cutout and the system bars shown over it, and `SafeAreaEvent` follows
it as the phone turns and the bars show or hide, so ui's roots stay clear of
the notch and the navigation bar, as
[ui's guide](../../ui/docs/README.md#the-safe-area) shows. A hidden status
bar and the edges that take the system's swipes leave it as it is. It needs
the fork's `org.gogpu.GoGPUActivity`, as the keyboard does: under a plain
`NativeActivity` it is the whole window, as on Windows, macOS and Linux.

## Building for Android

A game for Android is the shared library a NativeActivity loads, arm64 for
API 29 and later, built with cgo and the NDK's clang, its `main` the one it
has on the desktop: [the fork's README](https://github.com/dvoyni/gogpu#android) gives the command.
For the on-screen keyboard and the safe area, the APK holds the fork's
`org.gogpu.GoGPUActivity`, compiled to its `classes.dex`, and its manifest
names that class, without `android:hasCode="false"`, as the same README
says.

Its log is in logcat, with no code in the game: everything it writes to
stdout and stderr shows under the tag `CogLog`, stdout at INFO and stderr at
WARN, each line an entry and a line over 4000 bytes in pieces. That is Go's
`fmt`, `log` and `slog`, the kernel's warnings and debug lines, and what C
libraries write. A panic also shows under the runtime's own tag, `Go`.
Read both with:

```bash
adb logcat -s CogLog Go
```

On the desktop, stdout and stderr are as they were.

## Limits

- Wayland supports one window; a second fails to open.
- Android has one window, always fullscreen, and no cursor: a second window
  fails to open, and the window's title, size and cursor change nothing.
- A panic on Android reaches logcat as its first line alone, under `Go` and
  `CogLog` alike.
- Committed text from the IME, the emoji picker and dictation arrives on
  Windows only.
- Metal never reports a device loss, so gfx never recovers there.
- On Windows the frame freezes while a window is dragged or resized.
