# wgpunative: guide

How a game runs gfx on the wgpunative plugin, beside
[sdl3](../../sdl3/docs/README.md), on Windows (Vulkan and DX12), Linux
(Vulkan) and macOS (Metal). The design behind it is in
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

wgpunative is listed after gfx, whose `Tasks` its `Init` pins, beside sdl3,
which opens the windows it draws into, as
[sdl3's guide](../../sdl3/docs/README.md#listing-the-plugins) shows. It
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

The plugin's `Init` looks where sdl3 looks for SDL3, in the order
[sdl3's guide](../../sdl3/docs/README.md#where-sdl3-is-found) gives, its
embedded copy written to the user's cache folder under
`cog/wgpu_native-29.0.1.1-cog.3-<hash>/`, and left out by the `nolibraries`
build tag.

The file is wgpu-native v29.0.1.1 from cog's fork, `dvoyni/wgpu-native`, its
release `v29.0.1.1-cog.3`: upstream's, with a lost device reported instead of
aborting the process, a command buffer never submitted freed, and a surface's
unconfigure releasing its device, so a lost DX12 device can be replaced. The
version is checked for an exact match, so a file of another release fails the
spawn, naming it, as does a second file when the process already loaded one.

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
beside its executable, or in its `.app`'s `Contents/Frameworks`, beside
SDL3, taken from the `redist` module:

| System | File | In `redist` |
|---|---|---|
| Windows amd64, arm64 | `wgpu_native.dll`, static C runtime, no Visual C++ runtime needed | `wgpunative/windows_amd64/`, `windows_arm64/` |
| Linux amd64, arm64 | `libwgpu_native.so`, needing glibc 2.28, `libgcc_s.so.1` and `libvulkan.so.1` | `wgpunative/linux_amd64/`, `linux_arm64/` |
| macOS | `libwgpu_native.dylib`, one universal file | `wgpunative/darwin/` |

The commands for each system, with the macOS `.app`, joining the game's Go
binaries with `lipo`, signing from the inside out and notarizing, are in
[sdl3's guide, Shipping a game](../../sdl3/docs/README.md#shipping-a-game).

## Limits

- **Metal reports no device loss:** a command buffer the watchdog kills
  loses that frame's work.
- **Metal has no software adapter.**
- **A DX12 removal may go unnoticed until something is created:** DX12's
  removal signals every fence, so a submit or a poll may pass it by, while
  the next creation of a resource reports it.
- **A covered macOS window draws nothing:** Metal answers its acquire
  Occluded, and gfx skips its frame, logging nothing.
- **The window side's limits are sdl3's,** a frame frozen while a window is
  dragged and a bare macOS binary opening covered among them:
  [sdl3's limits](../../sdl3/docs/README.md#limits).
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
