# sdl3: guide

How a game runs on the sdl3 plugin, beside [wgpunative](../../wgpunative/docs/README.md),
on Windows, Linux (X11 and Wayland) and macOS, and how it ships there. The
design behind it is in [`design.md`](design.md), and what stands for each of
the gogpu plugin's tests in [`gogpu-tests.md`](gogpu-tests.md). It assumes the
[platform](../../platform/docs/README.md) and
[input](../../input/docs/README.md) guides.

- [Listing the plugins](#listing-the-plugins)
- [Configuring](#configuring)
- [Where SDL3 is found](#where-sdl3-is-found)
- [Text fields and the input method](#text-fields-and-the-input-method)
- [Opening a URL](#opening-a-url)
- [Shipping a game](#shipping-a-game)
- [Limits](#limits)

## Listing the plugins

A game lists `sdl3` for its windows, keys and mouse, and `wgpunative` for the
GPU, where it would list `gogpu`, and spawns its kernel from the main thread.
`tracks` stands for the game's metronome tracks and `game` for its own
plugin; cog's README spawns a complete program with both:

```go
package main

import (
	"fmt"
	"os"
	"runtime"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/gfx"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/metronome"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/sdl3"
	"github.com/dvoyni/cog/plugins/wgpunative"
)

// SDL, like every window system, is called from the main thread, which
// LockOSThread keeps for main.
func init() { runtime.LockOSThread() }

func main() {
	s := kernel.NewSupervisor(nil)
	config := map[kernel.PluginName]any{
		metronome.PluginName: &metronome.Config{Tracks: tracks},
		sdl3.PluginName:      &sdl3.Config{MainWindow: platform.WindowEntry{Title: "My game", Size: platform.Size{Width: 1280, Height: 720}}},
	}
	if _, err := s.Spawn(config, runtime.GOMAXPROCS(0),
		metronome.NewPlugin(),
		platform.NewPlugin(),
		input.NewPlugin(),
		gfx.NewPlugin(),
		sdl3.NewPlugin(),
		wgpunative.NewPlugin(),
		game,
	); err != nil {
		fmt.Fprintln(os.Stderr, err)
		os.Exit(1)
	}
	for s.WaitMainThread() {
		s.TickMainThread()
	}
}
```

- **Order.** sdl3 comes after platform, whose `WindowManager` its `Init`
  opens the main window in, and input is listed too, before or after it,
  since sdl3 binds input's keyboard and mouse. wgpunative comes after gfx,
  whose `Tasks` its `Init` pins.
- **Main thread.** SDL wants every call on the main thread, on every system.
  sdl3 starts SDL's video from a task of its own pinned there, and makes every
  other call from platform's `ProcessEvents` and input's `ProcessInput`, which
  their plugins pin. Spawning from another goroutine is not checked, and
  breaks SDL's rule.
- **From gogpu.** The game's code stays as it is; its plugin list and config
  change:

  | gogpu's | sdl3's and wgpunative's |
  |---|---|
  | `gogpu.NewPlugin()` | `sdl3.NewPlugin()`, `wgpunative.NewPlugin()` |
  | `gogpu.Config.MainWindow` | `sdl3.Config.MainWindow` |
  | `gogpu.Config.Backend`, `HardwareAdapterOnly` | `wgpunative.Config.Backend`, `HardwareAdapterOnly` |

- **The `redist` module.** The libraries come with cog, in its nested module
  `github.com/dvoyni/cog/redist`, which cog's `go.mod` requires; until its
  first tag a game replaces it, as [cog's README](../../../README.md) says.

## Configuring

The plugin's part of the kernel's config is a `*sdl3.Config`:

- **`MainWindow`:** the window opened at start, as a `platform.WindowEntry`.
  Zero opens none; the game opens its windows through `platform.WindowManager`.
- **`LibraryDir`:** a folder holding SDL3, the plugin joining the system's
  file name to it: `SDL3.dll`, `libSDL3.so.0` or `SDL3.framework/SDL3`. The
  same folder serves every system, so a game needs no `GOOS` switch. Empty,
  or a folder without the file, goes on to the shipped place and the
  embedded copy. A game that ships its libraries where the plugins look
  leaves it empty.

wgpunative's `Config` has a `LibraryDir` of its own, for wgpu-native's file:
[wgpunative's guide](../../wgpunative/docs/README.md#configuring).

## Where SDL3 is found

The plugin's `Init` looks in this order, and the first file it finds is the
one loaded:

1. `Config.LibraryDir`, if set;
2. beside the executable, symlinks resolved, or in `Contents/Frameworks`
   when the executable is in a `.app`'s `Contents/MacOS`;
3. the copy embedded in the build, written once to the user's cache folder,
   `os.UserCacheDir()`, under `cog/SDL3-3.4.22-<hash>/`, and loaded from
   there. The hash is the first 12 hex digits of
   the SHA-256 of the embedded files, so two architectures, or two builds of
   one version, never share a folder.

So `go run`, `go test` and CI need nothing: the third place always has a copy.
The cache folders are `~/Library/Caches/cog` on macOS, `$XDG_CACHE_HOME/cog`
or `~/.cache/cog` on Linux, and `%LocalAppData%\cog` on Windows; deleting
them only makes the next run write them again.

**The `nolibraries` build tag** leaves the embedded copies out, SDL3's,
wgpu-native's and Steam's alike, about 4.5 MB on Windows and Linux and 7.5 MB
on macOS. A shipped game is built with it, so that a library missing from
its folder is an error, not a copy written to the player's cache. That error
fails the spawn, naming the file and every folder looked in:

```
kernel: plugin "sdl3" failed to init: sdl3: redist: SDL3.framework/SDL3 is in none of the folders looked in (/Users/me/mygame/build), and this build embeds no copy of it
```

A Windows build made with `-H=windowsgui` has no console to print that error
to, so a game missing a DLL just doesn't start. Check a shipped folder once
with a console build, without `-H=windowsgui`, or have the game write a
failed spawn's error somewhere the player sees it, such as a log file or a
message box.

The spawn fails too when the file found is an SDL other than 3, or older
than 3.4.22, or when the process already loaded another SDL file: a process
holds one SDL. The plugin always loads its file by absolute path, never the
system's SDL or the Steam Runtime's by name.

## Text fields and the input method

SDL's text input is on in a window only while a text field is edited there,
which [ui](../../ui/docs/README.md) tells input, and input tells sdl3. So an
input method never catches gameplay keys: W moves the player rather than
start a composition. While a field is edited, its area is SDL's text input
area, so the input method's candidates show beside it. Committed text arrives
as input's text, a character at a time, on every system, from an input
method, dead keys or Compose alike.

## Opening a URL

A game opens a URL through platform's `URLOpener`, as
[platform's guide](../../platform/docs/README.md#opening-a-url) shows, sdl3
opening it with the system's own command. sdl3 binds no on-screen keyboard: platform's `OnScreenKeyboard.Show` answers false
on the desktop.

## Shipping a game

A shipped game is built with `-tags nolibraries` and carries its system's
libraries where the plugins look: beside the executable on Windows and Linux,
and in its `.app`'s `Contents/Frameworks` on macOS. On macOS that is not a
choice: the hardened runtime a notarized game runs under loads no library
written at run time, as the embedded copy is, nor any not signed with the
game's own Team ID.

| System | The folder | SDL3 | wgpu-native |
|---|---|---|---|
| Windows, amd64 and arm64 | `MyGame\`, beside `mygame.exe` | `SDL3.dll` | `wgpu_native.dll` |
| Linux, amd64 and arm64 | `MyGame/`, beside `mygame` | `libSDL3.so.0` | `libwgpu_native.so` |
| macOS, one universal build | `MyGame.app/Contents/Frameworks/` | `SDL3.framework`, whole | `libwgpu_native.dylib` |

### The files

The files are the ones the plugins check their versions against: SDL3 3.4.22,
and wgpu-native v29.0.1.1 from cog's fork's release `v29.0.1.1-cog.3`. Each
is in the `redist` module, gzipped, each system's in a folder named for it,
and a game takes them from the module its own build uses, so that they are
always the version its plugins load:

```bash
REDIST=$(go list -m -f '{{.Dir}}' github.com/dvoyni/cog/redist)
ls "$REDIST/sdl3" "$REDIST/wgpunative"
# sdl3:       darwin  linux_amd64  linux_arm64  windows_amd64  windows_arm64 …
# wgpunative: darwin  linux_amd64  linux_arm64  windows_amd64  windows_arm64 …
```

Run it in the game's own module. Where they come from:

- **SDL3 for Windows** is `SDL3.dll` from SDL's release zips, importing
  Windows' own DLLs alone.
- **SDL3 for Linux** is built by cog's workflow `sdl3-linux.yml` in the Steam
  Runtime 3 (sniper) SDK, so it needs no glibc newer than 2.31: Ubuntu 20.04
  and later, Debian 11 and later, and Steam's runtime. It links glibc alone
  and opens the rest as it starts: `libX11.so.6` for X11, and
  `libwayland-client.so.0`, `libwayland-cursor.so.0`, `libwayland-egl.so.1`
  and `libxkbcommon.so.0` for Wayland, which a desktop session has.
- **SDL3 for macOS** in `redist` is the universal framework's library and its
  `Info.plist` alone, laid out flat, for development: codesign finds its seal
  broken. A shipped game carries the whole `SDL3.framework` from SDL's
  release `.dmg` instead, as [the macOS steps](#macos-the-app) do.
- **wgpu-native** is the fork's release files, which
  [wgpunative's guide](../../wgpunative/docs/README.md#shipping) lists with
  what each needs.

Every library a game's plugins take from `redist` ships the same way. A game
on Steam takes Steam's library from `$REDIST/steam`:
`steam_api64.dll` beside the executable on Windows amd64, `libsteam_api.so` on
Linux amd64, and `libsteam_api.dylib` in `Contents/Frameworks`, signed as
wgpu-native's dylib is, on macOS.

### Windows

Built from any system with Go, from a shell with `gunzip` (macOS, Linux, or
Git Bash and WSL on Windows), for amd64, or arm64 with `ARCH=arm64`:

```bash
ARCH=amd64
REDIST=$(go list -m -f '{{.Dir}}' github.com/dvoyni/cog/redist)
GAME=dist/MyGame-windows-$ARCH
mkdir -p $GAME
CGO_ENABLED=0 GOOS=windows GOARCH=$ARCH go build -tags nolibraries -ldflags=-H=windowsgui -o $GAME/mygame.exe .
gunzip -c "$REDIST/sdl3/windows_$ARCH/SDL3.dll.gz" > $GAME/SDL3.dll
gunzip -c "$REDIST/wgpunative/windows_$ARCH/wgpu_native.dll.gz" > $GAME/wgpu_native.dll
```

`-H=windowsgui` opens no console window beside the game; leave it out to keep
one, with the game's stdout and stderr in it. From PowerShell on Windows,
which has no `gunzip`:

```powershell
$arch = "amd64"
$redist = go list -m -f '{{.Dir}}' github.com/dvoyni/cog/redist
$game = "$PWD\dist\MyGame-windows-$arch"
New-Item -ItemType Directory -Force $game | Out-Null
$env:CGO_ENABLED = "0"; $env:GOOS = "windows"; $env:GOARCH = $arch
go build -tags nolibraries "-ldflags=-H=windowsgui" -o "$game\mygame.exe" .
# The variables last for the rest of the window's session; clear them so a
# later go run or go test builds for this machine again.
Remove-Item Env:CGO_ENABLED, Env:GOOS, Env:GOARCH
function Expand-Gzip($from, $to) {
    $in = [IO.File]::OpenRead($from)
    $gzip = [IO.Compression.GZipStream]::new($in, [IO.Compression.CompressionMode]::Decompress)
    $out = [IO.File]::Create($to)
    $gzip.CopyTo($out)
    $out.Dispose(); $gzip.Dispose(); $in.Dispose()
}
Expand-Gzip "$redist\sdl3\windows_$arch\SDL3.dll.gz" "$game\SDL3.dll"
Expand-Gzip "$redist\wgpunative\windows_$arch\wgpu_native.dll.gz" "$game\wgpu_native.dll"
```

The folder is the game: zip it, or hand it to an installer or a store. It
runs on Windows 10 and later, which Go needs, with nothing installed.

**Signing.** Windows loads an unsigned DLL, but Smart App Control, on Windows
11, blocks unknown unsigned code. A game that signs its executable signs both
DLLs with the same certificate, with `signtool` from the Windows SDK. It is
on the PATH only in Visual Studio's "Developer PowerShell"; elsewhere it is
at `C:\Program Files (x86)\Windows Kits\10\bin\<version>\x64\signtool.exe`:

```powershell
$game = "dist\MyGame-windows-amd64"
signtool sign /fd SHA256 /tr http://timestamp.digicert.com /td SHA256 /a "$game\mygame.exe" "$game\SDL3.dll" "$game\wgpu_native.dll"
signtool verify /pa "$game\mygame.exe" "$game\SDL3.dll" "$game\wgpu_native.dll"
```

`/a` picks the best certificate in the user's store; `/f file.pfx /p
password`, or the signing service's own options, name another.

### Linux

From any system with Go, for amd64, or arm64 with `ARCH=arm64`:

```bash
ARCH=amd64
REDIST=$(go list -m -f '{{.Dir}}' github.com/dvoyni/cog/redist)
GAME=dist/MyGame-linux-$ARCH
mkdir -p $GAME
CGO_ENABLED=0 GOOS=linux GOARCH=$ARCH go build -tags nolibraries -o $GAME/mygame .
gunzip -c "$REDIST/sdl3/linux_$ARCH/libSDL3.so.0.gz" > $GAME/libSDL3.so.0
gunzip -c "$REDIST/wgpunative/linux_$ARCH/libwgpu_native.so.gz" > $GAME/libwgpu_native.so
tar -C dist -czf $GAME.tar.gz MyGame-linux-$ARCH
```

The executable needs no `$ORIGIN` nor `LD_LIBRARY_PATH`: the plugins open
the libraries by absolute path, beside the executable, symlinks resolved, so
a symlink to it from `/usr/local/bin` works too. It runs under X11 or
Wayland, whichever the session has, SDL choosing, on glibc 2.31 and later.
The player needs a Vulkan driver, Mesa's, NVIDIA's or AMD's, which every
desktop distribution installs with its graphics stack; without one the spawn
fails with wgpunative's `ErrNoAdapter`.
Under Steam it runs inside the Steam Runtime as it is, and still loads its
own SDL, not the runtime's.

### macOS: the .app

A game for macOS ships as an `.app`, one universal bundle for Apple silicon
and Intel, on macOS 13 and later, Go 1.27's floor; a bare executable may
open behind other windows (see [Limits](#limits)). These steps need a Mac, with Xcode's command line
tools. The layout:

```
MyGame.app/
  Contents/
    Info.plist
    MacOS/
      mygame                     the game, arm64 and x86_64 joined
    Frameworks/
      SDL3.framework/            from SDL's .dmg, its symlinks kept
      libwgpu_native.dylib       from redist, already universal
    Resources/                   the icon, and the game's own files
```

**1. Build both architectures and join them with `lipo`:**

```bash
APP=dist/MyGame.app
mkdir -p build "$APP/Contents/MacOS" "$APP/Contents/Frameworks" "$APP/Contents/Resources"
CGO_ENABLED=0 GOOS=darwin GOARCH=arm64 go build -tags nolibraries -o build/mygame-arm64 .
CGO_ENABLED=0 GOOS=darwin GOARCH=amd64 go build -tags nolibraries -o build/mygame-amd64 .
lipo -create -output "$APP/Contents/MacOS/mygame" build/mygame-arm64 build/mygame-amd64
lipo -archs "$APP/Contents/MacOS/mygame"   # x86_64 arm64
```

**2. Add wgpu-native, and SDL3's framework from SDL's release `.dmg`,** with
`ditto`, which keeps the framework's symlinks that its signature needs:

```bash
REDIST=$(go list -m -f '{{.Dir}}' github.com/dvoyni/cog/redist)
gunzip -c "$REDIST/wgpunative/darwin/libwgpu_native.dylib.gz" > "$APP/Contents/Frameworks/libwgpu_native.dylib"

curl -fLO https://github.com/libsdl-org/SDL/releases/download/release-3.4.22/SDL3-3.4.22.dmg
echo "9f5e89a9280b25ed82fc74f647d56fc75e5aac10da3e79851db43c9725365231  SDL3-3.4.22.dmg" | shasum -a 256 -c
MOUNT=$(mktemp -d)
hdiutil attach -quiet -nobrowse -readonly -mountpoint "$MOUNT" SDL3-3.4.22.dmg
ditto "$MOUNT/SDL3.xcframework/macos-arm64_x86_64/SDL3.framework" "$APP/Contents/Frameworks/SDL3.framework"
hdiutil detach -quiet "$MOUNT"
```

**3. Write `Contents/Info.plist`,** naming the executable and the game:

```bash
cat > "$APP/Contents/Info.plist" <<'EOF'
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
	<key>CFBundleExecutable</key>
	<string>mygame</string>
	<key>CFBundleIdentifier</key>
	<string>com.example.mygame</string>
	<key>CFBundleName</key>
	<string>My Game</string>
	<key>CFBundlePackageType</key>
	<string>APPL</string>
	<key>CFBundleShortVersionString</key>
	<string>1.0.0</string>
	<key>CFBundleVersion</key>
	<string>1</string>
	<key>CFBundleInfoDictionaryVersion</key>
	<string>6.0</string>
	<key>LSMinimumSystemVersion</key>
	<string>13.0</string>
	<key>NSHighResolutionCapable</key>
	<true/>
</dict>
</plist>
EOF
plutil -lint "$APP/Contents/Info.plist"
```

An icon is `Contents/Resources/MyGame.icns`, named by a `CFBundleIconFile`
key of `MyGame`.

**4. Sign from the inside out,** each library first and the app last, with
the game's Developer ID Application certificate and a secure timestamp, and
the app with the hardened runtime (`--options runtime`). Signing replaces the
ad hoc signatures SDL and wgpu-native are released with, which carry no Team
ID, and so would not load under the hardened runtime. Never sign with
`--deep`, and give the libraries no entitlements; the game needs none:

```bash
IDENTITY="Developer ID Application: Your Name (TEAMID)"
codesign --force --timestamp --sign "$IDENTITY" "$APP/Contents/Frameworks/SDL3.framework"
codesign --force --timestamp --sign "$IDENTITY" "$APP/Contents/Frameworks/libwgpu_native.dylib"
codesign --force --timestamp --options runtime --sign "$IDENTITY" "$APP"
codesign --verify --strict --deep --verbose=2 "$APP"
```

`security find-identity -v -p codesigning` lists the identities the keychain
holds. A Steam game signs `libsteam_api.dylib` beside `libwgpu_native.dylib`,
before the app.

**5. Notarize and staple.** Store the notary's credentials once, under a
profile name, with an app-specific password made at
[account.apple.com](https://account.apple.com); then zip the app, submit it,
staple the ticket, and zip it again for players:

```bash
xcrun notarytool store-credentials mygame-notary --apple-id you@example.com --team-id TEAMID   # asks for the password
ditto -c -k --keepParent "$APP" build/MyGame-notarize.zip
xcrun notarytool submit build/MyGame-notarize.zip --keychain-profile mygame-notary --wait
xcrun stapler staple "$APP"
xcrun stapler validate "$APP"
spctl --assess --type execute --verbose=4 "$APP"   # accepted, source=Notarized Developer ID
ditto -c -k --keepParent "$APP" dist/MyGame-macos.zip
```

A submission answered Invalid tells why with
`xcrun notarytool log <submission id> --keychain-profile mygame-notary`. A
`.dmg` can be notarized and stapled in place of the zip.

**Checking a build without a Developer ID.** Signing ad hoc, `--sign -`,
runs steps 1 to 4 on any Mac, and `codesign --verify` passes, but no ad hoc
signature has a Team ID, so under `--options runtime` the game fails at
start, naming SDL3 with "mapping process and mapped file (non-platform) have
different Team IDs". The same error from a Developer ID build names a
library left unsigned by step 4. To run an ad hoc build, sign in place of
step 4 with no `--options runtime`:

```bash
codesign --force --sign - "$APP/Contents/Frameworks/SDL3.framework"
codesign --force --sign - "$APP/Contents/Frameworks/libwgpu_native.dylib"
codesign --force --sign - "$APP"
codesign --verify --strict --deep --verbose=2 "$APP"
open "$APP"
```

A bundling tool doing all this is a later effort.

## Limits

What sdl3 does not do, or does otherwise than gogpu, on the desktop.
wgpunative's are in [its guide](../../wgpunative/docs/README.md#limits).

- **A Windows modal loop or a macOS live resize freezes the frame** while a
  window is dragged or resized, as with the gogpu plugin: the kernel's beats
  stop inside SDL's event poll until the drag ends, and SDL releases the keys
  held as it starts. Drawing through it is
  [its own task](https://github.com/dvoyni/cog/issues/1218).
- **A bare macOS binary started from a terminal may open behind other
  windows,** under macOS's cooperative activation, and while covered Metal
  answers its frames Occluded, which gfx skips, until it is brought forward.
  A shipped game runs as an `.app`, which comes forward.
- **Wayland:**
  - some compositors give these windows no focus;
  - a window leaves fullscreen only at the next frame drawn in it, so one
    that draws nothing stays fullscreen;
  - a window is told no minimize, so a minimized window keeps its size;
  - the cursor mode in force is an estimate, since SDL hides whether the
    compositor's lock holds.
- **A lock SDL refuses only as the window's focus returns reads Locked,**
  on every system.
- **X11 with no window manager,** such as a bare Xvfb, applies no
  fullscreen.
- **macOS reports a layout change at the next key press.**
- **Scrolls are in lines,** a touchpad's in fractions of one, since SDL does
  not say which device scrolled.
- **Touch and pen drive the mouse,** with no pointer kind.
- **No desktop suspends or resumes a game,** and there is no on-screen
  keyboard.
- **Input methods, dead keys and Compose were tested only through SDL's
  events,** pushed onto its queue, not typed by hand on each system.
- **Android, iOS and the browser are not this plugin's:** they are their own
  maps, [Android](https://github.com/dvoyni/cog/issues/1215),
  [iOS](https://github.com/dvoyni/cog/issues/1216) and
  [the browser](https://github.com/dvoyni/cog/issues/1217). On Android the
  gogpu plugin runs meanwhile.
