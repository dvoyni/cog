# gfx, platform and input in the browser, over WebGPU and the DOM through syscall/js

Research for [cog#1179](https://github.com/dvoyni/cog/issues/1179), on the map [cog#1175](https://github.com/dvoyni/cog/issues/1175). Gathered 2026-12-05.

The question: how do gfx, platform and input run in the browser (`GOOS=js GOARCH=wasm`), with WebGPU and the DOM reached through `syscall/js` and no SDL? In particular:

1. what a gfx backend over `navigator.gpu` needs, and which parts of `gfx.BackendSocket` the browser cannot keep;
2. what `platform.WindowsSocket` and `input.KeyboardMouseSocket` become over one canvas and DOM events;
3. how the kernel's `TickMainThread` is driven when the page owns the loop;
4. how `platform.NativeHandle`, two `uintptr`s, names a canvas.

## Sources and versions

| Source | Version |
|---|---|
| wgpu fork | `dvoyni/wgpu` [`2538bc3`](https://github.com/dvoyni/wgpu/tree/2538bc3f1982bfd0f2d654dd2e213d1b25bbffe6), the commit cog's `go.mod` requires. MIT. |
| gogpu fork | `dvoyni/gogpu` [`f0e7121`](https://github.com/dvoyni/gogpu/tree/f0e7121b57170fd319cae508fca0eceabdc09963), the commit cog's `go.mod` requires. MIT. |
| oliverbestmann/webgpu | [`6bfac67`](https://github.com/oliverbestmann/webgpu/tree/6bfac67f54a4efd9719c840d5686d74da312b3b7) (2026-11-13). Apache-2.0, a fork of cogentcore/webgpu. |
| WebGPU | [Editor's Draft](https://gpuweb.github.io/gpuweb/) and its [explainer](https://gpuweb.github.io/gpuweb/explainer/), read 2026-12-05 |
| HTML, Fullscreen | [HTML Living Standard](https://html.spec.whatwg.org/multipage/), [Fullscreen API](https://fullscreen.spec.whatwg.org/), read 2026-12-05 |
| MDN | linked inline, with browser-compat-data as MDN shows it on 2026-12-05 |
| Go | [`syscall/js`](https://pkg.go.dev/syscall/js); runtime sources at [go1.25.0](https://github.com/golang/go/tree/go1.25.0/src/runtime); release notes for 1.24 to 1.26. Local toolchain go1.27.4. |
| cog | `main` at `52aad2c` |

`W:` below is `https://github.com/dvoyni/wgpu/blob/2538bc3f1982bfd0f2d654dd2e213d1b25bbffe6/`, `G:` is `https://github.com/dvoyni/gogpu/blob/f0e7121b57170fd319cae508fca0eceabdc09963/` and `O:` is `https://github.com/oliverbestmann/webgpu/blob/6bfac67f54a4efd9719c840d5686d74da312b3b7/`.

## Answer in short

- **The kernel needs no change.** Go on `js/wasm` runs every goroutine on one thread, with no preemption. When every goroutine is blocked, the runtime hands the thread back to the page's event loop. So main's `for s.WaitMainThread() { s.TickMainThread() }` does not freeze the page: main blocks, the page runs, and a pinned job pushed later wakes main again. Pins to the main thread hold trivially, since there is only one thread. What the browser does add is a set of rules about where blocking is allowed:
  - Code that awaits a JS Promise blocks its goroutine until the page's event loop runs. Done inside a `js.FuncOf` callback, or in a job that such a callback waits for, it deadlocks the page.
  - So `Spawn`, whose gfx `Start` awaits `requestAdapter` and `requestDevice`, is called from `main`, never from an event or animation-frame callback.
  - An animation-frame callback may only signal the kernel and return, never wait on its jobs.
- **`requestAnimationFrame` paces the render beat. It is not a loop the kernel needs.** A WebGPU canvas texture must be acquired, rendered and submitted within one JS task. After a callback returns, the Go runtime runs every runnable goroutine before it gives the thread back. A frame whose jobs never wait on JS therefore finishes in the task that started it, whether a timer or an animation frame started it.
  - rAF buys vsync pacing and the browser's pause in hidden tabs.
  - metronome's `Clock` is the place to plug it in: its `Timer` may "fire … on an outside event".
  - That `Clock` is one per metronome, not one per track, so pacing the render track alone by rAF is an open question for the spec.
- **gfx's seam fits WebGPU with three changes of meaning, none of signature:**
  - `Poll`'s submission indexes come from one `queue.onSubmittedWorkDone()` Promise per `Submit`.
  - `MapStatus` is set by the `mapAsync` Promise's callback.
  - Validation errors arrive late, through `uncapturederror` or error scopes, not as the error a `Create…` call answers. Only what gfx and naga check in Go is answered at the call.
  - Device loss comes from `device.lost` and is latched, so the next call answers `ErrDeviceLost` as gfx expects.
  - `Present` is a no-op: the browser presents the canvas at its next rendering update.
  - Neither existing Go wrapper is complete enough to adopt: the wgpu fork's browser backend fakes `Poll` and fences, and oliverbestmann/webgpu fakes `Poll` and errors. Both are worth reading for their conversions.
- **Bytes copied into JS cost little if the target array is reused.** One `js.CopyBytesToJS` into a reused `Uint8Array` ran at about 45 GB/s for large writes. Making a new `Uint8Array` on every call, as both wrappers do, was about ten times slower and about 2 µs for a 64-byte write.
- **Windows and input fit their seams over one canvas, with the browser's limits reported where the seams already allow it.** None of the limits needs a new seam call:
  - pointer lock and fullscreen need a recent user gesture;
  - there is no confined mode and no cursor warp;
  - the user cannot be asked whether to close.
- **Two gaps need a decision:**
  - Text input beyond single keys (dead keys, IME, phone keyboards) needs a focused editable element. The keyboard source would have to learn when a text field is edited, which `KeyboardMouseSocket` does not tell it.
  - Key labels come from `navigator.keyboard.getLayoutMap()`, which only Chromium has.
- **A canvas is named in `NativeHandle` by a number:** `Window` is the value of the canvas's `data-raw-handle` attribute, and `Display` is 0. This is raw-window-handle's web convention, which the wgpu fork's browser surface already reads. A `js.Value` cannot travel in a `uintptr`, because it holds a pointer that keeps the JS object alive.

## 1. WebGPU

### What the backend calls, and when JS answers

- **Everything slow is a Promise.** In the WebGPU IDL these return one:
  - `requestAdapter` and `requestDevice`;
  - `GPUBuffer.mapAsync` ([#dom-gpubuffer-mapasync](https://gpuweb.github.io/gpuweb/#dom-gpubuffer-mapasync));
  - `GPUQueue.onSubmittedWorkDone` ([#dom-gpuqueue-onsubmittedworkdone](https://gpuweb.github.io/gpuweb/#dom-gpuqueue-onsubmittedworkdone));
  - `popErrorScope` ([#dom-gpudevice-poperrorscope](https://gpuweb.github.io/gpuweb/#dom-gpudevice-poperrorscope));
  - `GPUDevice.lost`, an attribute holding a Promise ([#dom-gpudevice-lost](https://gpuweb.github.io/gpuweb/#dom-gpudevice-lost)).

  There is no synchronous wait of any kind. The explainer: "it is not possible to send the message to create the GPUBuffer to the GPU process and synchronously wait for its processing before continuing Javascript execution" ([explainer §3.2.1](https://gpuweb.github.io/gpuweb/explainer/#error-monad)). "Synchronous getError, like WebGL" is listed as a rejected alternative ([§3.3.3](https://gpuweb.github.io/gpuweb/explainer/#errors-alternatives)).
- **A Promise only resolves when the page's event loop runs.** Go's docs for `js.FuncOf`: "Invoking the wrapped Go function from JavaScript will pause the event loop and spawn a new goroutine. Other wrapped functions which are triggered during a call from Go to JavaScript get executed on the same goroutine. As a consequence, if one wrapped function blocks, JavaScript's event loop is blocked until that function returns. Hence, calling any async JavaScript API, which requires the event loop, like fetch (http.Client), will cause an immediate deadlock. Therefore a blocking function should explicitly start a new goroutine" ([syscall/js#FuncOf](https://pkg.go.dev/syscall/js#FuncOf)).
- **Both wrappers await Promises the same way.** They attach `then` and `catch` callbacks made with `js.FuncOf`, and block the calling goroutine on a channel:
  - wgpu fork: [W:internal/browser/promise.go#L17-L55](https://github.com/dvoyni/wgpu/blob/2538bc3f1982bfd0f2d654dd2e213d1b25bbffe6/internal/browser/promise.go#L17-L55), used by `RequestAdapter`, `RequestDevice` and `PopErrorScope`.
  - oliverbestmann: `jsx.Await` in [O:jsx/jsx.go](https://github.com/oliverbestmann/webgpu/blob/6bfac67f54a4efd9719c840d5686d74da312b3b7/jsx/jsx.go), used by `RequestAdapter`, `RequestDevice`, `TryMapAsync` and `OnSubmittedWorkDone`.

  This is safe on a goroutine the page is not waiting for. gfx calls `RequestAdapter` and `RequestDevice` from its `Start`, which `Spawn` runs on its caller's goroutine. They also run from `RecoverDevice`, a job on a worker. Both are safe as long as no callback waits on them.
- **WGSL goes to the browser as text.** Both wrappers pass it straight to `createShaderModule` ([W:internal/browser/shader.go#L9-L11](https://github.com/dvoyni/wgpu/blob/2538bc3f1982bfd0f2d654dd2e213d1b25bbffe6/internal/browser/shader.go#L9-L11)). gfx's reflection (`Reflect…` on `BackendDevice`) still needs naga in Go, its parser and validator alone, as the map settled. A useful side effect: naga parses the WGSL first, so `CreateShaderModule` can still answer invalid WGSL synchronously, as gfx's seam asks. The browser compiles it again, and its own compiler (Tint, or naga in Firefox) may disagree; its complaints arrive late, as below.
- **WebGPU needs a secure context** (an https page, or localhost). Where `navigator.gpu` is undefined, `RequestAdapter` answers an error, as the wgpu fork does with `ErrWebGPUNotSupported` ([W:internal/browser/instance.go#L23-L35](https://github.com/dvoyni/wgpu/blob/2538bc3f1982bfd0f2d654dd2e213d1b25bbffe6/internal/browser/instance.go#L23-L35)).

### What of gfx's seam the browser keeps

`gfx.BackendSocket` (`plugins/gfx/sockets.go`) is mirrored on wgpu's API. Taking its calls one by one:

| Seam call | Over WebGPU |
|---|---|
| `RequestAdapter`, `RequestDevice` | Await the Promises on the caller's goroutine. `Info`, `Features` and `Limits` read `adapter.info`, `adapter.features` and `adapter.limits` synchronously, once the adapter is there. |
| `Create…`, `Release…` | `device.create…` with a JS descriptor built from gfx's. Buffers, textures, query sets and the device have `destroy()`. Other objects have no release, and JS's garbage collector takes them once the backend drops its `js.Value` ([W:internal/browser/buffer.go#L61-L67](https://github.com/dvoyni/wgpu/blob/2538bc3f1982bfd0f2d654dd2e213d1b25bbffe6/internal/browser/buffer.go#L61-L67), [W:sampler_browser.go#L34-L37](https://github.com/dvoyni/wgpu/blob/2538bc3f1982bfd0f2d654dd2e213d1b25bbffe6/sampler_browser.go#L34-L37)). |
| `Create…` answering an error | Not for validation. See *Errors* below. |
| `WriteBuffer`, `WriteTexture` | `queue.writeBuffer` and `queue.writeTexture` copy the data at the call ("Let dataContents be a copy of the bytes held by the buffer source data", [#dom-gpuqueue-writebuffer](https://gpuweb.github.io/gpuweb/#dom-gpuqueue-writebuffer)). So a reused staging array is safe. See *Copies* below. |
| `MapBuffer`, `MapStatus` | `mapAsync` with a `then` callback that records ready or failed, and `MapStatus` reading what it recorded. Nothing blocks. The map resolves in a later JS task, so a `Poll` in a later job sees it. |
| `MappedRange` | `getMappedRange` answers a JS `ArrayBuffer`, not Go memory, so the bytes are copied into a Go slice with `js.CopyBytesToGo`. For a write map, the slice must be copied back before `unmap()`. The wgpu fork misses this: it hands out a zeroed slice and copies it back only on an explicit `Flush`, and its `Unmap` does not flush ([W:internal/resource/mapped_range_browser.go#L61-L87](https://github.com/dvoyni/wgpu/blob/2538bc3f1982bfd0f2d654dd2e213d1b25bbffe6/internal/resource/mapped_range_browser.go#L61-L87), [W:internal/resource/buffer_browser.go#L221-L234](https://github.com/dvoyni/wgpu/blob/2538bc3f1982bfd0f2d654dd2e213d1b25bbffe6/internal/resource/buffer_browser.go#L221-L234)). oliverbestmann's `GetMappedRange` copies out and never back, with a `TODO(kai)` ([O:wgpu/buffer_js.go](https://github.com/oliverbestmann/webgpu/blob/6bfac67f54a4efd9719c840d5686d74da312b3b7/wgpu/buffer_js.go)). |
| `Submit`, `Poll` | WebGPU has no submission index. The backend counts its own and, after each `queue.submit`, calls `onSubmittedWorkDone()` with a `then` callback that records that index as finished. `Poll` answers the highest recorded. The spec makes this exact: the Promise "resolves once this queue finishes processing all the work submitted up to this moment", so every earlier index is finished too, whatever order the callbacks run in. One `js.FuncOf` can serve every submit, with the index bound in by `Function.prototype.bind`, so no Go closure is made per submit. Neither wrapper does this: the wgpu fork answers index 0 from `Submit` and `Poll` ([W:internal/queue/queue_browser.go#L31-L43](https://github.com/dvoyni/wgpu/blob/2538bc3f1982bfd0f2d654dd2e213d1b25bbffe6/internal/queue/queue_browser.go#L31-L43)), and its `Device.Poll` does nothing ([W:device_browser.go#L348-L350](https://github.com/dvoyni/wgpu/blob/2538bc3f1982bfd0f2d654dd2e213d1b25bbffe6/device_browser.go#L348-L350)). oliverbestmann's `Device.Poll` is `return false // no-op` ([O:wgpu/device_js.go](https://github.com/oliverbestmann/webgpu/blob/6bfac67f54a4efd9719c840d5686d74da312b3b7/wgpu/device_js.go)). gfx's `DrawEvent.GPULatency` is measured when `Poll` runs, not when the GPU finished, so it reads late by up to a frame. |
| `WaitIdle` | Await `onSubmittedWorkDone()`. This is safe in a job and deadlocks in a callback. |
| `TimestampPeriod` | 1. WebGPU timestamps are nanoseconds, and `timestamp-query` is an optional feature. |
| `ConfigureSurface` | `context.configure({device, format, usage, alphaMode})`, after setting `canvas.width` and `canvas.height` to the configured size, as the wgpu fork does ([W:internal/browser/surface.go#L87-L99](https://github.com/dvoyni/wgpu/blob/2538bc3f1982bfd0f2d654dd2e213d1b25bbffe6/internal/browser/surface.go#L87-L99)). The backend, not the platform, owns the canvas's pixel size, as a swapchain's is configured on the desktop. `configure` "clears the drawing buffer to transparent black" ([#dom-gpucanvascontext-configure](https://gpuweb.github.io/gpuweb/#dom-gpucanvascontext-configure)). |
| `SurfaceCapabilities` | Formats: `getPreferredCanvasFormat()`, which "Must only return "rgba8unorm" or "bgra8unorm"" ([#dom-gpu-getpreferredcanvasformat](https://gpuweb.github.io/gpuweb/#dom-gpu-getpreferredcanvasformat)), first, then `rgba16float`. One present mode, FIFO in effect. Alpha: opaque, as gfx configures. |
| `AcquireFramebuffer` | `context.getCurrentTexture()`. With `captured`, the canvas is configured with `COPY_SRC` in its usage, so gfx copies straight out of the canvas texture and needs no offscreen texture. The status is Acquired. If the canvas's pixel size no longer matches the configured size, answering Suboptimal has gfx configure again. |
| `Present` | A no-op that answers Presented. The browser presents in the event loop's "update the rendering" step ([#abstract-opdef-updating-the-rendering-of-a-webgpu-canvas](https://gpuweb.github.io/gpuweb/#abstract-opdef-updating-the-rendering-of-a-webgpu-canvas)). Both wrappers do the same. |
| `Release` (device) | `device.destroy()`. Its loss reason is `"destroyed"`, which the backend does not report as a loss. |

**One rule the browser adds to acquire and present:** "An application should call getCurrentTexture() in the same task that renders to the canvas texture. Otherwise, the texture could get destroyed", and its expiry task may run "as early as the next task" ([#dom-gpucanvascontext-getcurrenttexture](https://gpuweb.github.io/gpuweb/#dom-gpucanvascontext-getcurrenttexture)). gfx's frame (acquire, draw, submit, present) must therefore never give the thread back to JS halfway. Part 3 shows that it does not, as long as no job of the frame waits on a Promise or a timer.

### Errors and device loss

- **Validation errors are asynchronous.** "No errors are generated from a device which is lost" ([#gpuerror](https://gpuweb.github.io/gpuweb/#gpuerror)). Otherwise an error goes to the innermost error scope:
  - `pushErrorScope`, then `popErrorScope`, a Promise that "resolves to any GPUError observed by the error scope, or null if none" ([#error-scopes](https://gpuweb.github.io/gpuweb/#error-scopes)).
  - An error no scope catches "may fire an event named uncapturederror", and such events "won't necessarily be dispatched for all uncaptured errors … Prefer using pushErrorScope() and popErrorScope()" ([#telemetry](https://gpuweb.github.io/gpuweb/#telemetry)).

  Only a few failures throw at the call. One is `writeBuffer` with a size that is not a multiple of 4, which throws `OperationError`. syscall/js turns a JS throw into a Go panic of `js.Error`, which oliverbestmann's `Try…` methods recover ([O:wgpu/error_js.go](https://github.com/oliverbestmann/webgpu/blob/6bfac67f54a4efd9719c840d5686d74da312b3b7/wgpu/error_js.go)).
- **What that does to gfx's seam.** A `Create…` call cannot answer the browser's own validation error, and blocking on `popErrorScope` in the call would deadlock under a callback, while costing a round trip anyway. The backend can do one of two things, and the spec has to pick:
  - *Log late.* Answer nil, and send every `uncapturederror` to `LogErr`, naming the object by the label gfx gave it. This is what the wgpu fork wires up ([W:internal/browser/device.go#L111-L147](https://github.com/dvoyni/wgpu/blob/2538bc3f1982bfd0f2d654dd2e213d1b25bbffe6/internal/browser/device.go#L111-L147)).
  - *Scope each call.* Wrap each call in `pushErrorScope` and `popErrorScope`, and attach a `then` that logs what it finds. This catches every error, unlike `uncapturederror`, at the cost of three extra JS calls per `Create…`.

  In both cases what gfx validates in Go stays synchronous: handles, descriptors, and pipelines against naga's reflection. The browser's errors become log lines, not failed calls.
- **Device loss fits gfx as it is.**
  - `device.lost` is a Promise that "remains pending for the lifetime of the device, then resolves when the device is lost", with reason `"unknown"` or `"destroyed"` ([#dom-gpudevice-lost](https://gpuweb.github.io/gpuweb/#dom-gpudevice-lost)).
  - A `then` callback latches the loss, and every later call answers `ErrDeviceLost`, which gfx's `checkLoss` turns into its recovery.
  - The wgpu fork does this ([W:internal/browser/device.go#L103-L127](https://github.com/dvoyni/wgpu/blob/2538bc3f1982bfd0f2d654dd2e213d1b25bbffe6/internal/browser/device.go#L103-L127)). oliverbestmann does not listen to `lost` at all.
  - `RecoverDevice` awaits `requestAdapter` and `requestDevice` on its worker. That is safe, since no callback waits for it.
  - With one worker (see part 3), the kernel's other jobs wait while it does.

### What can be adapted

- **The wgpu fork's browser backend** (MIT, like cog). It is a full mirror of wgpu's API over `navigator.gpu`, with every file under `//go:build js && wasm`. These parts are worth taking:
  - descriptor and enum conversions (`internal/browser/convert_*.go`);
  - the device-loss and uncaptured-error wiring;
  - the Promise helper;
  - the canvas lookup by `data-raw-handle` (part 4).

  Not to take:
  - `Poll`, fences and submission indexes, which are no-ops ([W:internal/device/device_browser.go#L216-L226](https://github.com/dvoyni/wgpu/blob/2538bc3f1982bfd0f2d654dd2e213d1b25bbffe6/internal/device/device_browser.go#L216-L226));
  - the write map's lost writes;
  - `WriteTexture`, which drops the copy's aspect ([W:internal/browser/queue.go#L73-L77](https://github.com/dvoyni/wgpu/blob/2538bc3f1982bfd0f2d654dd2e213d1b25bbffe6/internal/browser/queue.go#L73-L77));
  - surface capabilities that offer only opaque alpha and FIFO.

  gogpu's own frame readback (`Poll`, `MapAsync`, `Poll`, `Status`) fails in the browser, because the map is still pending in the same task.
- **oliverbestmann/webgpu's `*_js.go`** (Apache-2.0, under `wgpu/`). Worth taking:
  - descriptor objects reused between calls, since "WebGPU copies a descriptor when the method is called, and Go on wasm runs on a single thread" ([O:wgpu/to_js.go](https://github.com/oliverbestmann/webgpu/blob/6bfac67f54a4efd9719c840d5686d74da312b3b7/wgpu/to_js.go));
  - enum strings cached as `js.Value`s;
  - the zero-copy write path (below).

  It has no `Poll`, no error scopes, no device loss, and hard-coded surface capabilities ([O:wgpu/surface_js.go](https://github.com/oliverbestmann/webgpu/blob/6bfac67f54a4efd9719c840d5686d74da312b3b7/wgpu/surface_js.go)). Code copied into MIT cog keeps Apache-2.0's notice and a statement of the changes made, file by file.
- **Neither is a dependency to adopt.** Both mirror wgpu's API, while gfx's backend takes gfx's own descriptors and handles (`plugins/gfx/sockets.go`). A browser backend writes those straight to JS objects, which is about the size of one wrapper's conversion files.

### Copies

- **Go memory and JS memory are apart.** Go's heap is the WebAssembly instance's linear memory. `syscall/js` offers only `CopyBytesToJS` and `CopyBytesToGo`, which panic if the JS side "is not a Uint8Array or Uint8ClampedArray" ([syscall/js#CopyBytesToJS](https://pkg.go.dev/syscall/js#CopyBytesToJS)). Each write is therefore one copy into a JS array, plus WebGPU's own copy at `writeBuffer`.
- **Measured** with Go 1.27.4 and Node 24.19 on this Windows machine. The program lives in the session's scratchpad, not the repository. It copies `n` bytes into a JS array and calls a JS function with the array, an offset and a size, as `writeBuffer` is called:

  | Bytes | New `Uint8Array` each call | Reused `Uint8Array` | The call alone |
  |---|---|---|---|
  | 64 | 2.13 µs | 0.22 µs | 0.12 µs |
  | 4 KiB | 3.15 µs | 0.27 µs | 0.11 µs |
  | 256 KiB | 61 µs (4.3 GB/s) | 5.4 µs (48 GB/s) | 0.10 µs |
  | 4 MiB | 795 µs (5.3 GB/s) | 92 µs (46 GB/s) | 0.11 µs |

  - **A new array per call is about ten times slower.** It allocates a zeroed array and leaves garbage behind every time. Both wrappers do this: the wgpu fork in [W:internal/browser/queue.go#L54-L64](https://github.com/dvoyni/wgpu/blob/2538bc3f1982bfd0f2d654dd2e213d1b25bbffe6/internal/browser/queue.go#L54-L64), and oliverbestmann's `bytesToJS` on its default path.
  - **A staging `Uint8Array` the backend grows to the largest write costs a memcpy**, which is not worth avoiding at a game's upload sizes. It is passed whole, with `dataOffset` 0 and the write's `size`, so no subarray is made per call. In `writeBuffer`, `dataOffset` and `size` "are in elements if data is a TypedArray", which for a `Uint8Array` means bytes.
  - Node's V8 is Chrome's engine. The other browsers were not measured.
- **The copy can be skipped, unofficially.** Go's linker exports the linear memory as `mem` for `GOOS=js` (`cmd/link/internal/wasm/asm.go`: `writeName(ctxt.Out, "mem") // inst.exports.mem in wasm_exec.js`). oliverbestmann's `queue_wasm.go` uses it when the page keeps the instance in a global `wasm`: it builds a `Uint8ClampedArray` view over `&data[0]` and passes that straight to `writeBuffer`, with `runtime.KeepAlive(data)` ([O:wgpu/queue_wasm.go](https://github.com/oliverbestmann/webgpu/blob/6bfac67f54a4efd9719c840d5686d74da312b3b7/wgpu/queue_wasm.go)). This is safe because WebGPU copies at the call. But:
  - it depends on the page's loader exposing the instance;
  - a view must be made again after the memory grows, since growing detaches the old `ArrayBuffer`;
  - no Go document promises it.

  At 48 GB/s the copy it saves is not worth that.
- **Readback costs a copy too:** `getMappedRange`, then a `Uint8Array` view, then `CopyBytesToGo` into a Go slice ([W:internal/browser/buffer.go#L97-L121](https://github.com/dvoyni/wgpu/blob/2538bc3f1982bfd0f2d654dd2e213d1b25bbffe6/internal/browser/buffer.go#L97-L121)).

## 2. Windows and input

### What gogpu's browser platform does today

[G:internal/platform/platform_browser.go](https://github.com/dvoyni/gogpu/blob/f0e7121b57170fd319cae508fca0eceabdc09963/internal/platform/platform_browser.go) gives one canvas the window calls. It shows what a first version looks like, and where it falls short:

- **Canvas and windows.**
  - It takes the first `<canvas>`, or makes one and appends it to `<body>` (L43-L47).
  - The configured size goes to both the canvas's pixel size and its CSS size, not scaled by `devicePixelRatio` (L50-L57).
  - Every `CreateWindow` reuses that one canvas (L69).
  - The title is `document.title`.
  - Fullscreen uses `requestFullscreen` and `exitFullscreen` (L465-L477).
- **Events.** It listens with `js.FuncOf` on:
  - the canvas, which it gives `tabindex="0"` but never focuses: `keydown`, `keyup`, `pointerdown`, `pointerup`, `pointermove`, `pointerenter`, `pointerleave`, `wheel` and `contextmenu`;
  - the window: `resize`.

  It calls `preventDefault` on every key and on `pointerdown`, `wheel` and `contextmenu` (L223-L354). There is no `focus`, `blur`, composition or `pointerlockchange` listener.
- **Keys and text.**
  - Keys map from `KeyboardEvent.code` through a switch (L666-L891). `code` is the physical key, which "isn't altered by keyboard layout or the state of the modifier keys" ([MDN KeyboardEvent.code](https://developer.mozilla.org/en-US/docs/Web/API/KeyboardEvent/code)).
  - Text is `keydown`'s `key` when `len(key)==1` (L236-L243). That is a byte count, so every non-ASCII character is lost, and Ctrl with a letter still types the letter.
- **Cursor.**
  - Shapes set `canvas.style.cursor` (L632-L661).
  - Pointer lock is missing: `SetCursorMode` does nothing and `CursorMode` answers 0 (L526-L529).
  - `SetCursorPosition` answers an error (L532).
- **Scale.**
  - `ScaleFactor` is `window.devicePixelRatio`.
  - Each frame, the canvas's pixel size is set to the truncated `clientWidth*dpr` (L394-L419).
  - There is no `ResizeObserver` and no `matchMedia` watch of the ratio.
- **Loop.** The rAF callback runs gogpu's frame inline and blocks on a channel until the render goroutine is done ([G:app_run_browser.go#L79-L102](https://github.com/dvoyni/gogpu/blob/f0e7121b57170fd319cae508fca0eceabdc09963/app_run_browser.go#L79-L102)). That works only because nothing on that path awaits a Promise.

### `WindowsSocket` over canvases

`platform.WindowsSocket` (`plugins/platform/sockets.go`) is called only from `ProcessEvents`, a pinned task. In the browser it runs on the one thread like every other goroutine. DOM listeners run in `js.FuncOf` callbacks on goroutines of their own. They append what happened to a queue under a mutex, and `Pump` drains it, as gogpu's event queue does. A listener never waits on anything.

| Seam call | In the browser |
|---|---|
| `Open` | Takes the page's canvas for the window, or makes one. Which canvas is a question for the spec: a selector in the plugin's `Config`, the first canvas, or a new one filling `<body>`. Sets `tabindex="0"` and `data-raw-handle`, adds its listeners, and reports `WindowChangeOpened` from the next `Pump` with the sizes, the scale and the `NativeHandle` (part 4). A browser page opens no other OS windows: a second `Open` either takes or makes a second canvas, for a page that lays out several, or answers an error. The spec picks one. |
| `Change` | Title: `document.title`. Size: the canvas's CSS size, unless the page lays the canvas out itself, which `Config` would say. `Hidden`: the canvas's `display`. Fullscreen: `requestFullscreen()`, which needs transient activation (below), so it may only take effect at the user's next gesture. The state in force comes back through `fullscreenchange` and is reported as a resize. |
| `SetCursor` | Shape: `canvas.style.cursor`. Each of cog's eleven `CursorShape`s has a CSS keyword: `default`, `pointer`, `text`, `crosshair`, `move`, `ns-resize`, `ew-resize`, `nwse-resize`, `nesw-resize`, `not-allowed` and `wait` ([MDN cursor](https://developer.mozilla.org/en-US/docs/Web/CSS/cursor)). Hidden: `none`. Locked: `canvas.requestPointerLock()`, with `{unadjustedMovement: true}` where it is supported (Chrome 88, Firefox 152, Safari 18.4). Confined: the web has no such mode. |
| `EffectiveCursorMode` | Locked while `document.pointerLockElement` is the canvas, and Normal otherwise. That covers Confined, while the lock is refused, and after the user leaves it. The seam already allows this: the mode in force "differs from the requested one while the window lacks the focus or the platform lacks the mode". |
| `SetCursorPosition` | Answers an error. The web cannot move the cursor. |
| `MonitorMetrics` | `screen.width` and `screen.height` times `devicePixelRatio`, and the ratio as the scale. |
| `Close` | Removes the listeners, releases their `js.Func`s, and removes the canvas if the plugin made it. |
| `Pump` | Drains the queue: resizes, focus changes, fullscreen changes. `WindowChangeCloseRequested` never comes. A page cannot ask the user whether to close except through `beforeunload`, which only shows the browser's own prompt. |

- **Pointer lock and fullscreen need a user gesture.**
  - Pointer lock: "Transient activation is required" ([MDN requestPointerLock](https://developer.mozilla.org/en-US/docs/Web/API/Element/requestPointerLock)).
  - Fullscreen: `requestFullscreen` proceeds only if the window "has transient activation", and consumes it ([Fullscreen API](https://fullscreen.spec.whatwg.org/)).
  - Transient activation lasts for the "transient activation duration", which "is expected be at most a few seconds" after the last gesture ([HTML §6.4.1](https://html.spec.whatwg.org/multipage/interaction.html#transient-activation-duration)).

  So `SetCursor` or `Change`, run by `ProcessEvents` a frame after a click, still falls within it. A request with no recent gesture fails with `pointerlockerror`. For that case the backend keeps the request and tries again from its next `pointerdown` or `keydown` listener while the requested mode is not in force. Retrying from inside the listener is also what Safari's stricter checks need. The user leaves pointer lock with the browser's own gesture (Escape), and "If calling requestPointerLock() immediately after releasing the pointer lock via the default unlock gesture … the call will fail" (MDN), so the retry waits for a fresh gesture. platform re-applies `SetCursor` when a window regains the focus, but leaving the lock does not take the focus, so the browser plugin retries by itself.
- **Pointer lock's motion** is `movementX` and `movementY`, `screenX` deltas with "no limit … if the mouse is continuously moving" ([MDN Pointer Lock API](https://developer.mozilla.org/en-US/docs/Web/API/Pointer_Lock_API)). They map to `Change.PointerDelta`. `pointerlockchange` and `pointerlockerror` are dispatched to `document`. iOS Safari has no pointer lock.
- **Scale and size.**
  - `Scale` is `window.devicePixelRatio`, physical pixels per CSS pixel ([MDN](https://developer.mozilla.org/en-US/docs/Web/API/Window/devicePixelRatio)).
  - Window space is CSS pixels: `offsetX` and `offsetY` are already in it.
  - The framebuffer size comes from a `ResizeObserver` with `{box: "device-pixel-content-box"}`. Its `devicePixelContentBoxSize` is exact where rounding `clientWidth*dpr` is not. It is supported in Chrome 84 and Firefox 108, not Safari ([MDN](https://developer.mozilla.org/en-US/docs/Web/API/ResizeObserverEntry/devicePixelContentBoxSize)). Safari falls back to `Math.round(contentRect.width*dpr)`.
  - A change of the ratio alone (zoom, or moving to another monitor) comes from `matchMedia(`(resolution: ${dpr}dppx)`)`, whose query is rebuilt after every change (MDN's example).
  - Each of these is reported as `WindowChangeResize`. gfx then configures the surface, which sets the canvas's pixel size (part 1).
- **Focus.**
  - `tabindex="0"` makes the canvas focusable by script and by click ([MDN tabindex](https://developer.mozilla.org/en-US/docs/Web/HTML/Reference/Global_attributes/tabindex)). The plugin calls `canvas.focus({preventScroll: true})` on `pointerdown`.
  - The canvas's `focus` and `blur` events are the window's focus changes (`blur` does not bubble). `visibilitychange` to hidden counts as a loss too: it "is the last event that's reliably observable" ([MDN](https://developer.mozilla.org/en-US/docs/Web/API/Document/visibilitychange_event)).

### `KeyboardMouseSocket` over DOM events

`input.KeyboardMouseSocket` (`plugins/input/sockets.go`) has two calls. `AppendChanges` drains the same kind of queue. `Label` answers a key's unshifted character.

- **Keys.**
  - `KeyboardEvent.code` maps to `input.Key`, as gogpu's switch does. `code` is what MDN recommends for WASD-style input.
  - Repeats need nothing: input tells a repeat from a press of a key already held.
  - Modifiers come from `shiftKey`, `ctrlKey`, `altKey` and `metaKey`.
  - A loss of focus is reported, and input makes up the releases.
- **`preventDefault` must be decided in the listener**, since it is too late by the next `Pump`. The browser plugin needs a fixed rule, possibly a `Config` bool named for what `true` gives:
  - keep the page from scrolling on arrows, Space, Tab and Backspace while the canvas has the focus;
  - leave Ctrl and Meta shortcuts alone. Some, such as closing the tab, cannot be blocked outside fullscreen anyway.
- **Pointer.**
  - `pointerdown` and `pointerup` become `ChangeKey` for the mouse buttons (`button`: 0 left, 1 middle, 2 right).
  - `pointermove` becomes `ChangePointerMove`, with `offsetX`/`offsetY` as the position and `movementX`/`movementY` as the delta.
  - `pointerenter` and `pointerleave` become the enter and leave changes.
  - `setPointerCapture` on `pointerdown` keeps a drag reporting once it leaves the canvas.
  - A touch arrives as a pointer event with `pointerType` `"touch"`, and gets no special treatment here.
- **Scroll.** `wheel` becomes `ChangeScroll`. `deltaMode` 1 (lines) sets `ScrollLines`, 0 is CSS pixels, and 2 (pages) is scaled to lines. gogpu ignores `deltaMode`.
- **Text: the first gap.**
  - `keydown`'s `key` is the layout's character, "taking into consideration the state of modifier keys such as Shift as well as the keyboard locale and layout" ([MDN KeyboardEvent.key](https://developer.mozilla.org/en-US/docs/Web/API/KeyboardEvent/key)). It covers a character typed with one key: when `key` is a single code point (`utf8.RuneCountInString`, not `len`) and neither Ctrl nor Meta is held, it becomes `ChangeText`.
  - It does not cover:
    - dead keys, where `key` is `"Dead"` and the composed character never comes to the canvas;
    - IME composition (`compositionstart`, `compositionend`, `isComposing`);
    - phones' on-screen keyboards, which open only for an editable element.

    For these the browser "automatically provides the text edit context" only to `<textarea>`, `<input>` and `contenteditable` ([MDN EditContext API](https://developer.mozilla.org/en-US/docs/Web/API/EditContext_API)). `EditContext`, which gives a canvas the same, is Chromium only (Chrome 121).
  - The usual way is a hidden `<textarea>`, focused while a text field is edited, whose `input` events become `ChangeText`.
  - The socket would need to know when a field is edited. `input.EditedTextFields` holds that, and ui fills it, but `KeyboardMouseSocket` tells its implementation nothing. The browser plugin can read the resource in a task of its own, or the seam gains a call. Desktop IME, which the gogpu fork commits on Windows only, needs the same knowledge, so the decision belongs with SDL3's text input (`SDL_StartTextInput`) rather than to the browser alone.
- **Labels: the second gap.**
  - `navigator.keyboard.getLayoutMap()` answers a Promise of a map from `code` to the layout's character ([MDN](https://developer.mozilla.org/en-US/docs/Web/API/Keyboard/getLayoutMap)). It is Chromium only (Chrome 69), needs a secure context, and is Experimental.
  - The plugin awaits it at start, off any callback, and reports `ChangeLayout` once it has resolved.
  - Elsewhere, `Label` can answer a US layout, or learn each key's label from an unmodified `keydown`'s `key` and report `ChangeLayout` when a learnt label differs. Firefox and Safari will label keys wrongly on other layouts until each key is pressed. The spec picks which.

## 3. The loop

### How Go runs on the page

- **One thread, no preemption.** "js/wasm has no support for threads yet. There is no preemption" ([runtime/lock_js.go](https://github.com/golang/go/blob/go1.25.0/src/runtime/lock_js.go)). `getCPUCount` answers 1 ([runtime/os_wasm.go](https://github.com/golang/go/blob/go1.25.0/src/runtime/os_wasm.go)), so `runtime.GOMAXPROCS(0)` is 1. Thread support is the open [golang/go#28631](https://github.com/golang/go/issues/28631). Nothing in the release notes for Go 1.24 to 1.26 changes this.
- **A blocked program hands the thread back.** When no goroutine can run and no callback is in progress, the scheduler starts `handleAsyncEvent`, which pauses Go and returns to the page (`beforeIdle` in [lock_js.go](https://github.com/golang/go/blob/go1.25.0/src/runtime/lock_js.go)). Go timers become a `setTimeout` for the nearest deadline (`scheduleTimeoutEvent`, rounded up to the millisecond). So main blocking on a channel, as `WaitMainThread` does, idles the page and does not freeze it. `main` returning ends the program, so main must keep blocking ([Go spec, Program execution](https://go.dev/ref/spec#Program_execution)).
- **A callback runs every goroutine before it returns.** `handleEvent` runs the `js.FuncOf` function, then marks the event returned and parks: "wait until all goroutines are idle", and only then "return execution to JavaScript" ([lock_js.go](https://github.com/golang/go/blob/go1.25.0/src/runtime/lock_js.go)). Whatever a callback wakes runs to completion in the same JS task, or until it blocks on something only the event loop can deliver: a Promise, a timer or another event.

### What follows for the kernel

- **`TickMainThread` needs no driver of its own.** main keeps its loop, `for s.WaitMainThread() { s.TickMainThread() }`, after `Spawn`.
  - A pinned job pushed by any goroutine wakes main through `mainWake`, and main runs it before Go gives the thread back.
  - `TickMainThread` could also be called from a rAF callback, since it "never waits", but that would add nothing. Every goroutine is on the page's one thread, and `syscall/js` may be called from any of them, so pins to the main thread hold trivially.
  - The browser plugins pin nothing for the browser's sake. Pins other plugins make cost nothing.
  - `runtime.LockOSThread` in the doc's example is harmless on `js`.
- **`Spawn` is called from `main`, not from a callback.** gfx's `Start` awaits `requestAdapter` and `requestDevice`, which would deadlock under a callback (part 1).
- **The worker count is a choice.** `Spawn(config, runtime.GOMAXPROCS(0), …)` makes one worker on `js`.
  - More workers give no parallelism, since there is one thread.
  - With one worker, a job blocked on a Promise, such as `RecoverDevice` or a `WaitIdle`, holds back every other job until the Promise resolves. A second worker lets the rest go on meanwhile.
- **No preemption means a long job stalls the page.** Until it blocks or ends, no input arrives, no frame is drawn and no Promise resolves. This is not new work for the kernel, but games written for the desktop's several cores will notice it.
- **A frame stays in one JS task.** Suppose a render beat is woken by a timer or by an animation frame. metronome's track goroutine publishes `RenderEvent`, gfx schedules configure, acquire, draw, flush and present, and the jobs run on the worker and on main, one after another. None of them waits on JS, so all of them run before Go returns to the page. `getCurrentTexture` and the submit therefore fall in one task, as WebGPU asks. A job of the frame that awaited a Promise, or slept, would end the task halfway. It must not, and the backend's calls on the frame path never do.

### Where `requestAnimationFrame` comes in

- **rAF paces drawing. It is not needed for correctness.**
  - rAF calls back once per display frame. Its timestamp is "the end time of the previous frame's rendering", and "calls are paused in most browsers when running in background tabs or hidden <iframe>s" ([MDN](https://developer.mozilla.org/en-US/docs/Web/API/Window/requestAnimationFrame)).
  - A render track paced by Go timers also works: its frames are drawn in `setTimeout` tasks, and the browser presents the last one at its next rendering update. Such frames are not aligned with the display, though, and a hidden tab throttles timers rather than stopping them.
  - The HTML timers spec also clamps a `setTimeout` nested more than five deep to at least 4 ms ("If nestingLevel is greater than 5, and timeout is less than 4, then set timeout to 4", [HTML timers](https://html.spec.whatwg.org/multipage/timers-and-user-prompts.html#timer-initialisation-steps)). Go sets each timeout from inside the last one's task, so a fine-grained Go timer may be held back that much.
- **metronome's `Clock` is where rAF can plug in, without changing kernel or gfx.** A `Timer` "may fire on time, late, on an outside event, or never" (`plugins/metronome/clock.go`). A browser `Clock` whose `Timer` fires at the first animation frame after its deadline would make the rAF callback only a signal. The callback sends on the timer's channel and returns, and the runtime then runs the track, gfx and the frame's jobs before giving the thread back. This is the opposite of gogpu's callback, which waits for its frame.
- **The open question.** A `Clock` serves one metronome, and metronome makes one `Timer` per track without saying which track it is for. A rAF clock would pace every track by animation frames: the update track's beats would land on frames and stop in a hidden tab. Pacing the render track alone needs a choice:
  - a clock per track;
  - a timer told its track;
  - or keeping updates on Go timers and accepting that drawing follows them.

  This belongs to the spec. Today's seams need no change for a first version on Go timers.

## 4. How a canvas is named in `NativeHandle`

- **A `js.Value` cannot be a `uintptr`.** A `js.Value` is `{ref ref; gcPtr *ref}`. `ref` is a NaN-boxed index into `wasm_exec.js`'s table of values, and `gcPtr` carries the finalizer that frees that slot once Go no longer holds the value ([syscall/js/js.go](https://github.com/golang/go/blob/go1.25.0/src/syscall/js/js.go)). A copy of `ref` in a `uintptr` keeps nothing alive, so its slot can be freed and reused for another object.
- **raw-window-handle's web convention fits.** Its web handle is a number, "An ID value inserted into the data attributes of the canvas element as 'raw-handle'" ([raw-window-handle 0.6.2, WebWindowHandle](https://docs.rs/raw-window-handle/0.6.2/raw_window_handle/struct.WebWindowHandle.html)). The wgpu fork's browser surface already reads it: a window handle of 0 takes the first `<canvas>`, and any other value takes `[data-raw-handle="N"]` ([W:surface_browser.go#L94-L122](https://github.com/dvoyni/wgpu/blob/2538bc3f1982bfd0f2d654dd2e213d1b25bbffe6/surface_browser.go#L94-L122)). gogpu's browser window answers `(0, 0)` ([G:internal/platform/platform_browser.go#L372](https://github.com/dvoyni/gogpu/blob/f0e7121b57170fd319cae508fca0eceabdc09963/internal/platform/platform_browser.go#L372)), so it relies on the first canvas.
- **So, for cog:**
  - The platform's browser plugin gives each canvas it opens a `data-raw-handle` of its own, a non-zero number. It reports `NativeHandle{Display: 0, Window: N}` in `WindowChangeOpened`.
  - gfx's browser backend finds the canvas with `document.querySelector('[data-raw-handle="N"]')` once, in `CreateSurface`, and keeps the `js.Value`.
  - Nothing else is shared between the two plugins, and the page can see which canvas is which.
- **The alternative is a table.** The two plugins could share a table from numbers to `js.Value`s, in a package both import. That skips one `querySelector` per surface, but adds a package only the browser uses, and a lifetime rule for entries. Since it is a lookup once per window, the attribute is the simpler choice.

## Gaps and open questions

- **Text input** beyond single keys needs a focused editable element, and the keyboard source does not learn when a text field is edited. The decision is shared with SDL3's text input on the desktop.
- **Key labels** outside Chromium: a US layout, or labels learnt from key presses.
- **Pacing the render beat by rAF** without pacing every track by it: metronome's `Clock` is per metronome.
- **How errors are reported.** The browser's own validation errors are logged late, either from `uncapturederror` or from a scope around each `Create…`. `Create…` calls no longer answer them.
- **Which canvas a window takes**, and whether a page may hold several windows.
- **Not measured:**
  - the size of a cog game's `.wasm` with naga's parser and validator in it. The Go wiki puts the smallest at "~2MB", with "10MB+ is common" ([go.dev/wiki/WebAssembly](https://go.dev/wiki/WebAssembly));
  - per-call costs in Firefox's and Safari's engines;
  - how many JS calls a frame makes through `syscall/js`. Each call to a JS function measured about 0.1 µs above.
