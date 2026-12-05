# PROTOTYPE: wgpu-native through purego on Windows amd64

This is throwaway code for [wgpu-native spike: a device and its callbacks through purego on Windows](https://github.com/dvoyni/cog/issues/1180). It lives only on the branch `prototype/wgpu-native-purego`.

**Question:** do wgpu-native's adapter and device, with their callbacks, work through purego on Windows amd64 at `CGO_ENABLED=0`?

**Answer:** yes, with three things the spec must hold to. See "For the spec" below.

Run at Go 1.27.4 and purego v0.11.0 (cog's `go.mod`), on wgpu-native v29.0.1.1 `wgpu-windows-x86_64-msvc-release`. The machine is a Ryzen 9 7950X3D with an RTX 4070 SUPER, on Windows 11.

```
CGO_ENABLED=0 go build -o spike.exe ./plugins/gfx/prototype-wgpunative-purego
spike.exe -dll path/to/wgpu_native.dll [-backend vulkan] [-fallback] [-lose]
```

## What ran

- **The library.** `wgpu_native.dll` was loaded with `syscall.LoadLibrary` and `GetProcAddress`. purego's `Dlopen` exists on Unix only. `RegisterLibFunc` accepted the Windows handle.
- **The adapter.**
  - DX12 gave "NVIDIA GeForce RTX 4070 SUPER", and Vulkan gave the same adapter.
  - `-fallback` gave WARP: "Microsoft Basic Render Driver", whose type is CPU.
  - `AdapterInfo.vendor` holds the driver version on DX12 ("32.0.16.1088") and "NVIDIA" on Vulkan. `vendorID` and `deviceID` are reliable.
- **The device.**
  - It was requested with the device-lost callback, the uncaptured-error callback and a label: a Go byte slice pinned for the call.
- **Callbacks.**
  - Each `WGPUStringView` arrived as a pointer to a copy, as Windows x64 passes a 16-byte struct. Each parameter was declared `uintptr`, and `purego.NewCallback` (Go's `syscall.NewCallback`) accepted every one.
  - Every callback ran on the thread that made the call, before the call returned: the request adapter, request device, pop error scope, uncaptured error and work-done callbacks.
  - The `…CallbackInfo` structs (40 bytes) were passed by value as a pointer to a copy. `WGPUAdapterInfo` was passed the same way to `FreeMembers`.
- **Errors.**
  - An invalid buffer (MapRead with Storage) reached the uncaptured-error callback with the whole message: `Validation Error | Caused by: | In wgpuDeviceCreateBuffer | MAP usage can only be combined with the opposite COPY…`.
  - Inside a validation scope, `PopErrorScope` answered the same error before it returned.
- **Submit and poll.**
  - An empty command buffer was encoded, finished, submitted with `wgpuQueueSubmitForIndex` (index 1), and given an `OnSubmittedWorkDone` callback whose userdata was the index. Polling `wgpuDevicePoll(device, false, NULL)` then reported it done.
  - On DX12 that took one poll. On Vulkan the first submit took 21 ms (185k polls). On WARP it took 0.5 ms.
  - After 20,002 submits, the newest index done was 20002.
- **Device loss (`-lose`).**
  - After `wgpuDeviceDestroy`, `wgpuDeviceCreateBuffer` still returned a buffer. Neither the device-lost nor the error callback fired.
  - The next `wgpuQueueSubmitForIndex` aborted the process: a Rust panic, "Error in wgpuQueueSubmitForIndex: Validation Error. Caused by: Parent device is lost", raised as Windows exception 0xe06d7363 through `runtime.cgocall`.

## Times

| Call | ns/op | allocs/op | Map's figure |
|---|---|---|---|
| `wgpuGetVersion`, `SyscallN` through a variadic helper | 34 | 0 | 27 ns |
| `wgpuGetVersion`, `RegisterLibFunc` | 154 | 2 | 200 ns, 5 allocs |
| `wgpuDevicePoll(device, false, NULL)`, argument slice reused | 101 | 0 | |
| encoder, finish, `SubmitForIndex` and work-done registration, through the variadic helper | 5,057 | 6 | |

## For the spec

1. **Never pass a Go address as a `uintptr` through a helper.** The spike's `call(fn, uintptr(unsafe.Pointer(&desc)))` kept every descriptor on the goroutine stack: `-gcflags=-m` shows none moved to the heap. A stack that grows before the C call would leave the address stale. It worked here by luck. Bindings either convert inline in the `purego.SyscallN` call, which is `//go:uintptrescapes`, take `unsafe.Pointer` parameters, or write descriptors into one pinned block, as the research proposes.
2. **`go vet`'s unsafeptr check flags `uintptr` to `unsafe.Pointer`.** The spike does this to read C memory: the string views in callbacks, and what wgpu-native fills in. Generated bindings need a form that passes vet, such as holding C pointers as `unsafe.Pointer` from the start.
3. **The argument slice must be reused.** A variadic call allocates its slice (6 allocations per submit cycle here). A reused one allocates nothing, as the poll timing shows.
4. **A device destroyed by `wgpuDeviceDestroy` reports nothing until a submit aborts.** So a test of device loss cannot be built on `Destroy` either, until the fix [wgpu-native device loss](https://github.com/dvoyni/cog/issues/1189) decides.
5. **WARP through `forceFallbackAdapter` works**, so the plugin's tests have a software adapter on Windows.
6. The MSVC DLL needs `VCRUNTIME140.dll`, which this machine has. The GNU build does not need it.
