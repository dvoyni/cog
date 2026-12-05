# What gfx's backend needs from wgpu-native's C API, called through purego

Research for [cog#1176](https://github.com/dvoyni/cog/issues/1176), on the map [cog#1175](https://github.com/dvoyni/cog/issues/1175). Gathered 2026-12-05.

The question: what does gfx's backend need from wgpu-native's C API, and how is each piece called through purego, with no cgo on desktop, on every target? That means which `webgpu.h` or `wgpu.h` call serves each method of `gfx.BackendSocket`, `BackendAdapter` and `BackendDevice` and each encoder and pass call gfx records; whether Go bindings can be generated from webgpu-headers' `webgpu.yml`; how structs passed by value, callbacks and float arguments go through purego on each ABI; what wgpu-native's release ships for each target; and what a backend must fill in itself.

This file reports facts. It does not design the plugin.

## Sources and versions

| Source | Version | Role |
|---|---|---|
| `gfx-rs/wgpu-native` | [v29.0.1.1](https://github.com/gfx-rs/wgpu-native/releases/tag/v29.0.1.1), the latest release (2026-06-23), commit `6aed509` | the C API's implementation: `ffi/wgpu.h`, `src/lib.rs`, `src/unimplemented.rs`, `src/conv.rs` |
| `webgpu-native/webgpu-headers` | [`673658b`](https://github.com/webgpu-native/webgpu-headers/tree/673658bc2bd70ec39fc55ebe6bb0173cf6d0a603) (2026-05-07), the submodule v29.0.1.1 pins at `ffi/webgpu-headers` | `webgpu.h`, `webgpu.yml`, `schema.json`, the generator in `gen/` |
| `gfx-rs/wgpu` | [v29.0.1](https://github.com/gfx-rs/wgpu/tree/v29.0.1), the wgpu-core, wgpu-hal and wgpu-types version wgpu-native's `Cargo.toml` requires | where device loss, polling and adapter selection happen |
| `ebitengine/purego` | [v0.11.3](https://github.com/ebitengine/purego/tree/v0.11.3), the latest release (2026-11-03) | `RegisterFunc`, `SyscallN`, `NewCallback` |
| Go | 1.27.4, `$GOROOT/src` | `runtime.Pinner`, Windows' `syscall.SyscallN` and `syscall.NewCallback` |
| cog | `main` at `52aad2cf` | `plugins/gfx` (`sockets.go`, `encoders.go`, `enums.go`, `surface.go`), `plugins/platform/window.go`, `plugins/gogpu` |

Citation prefixes:

- `N:` is `https://github.com/gfx-rs/wgpu-native/blob/v29.0.1.1/`
- `H:` is `https://github.com/webgpu-native/webgpu-headers/blob/673658bc2bd70ec39fc55ebe6bb0173cf6d0a603/`
- `W:` is `https://github.com/gfx-rs/wgpu/blob/v29.0.1/`
- `P:` is `https://github.com/ebitengine/purego/blob/v0.11.3/`
- `GO:` is `$GOROOT/src/` of Go 1.27.4

Every release asset of v29.0.1.1 marked `release` was downloaded and unpacked. Library sizes are the unpacked files. The glibc floor was read with `readelf -V`, Android's API level with `readelf -n`, the Apple deployment targets and install names with `llvm-objdump --macho`, and the Windows imports with `objdump -p`. The `webgpu.yml`, `webgpu.h` and `wgpu.h` the release ships are byte-identical to the files at the commits above. gfx's enum values were compared with `webgpu.h`'s by a script matching constant names.

## Answer in short

- **Coverage.** Every method of gfx's seam has a C call, except shader preprocessing and reflection, which stay in Go as the map already says. Three promises cannot be kept as wgpu-native v29.0.1.1 stands:
  - **A device loss aborts the process instead of answering `ErrDeviceLost`** when `wgpuQueueSubmit`, `wgpuQueueSubmitForIndex`, `wgpuDevicePoll`, `wgpuSurfaceGetCurrentTexture` or the last `wgpuDeviceRelease` meets it. Each goes through `handle_error_fatal`, a Rust panic inside an `extern "C"` function. This blocks gfx's recovery on every backend until wgpu-native routes those errors to its error sink. Its issue [#588](https://github.com/gfx-rs/wgpu-native/issues/588) is open, and a maintainer asked for a PR.
  - **`wgpuSurfacePresent` drops the Outdated and Lost statuses.** The next acquire reports them instead.
  - **A command buffer finished and released without a submit is never freed.** On DX12 it then breaks the surface ([#638](https://github.com/gfx-rs/wgpu-native/issues/638)).
- **Submit and Poll.** `wgpuQueueSubmitForIndex` answers an index counted from one on each device. `wgpuDevicePoll` answers only whether the queue is empty, so the newest finished index comes from a `wgpuQueueOnSubmittedWorkDone` callback registered after each submit, which fires inside the next submit or poll.
- **Errors as values.** Error scopes work and answer synchronously: `wgpuDevicePopErrorScope` calls its callback before it returns. The scope stack is one per device, not one per thread, so a backend serializes push, call and pop. An uncaptured error panics unless the device descriptor sets a callback.
- **Generation.** Go types, enums, structs and function lists can be generated from `webgpu.yml` at `673658b`, the copy the release ships in `wgpu-native-meta/webgpu.yml`. `wgpu.h` is written by hand: the `wgpu.yml` on wgpu-native's trunk is not in the release and uses a section the schema does not have. A dozen of gfx's enums use other values than `webgpu.h`, so the backend converts those by table.
- **purego.** Every by-value struct gfx needs is either a 16-byte `WGPUStringView` or a struct over 16 bytes (the 40-byte `…CallbackInfo`), and both lower to plain integer arguments on every 64-bit ABI, so `SyscallN` can call them. Callbacks that receive a `WGPUStringView` are declared per target: a pointer on Windows x64, two integers on Windows arm64, the struct itself elsewhere. `SetViewport`, the only call with float arguments, needs `RegisterFunc` everywhere except Windows x64.
- **Artifacts.** The release ships a shared library and a static one for each target: Windows x64 and arm64 (MSVC, needing `VCRUNTIME140.dll`), Windows x64 GNU, Linux x64 and arm64 (glibc 2.28), macOS x64 and arm64 (no universal binary), iOS device and simulators, and Android arm64, armv7, x86 and x64 (API 21). Shared libraries are 6.9 to 13.9 MB. Nothing needs a cargo build of our own, though iOS's dylib carries a build-machine install name, so iOS links the static library.

## Coverage

### Instance and adapter

| gfx | C call | Notes |
|---|---|---|
| `BackendSocket.RequestAdapter` | `wgpuCreateInstance` (once), `wgpuInstanceRequestAdapter` | `WGPURequestAdapterOptions{powerPreference, forceFallbackAdapter, backendType}` (H:webgpu.h:4138). The callback fires before the call returns (N:src/lib.rs:2849-2933). Backends are chosen with `WGPUInstanceExtras.backends` in the instance descriptor's chain (N:ffi/wgpu.h:1124-1178) |
| `BackendSocket.CreateSurface` | `wgpuInstanceCreateSurface` with a chained `WGPUSurfaceSource…` | See [Surfaces](#surfaces). A failure panics (N:src/lib.rs:2786-2834) |
| `BackendSocket.ReleaseSurface` | `wgpuSurfaceUnconfigure`, `wgpuSurfaceRelease` | |
| `BackendSocket.PreprocessShader` | none | wgpu-native has no WGSL preprocessor; GLSL defines (`WGPUShaderSourceGLSL`) are the only defines it takes. `plugins/gogpu/shader` imports only gfx and the standard library, so it can serve another backend |
| `BackendSocket.Release` | `wgpuInstanceRelease` | |
| `BackendAdapter.Info` | `wgpuAdapterGetInfo`, `wgpuAdapterInfoFreeMembers` | wgpu-native fills `vendor` with the driver's name, `device` with the adapter's name and `description` with the driver info, and leaves `architecture` empty (N:src/lib.rs:773-794). gfx's `AdapterInfo.Vendor` has no source; `VendorID` and `DeviceID` do |
| `BackendAdapter.Features` | `wgpuAdapterGetFeatures`, `wgpuSupportedFeaturesFreeMembers` | A list of `WGPUFeatureName`, from which gfx's bit set is built. See below |
| `BackendAdapter.Limits` | `wgpuAdapterGetLimits` | `WGPULimits` holds every field of gfx's `Limits` |
| `BackendAdapter.RequestDevice` | `wgpuAdapterRequestDevice` | The descriptor holds `deviceLostCallbackInfo` and `uncapturedErrorCallbackInfo` (H:webgpu.h:4562). The callback fires before the call returns (N:src/lib.rs:824-903) |
| `BackendAdapter.Release` | `wgpuAdapterRelease` | |

gfx's feature flags map to `WGPUFeatureName` values, or to wgpu.h's native ones (N:src/conv.rs:1447-1518):

- DepthClipControl, Depth32FloatStencil8, the BC, ETC2 and ASTC compressions, IndirectFirstInstance, ShaderF16, RG11B10UfloatRenderable, BGRA8UnormStorage, Float32Filterable and TimestampQuery are in `webgpu.h`.
- ShaderFloat64, VertexAttribute64bit, SubgroupOperations and SubgroupBarrier are `WGPUNativeFeature_ShaderF64`, `…_VertexAttribute64bit`, `…_Subgroup` and `…_SubgroupBarrier`. `webgpu.h`'s own `WGPUFeatureName_Subgroups` is not mapped by wgpu-native.
- MultiDrawIndirect has no feature. `wgpuRenderPassEncoderMultiDrawIndirect` is in `wgpu.h` without one, and wgpu.h's note on `WGPUNativeFeature_MultiDrawIndirectCount` says that without it the multi-draw calls may be emulated by single indirect draws (N:ffi/wgpu.h:141-157).

### Device

| gfx | C call |
|---|---|
| `CreateBuffer`, `ReleaseBuffer` | `wgpuDeviceCreateBuffer`; `wgpuBufferDestroy`, `wgpuBufferRelease` |
| `CreateTexture`, `ReleaseTexture` | `wgpuDeviceCreateTexture`; `wgpuTextureDestroy`, `wgpuTextureRelease` |
| `CreateTextureView`, `ReleaseTextureView` | `wgpuTextureCreateView`; `wgpuTextureViewRelease` |
| `CreateSampler`, `ReleaseSampler` | `wgpuDeviceCreateSampler`; `wgpuSamplerRelease` |
| `CreateQuerySet`, `ReleaseQuerySet` | `wgpuDeviceCreateQuerySet`; `wgpuQuerySetDestroy`, `wgpuQuerySetRelease` |
| `TimestampPeriod` | `wgpuQueueGetTimestampPeriod` (wgpu.h), which answers a `float` |
| `CreateShaderModule`, `ReleaseShaderModule` | `wgpuDeviceCreateShaderModule` with a chained `WGPUShaderSourceWGSL`; `wgpuShaderModuleRelease`. Invalid WGSL goes to the error sink as a validation error (N:src/lib.rs:2458-2475) |
| `CreateBindGroupLayout`, `CreateBindGroup`, `CreatePipelineLayout` and their releases | `wgpuDeviceCreate…`, `wgpu…Release` |
| `ReflectRenderPipelineLayout`, `ReflectComputePipelineLayout`, `ReflectVertexInputs`, `ReflectBindings`, `ReflectEntryPoints` | none. `wgpuRenderPipelineGetBindGroupLayout` answers a layout object, not its entries. Reflection stays in Go, over naga's parser and validator, as `plugins/gogpu/modulereflection.go` does now |
| `CreateRenderPipeline`, `CreateComputePipeline` and their releases | `wgpuDeviceCreateRenderPipeline`, `wgpuDeviceCreateComputePipeline`. The `…Async` forms are unimplemented and abort (N:src/unimplemented.rs:67-83) |
| `WriteBuffer`, `WriteTexture` | `wgpuQueueWriteBuffer`, `wgpuQueueWriteTexture` |
| `MapBuffer`, `MapStatus`, `MappedRange`, `UnmapBuffer` | `wgpuBufferMapAsync`; a state kept by the backend; `wgpuBufferGetMappedRange` or `…GetConstMappedRange`; `wgpuBufferUnmap`. See [Mapping](#mapping) |
| `Poll` | `wgpuDevicePoll(device, false, NULL)`, with work-done callbacks. See [Submit and Poll](#submit-and-poll) |
| `CreateCommandEncoder` | `wgpuDeviceCreateCommandEncoder` |
| `Submit` | `wgpuQueueSubmitForIndex` (wgpu.h) |
| `SurfaceCapabilities` | `wgpuSurfaceGetCapabilities(surface, adapter, …)`, `wgpuSurfaceCapabilitiesFreeMembers` |
| `ConfigureSurface` | `wgpuSurfaceConfigure`, with `WGPUSurfaceConfigurationExtras.desiredMaximumFrameLatency` chained for the frame latency (N:ffi/wgpu.h:1341-1353) |
| `AcquireFramebuffer` | `wgpuSurfaceGetCurrentTexture`, then `wgpuTextureCreateView` |
| `Present` | `wgpuSurfacePresent` |
| `WaitIdle` | `wgpuDevicePoll(device, true, NULL)`, which waits without a timeout (N:src/lib.rs:4485-4513) |
| `Release` | `wgpuDeviceDestroy`, `wgpuDeviceRelease`, after releasing what the device holds |

### Encoders and passes

Every recorded call has a C call of the same shape. The few that do not take plain integers:

- `CopyBufferToTexture`, `CopyTextureToBuffer` and `CopyTextureToTexture` take one region each, so gfx's `regions` slice becomes one call per region.
- `SetBlendConstant` takes `WGPUColor const *`, a pointer to four doubles (H:webgpu.h:6539).
- `SetViewport` takes six `float`s (H:webgpu.h:6552). It is the only call in `webgpu.h` with float arguments.
- `SetBindGroup` takes `size_t dynamicOffsetCount, uint32_t const * dynamicOffsets`.
- `MultiDrawIndirect` and `MultiDrawIndexedIndirect` are in `wgpu.h` (N:ffi/wgpu.h:1525-1526).
- A pass's timestamps are `WGPUPassTimestampWrites`, pointed to from the pass descriptor (H:webgpu.h:2329).
- `Finish` is `wgpuCommandEncoderFinish`. Errors recorded into the encoder or its passes go to the device's error sink there (N:src/lib.rs:1476-1506).
- `DiscardEncoding` is `wgpuCommandEncoderRelease` without a finish, which frees the encoder (N:src/lib.rs:126-133).
- `CommandBuffer.Release` is `wgpuCommandBufferRelease`. A command buffer that was finished and never submitted is never dropped in wgpu-core, because the drop runs only when a submit has set its `open` flag (N:src/lib.rs:111-118). Issue [#638](https://github.com/gfx-rs/wgpu-native/issues/638), open, reports that on DX12 and WARP such a buffer keeps the surface's back buffer referenced, so the next `wgpuSurfaceConfigure` fails and aborts.

### Submit and Poll

- `wgpuQueueSubmitForIndex` answers `WGPUSubmissionIndex`, a `uint64_t` (N:ffi/wgpu.h:1242, 1485). wgpu-core counts it from one on each device, adding one per submit and nowhere else (W:wgpu-core/src/device/queue.rs:1205-1206; the counter starts at 0, W:wgpu-core/src/device/resource.rs:535). That is the index gfx's `Submit` promises.
- `wgpuDevicePoll(device, wait, submissionIndex)` answers only whether the queue is empty (N:src/lib.rs:4485-4513). wgpu-core computes the newest finished index inside the poll and does not return it (W:wgpu-core/src/device/resource.rs:892-900).
- `wgpuQueueOnSubmittedWorkDone` adds a closure to the newest submission still running, or, if none is, to a list that fires at the next maintenance (W:wgpu-core/src/device/life.rs:347-363). Closures fire in `wgpuDevicePoll` (W:wgpu-core/src/device/global.rs:1860-1874), in `wgpuInstanceProcessEvents`, and at the end of every submit, after its own poll (W:wgpu-core/src/device/queue.rs:1474-1501). They fire on the calling thread, with nothing locked.
- wgpu-native ignores the `mode` of every `…CallbackInfo` and returns a null `WGPUFuture` (N:src/lib.rs:3039-3067). `wgpuInstanceWaitAny` is unimplemented (N:src/unimplemented.rs:227-235).

So gfx's `Poll` is served by registering a work-done callback after each `SubmitForIndex`, its userdata the index, and keeping the largest index the callback has seen. `Poll` calls `wgpuDevicePoll(device, false, NULL)` and answers that largest index.

### Device loss

What wgpu-native does with a lost device:

- wgpu-hal reports a loss as `DeviceError::Lost`. On Vulkan it comes from `VK_ERROR_DEVICE_LOST` (W:wgpu-hal/src/vulkan/mod.rs:1478-1486). On DX12 it comes from `DXGI_ERROR_DEVICE_REMOVED` and `DXGI_ERROR_DEVICE_RESET` (W:wgpu-hal/src/auxil/dxgi/result.rs:14-19). On Metal it comes only from a fence wait that finds no command buffer for the value it waits on (W:wgpu-hal/src/metal/device.rs:1889-1894); a command buffer that failed is not mapped to a loss.
- wgpu-core marks the device invalid on a lost device, an out-of-memory error or an unexpected error (W:wgpu-core/src/device/resource.rs:702-711, 5209-5223). From then on every call that checks the device fails with `DeviceError::Lost` (W:wgpu-core/src/device/resource.rs:673-679).
- wgpu-native never registers wgpu-core's device-lost closure. Its `deviceLostCallbackInfo` callback fires only from its own error sink, when a call that hands its error to the sink finds `DeviceError::Lost` in it (N:src/lib.rs:511-530, 608-640). The reason is always `WGPUDeviceLostReason_Destroyed`. The callback fires again for each such call, and it runs with the sink's mutex held, so it must not call back into the device.
- `wgpuDeviceGetLostFuture` is unimplemented (N:src/unimplemented.rs:93-96).
- These calls do not hand their errors to the sink. They call `handle_error_fatal`, which panics (N:src/lib.rs:601-606), and a panic out of an `extern "C"` function aborts the process:
  - `wgpuQueueSubmit` (N:src/lib.rs:3090) and `wgpuQueueSubmitForIndex` (4479);
  - `wgpuDevicePoll` (4510) and `wgpuInstanceProcessEvents` (2843);
  - `wgpuSurfaceGetCurrentTexture` (4172, 4211), whose device errors wgpu-core returns as errors, not statuses (W:wgpu-core/src/present.rs:255-266);
  - `wgpuSurfaceConfigure` (4054) and `wgpuInstanceCreateSurface` (2808-2822);
  - `wgpuBufferGetMappedRange` and `…GetConstMappedRange` (975, 1001);
  - `wgpuTextureRelease` of a surface texture never presented (377);
  - the last `wgpuDeviceRelease`, whose drop waits on the device without a timeout and aborts if the wait fails (192). On a lost device the wait fails.

So on every backend, a loss first met in a submit, a poll, an acquire or the device's release aborts the game. gfx's contract that "any call answering an error answers `ErrDeviceLost`" can be kept only for calls that use the sink: the create calls, writes, map requests and encoder finishes. Issue [#588](https://github.com/gfx-rs/wgpu-native/issues/588), open since 2026-04, asks for the submit path to stop aborting, and a maintainer replied that a PR would be appreciated. Issue [#113](https://github.com/gfx-rs/wgpu-native/issues/113), open since 2021, asks the same of every panic. A loss-recovering backend needs that change upstream first, covering at least the paths listed here. It is a change wgpu-native has asked for, so it stays upstreamable.

### Errors as values

- Error scopes are implemented. `wgpuDevicePushErrorScope(device, filter)` takes Validation or OutOfMemory. Any other filter panics (N:src/lib.rs:2756-2771).
- `wgpuDevicePopErrorScope` calls its callback before it returns, with the scope's first error or `WGPUErrorType_NoError` (N:src/lib.rs:2709-2753). Popping an empty stack panics.
- The stack is one `Vec` in the device's error sink, behind a mutex, shared by every thread (N:src/lib.rs:494-499). Two goroutines that push and pop around their own calls at once take each other's errors. A backend that wants one call's error as a value holds a lock of its own across the push, the call and the pop.
- A device loss bypasses the scopes and goes to the device-lost callback (N:src/lib.rs:511-530).
- An error no scope catches goes to `uncapturedErrorCallbackInfo`. Its default panics (N:src/lib.rs:413-427), so a backend sets it in every device descriptor.
- Validation errors met in a submit are not routed at all: they abort with the rest of `handle_error_fatal`. A comment on #113 reports one, a bind group mismatch. The backend has to keep a submit valid itself. For example, a buffer that is mapped must not be used by the commands submitted.

### Mapping

- `wgpuBufferMapAsync(buffer, mode, offset, size, WGPUBufferMapCallbackInfo)` takes its callback info by value. The callback fires from a submit or a poll, with Success, Aborted or Error and a message (N:src/lib.rs:1020-1075).
- `WGPU_WHOLE_MAP_SIZE` as the size fails validation in v29.0.1.1 ([#601](https://github.com/gfx-rs/wgpu-native/issues/601), fixed on trunk by #602, not released). A backend passes the explicit size.
- `wgpuBufferGetMapState` is unimplemented and aborts (N:src/unimplemented.rs:25-28). gfx's `MapStatus` answers from the state the backend's callback records.
- `wgpuBufferGetMappedRange` aborts on a range wgpu-core refuses (N:src/lib.rs:982-1005). The backend checks the buffer is mapped and the range is inside the map before calling. gfx's `MappedRange` already answers an error for those cases.

### Timestamps

- Query sets are `wgpuDeviceCreateQuerySet` with `WGPUQueryType_Timestamp`, under `WGPUFeatureName_TimestampQuery`. Pass timestamps are `WGPUPassTimestampWrites`, and the resolve is `wgpuCommandEncoderResolveQuerySet`.
- The period comes from `wgpuQueueGetTimestampPeriod`. With `WGPUInstanceFlag_AutomaticTimestampNormalization` the resolve writes nanoseconds and the period is 1.0 (N:ffi/wgpu.h:884-893).
- Issue [#624](https://github.com/gfx-rs/wgpu-native/issues/624), open, reports that on macOS 26 with Metal an encoder-level `wgpuCommandEncoderWriteTimestamp` makes the submission never finish. gfx writes timestamps at pass boundaries only, which the issue does not cover.

### Surfaces

`wgpuInstanceCreateSurface` follows the descriptor's chain to one of these (N:src/lib.rs:2795-2803; H:webgpu.h:3175-3340):

| Window system | Chained struct | Fields |
|---|---|---|
| Windows | `WGPUSurfaceSourceWindowsHWND` | `hinstance`, `hwnd` |
| X11 | `WGPUSurfaceSourceXlibWindow`, or `…XCBWindow` | `display`, `window` (`uint64_t`) |
| Wayland | `WGPUSurfaceSourceWaylandSurface` | `display`, `surface` |
| macOS, iOS | `WGPUSurfaceSourceMetalLayer` | `layer`, a `CAMetalLayer` |
| Android | `WGPUSurfaceSourceAndroidNativeWindow` | `window`, an `ANativeWindow` |
| WinUI | `WGPUSurfaceSourceSwapChainPanel` (wgpu.h) | `panelNative` |

- `platform.NativeHandle` is `{Display, Window uintptr}` with no kind (`plugins/platform/window.go:47-51`). On Linux a backend cannot tell an X11 window from a Wayland one by it. On Apple platforms the window part must be a `CAMetalLayer`, not a view or a window.
- The instance needs no display connection except for the GL backend on Wayland (N:ffi/wgpu.h:1102-1122).
- Acquire statuses map to gfx's: SuccessOptimal is Acquired, SuccessSuboptimal is Suboptimal, Outdated, Lost and Timeout are the same, and `WGPUSurfaceGetCurrentTextureStatus_Occluded` (wgpu.h, macOS Metal only, N:ffi/wgpu.h:50-80) has no gfx status. Timeout's meaning, no frame this time and nothing else, fits it. `…_Error` comes from a validation failure (N:src/lib.rs:4180-4200).
- `wgpuSurfacePresent` answers only Success or Error. wgpu-core's Outdated and Lost present statuses are dropped (N:src/lib.rs:4216-4235; W:wgpu-core/src/present.rs:312-321). The same condition shows up at the next acquire.
- `wgpuSurfaceConfigure` aborts on any configuration wgpu-core refuses: a zero width or height, a format, present mode, alpha mode or usage the surface does not offer, or a texture still acquired (W:wgpu-core/src/present.rs:70-110). The backend checks the configuration against `wgpuSurfaceGetCapabilities` and skips a zero-sized window.
- A captured frame needs `CopySrc` in the configured usage. `WGPUSurfaceCapabilities.usages` says whether the surface offers it, which decides whether gfx's offscreen fallback is used.

### Forcing the fallback adapter

`forceFallbackAdapter` keeps only adapters wgpu-hal reports as `DeviceType::Cpu` (W:wgpu-core/src/instance.rs:512-521). If none is left, the request answers `WGPURequestAdapterStatus_Unavailable` (N:src/lib.rs:2908-2925).

- On DX12, the CPU adapter is WARP, "Microsoft Basic Render Driver", which ships with Windows (W:wgpu-hal/src/dx12/adapter.rs:171-199; the headless duplicate is skipped, W:wgpu-hal/src/auxil/dxgi/factory.rs:35-41).
- On Vulkan, it is whatever software driver is installed, such as Mesa's lavapipe.
- On Metal there is none.

## Generation

- **The file to generate from.** `webgpu.yml` at `673658b` matches v29.0.1.1. The release zip of every target ships it as `wgpu-native-meta/webgpu.yml`, byte-identical to that commit. The Windows zips have CRLF line ends.
- **What it holds.** It is validated by `schema.json`. It lists 54 enums, 5 bit-flag sets, 80 structs, 10 callbacks, 4 free functions and 23 objects with 146 methods (`webgpu.h` exports 202 functions, counting the generated `AddRef`, `Release` and `FreeMembers`).
- **Values.** Enum values are not written out. They follow from position and `enum_prefix` by the rule in `EnumValue32` (H:gen/gen.go:509-540). Bit flags have their own rule in `BitflagValue` (H:gen/gen.go:561).
- **The generator.** webgpu-headers' own generator is Go (`gen/`, module `github.com/webgpu-native/webgpu-headers`, BSD-3-Clause). It is `package main`, not importable, but its `yml.go` types and its value rules can be copied into a cog generator.
- **Struct layouts.** These need nothing beyond the types. `WGPUFlags` is `uint64_t`, `WGPUBool` is `uint32_t` (H:webgpu.h:206-207), every enum is 32-bit (`…_Force32 = 0x7FFFFFFF`), and the rest are pointers, `size_t`, fixed-width integers, floats and doubles. On every 64-bit target these align in Go as in C, and a `structs.HostLayout` field says so.
- **Written by hand: all of `wgpu.h`.** That covers:
  - `WGPUSubmissionIndex`, `wgpuQueueSubmitForIndex`, `wgpuDevicePoll` and `wgpuQueueGetTimestampPeriod`;
  - the multi-draw calls, the pass `WriteTimestamp` calls and `wgpuCommandEncoderClearTexture`;
  - `WGPUInstanceExtras` with `WGPUInstanceBackend` and `WGPUInstanceFlag`, and `WGPUSurfaceConfigurationExtras`;
  - `WGPUNativeFeature`, `WGPUNativeSType` and the Occluded status;
  - the log callback and level, and `wgpuGetVersion`.

  wgpu-native's trunk added `ffi/wgpu.yml` after the release ([#606](https://github.com/gfx-rs/wgpu-native/pull/606), merged 2026-08-14). It lists the same functions as v29.0.1.1's `wgpu.h`, but it is not in the release and uses an `extension-objects` section that `schema.json` does not define. wgpu-native still writes `wgpu.h` by hand.
- **What not to bind.** Generation must leave out, or mark, what wgpu-native does not implement, because calling it aborts (N:src/unimplemented.rs):
  - every `…SetLabel`;
  - `wgpuBufferGetMapState`, `wgpuDeviceGetLostFuture`, `wgpuInstanceWaitAny` and `wgpuGetProcAddress`;
  - the async pipeline creations and `wgpuShaderModuleGetCompilationInfo`;
  - the WGSL language-feature queries, the instance-feature functions, and `wgpuBufferReadMappedRange` and `…WriteMappedRange` (N:src/lib.rs:686-723).

  Labels still reach wgpu through descriptors.

gfx's enums are not `webgpu.h`'s. Texture formats (102 values), blend factors and operations, compare functions, stencil operations, load and store ops, address and filter modes, index formats, texture dimensions, view dimensions and aspects, present and alpha modes, map modes, and the buffer, texture, shader-stage and color-write flags have the same values. These differ and need a table:

- BufferBindingType, SamplerBindingType, TextureSampleType and StorageTextureAccess: gfx counts from 0 where `webgpu.h` counts from 1;
- CullMode and FrontFace;
- PrimitiveTopology (TriangleList, TriangleStrip);
- VertexFormat (all 31) and VertexStepMode;
- QueryType;
- Backend and DeviceType;
- FeatureFlags, a bit set where `webgpu.h` has a list of names.

## Calling through purego

### Arguments passed by value

- **What purego supports.** `RegisterFunc` passes and returns structs by value on Android, Darwin (macOS and iOS), Linux and Windows on amd64 and arm64 (P:func.go:71, 109; P:README.md, note 2). On Android and iOS purego needs `CGO_ENABLED=1` (P:README.md, note 1).
- **What it costs.** `RegisterFunc`'s call is the reflection path the map measured at about 200 ns and 3 to 5 allocations. `SyscallN` takes only `uintptr`s, and a struct is lowered by hand to what the ABI passes.
- **The structs gfx needs.** Two sizes occur:
  - 16 bytes: `WGPUStringView` and `WGPUSupportedFeatures`;
  - more than 16 bytes: every `…CallbackInfo` (40 bytes: `nextInChain`, a 4-byte `mode` padded to 8, `callback`, `userdata1`, `userdata2`; H:webgpu.h:1533-1754), `WGPUSurfaceCapabilities` (64) and `WGPUAdapterInfo` (96) to their `FreeMembers`.
- **Which calls take one.** `wgpuInstanceRequestAdapter`, `wgpuAdapterRequestDevice`, `wgpuBufferMapAsync`, `wgpuQueueOnSubmittedWorkDone` and `wgpuDevicePopErrorScope` take a `…CallbackInfo`. A `WGPUStringView` is passed by value only to `…SetLabel` (unimplemented) and the debug-marker calls, which gfx does not record. Every other string is inside a descriptor.

| ABI | 16-byte struct of two integers | Struct over 16 bytes |
|---|---|---|
| Windows x64 | Pointer to a copy the caller makes, in one integer slot | same |
| Windows arm64 | Two consecutive integer registers | Pointer to a copy the caller makes |
| System V amd64 (Linux) | Two integer registers | Copied onto the stack (MEMORY class), the following integer arguments still taking registers |
| AArch64 on Linux and Android | Two integer registers | Pointer to a copy the caller makes |
| Apple arm64 (macOS, iOS) | Two integer registers | Pointer to a copy the caller makes |

purego implements the same rules: `addStructWindows` (P:struct_amd64.go:161-178) and `addStruct` on amd64 (P:struct_amd64.go:129-158) and arm64 (P:struct_arm64.go:80-98). Every case is integers, so every one of these calls can go through `SyscallN` with the struct lowered by target-specific code. On System V the struct's words follow padding that fills the unused integer registers: `wgpuBufferMapAsync`'s four integers take four of the six registers, so two zeros come before the struct's five words. These calls are rare (one per map, per submit, per request, per scope), so `RegisterFunc` serves them as well. A `WGPUFuture` return is an 8-byte struct of one `uint64_t`, returned in the first integer register on every ABI. wgpu-native always returns zero there.

### Callbacks

- **Which callbacks carry a struct.** Every `webgpu.h` callback but `compilation_info` takes a `WGPUStringView message` by value, between the status or object and the two userdata pointers (H:webgpu.h:1390-1501). So does `WGPULogCallback` (N:ffi/wgpu.h:1400).
- **Unix.** purego's `NewCallback` accepts struct arguments on amd64 and arm64 for Android, Darwin, iOS and Linux (P:syscall_unix.go:52-100; P:func.go:670-678).
- **Windows.** `NewCallback` is Go's `syscall.NewCallback`, whose arguments must each fit in a `uintptr` (P:syscall_windows.go:19-44). Go refuses float arguments and results in Windows callbacks (GO:runtime/syscall_windows.go:103-109, 288-292). No WebGPU callback has a float, and the struct argument is lowered by declaring the Go function per target:
  - On Windows x64 the 16-byte `WGPUStringView` arrives as a pointer to a copy, so the parameter is a `uintptr` or `*StringView`.
  - On Windows arm64 it arrives in two integer registers, so the parameter is two `uintptr`s, data then length.

  With at most five C parameters, six registers, nothing spills to the stack. So the Windows limit is met with build-tagged signatures and no change to purego.
- **Numbers.** purego keeps at most 2000 callbacks on Unix (P:syscall_unix.go:44), and Go's Windows callbacks are similarly bounded and never freed. A backend makes one callback per callback type at start and tells calls apart by userdata. Userdata is an integer key into a Go table, not a Go pointer, since C keeps it.
- **Threads.** Every callback wgpu-native calls runs on the thread that made the call: inside the request functions and `PopErrorScope` before they return, inside submit and poll for maps and work-done, and inside the failing call for errors and loss. So each runs on a Go thread inside a purego call. The device-lost and uncaptured-error callbacks run with the error sink's mutex held. Calling into the same device from them deadlocks.

### Floats

- **The calls.** `wgpuRenderPassEncoderSetViewport` (six `float`s) is the only `webgpu.h` call with float arguments. `wgpuQueueGetTimestampPeriod` returns a `float`. `SetBlendConstant` takes a pointer.
- **`RegisterFunc`** passes float32 and float64 arguments and returns floats in their registers on amd64 and arm64 (P:func.go:142-205).
- **`SyscallN` on Unix** copies the same argument array into both the integer and the float registers (P:syscall.go:86-93). It says it cannot call a function that mixes integer and float parameters (P:syscall.go:62-64). `SetViewport` mixes them.
- **`SyscallN` on Windows x64** is Go's `syscall.SyscallN`. Its trampoline loads the first four arguments into both the integer and the XMM registers, and the rest go to stack slots (GO:internal/runtime/syscall/windows/asm_windows_amd64.s:50-65). Passing each float as `uintptr(math.Float32bits(f))` therefore calls `SetViewport` correctly. A float result is in `r2` (same file, 77-80).
- **`SyscallN` on Windows arm64** loads no float registers (GO:internal/runtime/syscall/windows/asm_windows_arm64.s:82).

So `SetViewport` and `GetTimestampPeriod` go through `RegisterFunc` on every target but Windows x64. That is one reflection call per viewport set.

### Nested descriptor pointers

- **The rule.** purego's docs send memory passed to C to the cgo rules (P:func.go:83-85). Under those rules ([cmd/cgo](https://pkg.go.dev/cmd/cgo#hdr-Passing_pointers)), C may read Go memory passed to it only if that memory holds no unpinned Go pointers. `SyscallN` is `//go:uintptrescapes`, so the objects its direct arguments point to are kept on the heap and alive for the call. Objects reached through them are not.
- **What `runtime.Pinner` does.** A pinned object may be pointed to from Go memory passed to C, and objects it points to must be pinned separately (GO:runtime/pinner.go). A reused `Pinner` is encouraged, `Unpin` releases all at once, and `Pin` on a non-Go pointer does nothing. Pinning makes each pinned object a heap object.
- **What has to be pinned.** A render pipeline descriptor reaches its vertex state, its buffers, their attributes, its fragment state, its targets and their blend states, its entry-point and label strings, and the chained WGSL source.
- **Two ways to keep a descriptor alive across the call:**
  - pin each nested array and string with one reused `Pinner`, and `Unpin` after the call;
  - write the whole tree into one reused block, allocated once and pinned once, with addresses into it as `uintptr`s. This allocates nothing per call, and strings are copied in.

  wgpu-native copies what it needs during the call and keeps no descriptor pointer afterwards, so the pin ends when the call returns. The only values C keeps are the callbacks' userdata.

## Artifacts

v29.0.1.1's release zips (13 to 17 MB compressed each) hold `lib/`, `include/webgpu/{webgpu.h,wgpu.h}` and `wgpu-native-meta/`. 32-bit builds are listed for completeness; the map leaves them out.

| Target | Shared library | Static library | Floor and dependencies |
|---|---|---|---|
| Windows x64, MSVC | `wgpu_native.dll`, 9.1 MB (and `.pdb`, `.dll.lib`) | `wgpu_native.lib`, 54.8 MB | Imports `VCRUNTIME140.dll` and the UCRT: the Visual C++ runtime must be installed or shipped |
| Windows x64, GNU | `wgpu_native.dll`, 13.9 MB | `libwgpu_native.a`, 37.5 MB | Imports the UCRT and system DLLs, no `VCRUNTIME140.dll` |
| Windows arm64, MSVC | `wgpu_native.dll`, 7.7 MB | `wgpu_native.lib`, 52.1 MB | Imports `VCRUNTIME140.dll` |
| Linux x64 | `libwgpu_native.so`, 9.3 MB | 52.0 MB | glibc 2.28: built in `manylinux_2_28` (N:.github/workflows/cd.yml:215-225); needs `GLIBC_2.28` (`statx`) and `GLIBC_2.27` (`expf`, `powf`…). Vulkan's loader is opened at run time |
| Linux arm64 | `libwgpu_native.so`, 9.5 MB | 51.7 MB | glibc 2.28 |
| macOS arm64 | `libwgpu_native.dylib`, 6.9 MB | 34.4 MB | macOS 11.0; install name `@rpath/libwgpu_native.dylib` |
| macOS x64 | `libwgpu_native.dylib`, 7.3 MB | 33.8 MB | `MACOSX_DEPLOYMENT_TARGET` 10.13 (N:.github/workflows/cd.yml:340). No universal binary: a universal app joins the two with `lipo` |
| iOS arm64 | `libwgpu_native.dylib`, 6.9 MB | 34.1 MB | iOS 10.0. The dylib's install name is the build machine's path (`/Users/runner/work/…/libwgpu_native.dylib`), and an App Store app ships dynamic code only in frameworks |
| iOS simulator arm64, x64 | 6.9 MB, 7.3 MB | 34.1 MB, 32.9 MB | |
| Android arm64 | `libwgpu_native.so`, 10.2 MB | 54.0 MB | API 21 (NDK r29, `aarch64-linux-android21`, N:.github/workflows/cd.yml:24, 137); needs `libandroid.so` |
| Android x64, armv7, x86 | 9.7 MB, 7.0 MB, 10.1 MB | 54.5, 42.1, 43.0 MB | API 21 |

- **No cargo build of our own.** Every target cog names has a prebuilt library.
- **Android.** It ships `.so` files to place in the APK's `lib/<abi>/`.
- **iOS.** Go on iOS needs cgo anyway, so the static library is linked into the c-archive. Two things are left for the iOS spike, and this research has not tested them:
  - whether purego's `Dlsym` finds the statically linked symbols in the main executable;
  - whether the linker keeps symbols nothing references, or a `-force_load` or a cgo reference is needed.

  Using the dylib instead would need its install name rewritten and the dylib wrapped in a framework.
- **DX12 shaders.** The default compiler is FXC, `d3dcompiler_47.dll`, part of Windows. DXC needs `dxcompiler.dll` and is opt-in through `WGPUInstanceExtras` (N:ffi/wgpu.h:919-941).

## Gaps

What a backend must fill in itself:

- **Shader preprocessing and reflection** stay in Go: `plugins/gogpu/shader`, and naga's parser and validator, as the map says.
- **The newest finished submission** comes from a work-done callback per submit ([Submit and Poll](#submit-and-poll)).
- **A buffer's map state** is kept by the backend from its map callback.
- **Errors as values** need a lock of the backend's own around push, call and pop, and a non-panicking uncaptured-error callback in every device descriptor.
- **Enum conversion tables** for the dozen enums whose values differ, and a feature bit set built from a list.
- **Checks that wgpu-native would abort on**, made before the call:
  - surface configurations against the surface's capabilities, and no zero-sized configure;
  - mapped ranges against the map;
  - submits with no buffer still mapped;
  - no `…SetLabel`, `GetMapState`, `WaitAny` or async pipeline call.
- **A surface's kind on Linux.** X11 or Wayland comes from outside `platform.NativeHandle`. On Apple platforms the handle must carry a `CAMetalLayer`.
- **`AcquireStatus` for Occluded** maps to Timeout.

What gfx's seam promises that wgpu-native v29.0.1.1 cannot keep:

- **`ErrDeviceLost` from `Submit`, `Poll`, `AcquireFramebuffer`, `ConfigureSurface`, and `Release` of a lost device.** wgpu-native aborts the process. This is the blocker: device-loss recovery under wgpu-native waits on an upstream change ([#588](https://github.com/gfx-rs/wgpu-native/issues/588)).
- **A device loss on Metal.** wgpu-hal does not detect a failed command buffer as a loss, so no backend over wgpu-native reports one. This matches the map's open item "Device loss on Metal".
- **`Present` answering Outdated or Lost.** It answers Presented, and the next acquire reports the condition.
- **`CommandBuffer.Release` of a buffer never submitted.** It leaks, and on DX12 breaks the surface's next configure, which then aborts ([#638](https://github.com/gfx-rs/wgpu-native/issues/638)). Until that is fixed upstream, a backend has to avoid finishing command buffers it may not submit.
- **`AdapterInfo.Vendor` as a vendor name.** wgpu-native fills its vendor string with the driver's name.
- **The browser.** wgpu-native has no part in it: Go's js/wasm cannot load it, and the browser's own WebGPU is reached through `syscall/js`, outside this research.

Known upstream issues met along the way: Metal timestamps written outside passes hang on macOS 26 ([#624](https://github.com/gfx-rs/wgpu-native/issues/624)), and `WGPU_WHOLE_MAP_SIZE` fails in `wgpuBufferMapAsync` ([#601](https://github.com/gfx-rs/wgpu-native/issues/601), fixed on trunk after v29.0.1.1).
