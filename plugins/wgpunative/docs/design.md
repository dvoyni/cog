# wgpunative: design

`github.com/dvoyni/cog/plugins/wgpunative` is the plugin that implements
[gfx](../../gfx/docs/design.md)'s backend seam over
[wgpu-native](https://github.com/gfx-rs/wgpu-native), the Rust wgpu's C API, on
Windows (Vulkan and DX12), Linux (Vulkan), macOS (Metal) and Android
(Vulkan). It calls wgpu-native through a purego binding of its own, with no
cgo but on Android, and loads it from our fork, `dvoyni/wgpu-native`. Its partner on the window side is
[host](../../host/docs/design.md). Together they replaced
the gogpu plugin on the desktop, which has since been removed.

Status: built, every section, by the tickets of the map: the binding loads
wgpu-native and calls it
([binding](https://github.com/dvoyni/cog/issues/1242)), gfx starts on its
adapter and device, submitting and polling
([adapter and device](https://github.com/dvoyni/cog/issues/1243)), it
creates and releases buffers, textures, views, samplers and query sets, with
writes and maps ([resources](https://github.com/dvoyni/cog/issues/1245)), and
each window's surface is created, configured, acquired and presented, its
frame cleared by a render pass
([surfaces](https://github.com/dvoyni/cog/issues/1244)), and it creates shader
modules, reflected through `libs/wgsl/reflection`, bind group and pipeline
layouts, bind groups, and render and compute pipelines
([pipelines](https://github.com/dvoyni/cog/issues/1246)), and its command
encoders record passes, draws, dispatches, copies, clears and timestamps, so
gfx's capture runs on it
([encoders](https://github.com/dvoyni/cog/issues/1247)), and its validation
errors are logged and a device loss recovered, tested on Vulkan and DX12
([device loss](https://github.com/dvoyni/cog/issues/1248)), and the gogpu
plugin's behaviour tests pass ported
([ported tests](https://github.com/dvoyni/cog/issues/1250)), and the READMEs
and guides say how a game lists, configures and ships it
([READMEs and guides](https://github.com/dvoyni/cog/issues/1251)), and it
carries wgpu-native in its own `redist` tree, found through `libs/plugin`
and shipped by cogship
([its redist tree](https://github.com/dvoyni/cog/issues/1339)). The design
is the map
[cog on the desktop without gogpu](https://github.com/dvoyni/cog/issues/1175).
On Android, by the map [cog on
Android](https://github.com/dvoyni/cog/issues/1348), it carries wgpu-native
for android/arm64 and draws host's activity window through Vulkan
([the surface](https://github.com/dvoyni/cog/issues/1350)).
Each decision links the ticket that holds its detail.

## Problem

gfx's backend was the gogpu plugin, over our forks of gogpu, wgpu (the Go
port) and goffi. We have been fixing the Go port's bugs in forks: naga's MSL
writer, and Vulkan's present queue. Rust wgpu is more mature.

A game should draw through a maintained GPU library with its device-loss
recovery intact, and with no Go port of wgpu to keep in step.

## Solution

gfx's seam is served by wgpu-native, called through purego. gfx keeps its handle
tables, frames, surfaces, capture and recovery, and the plugin passes each call
through to wgpu-native. Where wgpu-native aborts on a lost device, our fork
reports it instead. Shader preprocessing and reflection stay in Go, over naga.

## User stories

1. As a game developer, I want to list `wgpunative` in place of `gogpu`, so
   that my game draws with Rust wgpu with no other change.
2. As a game developer, I want my game to survive a GPU driver reset, so that a
   player's crash becomes a short hiccup.
3. As a game developer, I want gfx's recovery to recreate my resources under
   their old handles after a loss, as it does today, so that my code needs no
   change.
4. As a game developer, I want to choose DX12 or Vulkan on Windows, or leave it
   to wgpu-native, so that I can work around a driver.
5. As a game developer, I want a software adapter where no GPU exists, so that
   my game and tests run on CI and on virtual machines.
6. As a game developer, I want to forbid the software adapter, so that a player
   with no usable GPU gets a clear error instead of a slideshow.
7. As a game developer, I want a validation error logged with its message, so
   that I can find the bug without a debugger.
8. As a game developer, I want calls to stay fast, so that error handling costs
   nothing on the hot path.
9. As a game developer, I want `go run` and `go test` to find wgpu-native with
   no setup step, so that I can start working at once.
10. As a game developer, I want my shipped game to carry wgpu-native beside its
    executable, or inside its `.app`, with no Visual C++ runtime to install, so
    that players need nothing installed.
11. As a game developer, I want a wrong wgpu-native to be an error naming the
    file and its version, so that I know what to fix.
12. As a game developer, I want closing a window never to hang or stall
    presenting, so that my other windows keep drawing.
13. As a player on macOS, I want a covered window to cost no GPU work, so that
    my laptop stays cool.
14. As a game developer, I want my WGSL preprocessed and reflected as it is
    today, so that my shaders need no change.
15. As a game developer, I want the plugin's limits written down, so that I
    know what Metal does not report.
16. As a maintainer, I want device-loss recovery tested in CI on Vulkan and
    DX12, so that it cannot rot unseen.

## Constraints

- **purego, no cgo** on the desktop: builds at `CGO_ENABLED=0`. Android
  builds with cgo, which a c-shared game needs, and purego loads wgpu-native
  there as everywhere, from the fork's `wgpu-android-aarch64-release.zip`.
- **wgpu-native comes from our fork,** `dvoyni/wgpu-native`, at upstream's
  v29.0.1.1 plus the fixes listed under [The fork](#the-fork)
  ([device loss](https://github.com/dvoyni/cog/issues/1189)). It is checked at
  `Load` for an exact version.
- **Fork changes stay upstreamable:** each is offered upstream, and nothing
  waits on upstream taking it.

## Shape

([the desktop plugins](https://github.com/dvoyni/cog/issues/1221))

- `NewPlugin()`, configured by a `*Config`:
  - `Backend gfx.Backend`: the graphics API the adapter is requested on. Zero
    is wgpu-native's choice, which picked Vulkan on an NVIDIA card and WARP on
    CI's Windows runner.
  - `HardwareAdapterOnly bool`: fail where there is no hardware. Unset, the
    request falls back to the software adapter (WARP, lavapipe) where there is
    no hardware. An adapter whose type is CPU counts as no hardware, as the
    adapter request below says.
  - `FrameLatency uint32`: the most frames each window's surface queues ahead
    of the display, chained to its configuration. Zero is 2, wgpu's default.
- It binds `gfx.BackendSocket` through a private type of its own.
- **The binding is in `internal/wgpu`:**
  - Types, enums, structs and the function list are generated from the
    release's `webgpu.yml`, by a `go:generate` tool in the plugin's `internal`,
    `internal/generate`, which reads it with `go.yaml.in/yaml/v3`. The
    release's `webgpu.yml`, `webgpu.h` and `wgpu.h` are kept byte for byte in
    `internal/wgpu/headers`.
  - `wgpu.h` is written by hand: the instance's and the surface
    configuration's extras, the native features and statuses, submitting for
    an index, polling, the timestamp period, the multi-draw calls, the passes'
    timestamps, clearing a texture, the log and the version.
  - Struct layouts and constants are tested against a table of what the
    headers compile to, which clang checks for every target.
  - Functions wgpu-native leaves unimplemented abort when called, so they are
    left out: `SetLabel`, `WaitAny`, `GetLostFuture`, and the async pipeline
    calls.
  - About a dozen of gfx's enums take other values than `webgpu.h`'s, and are
    converted by table: `QueryType`, the four binding types, whose zero is
    `webgpu.h`'s BindingNotUsed, `VertexFormat`, `VertexStepMode`,
    `PrimitiveTopology`, `FrontFace` and `CullMode`. The others are numbered
    alike, and are checked against their last value.

## Calling wgpu-native

([wgpu-native research](https://github.com/dvoyni/cog/issues/1176),
[wgpu-native spike](https://github.com/dvoyni/cog/issues/1180))

- **`purego.SyscallN`, with argument slices reused.** A variadic call
  allocates its slice; a reused one allocates nothing.
- **No Go address passes as a `uintptr` through a helper.** Escape analysis keeps
  descriptors on a goroutine stack, which may move before the C call.
  Descriptors are written into one block, allocated once and pinned once, and
  addresses into it are passed. Strings are copied in. wgpu-native keeps no
  descriptor pointer after the call.
- **A `Caller` makes the calls:** every function is a method of it, and it
  holds the reused argument slice and the pinned block, so one goroutine uses
  a `Caller` at a time, and `Free` unpins its block before it is dropped.
  Every pointer a call passes or a descriptor holds is into its block or into
  C memory.
- **A pointer from C is a `uintptr` until checked.** wgpu-native passes an
  empty string or array as Rust's placeholder address, `0x1` or the
  element's alignment, with a length of zero. The runtime aborts with
  "invalid pointer found on stack" when it finds such an address where a
  pointer is declared while it copies a goroutine's stack, as a buffer map's
  callback did inside `wgpuQueueSubmit` on Windows
  ([#1247](https://github.com/dvoyni/cog/issues/1247)). So every address C
  hands Go is held as a `uintptr`:
  - `WGPUStringView`'s data, in callbacks, the log, and structs such as the
    adapter's information;
  - the arrays of a struct wgpu-native fills: one its `FreeMembers` frees, or
    one a callback receives;
  - the mapped range;
  - a void pointer member, a window system's handle Go never follows.

  It becomes a pointer only where its length says it points at something:
  `StringView.String` for a length above zero, and `View` for a count above
  zero, which answers nil otherwise. A pointer webgpu.h promises null or
  valid, such as the device the device-lost callback names, keeps its type.
- **The code passes `go vet`:** an address from C becomes a pointer through
  `*(*unsafe.Pointer)(unsafe.Pointer(&address))`, not `unsafe.Pointer(address)`.
  Object handles, which Go passes and never follows, are integers.
- **Structs passed by value:** `WGPUStringView` and the 40-byte
  `…CallbackInfo`s are lowered to integer arguments per target. That is a
  pointer to a copy for structs over 16 bytes on Windows x64, Windows arm64 and
  AArch64, the struct's words on the stack on System V, and two registers for a
  16-byte struct where the ABI passes it so.
- **Floats:** `SetViewport` and `GetTimestampPeriod` go through
  `RegisterFunc`.
- **Callbacks:** one `purego.NewCallback` per callback type, made once, told
  apart by userdata, which is an integer key into a Go table, never a Go
  pointer.
  - A callback's `WGPUStringView` is declared per target: a pointer on Windows
    x64, two words on Windows arm64, and the struct or its two words elsewhere,
    its data a `uintptr` on every target.
  - Every callback runs on the calling thread, before or during the call that
    caused it.
  - The device-lost and uncaptured-error callbacks run under wgpu-native's
    error-sink mutex and must not call back into the device.

## Loading wgpu-native

([shipping the desktop libraries](https://github.com/dvoyni/cog/issues/1222),
[its redist tree](https://github.com/dvoyni/cog/issues/1339))

- **The plugin carries wgpu-native in its `redist` tree,** as
  [libs/plugin's design](../../../libs/plugin/docs/design.md) specifies, in
  plain files: the fork's release files
  ([#1236](https://github.com/dvoyni/cog/issues/1236)) from
  `v29.0.1.1-cog.3`, each system's under `lib/`, as
  [the guide](README.md#where-wgpu-native-is-found) lists them, and its
  licence under `all/res/`. The Windows DLLs, linked with the static C
  runtime, need no Visual C++ runtime, and macOS's is the arm64 slice of the
  fork's, taken with `lipo -thin arm64`, cog running on Apple silicon alone. The
  package's `.gitattributes` keeps the tree byte for byte, and its test names
  each library's SHA-256.
- **`Init` loads `plugin.Library(p, wgpu.LibraryFile)` once for the
  process,** where libs/plugin looks, nothing searched and no folder
  configured, and fails the spawn with an error naming the file. A later
  `Load` of another file is an error naming both: a process holds one
  wgpu-native.
- **`wgpuGetVersion()`** is checked for an exact match. It packs the release
  tag's first four numbers into a `uint32` (v29.0.1.1 is `0x1D000101`), so the
  fork's tags keep upstream's four numbers.
- **A game ships through `go tool cogship`,** which lays the tree beside the
  executable, or `lib` in a `.app`'s `Contents/Frameworks` and `res` in its
  `Contents/Resources`. It signs nothing: the guide's steps sign the library
  and the `.app`.

## The adapter and the device

- **The instance** is created once. The backend is chosen through
  `WGPUInstanceExtras.backends`.
- **The adapter request** carries `Backend` and `forceFallbackAdapter` (WARP on
  DX12, lavapipe on Vulkan, nothing on Metal). With `HardwareAdapterOnly` unset,
  a request that finds no hardware adapter is made again with the fallback.
  A request wgpu-native answers Unavailable, as Metal answers a forced
  fallback, wraps `ErrNoAdapter`, with wgpu-native's message.
- **A CPU adapter is no hardware adapter.** Vulkan lists lavapipe as an
  ordinary device, and wgpu-native answers it to the request for a hardware
  adapter where it is the only one, as under WSL; DX12 answers WARP only to
  a forced fallback. Where an unforced request is answered an adapter whose
  type is CPU, the plugin takes it as the software adapter without asking
  again, since the fallback's request would answer the same one. With
  `HardwareAdapterOnly` set, it releases the adapter and fails with
  `ErrNoAdapter`, naming it.
- **`AdapterInfo`:** wgpu-native fills `vendor` with the driver's name or
  version, so gfx's `Vendor` has no source, and that name is `Driver`.
  `VendorID` and `DeviceID` are reliable on Vulkan and DX12; Metal answers
  zero for both.
- **Features and limits** map to `WGPUFeatureName` and `WGPULimits`, with
  wgpu.h's native features for 64-bit floats, 64-bit vertex attributes and
  subgroups. gfx's `MultiDrawIndirect` maps to none: wgpu offers multi-draw on
  every adapter, so every adapter answers it. `TimestampQuery` is
  `WGPUFeatureName_TimestampQuery`, which allows timestamps at pass
  boundaries only.
- **The device's limits** are gfx's, each `WGPULimits` field gfx lacks left
  undefined, which wgpu-native takes as its base for the adapter. A feature or
  limit beyond the adapter's is answered in Go, naming it, before the request.
  wgpu-native neither reports nor enforces `maxBindGroupsPlusVertexBuffers`,
  which it answers zero; gfx checks it.
- **The device descriptor** always sets the device-lost callback and the
  uncaptured-error callback, whose default panics. Their userdata, and the
  work-done callbacks', is the device's key in a table of the plugin's.
- **Calls are serialised:** the instance's, its adapters' and the windows'
  surfaces' through one `Caller` under the plugin's mutex, each device's
  through its own under the device's, since gfx calls the device from any
  worker. A command encoder's calls go through its device's.

## Submit and poll

- **`Submit`** calls `wgpuQueueSubmit` and answers an index the plugin counts
  itself, from one on each device. After each submit it registers
  `wgpuQueueOnSubmittedWorkDone`, its userdata the index.
- **`Poll`** calls `wgpuDevicePoll(device, false, NULL)` and answers the largest
  index a work-done callback has seen. The callbacks fire inside the next submit
  or poll.
- **`WaitIdle`** polls with `wait` true.

## Resources

([resources](https://github.com/dvoyni/cog/issues/1245))

- **Objects are kept by gfx's indexes:** each device holds a table per kind of
  object, read and written under its mutex, and its `Release` releases what
  they still hold, views before their textures.
- **Zero means WebGPU's default:** a texture's mip
  level count, sample count, height and depth are one, a sampler's
  `LodMaxClamp` 32 and its anisotropy one, and a view's mip level and array
  layer counts, and a write's strides, undefined.
- **What wgpu-native aborts on is answered in Go:** a texture of no format, a
  map neither for reading nor writing, a query type gfx does not name, a
  write's or a copy's texture aspect naming none, and a handle holding no
  object.
- **Writes copy their bytes into the device's `Caller`,** through
  `Caller.Bytes`, as every pointer a call passes is into its block. The block
  grows to hold the largest writes and keeps what it grew to.
- **Query types** are converted by table: webgpu.h numbers them from one.

## Mapping

- `MapBuffer` is `wgpuBufferMapAsync`, and `MapStatus` reads what its callback
  recorded: the plugin tracks map state itself, since `GetMapState` aborts.
  The callback's userdata is a key into a table of the maps pending, never a
  Go pointer.
- Sizes are always passed explicitly, since `WGPU_WHOLE_MAP_SIZE` is broken in
  v29.0.1.1.
- **`MappedRange` answers an error where `wgpuBufferGetMappedRange` answers
  NULL:** the fork's release answers NULL for every range it refuses, a
  buffer not mapped, a range outside its map, an offset not a multiple of 8
  or a size not a multiple of 4, where upstream's aborted
  ([#1236](https://github.com/dvoyni/cog/issues/1236)). wgpu-native only logs
  why, so the error names the refusals it may be. A size of
  `WGPU_WHOLE_MAP_SIZE` is answered in Go, since wgpu-native would take it
  for the rest of the map, longer than the bytes the plugin answers.
- **A buffer mapped at its creation without `MapWrite`** is mapped through
  wgpu-core's staging copy, so what is written into it lands at the submit
  after its unmap, as a write does.

## Surfaces

([NativeHandle](https://github.com/dvoyni/cog/issues/1195),
[pacing](https://github.com/dvoyni/cog/issues/1199))

- **The surface source** follows `NativeHandle.System`:
  - Windows: `WGPUSurfaceSourceWindowsHWND`;
  - X11: `WGPUSurfaceSourceXlibWindow`;
  - Wayland: `WGPUSurfaceSourceWaylandSurface`;
  - macOS: `WGPUSurfaceSourceMetalLayer`;
  - Android: `WGPUSurfaceSourceAndroidNativeWindow`.
- **The surfaces are the plugin's,** by window, created on the instance and
  kept across a recovery: each device configures, acquires and presents them
  through the plugin's `Caller`, under its mutex, never the device's, so an
  acquire that waits on the display holds up no worker's call.
- **Capabilities** are freed with `wgpuSurfaceCapabilitiesFreeMembers`.
  gfx numbers formats, present modes and alpha modes as `webgpu.h` does.
- **Configure** chains `WGPUSurfaceConfigurationExtras` for
  `Config.FrameLatency`. It configures the frames as render attachments and,
  where the surface offers it, copy sources, for gfx's capture; opaque where
  the surface offers it, else wgpu-native's automatic alpha mode, which
  takes Inherit, all Android's surface offers. On Android a turn reaches
  gfx as a resize, which configures the surface at the sizes swapped:
  checked on the moto g06, the picture is drawn at the new size,
  unstretched.
- **Acquire statuses** map to gfx's:
  - SuccessOptimal is Acquired, and SuccessSuboptimal is Suboptimal.
  - Outdated, Lost and Timeout map to gfx's statuses of the same names.
  - **Occluded** (`0x30001`, which macOS answers while a window is fully covered)
    is `AcquireStatusTimeout`: nothing is drawn that frame, nothing is
    configured, and nothing is logged.
- **The texture acquired** is stored at gfx's texture index, and a view of it
  at the view's, in the device's tables of textures and views, until the
  present, which releases both.
- **Present** drops Outdated and Lost; the next acquire reports them.
- **A framebuffer never presented,** a window's closed or hidden after its
  acquire, is released by `DiscardFramebuffer`, which gfx calls in place of
  the present, and wgpu-native discards it, so the window's next acquire takes
  a new one. gfx configures a hidden window's surface again before that
  acquire, whether or not a frame was discarded: on Wayland, Mesa's Fifo waits
  at a present for the frame callback of the present before, which weston
  never sends a surface hidden before it repainted, and a swapchain a
  configure recreates starts without that wait. A lost device's frame skips
  both: the device's release releases each framebuffer left, and leaves each
  surface it configured unconfigured, for the next device to configure.
- **Pacing** stays metronome's: the vsync preset's 1/240 s floor bounds every
  case where a present does not block, such as an occluded window, or X11 under
  WSLg, whose Fifo does not pace.

## Errors

([validation errors](https://github.com/dvoyni/cog/issues/1190))

- **wgpu-native's own validation errors are logged, not answered.** The
  uncaptured-error callback sends each one to `LogErr`. No error scopes are
  used, so nothing is added to any call's path. `LogErr` runs inside the call
  that caused the error, under wgpu-native's error-sink mutex, so a
  `LogHandler` must not call into gfx's `Device`.
- **A call answers** only what gfx and naga check in Go, and `ErrDeviceLost`.
- **A submit's errors are logged too.** The fork reports what a submit meets
  through the device's error sink, where upstream's v29.0.1.1 aborts: a
  command buffer wgpu-native refused at its `Finish`, or using a buffer that
  is mapped or whose map is pending, is left out of the submit by wgpu-core,
  its error logged, and the device works on. The backend adds no check of
  its own, as [Encoders](#encoders) says.

## Device loss

([device loss](https://github.com/dvoyni/cog/issues/1189),
[Metal](https://github.com/dvoyni/cog/issues/1224))

- **A loss reported** by the device-lost callback, or met by a call through the
  fork's error sink, is latched. Every later call answers `ErrDeviceLost`, and
  gfx's recovery runs as it does today: handles survive, and contents are their
  owners'.
- **The callback's reason is ignored.** The fork answers Unknown for a loss,
  and Destroyed after `wgpuDeviceDestroy`, which the plugin never calls: its
  `Release` releases the device, which runs no callback, and a callback after
  it finds the device's key gone.
- **On DX12 a removal may be met late:** `RemoveDevice` signals every fence,
  so a submit or a poll may not report the loss, while the next creation of
  a resource does ([#1248](https://github.com/dvoyni/cog/issues/1248)).
- **On Metal no loss is reported:** wgpu-hal maps neither a removed device nor
  a GPU timeout to one. That is a documented limit.

## Shaders and reflection

([the desktop plugins](https://github.com/dvoyni/cog/issues/1221))

- **Preprocessing** is `libs/wgsl/preprocessor`, the gogpu plugin's WGSL preprocessor
  moved unchanged from `plugins/gogpu/shader`. It uses gfx and the standard
  library only.
- **Reflection** is `libs/wgsl/reflection`, the gogpu plugin's reflection
  over our naga fork, moved from it. wgpu-native has no reflection beyond an
  auto layout's `GetBindGroupLayout`.
- **Invalid WGSL** answers an error from `CreateShaderModule`, through naga:
  the module is reflected before wgpu-native is called, and reaches it only
  once naga takes it. The module and its reflection are stored together at
  its index.
- **The reflections are specified below,** as the gogpu plugin answered
  them before its removal: the "auto" layouts are `GroupLayouts` of the
  entry points' reflections, and a pipeline's empty entry point is its
  module's one of the stage, handed to wgpu-native by the name reflected.

### Reflected layouts

([gogpu plugin: pipeline layouts reflected at module creation](https://github.com/dvoyni/cog/issues/752))

- **A module is reflected once, at its creation:** naga parses and
  validates its WGSL with every capability allowed, before wgpu-native is
  handed the module and checks the device's. The reflection keeps each
  entry point's bindings at the module's index, and goes with it.
- **A zero layout is WebGPU's "auto":** a group for each from 0 to the last
  the pipeline's entry points use, one they skip empty, each binding
  visible to the stages that use it. A buffer's minimum size is its type's,
  a runtime-sized array counting one element; a sampler is filtering unless
  it compares; an f32 texture is filterable only when the entry point, or a
  function it calls, samples it with a sampler. WebGPU refuses a 32-bit
  float view where a layout says filterable, unless the device has
  Float32Filterable.
- **An empty entry point name is the module's one entry point of the
  stage,** at the pipeline's creation as at its reflection: wgpu-native is
  handed the name reflected. None, or several, answer an error naming the
  stage.

### Reflected vertex inputs

([gogpu plugin: vertex inputs reflected at module creation](https://github.com/dvoyni/cog/issues/753))

- **A vertex entry point's inputs are reflected with its bindings:** each
  argument at a location, and each member at a location of a structure
  argument, builtins aside, of its scalar type and component count, an f16
  one as `ScalarTypeFloat16`.
- **gfx checks them at pipeline creation,** before wgpu-native is called,
  so an input no attribute feeds, or one fed by a format of another type,
  is gfx's `ErrVertexMismatch`.

### Named reflection

([gogpu: named reflection from naga's IR](https://github.com/dvoyni/cog/issues/823))

- **A module's bindings are reflected by name with its entry points:** every
  global naga holds a binding for, in the order the module declares it,
  with its name, its kind as the "auto" layout's entry of a sampled one,
  a buffer's type described to its every member and element, and the entry
  points naga's analysis finds using it, their callees included. naga keeps
  a global no entry point uses, so a binding only declared is answered with
  no entry points.
- **A buffer's type is described recursively from naga's IR**
  ([gfx and gogpu: recursive reflection of a binding's struct and array types](https://github.com/dvoyni/cog/issues/880)),
  which holds every struct and array type, so naga's fork is unchanged:
  each type's size is what naga's layouter gives it, a runtime-sized
  array's counting one element; a struct's members are at the offsets naga
  gives; an array's element is described in turn, with naga's stride and
  its constant count, 0 for a runtime-sized one.
- **An f32 texture is filterable,** as no entry point's use narrows it,
  unless multisampled, as WebGPU refuses a filterable multisampled one.
- **`ReflectBindings` answers a copy** of what the module's reflection
  keeps, its slices the caller's.
- **`ReflectEntryPoints` answers each entry point naga holds,** in the order
  the module declares them, with its name and its stage as gfx's
  `ShaderStageFlags` flag.

## Layouts, bind groups and pipelines

([pipelines](https://github.com/dvoyni/cog/issues/1246))

- **Each is kept by gfx's index,** in the device's tables, as the resources
  are, and released before what it was made of at the device's release.
- **Zero means WebGPU's default,** where gfx's zero is not `webgpu.h`'s: a
  binding's view dimension is 2D, a bind group buffer's size the rest of the
  buffer, a render pipeline's sample count one and its sample mask every
  sample, and every buffer but an instance one steps per vertex, since
  wgpu-native aborts on an unused one. wgpu-native takes
  the defaults for zero stencil faces and blend components.
- **What wgpu-native aborts on is answered in Go:** a value of an enum that
  names none, a layout entry or bind group entry binding nothing, a
  visibility or write mask beyond its bits, a storage texture or depth-stencil
  state of no format, a minimum binding size of `WGPU_WHOLE_SIZE`, a depth
  write to `Stencil8`, and a handle holding no object.
- **A compute pipeline's constants** are its override constants, by name.

## Encoders

([encoders](https://github.com/dvoyni/cog/issues/1247))

- **Each command finds its objects by gfx's indexes,** in the device's
  tables, under its mutex. A handle holding no object, the zero one among
  them, is the encoder's error: `Finish` answers the first, and nothing is
  recorded after it, no pass begun included.
- **What wgpu-native aborts on is answered in Go,** as that error: a color
  attachment's load or store op undefined, a load op, store op, index format
  or texture aspect naming none. A clear of zero bytes records nothing.
- **Vertex and index buffers are bound to the rest of the buffer,**
  `WGPU_WHOLE_SIZE`, as gfx gives no size.
- **Multi-draws are `wgpu.h`'s** `MultiDrawIndirect` and
  `MultiDrawIndexedIndirect`.
- **Timestamps are written at pass boundaries,** through webgpu.h's
  `timestampWrites` on each pass's descriptor, both indexes written; a zero
  query set is none. `ResolveQuerySet` resolves them, and `TimestampPeriod`
  is `wgpuQueueGetTimestampPeriod`. Metal writes none for an empty compute
  pass. Its values are the implementation's, as WebGPU leaves them, and
  Metal's need handling: it writes a pass's timestamps when the GPU gets to
  them, which may be after a resolve recorded later in the same submission,
  or in the next, has run, so that resolve reads zeros, or the query set's
  values from before; resolved once the passes' submission has finished,
  they are all there. It also runs passes that need nothing of each other at
  once, so one pass's timestamps may fall inside those of the pass recorded
  before it: only a pass's end is after its own beginning.
- **A command buffer wgpu-native refuses is its to report:** an error met in
  its commands is logged at its `Finish`, and the buffer is still answered;
  its submit, and the submit of one using a buffer mapped or whose map is
  pending, are logged by the fork's `wgpuQueueSubmit`
  ([#1236](https://github.com/dvoyni/cog/issues/1236)), which upstream's
  release aborts on. The backend tracks neither, so recording costs no
  bookkeeping beyond the handle lookups.

## The main thread

([the desktop plugins](https://github.com/dvoyni/cog/issues/1221))

On every system, every gfx task that touches a surface or the device's lifetime
is pinned:

- `CreateSurface`, `ConfigureSurfaces`, `AcquireFramebuffers`,
  `PresentFramebuffers`;
- `ReleaseSurface`, `ReleaseOpenSurfaces`;
- `RecoverDevice`, `ReleaseDevice`.

Windows' swapchain calls may send messages to the window, and macOS wants the
main thread for the Metal layer's properties. Creates, writes, submits and
polls run on workers. The pinning is conservative: a task is unpinned only
after a run on each system shows it is safe.

## Changes beside the plugin

- **gfx** ([NativeHandle](https://github.com/dvoyni/cog/issues/1195),
  [validation errors](https://github.com/dvoyni/cog/issues/1190)):
  - **Present never presents a closed window.** Its task also takes
    `Read[*platform.WindowManager]`, and skips any window platform no longer has
    open, releasing its framebuffer unpresented. Presenting after a window's
    destruction hangs Wayland forever, and stalls DX12 for a second a frame.
  - **`BackendDevice`'s doc and its `Create…` calls** say: "a backend's own
    validation errors are logged through `LogErr`, not answered; a call answers
    only what gfx and naga check in Go, and `ErrDeviceLost`". gfx's design says
    so beside "Device loss".
- **libs:** `libs/wgsl/preprocessor` and `libs/wgsl/reflection`, as above. render's
  tests import them from there. gfx's recording adapter
  imports neither: it answers a file's text unprocessed and only the
  reflections a test queued.
- **libs/plugin** finds the fork's release files in the plugin's `redist`
  tree, and cogship lays the tree beside a shipped game, as
  [its design](../../../libs/plugin/docs/design.md) says.

## The fork

([device loss](https://github.com/dvoyni/cog/issues/1189))

`dvoyni/wgpu-native`, at upstream's v29.0.1.1:

- **Every fatal path a loss can reach reports an error instead.** Each
  `handle_error_fatal` becomes an error sent to the device's error sink. The
  paths are:
  - `wgpuQueueSubmit` and `wgpuQueueSubmitForIndex`;
  - `wgpuDevicePoll` and `wgpuInstanceProcessEvents`;
  - `wgpuSurfaceGetCurrentTexture`, which then answers Error with a null
    texture;
  - `wgpuSurfaceConfigure`;
  - `wgpuBufferGetMappedRange` and `…GetConstMappedRange`, which answer NULL
    for every range they refuse, logging why, as `webgpu.h` says;
  - **`wgpuTextureRelease` of a surface texture never presented,** which gfx
    now does for a closed window;
  - the release paths that wait on a lost device, the last `wgpuDeviceRelease`
    included.
- **A lost parent device reaches the device-lost callback,** not the
  uncaptured-error callback as a validation error, as wgpu-native does after
  DX12's `RemoveDevice` today.
- **[#638](https://github.com/gfx-rs/wgpu-native/issues/638) is fixed:** a
  command buffer finished and never submitted no longer leaks, nor breaks
  DX12's next configure.
- **Its own CI builds every target** with upstream's release workflow, and
  publishes zips in upstream's layout. On top of upstream's it:
  - links the C runtime statically on Windows (Rust's `+crt-static`, x64 and
    arm64), so no `VCRUNTIME140.dll` ships;
  - publishes a universal macOS `libwgpu_native.dylib`, joined with `lipo`.

  - makes `wgpuSurfaceUnconfigure` unconfigure wgpu-core's surface too
    ([#1248](https://github.com/dvoyni/cog/issues/1248)), through
    `Global::surface_unconfigure` in dvoyni/wgpu-rs: a configured surface kept
    the lost device alive, and on DX12, which gives one device per adapter,
    every new device then came back removed, so gfx could not recover.

  Its release tags keep upstream's four numbers: the plugin's `redist` tree
  holds `v29.0.1.1-cog.3`'s files.
- **Each fix is offered upstream** as a PR following wgpu-native's
  `CONTRIBUTING.md`, after or beside
  [#641](https://github.com/gfx-rs/wgpu-native/pull/641). If upstream takes them
  all, the fork can go.

## Documented limits

- **Metal reports no device loss:** wgpu-hal maps neither a removed device nor
  a GPU timeout to one, and a command buffer the watchdog kills loses that
  frame's work.
- **A DX12 removal may go unreported until a resource's creation:** a submit
  or a poll may pass it by.
- **`AdapterInfo.Vendor` is empty,** and Metal's `VendorID` and `DeviceID`
  are zero.
- **Metal has no software adapter:** a forced fallback fails the spawn with
  `ErrNoAdapter`.
- **Validation errors are logged, not answered.**

## Testing

([testing](https://github.com/dvoyni/cog/issues/1223),
[CI research](https://github.com/dvoyni/cog/issues/1220))

- **The plugin, through gfx's public API,** in a kernel with gfx, platform,
  input, `host` and `wgpunative`. Tests assert only through gfx's `Device` and
  events, and skip where there is no adapter or display. The bar for "done" is
  the gogpu plugin's behaviour tests, ported before its removal:
  [platformtest's coverage](../../platform/platformtest/docs/coverage.md)
  lists each by name with its counterpart here, in the shared suite or in
  host, or the documented limit in its place. A good
  test draws a known scene, captures it with `RequestCapture` and checks the
  image, never the plugin's own state. The draws, dispatches and copies are those the gogpu
  plugin tested, read back through copies and maps, and the surfaces' and
  a known scene's pixels through gfx's capture. The pipeline tests check what
  wgpu-native logs: a pipeline, layout or bind group it takes logs nothing,
  and one it refuses logs its error. The vertex inputs reflected, through gfx, and the layouts, through
  the backend device, as gfx keeps an "auto" layout's descriptors to itself,
  are compared with those the gogpu plugin's tests held for the same shaders.
- **Pixel tests force the fallback adapter** where one exists: WARP on Windows,
  lavapipe on Linux. On macOS they run on Metal, the paravirtual device in CI or
  the real GPU locally, with the tolerance the capture tests allow.
- **The binding's own unit tests:** struct sizes and offsets against the
  headers, the enum tables, `Load`'s version check, and the trampolines
  called through purego with an empty message at `0x1` while the handler
  grows the stack.
- **gfx's recording harness,** unchanged, for gfx's own changes: present
  skipping a closed window.
- **Device loss**
  ([device loss](https://github.com/dvoyni/cog/issues/1248)): one test, on
  the software adapter, draws a scene through a pipeline and captures it,
  loses the device, and checks that gfx logs the loss alone, recovers, and
  draws the same scene through the same pipeline handle. Until gfx publishes
  its recovery, each beat is preceded by a buffer's creation: DX12's
  `RemoveDevice` signals every fence, so a submit or a poll may pass the loss
  by, while a creation meets it.
  - **Vulkan:**
    - a C layer of our own, `VK_LAYER_COG_device_loss`, adapted from the
      fork's `tests/device_lost` layer, answers `VK_ERROR_DEVICE_LOST` from
      every call of the devices alive when its `losslayer_lose` is called that
      can report a loss, after waiting for their work; a device created
      later, gfx's recovered one, is passed through. Its source and manifest
      are in the plugin's `testdata/losslayer`, with a prebuilt Linux x64 `.so`
      committed beside them and `build.sh`, which fetches the Vulkan headers
      it names, checking their SHA-256, and rebuilds it with
      `zig cc -target x86_64-linux-gnu.2.17`;
    - the test sets `VK_ADD_LAYER_PATH` and `VK_INSTANCE_LAYERS` before its
      spawn, so the loader enables the layer in that kernel's instance alone,
      and calls `losslayer_lose` with purego;
    - it runs on Linux x64, and skips on arm64 or where the loader did not
      enable the layer.
  - **DX12:** the test gets wgpu-native's device on WARP, D3D12 answering every
    `D3D12CreateDevice` of an adapter its one device, and calls
    `ID3D12Device5::RemoveDevice` through `syscall`.
  - **Metal:** none, since no loss can be caused there: the test skips, naming
    the documented limit.
  - Both are the fork's acceptance too: on upstream, a loss aborts.
- **CI:**
  - Windows: WARP on DX12.
  - Ubuntu: lavapipe from `mesa-vulkan-drivers`, under Xvfb with `-race`, and
    under weston's headless backend.
  - macOS: the paravirtual Metal device.

  Builds are checked at `CGO_ENABLED=0` and `1`, and for android/arm64
  with cgo, the runner's NDK's clang as `CC` and `CXX`, built and vetted
  with no device.

## Out of scope

- **iOS and the browser:** their own maps; Android beyond the surface is
  [cog on Android](https://github.com/dvoyni/cog/issues/1348)'s.
- **GLES, and 32-bit targets.**
- **Detecting Metal's GPU timeouts as a loss:** a later follow-up, if hung
  frames show up, through a fork of wgpu-hal.
- **Retiring the gogpu plugin** and the gogpu, wgpu and goffi forks: done
  since, by the owner's decision, before the other three maps.
