# wgpunative: guide

How a game runs gfx on the wgpunative plugin, beside
[platformnative](../../platformnative/docs/README.md), on Windows (Vulkan and
DX12), Linux (Vulkan) and macOS (Metal), and how a game ships there, with
wgpu-native the one library it carries. The design behind it is in
[`design.md`](design.md). It assumes [gfx's guide](../../gfx/docs/README.md):
a game draws through gfx's `Device` alone, and wgpunative is the backend
under it.

- [Listing the plugin](#listing-the-plugin)
- [Configuring](#configuring)
- [Where wgpu-native is found](#where-wgpu-native-is-found)
- [Shaders](#shaders)
- [Validation errors](#validation-errors)
- [Device loss](#device-loss)
- [Capturing a frame](#capturing-a-frame)
- [Shipping](#shipping)
- [Limits](#limits)

## Listing the plugin

wgpunative is listed after gfx, whose `Tasks` its `Init` pins, beside
platformnative, which opens the windows it draws into, as
[platformnative's guide](../../platformnative/docs/README.md#listing-the-plugins)
shows. It
pins to the main thread gfx's tasks that touch a surface or the device's
lifetime, as Windows' swapchain and macOS's Metal layer want; creating,
writing, submitting and polling run on the kernel's workers. A window's
surface is made from its `platform.NativeHandle`, on Windows, X11, Wayland
and macOS alike, so any window plugin that reports one works under it.

## Configuring

The plugin's part of the kernel's config is a `*wgpunative.Config`:

- **`Backend`:** the graphics API the adapter is requested on,
  `gfx.BackendVulkan`, `gfx.BackendMetal` or `gfx.BackendDX12`. Zero is
  wgpu-native's choice among them. GL is never chosen.
- **`HardwareAdapterOnly`:** on a machine with no GPU, the adapter's request
  falls back to the software adapter, WARP on DX12 or lavapipe on Vulkan,
  whose `AdapterInfo` has `DeviceType` `gfx.DeviceTypeCPU` and which draws
  many times slower. Set it to fail the spawn there instead, with an error
  that `errors.Is` matches to `wgpunative.ErrNoAdapter`. A CPU adapter
  counts as none, so it also fails where lavapipe is the only Vulkan device,
  as under WSL.
- **`FrameLatency`:** the most frames each window's surface queues ahead of
  the display; zero is 2, wgpu's default.
- **`LibraryDir`:** a folder holding wgpu-native, the plugin joining the
  system's file name to it: `wgpu_native.dll`, `libwgpu_native.so` or
  `libwgpu_native.dylib`. Empty, or a folder without the file, goes on to
  the shipped place and the embedded copy.

The device is gfx's to configure: `gfx.Config`'s `PowerPreference`,
`RequiredFeatures` and `RequiredLimits` reach wgpunative, a feature or limit
beyond the adapter's failing the spawn with an error naming it, and
`ForceFallbackAdapter` asks for the software adapter, for pixels without a
GPU. Metal has none, so on macOS it fails the spawn with `ErrNoAdapter`.

## Where wgpu-native is found

The plugin's `Init` looks in this order, and the first file it finds is the
one loaded:

1. `Config.LibraryDir`, if set;
2. beside the executable, symlinks resolved, or in `Contents/Frameworks`
   when the executable is in a `.app`'s `Contents/MacOS`;
3. the copy embedded in the build, written once to the user's cache folder,
   `os.UserCacheDir()`, under `cog/wgpu_native-29.0.1.1-cog.3-<hash>/`, and
   loaded from there. The hash is the first 12 hex digits of the SHA-256 of
   the embedded files, so two architectures, or two builds of one version,
   never share a folder.

So `go run`, `go test` and CI need nothing: the third place always has a copy.
The cache folders are `~/Library/Caches/cog` on macOS, `$XDG_CACHE_HOME/cog`
or `~/.cache/cog` on Linux, and `%LocalAppData%\cog` on Windows; deleting
them only makes the next run write them again.

The file is wgpu-native v29.0.1.1 from cog's fork, `dvoyni/wgpu-native`, its
release `v29.0.1.1-cog.3`: upstream's, with a lost device reported instead of
aborting the process, a command buffer never submitted freed, and a surface's
unconfigure releasing its device, so a lost DX12 device can be replaced. The
version is checked for an exact match, so a file of another release fails the
spawn, naming it, as does a second file when the process already loaded one.
The plugin always loads its file by absolute path, never a system's
wgpu-native by name.

**The `nolibraries` build tag** leaves the embedded copies out:
wgpu-native's, about 3.3 MB on Windows and Linux and 5.4 MB on macOS, and
Steam's, where a game uses [storefrontsteam](../../storefrontsteam/README.md).
A shipped game is built with it, so that a library missing from its folder is
an error, not a copy written to the player's cache. That error fails the
spawn, naming the file and every folder looked in:

```
kernel: plugin "wgpunative" failed to init: wgpu: redist: libwgpu_native.dylib is in none of the folders looked in (/Users/me/mygame/build), and this build embeds no copy of it
```

A Windows build made with `-H=windowsgui` has no console to print that error
to, so a game missing its DLL just doesn't start. Check a shipped folder once
with a console build, without `-H=windowsgui`, or have the game write a
failed spawn's error somewhere the player sees it, such as a log file or a
message box.

## Shaders

A game preprocesses WGSL and creates its modules as
[gfx's guide](../../gfx/docs/README.md#shaders) shows. The preprocessor is
`libs/shader`, and the reflection that gfx's `ShaderModuleBindings`,
`ShaderModuleEntryPoints` and "auto" layouts answer is
`libs/shaderreflection`, over cog's naga fork, both the gogpu plugin's, so
a shader reflects alike under either. Invalid WGSL answers an error from
`CreateShaderModule` naming the problem, from naga, before wgpu-native sees
it.

## Validation errors

wgpu-native's own validation errors are logged through the kernel's
`LogErr`, not answered: a pipeline, bind group or sampler wgpu-native refuses
logs its message, and its `Create…` call answers no error. A call answers
only what gfx and naga check in Go, and `gfx.ErrDeviceLost`. A command buffer
wgpu-native refused is logged at its submit and left out of it.

`LogErr` runs inside the wgpu-native call that caused the error, under its
error-sink mutex: a `kernel.LogHandler` must not call into gfx's `Device`
from `LogErr`.

## Device loss

A device loss is gfx's to recover from, as
[gfx's guide](../../gfx/docs/README.md#device-loss) says. wgpunative reports
it, and gfx's recovery runs, on Vulkan and DX12, where it is tested. Metal
reports no loss, so gfx never recovers there.

## Capturing a frame

A capture works as [gfx's guide](../../gfx/docs/README.md#capture) says.
wgpunative configures each window's frames as copy sources where the surface
offers it, and gfx copies the frame itself, with no texture of the plugin's
in between.

## Shipping

A shipped game is built with `-tags nolibraries` and carries wgpu-native
where the plugin looks: beside the executable on Windows and Linux, and in
its `.app`'s `Contents/Frameworks` on macOS. On macOS that is not a choice:
the hardened runtime a notarized game runs under loads no library written at
run time, as the embedded copy is, nor any not signed with the game's own
Team ID. wgpu-native is the one library a game ships:
[platformnative](../../platformnative/docs/README.md#nothing-shipped), its
windows, keys and mouse, loads only the system's own.

| System | The folder | wgpu-native | It needs |
|---|---|---|---|
| Windows, amd64 and arm64 | `MyGame\`, beside `mygame.exe` | `wgpu_native.dll` | nothing: it is linked with the static C runtime, so no Visual C++ runtime is installed |
| Linux, amd64 and arm64 | `MyGame/`, beside `mygame` | `libwgpu_native.so` | glibc 2.28, `libgcc_s.so.1` and `libvulkan.so.1` |
| macOS, one universal build | `MyGame.app/Contents/Frameworks/` | `libwgpu_native.dylib`, one universal file | nothing |

### The files

The files are the ones the plugin checks its version against, wgpu-native
v29.0.1.1 from cog's fork's release `v29.0.1.1-cog.3`. They are in the
`redist` module, gzipped, each system's in a folder named for it, and a game
takes them from the module its own build uses, so that they are always the
version its plugin loads:

```bash
REDIST=$(go list -m -f '{{.Dir}}' github.com/dvoyni/cog/redist)
ls "$REDIST/wgpunative"
# darwin  linux_amd64  linux_arm64  windows_amd64  windows_arm64 …
```

Run it in the game's own module. A game on Steam takes Steam's library from
`$REDIST/steam` and ships it the same way, where
[storefrontsteam's README](../../storefrontsteam/README.md#steams-library)
says, signed on macOS as wgpu-native's dylib is.

### Windows

Built from any system with Go, from a shell with `gunzip` (macOS, Linux, or
Git Bash and WSL on Windows), for amd64, or arm64 with `ARCH=arm64`:

```bash
ARCH=amd64
REDIST=$(go list -m -f '{{.Dir}}' github.com/dvoyni/cog/redist)
GAME=dist/MyGame-windows-$ARCH
mkdir -p $GAME
CGO_ENABLED=0 GOOS=windows GOARCH=$ARCH go build -tags nolibraries -ldflags=-H=windowsgui -o $GAME/mygame.exe .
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
Expand-Gzip "$redist\wgpunative\windows_$arch\wgpu_native.dll.gz" "$game\wgpu_native.dll"
```

The folder is the game: zip it, or hand it to an installer or a store. It
runs on Windows 10 and later, which Go needs, with nothing installed.

**Signing.** Windows loads an unsigned DLL, but Smart App Control, on Windows
11, blocks unknown unsigned code. A game that signs its executable signs the
DLL with the same certificate, with `signtool` from the Windows SDK. It is on
the PATH only in Visual Studio's "Developer PowerShell"; elsewhere it is at
`C:\Program Files (x86)\Windows Kits\10\bin\<version>\x64\signtool.exe`:

```powershell
$arch = "amd64"
$game = "dist\MyGame-windows-$arch"
signtool sign /fd SHA256 /tr http://timestamp.digicert.com /td SHA256 /a "$game\mygame.exe" "$game\wgpu_native.dll"
signtool verify /pa "$game\mygame.exe" "$game\wgpu_native.dll"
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
gunzip -c "$REDIST/wgpunative/linux_$ARCH/libwgpu_native.so.gz" > $GAME/libwgpu_native.so
tar -C dist -czf $GAME.tar.gz MyGame-linux-$ARCH
```

The executable needs no `$ORIGIN` nor `LD_LIBRARY_PATH`: the plugin opens
wgpu-native by absolute path, beside the executable, symlinks resolved, so a
symlink to it from `/usr/local/bin` works too. It runs under X11 or Wayland,
whichever the session has, platformnative choosing, on glibc 2.28 and later,
with the system libraries
[platformnative's guide](../../platformnative/docs/README.md#what-a-players-system-needs)
lists. The player needs a Vulkan driver, Mesa's, NVIDIA's or AMD's, which
every desktop distribution installs with its graphics stack; without one the
spawn fails with `ErrNoAdapter`. Under Steam it runs inside the Steam Runtime
as it is.

### macOS: the .app

A game for macOS ships as an `.app`, one universal bundle for Apple silicon
and Intel, on macOS 13 and later, Go 1.27's floor; a bare executable started
by a process with no terminal in front may open behind other windows (see
[Limits](#limits)). These steps need a Mac, with Xcode's command line tools.
The layout:

```
MyGame.app/
  Contents/
    Info.plist
    MacOS/
      mygame                     the game, arm64 and x86_64 joined
    Frameworks/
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

**2. Add wgpu-native:**

```bash
REDIST=$(go list -m -f '{{.Dir}}' github.com/dvoyni/cog/redist)
gunzip -c "$REDIST/wgpunative/darwin/libwgpu_native.dylib.gz" > "$APP/Contents/Frameworks/libwgpu_native.dylib"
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

**4. Sign from the inside out,** the library first and the app last, with
the game's Developer ID Application certificate and a secure timestamp, and
the app with the hardened runtime (`--options runtime`). Signing replaces the
ad hoc signature wgpu-native is released with, which carries no Team ID, and
so would not load under the hardened runtime. Never sign with `--deep`, and
give the library no entitlements; the game needs none:

```bash
IDENTITY="Developer ID Application: Your Name (TEAMID)"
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
start, naming `libwgpu_native.dylib` with "mapping process and mapped file
(non-platform) have different Team IDs". The same error from a Developer ID
build names a library left unsigned by step 4. To run an ad hoc build, sign
in place of step 4 with no `--options runtime`:

```bash
codesign --force --sign - "$APP/Contents/Frameworks/libwgpu_native.dylib"
codesign --force --sign - "$APP"
codesign --verify --strict --deep --verbose=2 "$APP"
open "$APP"
```

A bundling tool doing all this is a later effort.

## Limits

- **Metal reports no device loss:** a command buffer the watchdog kills
  loses that frame's work.
- **Metal has no software adapter.**
- **A DX12 removal may go unnoticed until something is created:** DX12's
  removal signals every fence, so a submit or a poll may pass it by, while
  the next creation of a resource reports it.
- **A covered macOS window draws nothing:** Metal answers its acquire
  Occluded, and gfx skips its frame, logging nothing.
- **The window side's limits are platformnative's,** a frame frozen while a
  window is dragged and a bare macOS binary opening covered among them:
  [platformnative's limits](../../platformnative/docs/README.md#limits).
- **`AdapterInfo.Vendor` is empty,** wgpu-native giving the driver's name in
  its place, which is `Driver`; Metal's `VendorID` and `DeviceID` are zero.
- **`MaxBindGroupsPlusVertexBuffers`** is neither reported nor enforced by
  wgpu-native; gfx checks it in Go.
- **A vertex buffer gfx calls unused** steps per vertex, as in the gogpu
  plugin: wgpu-native does not support unused vertex buffers.
- **A clear of zero bytes records nothing:** wgpu-native aborts on one.
- **Android, iOS and the browser are their own maps:**
  [Android](https://github.com/dvoyni/cog/issues/1215),
  [iOS](https://github.com/dvoyni/cog/issues/1216) and
  [the browser](https://github.com/dvoyni/cog/issues/1217); GLES and 32-bit
  targets are out of scope.
