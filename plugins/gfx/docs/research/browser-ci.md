# Testing in browsers on CI runners, and what a syscall/js call costs

Research for [cog#1423](https://github.com/dvoyni/cog/issues/1423), on the map [cog#1217](https://github.com/dvoyni/cog/issues/1217). Gathered 2026-12-09.

The question: how can the browser plugins be tested, locally and on GitHub's hosted runners, and what does a `syscall/js` call cost in each browser?

This file reports facts and measurements. It does not design the browser plugins or their CI. Each claim is marked as one of three kinds:

- **measured**: run on this Windows machine. Every measured figure names the browser build it came from.
- **source**: read in a primary source, which is linked.
- **inferred**: reasoned from the two, and run nowhere.

## Answer in short

1. **WebGPU on the runners.** No standard runner has a GPU.
   - **Chrome** reaches WebGPU without one only through SwiftShader, and only when `--enable-unsafe-webgpu` is passed (source). On this machine, with the GPU turned off (`--disable-gpu`), headless Chrome 159 had no adapter. With `--enable-unsafe-webgpu --use-webgpu-adapter=swiftshader` it got the SwiftShader fallback adapter (measured).
   - **Headless Firefox** turns WebGPU off by default (source and measured).
   - **Safari** has WebGPU on `macos-latest` (macOS 26, Safari 27.2), with no headless mode (source).
   - Whether any of these gets an adapter on a real runner was not run.
2. **Running Go's tests in a browser.** `wasmbrowsertest` as `go test -exec` ran every js test cog has in headless Chrome, and all passed, at about 1.5 s a package (measured).
   - It cannot pass Chrome flags, so on a runner with no GPU it cannot turn SwiftShader on (source).
   - Its Chrome is driven through CDP. A test can dispatch only untrusted events itself. Trusted input, which user activation needs, has to come from the driver (source).
3. **What Node can run.** Node 24 has no `navigator.gpu`, `document`, `KeyboardEvent`, `AudioContext` or `requestAnimationFrame` (measured).
   - The tests that fake those objects can stay in Node, as gamepad's do. Tests that draw or need real DOM input cannot.
   - CI runs none of cog's js tests today. One of gamepad's fails under Node and passes in Chrome (measured).
4. **What a `syscall/js` call costs.** A method call by name, `Value.Call`, costs 0.29–0.53 µs in every engine measured. Calling a cached function with `Invoke` costs 0.05–0.15 µs (measured).
   - The difference comes from the method's name, which `valueCall` decodes from Go memory and looks up on every call (source).
   - A real WebGPU `draw(3)` from Go costs 0.43 µs through `Call` and 0.17 µs through a cached bound function, against 0.05 µs from JS alone (measured, Chrome 159).
   - A reused staging `Uint8Array` copies 64 B in about 0.1 µs and 64 KiB in about 1.1 µs. A new array per write costs 2.2–2.9 µs (measured).
   - A frame of N draws makes about 3 to 8 JS calls per draw, so 1,000 draws cost about 1–3 ms (inferred from the measurements).
5. **Time and cost of a job.** Standard runners are free for a public repository, and cog is public (source).
   - The images already carry Chrome, Edge and Firefox, and macOS carries Safari (source).
   - A Chrome job needs no browser download (source). Downloading Playwright's Firefox and WebKit took 16 s here (measured).

## 1. Browsers with WebGPU on each runner

### What the runners carry

The current images ([actions/runner-images](https://github.com/actions/runner-images)):

| Label | Image | Browsers | GPU |
|---|---|---|---|
| `ubuntu-latest` | Ubuntu 26.04 ([readme](https://github.com/actions/runner-images/blob/main/images/ubuntu/Ubuntu2604-Readme.md)) | Chrome and ChromeDriver 158, Chromium 158, Edge 158, Firefox 161, geckodriver 0.37.1; Xvfb. Mesa's Vulkan is not listed: cog's CI installs `mesa-vulkan-drivers` for lavapipe | none |
| `windows-latest` | Windows Server 2025 ([readme](https://github.com/actions/runner-images/blob/main/images/windows/Windows2025-Readme.md)) | Chrome 158, Edge 158, Firefox 161, geckodriver 0.37.1; Node 22 | none; WARP, which cog's CI already draws on |
| `macos-latest` = `macos-26` | macOS 26.7.2 arm64 ([readme](https://github.com/actions/runner-images/blob/main/images/macos/macos-26-arm64-Readme.md)) | Safari and SafariDriver 27.2, Chrome 158, Chrome for Testing 158, Edge 158, Firefox 161 | the VM's "Apple Paravirtual device", which wgpunative's Metal tests already run on in cog's CI |
| `macos-15` | macOS 15 arm64 ([readme](https://github.com/actions/runner-images/blob/main/images/macos/macos-15-arm64-Readme.md)) | Safari 27.2 | as above |

Standard runners have no GPU. GPU runners are larger runners, offered on the Team and Enterprise Cloud plans, and are never free ([hosted runners](https://docs.github.com/en/actions/reference/runners/github-hosted-runners), [pricing](https://docs.github.com/en/billing/reference/actions-runner-pricing)).

### Chrome and Edge

- **Default backends.** Chrome's WebGPU picks D3D12 on Windows and Metal on macOS. On Linux it picks Vulkan only when the compositor runs on Vulkan, Vulkan–GL interop is on, or Graphite runs on Dawn over Vulkan. Otherwise the backend is `Null` ([webgpu_decoder_impl.cc](https://chromium.googlesource.com/chromium/src/+/HEAD/gpu/command_buffer/service/webgpu_decoder_impl.cc), `CreatePreferredAdapter`). (source)
- **SwiftShader.** SwiftShader is Dawn's CPU Vulkan adapter, and Chrome allows it only with `--enable-unsafe-webgpu`. (source)
  - With that flag, Chrome tries SwiftShader after finding no usable hardware adapter. `--use-webgpu-adapter=swiftshader` forces it ([service_utils.cc](https://chromium.googlesource.com/chromium/src/+/HEAD/gpu/command_buffer/service/service_utils.cc)).
  - CPU adapters are blocklisted until that flag is passed ([webgpu_blocklist_impl.cc](https://chromium.googlesource.com/chromium/src/+/HEAD/gpu/config/webgpu_blocklist_impl.cc)).
  - Chromium's own SwiftShader web-test configuration passes `--enable-unsafe-webgpu --use-webgpu-adapter=swiftshader` ([FlagSpecificConfig](https://chromium.googlesource.com/chromium/src/+/HEAD/third_party/blink/web_tests/FlagSpecificConfig)).
- **Hardware on Linux.** Chrome's blog recipe for WebGPU in headless Chrome on Linux is `--headless=new --use-angle=vulkan --enable-features=Vulkan --disable-vulkan-surface --enable-unsafe-webgpu` ([Supercharge Web AI testing](https://developer.chrome.com/blog/supercharge-web-ai-testing)). It was written for a machine with an NVIDIA GPU. (source)
- **Headless modes.** Since Chrome 132, `--headless` is the new mode, which shares Chrome's code. The old mode is the separate `chrome-headless-shell` binary ([headless](https://developer.chrome.com/docs/chromium/headless)). (source)

Measured on this machine (Windows 11, AMD Ryzen 9 7950X3D, NVIDIA Ada GPU), by a page that calls `requestAdapter()`:

| Browser and flags | Adapter |
|---|---|
| Chrome 159 `--headless=new` | `nvidia / lovelace`, hardware |
| Edge 158 `--headless=new` | `nvidia / lovelace`, hardware |
| Chrome 159 `--headless=new --disable-gpu` (as on a runner with no GPU) | none |
| Chrome 159 `--headless=new --disable-gpu --enable-unsafe-webgpu --use-webgpu-adapter=swiftshader` | `google / swiftshader`, `isFallbackAdapter` true |
| Chrome 159 `--headless=new --enable-unsafe-webgpu --use-webgpu-adapter=swiftshader` | `google / swiftshader`, fallback |
| Chrome 159 `--headless=new --use-webgpu-adapter=d3d11` | none |
| Playwright's `chrome-headless-shell` 151, with or without `--enable-unsafe-webgpu --use-webgpu-adapter=swiftshader` (and `--use-angle=swiftshader`) | none |

The whole benchmark of part 4 also ran with WebGPU on SwiftShader in headless Chrome 159.

Not verified:

- That `ubuntu-latest`'s Chrome 158 gets SwiftShader with the flags above. The source says it should.
- Whether Windows's WARP passes as a D3D12 adapter with `--enable-unsafe-webgpu`. Dawn lists WARP as a CPU adapter ([BackendD3D.cpp](https://dawn.googlesource.com/dawn/+/refs/heads/main/src/dawn/native/d3d/BackendD3D.cpp)); SwiftShader works either way.
- Whether Chrome gets a Metal adapter on macOS's paravirtual GPU. WebGL2 works there, but a heavy page stalled at start ([runner-images#14840](https://github.com/actions/runner-images/issues/14840)).

### Firefox

- **Where it ships** (source):
  - Windows since Firefox 141 ([notes](https://developer.mozilla.org/en-US/docs/Mozilla/Firefox/Releases/141)).
  - Apple Silicon since 145, on every macOS version since 147 ([notes](https://developer.mozilla.org/en-US/docs/Mozilla/Firefox/Releases/147)).
  - Linux and Intel Macs on Nightly only ([implementation status](https://github.com/gpuweb/gpuweb/wiki/Implementation-Status)).
  - In the source, `dom.webgpu.enabled` defaults to true only on Windows and macOS aarch64 ([StaticPrefList.yaml](https://raw.githubusercontent.com/mozilla-firefox/firefox/main/modules/libpref/init/StaticPrefList.yaml)).
- **Headless.** Headless Firefox runs no GPU process unless `layers.gpu-process.allow-headless` is set. Without a GPU process WebGPU is off, unless `dom.webgpu.allow-in-parent` is set ([gfxPlatform.cpp](https://raw.githubusercontent.com/mozilla-firefox/firefox/main/gfx/thebes/gfxPlatform.cpp)); that pref defaults to false on Windows and macOS. (source)
- **Mesa.** On Linux, Mesa older than 26.0.1 is blocklisted for WebGPU ([GfxInfo.cpp](https://raw.githubusercontent.com/mozilla-firefox/firefox/main/widget/gtk/GfxInfo.cpp)). (source)
- **Measured:** Playwright's Firefox 159, headless on this machine, with its GPU present, got no adapter: "WebGPU is disabled by blocklist". It was the same with `gfx.webgpu.ignore-blocklist`, `layers.gpu-process.allow-headless` and `dom.webgpu.allow-in-parent` set.
  - Playwright's Firefox is a patched build, not the branded Firefox the runners carry.
  - Headed Firefox was not tried. Windows runners have an interactive session in which windows open, as cog's window tests show.

### Safari

- **Version needed.** WebGPU shipped in Safari 26 ([WebKit blog](https://webkit.org/blog/17333/webkit-features-in-safari-26-0/)), and `navigator.gpu` needs macOS 26 or later ([bug 299237](https://bugs.webkit.org/show_bug.cgi?id=299237)). So `macos-latest` (26) has it and `macos-15` does not, although both carry Safari 27.2. (source)
- **Driving it.** Safari is driven by `safaridriver`, enabled once with `safaridriver --enable` ([Testing with WebDriver in Safari](https://developer.apple.com/documentation/webkit/testing-with-webdriver-in-safari)). It allows one session at a time and puts its windows behind a "glass pane". Apple's documentation names no headless mode. (source)
- **Not verified:** whether Safari gets an adapter on the paravirtual GPU. Playwright's WebKit is not Safari ("Playwright doesn't work with the branded version of Safari", [browsers](https://playwright.dev/docs/browsers)). Its Windows build, measured here, has no `navigator.gpu` at all.

## 2. Running Go's tests in a browser

### wasmbrowsertest

[wasmbrowsertest](https://github.com/agnivade/wasmbrowsertest) is a `go test -exec` program, or `go_js_wasm_exec` on `PATH`. It serves the test binary and drives Chrome over CDP through chromedp.

- **Flags (source).** It starts Chrome with chromedp's default options and headless mode. `WASM_HEADLESS=off` shows the window. Only under WSL does it add `DisableGPU` (`main.go` at v0.11.0, lines 84–99). Nothing passes other Chrome flags through, such as `--enable-unsafe-webgpu`.
  - A wrapper named as the Chrome chromedp looks for could add them (inferred).
  - So could a small driver of cog's own, around chromedp or Playwright (inferred).
- **Other features (source).** It supports `-cpuprofile` and coverage through `-test.gocoverdir`. It offers `cleanenv` for an environment too large.
- **Versions.** `@latest` resolves to v0.11.0, tagged 2025-03-23. Master's last commit is 2026-06-09 (measured, `go list -m`).
  - With Chrome 159, v0.11.0 logs `could not unmarshal event: unknown IPAddressSpace value: Loopback` many times. Its 2024 cdproto does not know the newer event, and the tests pass anyway (measured).
- **Measured.** These ran in headless Chrome 159 and all passed, each package in 1.2–1.7 s:
  - `GOOS=js GOARCH=wasm go test -exec=wasmbrowsertest ./plugins/platform/filesystems/ ./plugins/gamepad/...`
  - A throwaway test that requested a WebGPU adapter got the hardware adapter.
- **Environment limit.** Go's `wasm_exec.js` copies the arguments and the whole environment below address 12288 and throws "total length of command line and environment variables exceeds limit" past it (`lib/wasm/wasm_exec.js`, line 545, Go 1.27.4). (source)
  - This machine's environment exceeded it, under Node and under wasmbrowsertest alike. The tests ran only with a trimmed environment (`env -i` keeping `PATH`, `GOCACHE` and the Windows essentials). (measured)
  - A runner's environment is large too, which is why wasmbrowsertest has `cleanenv`.

### Playwright, chromedp and WebDriver

- **Playwright's browsers** are a patched Chromium (with `chromium-headless-shell`), a patched Firefox, and WebKit built from WebKit's main branch. Branded Chrome and Edge are reached through channels ([browsers](https://playwright.dev/docs/browsers)). `npx playwright install --with-deps <browser>` installs them. (source)
  - Its Chromium switches always add `--enable-unsafe-swiftshader` ([chromiumSwitches.ts](https://github.com/microsoft/playwright/blob/main/packages/playwright-core/src/server/chromium/chromiumSwitches.ts)). That flag is for WebGL; WebGPU still needs `--enable-unsafe-webgpu`, passed through `launch({args})`. (source; that `args` passes it is inferred)
- **Input from the driver** (source):
  - Playwright's keyboard and mouse go through CDP `Input.dispatchKeyEvent` and `Input.dispatchMouseEvent` on Chromium, through Juggler on Firefox, and through WebKit's own `Input.dispatchKeyEvent` (`crInput.ts`, `ffInput.ts`, `wkInput.ts` in Playwright).
  - WebDriver BiDi's `input.performActions` works in Chrome 126+, Edge 126+ and Firefox 117+, not in Safari ([web-features](https://web-platform-dx.github.io/web-features-explorer/features/webdriver-bidi)). Safari has classic WebDriver actions.
- **Input from inside the test.** A test can build and dispatch `new KeyboardEvent(...)` itself, through `syscall/js`. Such an event has `isTrusted` false ([MDN](https://developer.mozilla.org/en-US/docs/Web/API/Event/isTrusted)). (source)
  - That is enough to test how DOM events become cog's input.
  - It is not enough for anything gated on user activation. Activation comes only from a trusted `keydown` (other than Escape), `mousedown`, `pointerdown`, `pointerup` or `touchend` ([HTML](https://html.spec.whatwg.org/multipage/interaction.html#activation-triggering-input-event)).
  - Activation gates fullscreen ([spec](https://fullscreen.spec.whatwg.org/)), pointer lock ([spec](https://w3c.github.io/pointerlock/)) and gamepads ([spec](https://w3c.github.io/gamepad/); WebDriver has no gamepad automation).
- **Trusted events from CDP.** That events from CDP's `Input` domain are trusted and grant activation is how Playwright's clicks unlock fullscreen. No primary source states it outright (inferred).
- **Asking the driver for trusted input.** A wasm test that needs trusted input has to ask its driver for it. wasmbrowsertest has no channel for that. A driver of cog's own could add one with CDP's `Runtime.addBinding` or Playwright's `exposeFunction` (inferred).

## 3. What Node can run

- **Go's runner** (source).
  - `go_js_wasm_exec` runs `node --stack-size=8192 wasm_exec_node.js`, from `lib/wasm` since Go 1.24 ([go1.24](https://go.dev/doc/go1.24), [go_js_wasm_exec](https://github.com/golang/go/blob/release-branch.go1.27/lib/wasm/go_js_wasm_exec)).
  - Go documents no minimum Node version.
- **On Windows** (measured). `go_js_wasm_exec` is a shell script that Go cannot run there. What runs is `-exec='node --stack-size=8192 "<GOROOT>/lib/wasm/wasm_exec_node.js"'`, with the environment trimmed as in part 2.
- **cog's js tests today.**
  - `.github/workflows/test.yml` runs no `GOOS=js` job, so CI runs none of them.
  - Platform's README runs the filesystems test under Node with `NODE_OPTIONS=--localstorage-file=...`.
- **Under Node 24.19 here** (measured):
  - `localStorage` stays undefined with `--localstorage-file` alone. With `--experimental-webstorage` added, `plugins/platform/filesystems` passes.
  - In `plugins/gamepad/internal/gamepad`, `TestUpdateFindsGamepadAfterConnectedEvent` panics: `globalThis.dispatchEvent` is undefined, because Node's global is no `EventTarget`. The package passes in Chrome through wasmbrowsertest.
  - The other gamepad packages pass under Node.
- **What Node 24 offers** (measured with `typeof`):
  - It has `EventTarget`, `Event`, `WebSocket`, and `localStorage` with the flags above.
  - It has no `navigator.gpu`, `document`, `KeyboardEvent`, `AudioContext` or `requestAnimationFrame`.

So, of the browser plugins' tests (inferred):

- **Could stay in Node,** with JS fakes installed as gamepad's tests install a fake `navigator`:
  - the gfx backend's bookkeeping against fake GPU objects: submission indexes from `onSubmittedWorkDone`, map status from `mapAsync`, device loss, and descriptor conversion recorded by a fake;
  - the translation of DOM events, given plain objects with `key` and `code`, into cog's input;
  - pacing by `requestAnimationFrame`, against a fake one;
  - localStorage.
- **Need a browser:**
  - anything that draws or reads pixels back through a real adapter;
  - real DOM events, focus, `ResizeObserver` and `devicePixelRatio`;
  - pointer lock and fullscreen, which need trusted input;
  - WebAudio and WebCodecs;
  - anything that dispatches on `window`, as gamepad's failing test does.

## 4. What a syscall/js call costs

### How a call crosses

In Go 1.27.4's `lib/wasm/wasm_exec.js` (source):

- **`Value.Call(name, args...)`** is `syscall/js.valueCall` (line 364). It loads the receiver, decodes the method name from Go memory with `TextDecoder` (`loadString`, line 213), and runs `Reflect.get(v, name)` and then `Reflect.apply(m, v, args)`. It stores the result in the value table.
- **`Value.Invoke(args...)`** is `valueInvoke` (line 382). It runs `Reflect.apply(v, undefined, args)`, with no name.
- **Arguments.** A Go number is passed inline. A `js.Value` is passed by reference. A Go `string` becomes a JS string through `ValueOf`, which is another call (`stringVal`).
- **Copies.** `CopyBytesToJS` is one call that copies a Go slice into an existing `Uint8Array` (line 458).

### The benchmark

A Go program built with `GOOS=js GOARCH=wasm` and Go 1.27.4 runs `testing.Benchmark` over each case twice, and reports through a JS `report` function. The source is under *Reproducing* below. Each case:

- **Call no args**: `bench.Call("noop")`.
- **Invoke no args**: `noop.Invoke()` on the cached function.
- **Call 4 numbers**: `bench.Call("nums", 1, 2, 3, 4)`. **Invoke 4 numbers** is the same through `Invoke`.
- **Call number, object, number**: `bench.Call("mixed", 1, object, 256)`, shaped like `setVertexBuffer(slot, buffer, offset)`.
- **Bound call**: `Function.prototype.call.bind(f).Invoke(this, 1, 2, 3, 4)`. This is how a cached method can be called on a receiver without `Call`'s name.
- **Copy reused**: `js.CopyBytesToJS` into one `Uint8Array` of 64 KiB kept across calls. **Copy 64 B + Call(write)** adds a `Call` with five arguments, shaped like `queue.writeBuffer(buffer, offset, staging, 0, size)`. **New Uint8Array(64) + copy** makes a new array each time.
- **WebGPU draw(3)**: a real `GPURenderPassEncoder.draw(3)`, through `Call` and through a bound `draw` with `Invoke`. The pass is ended and a new one begun every 1,024 draws. The page also times the same loop in JS alone.

Hosts, all on this machine:

- Node 24.19.0.
- Chrome 159 and Edge 158, `--headless=new`, with the hardware adapter.
- Playwright 1.65.2's Firefox 159 and WebKit 27.2, headless. Both are patched builds, not the branded browsers.
- Playwright's WebKit on Windows runs JavaScriptCore with its JIT. It is the nearest this machine has to Safari, and it is not Safari.

### Results, measured

Nanoseconds per operation, the range over two rounds (Node over four, from two runs):

| Case | Node 24.19 | Chrome 159 | Edge 158 | Firefox 159 (Playwright) | WebKit 27.2 (Playwright, Windows) |
|---|---|---|---|---|---|
| Call, no arguments | 381–527 | 334–350 | 326–421 | 388–439 | 294–423 |
| Invoke, no arguments | 67–95 | 62–69 | 80–90 | 135–154 | 47–65 |
| Call, 4 numbers | 558–677 | 399–443 | 519–553 | 497–564 | 387–446 |
| Call, number, object, number | 550–667 | 383–400 | 525–552 | 464–537 | 379–429 |
| Invoke, 4 numbers | 152–160 | 130–141 | 186–207 | 244–259 | 119–136 |
| Bound call Invoke(this, 4 numbers) | 180–186 | 148–157 | 194–224 | 323–359 | 160–173 |
| Call returning a number, read with `Int()` | 452–547 | 326–341 | 412–439 | 406–515 | 365–452 |
| CopyBytesToJS, reused array, 64 B | 96–122 | 88–104 | 109–131 | 139–152 | 106–109 |
| CopyBytesToJS, reused array, 4 KiB | 129–162 | 114–126 | 145–165 | 160–169 | 125–134 |
| CopyBytesToJS, reused array, 64 KiB | 1135–1604 | 1084–1118 | 1189–1233 | 1182–1192 | 1043–1089 |
| Copy 64 B + Call with 5 arguments | 793–963 | 601–603 | 697–813 | 927–1002 | 611–676 |
| New Uint8Array(64) + copy | 2152–2549 | 2164–2183 | 2335–2955 | 2591–2602 | 2210–2572 |
| WebGPU `draw(3)` through Call | — | 432–436 | 502–617 | no adapter | no `navigator.gpu` |
| WebGPU `draw(3)` through a bound Invoke | — | 168–180 | 189–227 | — | — |
| WebGPU `draw(3)` from JS alone | — | 45–65 | 45–63 | — | — |

What the table says:

- **Calls by name.** A call by name costs about the same everywhere: 0.3–0.5 µs with no arguments, about 0.1 µs more with a few. Most of it is the name. `Invoke` on a cached function costs a fifth to a third as much: 0.05–0.15 µs.
- **WebGPU methods.** A WebGPU method needs its receiver as `this`, so `Invoke` alone cannot call it. A bound `Function.prototype.call` brings `draw(3)` from 0.43 µs to 0.17 µs in Chrome.
  - That is still about three times the 0.05 µs JS pays for the same call. That 0.05 µs is the browser's own cost, which no binding avoids.
  - In Firefox the bound call costs more than in the other engines (0.32–0.36 µs), though still less than `Call`.
- **Copies.** A reused staging array copies 64 B in about 0.1 µs and 64 KiB in about 1.1 µs, which is 55–63 GB/s.
  - A new array per write costs 2.2–2.9 µs, 20 times as much.
  - This agrees with the [browser research](https://github.com/dvoyni/cog/issues/1179)'s 2.1 µs for a new array of 64 bytes. Its 0.22 µs for a reused one is twice the 0.10–0.12 µs measured here; it may have timed more than the copy.
- **Safari.** Safari is unmeasured. No primary source measures JavaScriptCore's wasm↔JS calls or `Reflect.apply`.
  - The one cross-browser figure is in [golang/go#32591](https://github.com/golang/go/issues/32591) (2019). There, `getBoundingClientRect().top` through `syscall/js` over 10k elements took 131 ms in Chrome 75, 94 ms in Firefox Nightly 69 and 57 ms in Safari TP, against 11.3, 7.4 and 5.1 ms in plain JS. That is about ten times plain JS in every engine, Safari the fastest.
  - JavaScriptCore on Windows, measured here, matches Chrome within the noise.
- **Noise.** Rounds differ by up to 30 %, as the ranges show. Each figure is from one machine, with the page in the foreground of a headless browser.
- **Timer resolution.** `performance.now()` is coarsened in pages that are not cross-origin isolated. Each benchmark ran for about a second, so that does not matter here.

### The calls a frame makes

The gfx seam is in `plugins/gfx/sockets.go`, with the encoder interfaces in `plugins/gfx/encoders.go`. A backend over `navigator.gpu` that maps each seam call to the WebGPU call of the same name makes these JS calls (inferred):

| Seam call | JS calls | Notes |
|---|---|---|
| `SetPipeline`, `SetVertexBuffer`, `Draw`, `DrawIndexed`, `End` | 1 | numbers and cached `js.Value`s only |
| `SetIndexBuffer` | 1 | 2 if the format is passed as a Go string rather than a cached JS string |
| `SetBindGroup`, no dynamic offsets | 1 | |
| `SetBindGroup`, with dynamic offsets | 2 | the offsets copied into a reused `Uint32Array`'s bytes, then `setBindGroup(i, group, array, 0, n)`; building a JS array of numbers instead costs a call per element |
| `BeginRenderPass` | 1–2 with a JS helper that builds the descriptor from numbers and views; about 15–25 if Go builds it, one call per object, array and property | |
| `WriteBuffer`, `WriteTexture` | 2 | a copy into the staging array, then `writeBuffer` or `writeTexture` |
| `CreateCommandEncoder`, `Finish` | 1 each | |
| `Submit` | 2–3 | the array of command buffers, then `submit`; one more for `onSubmittedWorkDone().then`, which `Poll` reads |
| `AcquireFramebuffer` | 2 | `getCurrentTexture`, `createView` |
| `Present`, `Poll`, `MapStatus` | 0 | they read what callbacks recorded |

Render sets state only when it changes. A draw sets the pipeline only when the material's differs, sets only the bind groups whose binding changed, sets vertex and index buffers only when they differ from those bound, and moves draw uniforms by dynamic offsets into one arena written once per chunk (`plugins/render/pass.go`, `bindgroupset.go`, `commandliststate.go`). So a draw makes (inferred):

- **A, same material and mesh, new draw uniforms:** `SetBindGroup` with offsets and `DrawIndexed`. 3 JS calls.
- **B, new mesh, same material:** A, plus 1–2 `SetVertexBuffer` and `SetIndexBuffer`. 5–6 JS calls.
- **C, new material and mesh:** B, plus `SetPipeline` and the material's `SetBindGroup`. 7–8 JS calls.

A frame adds about 10–15 calls of its own: acquire, encoder, pass begin and end, finish, submit, a few writes. That is about 10 µs, negligible beside the draws.

The cost of N draws at Chrome 159's measured costs (inferred):

- **Through `Call`:** about 0.43 µs a call, 0.6 µs for a copy and a call.
- **Through cached bound functions:** about 0.18 µs a call, 0.1 µs a copy.

| N draws | A, through Call | A, bound | B, through Call | B, bound | C, through Call | C, bound |
|---|---|---|---|---|---|---|
| 100 | 0.1 ms | 0.05 ms | 0.23 ms | 0.1 ms | 0.32 ms | 0.14 ms |
| 1,000 | 1.0 ms | 0.46 ms | 2.3 ms | 1.0 ms | 3.2 ms | 1.4 ms |
| 10,000 | 10 ms | 4.6 ms | 23 ms | 10 ms | 32 ms | 14 ms |

The browser's own floor is about 0.05 µs a call, measured from JS. For C at 10,000 draws that is about 4 ms, whatever the binding. A frame at 60 Hz has 16.7 ms.

So:

- A few hundred draws cost under a millisecond either way.
- At several thousand, how the backend calls matters. Cached bound functions cut the cost of calls by name by half to two thirds. Cached enum strings and a reused staging array avoid extra calls.
- A command stream copied once per pass and replayed by a small JS loop would approach the browser's floor. This is unmeasured.

These figures leave out Go's own recording work in render and gfx.

## 5. Time and cost of a browser job

- **Price** (source):
  - Standard runners are free for public repositories ([billing](https://docs.github.com/en/billing/concepts/product-billing/github-actions)), and `dvoyni/cog` is public.
  - For a private repository, a minute costs $0.006 on Linux, $0.010 on Windows and $0.062 on macOS. Each job is rounded up to whole minutes ([pricing](https://docs.github.com/en/billing/reference/actions-runner-pricing)).
  - Public repositories get 4 vCPU and 16 GB on Linux and Windows, and 3 M1 cores and 7 GB on macOS arm64 ([hosted runners](https://docs.github.com/en/actions/reference/runners/github-hosted-runners)).
- **Downloads.** Chrome, Edge and Firefox are on every image and Safari on macOS, so a job driving them downloads no browser (source).
  - Playwright's own browsers are downloaded each run. Its docs advise against caching them, since restoring takes about as long as downloading ([CI](https://playwright.dev/docs/ci)). (source)
  - Here, Playwright 1.65.2 downloaded Firefox and WebKit in 16 s, 354 MB and 176 MB unpacked (measured).
- **Time per package** (measured, this machine):
  - wasmbrowsertest: 1.2–1.7 s, most of it Chrome starting.
  - Node: 0.1–0.4 s.
- **Time per job** (inferred): a `GOOS=js` job of a dozen browser packages on `ubuntu-latest`, with checkout and setup-go, would take one to three minutes. macOS jobs start slower.

## Not measured or not verified

- **Any run on a GitHub runner.** Which runner's browsers get an adapter is from the sources alone:
  - Chrome with SwiftShader on Linux and Windows, with WARP on Windows, and with Metal on macOS's paravirtual GPU;
  - headed or headless Firefox with the prefs of part 1;
  - Safari on `macos-latest`.

  A `workflow_dispatch` job that opens a page calling `requestAdapter()` in each would settle it.
- **Safari's call costs.** WebKit on Windows stands in for JavaScriptCore and is not Safari.
- **Branded Firefox.** Its call costs and its WebGPU were not measured. Playwright's patched build stands in.
- **A command-stream backend's per-draw cost.**
- **Trusted events.** That CDP's or Juggler's input events are `isTrusted` and grant user activation is stated by no primary source.

## Reproducing

The benchmark, condensed, built with `GOOS=js GOARCH=wasm go build -o bench.wasm`:

```go
//go:build js

package main

import (
	"fmt"
	"runtime"
	"syscall/js"
	"testing"
)

func report(format string, args ...any) {
	js.Global().Call("report", fmt.Sprintf(format, args...))
}

func run(name string, f func(b *testing.B)) {
	r := testing.Benchmark(f)
	report("%-34s %10d ops %9.1f ns/op %6d B/op %4d allocs/op", name, r.N, float64(r.T.Nanoseconds())/float64(r.N), r.AllocedBytesPerOp(), r.AllocsPerOp())
}

func main() {
	g := js.Global()
	host := g.Get("bench") // noop(), nums(a,b,c,d), mixed(a,o,b), num(), write(o,off,arr,start,size), object, pass, resetPass(), done()
	report("go %s %s/%s, host %s", runtime.Version(), runtime.GOOS, runtime.GOARCH, g.Get("hostName").String())
	noop, nums, object := host.Get("noop"), host.Get("nums"), host.Get("object")
	bindCall := func(f js.Value) js.Value { return g.Get("Function").Get("prototype").Get("call").Call("bind", f) }
	data := make([]byte, 65536)
	for range 2 {
		run("Call no args", func(b *testing.B) { for b.Loop() { host.Call("noop") } })
		run("Invoke no args", func(b *testing.B) { for b.Loop() { noop.Invoke() } })
		run("Call 4 numbers", func(b *testing.B) { for b.Loop() { host.Call("nums", 1, 2, 3, 4) } })
		run("Call number,object,number", func(b *testing.B) { for b.Loop() { host.Call("mixed", 1, object, 256) } })
		run("Invoke 4 numbers", func(b *testing.B) { for b.Loop() { nums.Invoke(1, 2, 3, 4) } })
		callNums := bindCall(nums)
		run("bound call Invoke(this, 4 numbers)", func(b *testing.B) { for b.Loop() { callNums.Invoke(host, 1, 2, 3, 4) } })
		run("Call returning a number", func(b *testing.B) { for b.Loop() { _ = host.Call("num").Int() } })
		staging := g.Get("Uint8Array").New(65536)
		for _, size := range []int{64, 4096, 65536} {
			run(fmt.Sprintf("CopyBytesToJS reused %d B", size), func(b *testing.B) {
				for b.Loop() { js.CopyBytesToJS(staging, data[:size]) }
			})
		}
		run("Copy reused 64 B + Call(write)", func(b *testing.B) {
			for b.Loop() { js.CopyBytesToJS(staging, data[:64]); host.Call("write", object, 0, staging, 0, 64) }
		})
		run("New Uint8Array(64) + copy", func(b *testing.B) {
			for b.Loop() { js.CopyBytesToJS(g.Get("Uint8Array").New(64), data[:64]) }
		})
		if pass := host.Get("pass"); pass.Truthy() {
			reset := host.Get("resetPass") // ends the pass and begins a new one with the pipeline set
			draw := bindCall(g.Get("GPURenderPassEncoder").Get("prototype").Get("draw"))
			run("WebGPU pass.draw(3) via Call", func(b *testing.B) {
				for i := 0; b.Loop(); i++ {
					if i%1024 == 1023 { reset.Invoke(); pass = host.Get("pass") }
					pass.Call("draw", 3)
				}
			})
			run("WebGPU draw(3) via bound Invoke", func(b *testing.B) {
				for i := 0; b.Loop(); i++ {
					if i%1024 == 1023 { reset.Invoke(); pass = host.Get("pass") }
					draw.Invoke(pass, 3)
				}
			})
		}
	}
	host.Call("done")
}
```

The page defines `bench` with empty functions:

- It requests an adapter and a device.
- It makes a pipeline drawing into a 4×4 `rgba8unorm` texture, and puts `bench.pass` and `bench.resetPass` on it.
- It times the same `draw(3)` loop in JS with `performance.now()`.
- It posts each `report` line to a local Go server, which prints it.

The browsers were opened on that page:

- Chrome and Edge with `--headless=new` and a fresh `--user-data-dir`.
- Playwright's Firefox and WebKit through `playwright-core`'s `launch({headless: true})`.
- Node with a script that defines `bench` and `report` and loads `wasm_exec.js`.
