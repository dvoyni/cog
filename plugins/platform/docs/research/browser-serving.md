# Serving a cog game in a browser

Research for [cog#1421](https://github.com/dvoyni/cog/issues/1421), on the map [cog#1217](https://github.com/dvoyni/cog/issues/1217). Gathered 2026-12-09. It feeds [cog#1422](https://github.com/dvoyni/cog/issues/1422), which decides what cogship builds for the browser.

The question: what does serving a cog game in a browser take, and what does it cost? That covers the `.wasm`'s size with naga, `wasm_exec.js`, the secure context, hosting, and resource files.

## Sources and versions

| Source | Version |
|---|---|
| Go | 1.27.4 (`windows/amd64` host). Source links are to the `go1.27.4` tag. `G:` below means `https://github.com/golang/go/blob/go1.27.4/` |
| cog | `main` at `6986f91c`; naga fork at `v0.19.1-0.20261205070550-20917cdf3acf` |
| Compressors | gzip 1.13, brotli 1.1.0. `wasm-opt` (Binaryen) is not installed on the machine measured |
| Specs | [WebAssembly Web API](https://webassembly.github.io/spec/web-api/), [WebAssembly JS API](https://webassembly.github.io/spec/js-api/), [Secure Contexts](https://www.w3.org/TR/secure-contexts/), [WebGPU](https://www.w3.org/TR/webgpu/), [Keyboard Map](https://wicg.github.io/keyboard-map/), [Pointer Lock](https://w3c.github.io/pointerlock/), [Fullscreen](https://fullscreen.spec.whatwg.org/), [Gamepad](https://w3c.github.io/gamepad/), [Clipboard API](https://w3c.github.io/clipboard-apis/), [Web Audio](https://webaudio.github.io/web-audio-api/), [Permissions Policy feature registry](https://github.com/w3c/webappsec-permissions-policy/blob/main/features.md), all as published on 2026-12-09 |
| Hosts | [itch.io: Uploading HTML5 games](https://itch.io/docs/creators/html5), [GitHub Pages limits](https://docs.github.com/en/pages/getting-started-with-github-pages/github-pages-limits), [Cloudflare Pages headers](https://developers.cloudflare.com/pages/configuration/headers/), [Netlify headers](https://docs.netlify.com/manage/routing/headers/), as published on 2026-12-09 |

**[observed]** marks something seen in live responses on 2026-12-09 that no document states. **[unconfirmed]** marks something no primary source could confirm.

## Answer in short

1. **Size:** a game of kernel, platform, metronome, gfx, render and naga is **11.7 MB raw, 2.8 MB gzipped (-9) and 2.0 MB brotli'd (-11)** after `-s -w`, before any code or assets of the game's own. **Naga adds 2.7 MB raw, 0.62 MB gzipped and 0.43 MB brotli'd.** `-s -w` takes off only 4% (only `-s` does anything on wasm). `wasm-opt` was not measured. Importing `net/http` would add another 7.4 MB raw (1.2 MB brotli'd).
2. **`wasm_exec.js`:** it is copied from `$(go env GOROOT)/lib/wasm/` of the Go that built the `.wasm`. Nothing checks the version: a mismatch fails at link time, or misbehaves silently. The page loads it, makes `new Go()`, calls `WebAssembly.instantiateStreaming(fetch(...), go.importObject)` and then `go.run`. Streaming requires the response to be `Content-Type: application/wasm`.
3. **Secure context:** WebGPU, `getLayoutMap` and the async clipboard need one. Pointer lock and fullscreen do not, but an iframe gates them. `http://localhost`, `127.0.0.1` and `*.localhost` count as secure, so a development server on localhost needs no certificate. A phone or another machine on the LAN needs HTTPS that it trusts.
4. **Hosting:** itch.io takes a ZIP of at most 1,000 files, 500 MB extracted and 200 MB per file. It gzips `.wasm` itself, serves files precompressed as gzip (detected by content) or brotli (by a `.br` name), and lets a game set no headers. Its iframe allows fullscreen and gamepads and has no sandbox, so pointer lock works. It does not grant `keyboard-map`, so `getLayoutMap()` is expected to fail there. GitHub Pages serves `.wasm` correctly, gzipped, with no custom headers. Cloudflare Pages and Netlify allow headers through a `_headers` file.
5. **Resource files:** a path from `plugin.Resource` cannot be opened in a browser; only an `fs.FS` can work. The options:
   - Embedding costs start time and memory byte for byte, and works today.
   - Fetching beside the page costs nothing at start. It needs a manifest, a `fetch` through `syscall/js` rather than `net/http`, and must never block a goroutine called back from JavaScript.
   - A pack sits between the two.

## 1. The `.wasm`'s size

### How it was measured

Throwaway mains, not committed, built from `main` at `6986f91c` with Go 1.27.4 (`GOOS=js GOARCH=wasm GOWORK=off go build`), naga at the pin in `go.mod` (`v0.19.1-0.20261205070550-20917cdf3acf`):

- **hello:** `fmt.Println("hello")`, the floor every Go `.wasm` pays.
- **game:** `kernel.NewSupervisor`, `Spawn` of platform, metronome, gfx and render, and the main-thread loop. On `js`, gfx and render do not import `libs/wgsl/reflection` (only `plugins/wgpunative` and `plugins/gfx/recording` do), so this build has no naga.
- **game + naga:** the same with a call to `reflection.Reflect`, as a browser backend that reflects WGSL the way wgpunative does would make, which links naga's `wgsl`, `valid` and `ir`.

Compressed with gzip 1.13 (`-9`, and the default `-6`) and brotli 1.1.0 (`-q 11`, and `-q 5`, nearer what a server compressing on the fly uses).

| Build | Raw | gzip -6 | gzip -9 | brotli -5 | brotli -11 |
|---|---:|---:|---:|---:|---:|
| hello | 2,503,870 | 735,402 | 722,372 | 635,701 | 550,181 |
| hello, `-s -w` | 2,458,791 | 719,397 | 707,581 | 623,049 | 542,447 |
| game | 9,332,784 | 2,249,714 | 2,214,184 | 1,858,027 | 1,565,567 |
| game, `-s -w` | 8,961,945 | 2,196,648 | 2,162,322 | 1,808,342 | 1,529,840 |
| game + naga | 12,127,595 | 2,888,897 | 2,841,874 | 2,383,237 | 1,998,427 |
| game + naga, `-s -w` | **11,697,584** | 2,825,792 | 2,781,502 | 2,323,861 | **1,961,165** |

So a shipped cog game with gfx, render and naga is about **11.7 MB raw, 2.8 MB gzipped, 2.0 MB brotli'd**, before any game code or assets.

### What naga adds

`game + naga` less `game`, both `-s -w`: **+2.74 MB raw, +0.62 MB gzip -9, +0.43 MB brotli -11**, about a quarter of the build.

`go tool nm` does not read a `.wasm` ("unrecognized object file"), so the code was attributed per package from the `.wasm` itself: the code section's function bodies, named by the `name` section the linker writes when `-s` is not given. Of the 7.47 MB code section of `game + naga`, naga's packages are 1.77 MB, the largest single group, ahead of `runtime` (1.15 MB), `encoding/json` (0.78 MB, imported by kernel and platform), cog's kernel (0.76 MB), gfx (0.38 MB) and render (0.37 MB); `libs/wgsl/reflection` itself is 19 KB. The data section grows by 0.81 MB with naga (3.40 to 4.21 MB: its type data, strings and function tables). `image/png`, `image/jpeg` and `compress/flate` (0.47 MB together) come in through render.

Whether a shipped build keeps naga is #1422's question. WebGPU validates WGSL itself (`createShaderModule`, `getCompilationInfo`) and builds `"auto"` layouts (`getBindGroupLayout`), but it reflects no binding names, entry-point bindings or vertex inputs, which gfx's backends answer from `libs/wgsl/reflection`. Reflecting a game's shaders at build time and shipping the answers would drop the 0.43 MB brotli'd, for shaders known at build time only (an inference, not measured).

### What `-s -w` and `wasm-opt` take off

- **`-s -w`** takes off about **4% raw and under 3% compressed** (430 KB raw, 37 KB brotli'd, on `game + naga`). On `js/wasm`, `-s` drops only the `name` custom section: the linker writes it `if !*ld.FlagS` ([`src/cmd/link/internal/wasm/asm.go`](https://github.com/golang/go/blob/go1.27.4/src/cmd/link/internal/wasm/asm.go), `writeNameSec`). `-w` does nothing there: the linker never writes DWARF for `objabi.Hjs` or `Hwasip1` ([`src/cmd/link/internal/ld/dwarf.go`](https://github.com/golang/go/blob/go1.27.4/src/cmd/link/internal/ld/dwarf.go), `dwarfEnabled`). Without the `name` section a browser's stack traces show function indexes, not names.
- **`wasm-opt`** (Binaryen) is **not installed** on the machine measured, so what it takes off was not measured. It was not guessed.
- **Compression** takes off far more than either: brotli -11 leaves 17% of the raw size, gzip -9 24%.

### What else costs size

- **`net/http`** must not be how a browser game fetches its files. Adding one `http.Get` to `game + naga` (`-s -w`) took it from 11.7 to **19.1 MB raw, 3.2 MB brotli'd** (+7.4 MB raw, +1.2 MB brotli): on `js`, `net/http` still links `crypto` (2.2 MB of code) and `net` (1.2 MB), though its transport is the browser's `fetch` ([`src/net/http/roundtrip_js.go`](https://github.com/golang/go/blob/go1.27.4/src/net/http/roundtrip_js.go)). Calling `fetch` through `syscall/js`, as `writefs_js.go` calls `localStorage`, costs almost nothing.
- **An embedded file** costs its own size, byte for byte: 1 MiB of random bytes in a `//go:embed` added 1,048,802 bytes to `hello`'s `.wasm`.
## 2. `wasm_exec.js`

### Where it comes from

- Go 1.24 moved the support files: "The support files for WebAssembly have been moved to `lib/wasm` from `misc/wasm`" ([Go 1.24 release notes](https://go.dev/doc/go1.24)). Go 1.27.4 has `lib/wasm/wasm_exec.js`, `wasm_exec_node.js`, `go_js_wasm_exec` and `go_wasip1_wasm_exec`. Only `misc/wasm/wasm_exec.html`, an example page, is left in `misc/wasm`.
- The [WebAssembly wiki](https://go.dev/wiki/WebAssembly) says to copy it with `cp "$(go env GOROOT)/lib/wasm/wasm_exec.js" .`.

### How it is tied to the Go that built the `.wasm`

- The wiki says: "The same major Go version of the compiler and `wasm_exec.js` support file must be used together" ([wiki](https://go.dev/wiki/WebAssembly)).
- Nothing checks the version at run time. The two are tied only by the import ABI:
  - `syscall/js` and the runtime import functions such as `//go:wasmimport gojs syscall/js.valueGet` (`G:src/syscall/js/js.go`).
  - `wasm_exec.js` supplies them in `importObject.gojs`. Each reads its arguments at fixed offsets from Go's stack pointer (`this.mem.getInt32(sp + 8, …)`, `G:lib/wasm/wasm_exec.js`).
  - The module was named `go` through Go 1.20 and `gojs` from Go 1.21 (`misc/wasm/wasm_exec.js` at [go1.20](https://go.googlesource.com/go/+/refs/tags/go1.20/misc/wasm/wasm_exec.js) and [go1.21.0](https://go.googlesource.com/go/+/refs/tags/go1.21.0/misc/wasm/wasm_exec.js)).
- A mismatch fails in one of three ways:
  - A missing import module throws a `TypeError` at instantiation ([JS API, "read the imports"](https://webassembly.github.io/spec/js-api/#read-the-imports)).
  - A missing import function throws a `LinkError` (same section).
  - A function whose name is kept but whose stack layout changed links and then misbehaves silently. This last case is an inference from the code; no document states it.
- So cogship copies `wasm_exec.js` from the `GOROOT` of the Go that builds the `.wasm`, in the same build. It never vendors a copy.

### How a page loads it

From the [wiki](https://go.dev/wiki/WebAssembly) and `G:misc/wasm/wasm_exec.html`:

```html
<script src="wasm_exec.js"></script>
<script>
  const go = new Go();
  WebAssembly.instantiateStreaming(fetch("main.wasm"), go.importObject)
    .then((result) => go.run(result.instance));
</script>
```

- **`instantiateStreaming`** compiles while the bytes arrive. It requires the response's MIME type to equal `application/wasm` byte-case-insensitively, with no parameters. The response must also be CORS-same-origin and have an ok status; otherwise the promise rejects with a `TypeError` ([WebAssembly Web API](https://webassembly.github.io/spec/web-api/); [MDN](https://developer.mozilla.org/en-US/docs/WebAssembly/Reference/JavaScript_interface/instantiateStreaming_static)). A server that sends `.wasm` as `application/octet-stream` breaks it.
- **The fallback** is `WebAssembly.instantiate(await (await fetch(url)).arrayBuffer(), go.importObject)`. It accepts any MIME type, but compiles only once the download ends ([MDN](https://developer.mozilla.org/en-US/docs/WebAssembly/Reference/JavaScript_interface/instantiate_static)). Go's `wasm_exec.html` ships it as a polyfill for browsers without `instantiateStreaming`.
- **`go.run`** writes `argv` and the environment into linear memory at offset 4096, and throws if they pass `wasmMinDataAddr`, which is 4096 + 8192 (`G:lib/wasm/wasm_exec.js`). Flags such as the kernel's `--config` must therefore stay small if a page passes them through `go.argv`.
- **What the browser must provide:** `wasm_exec.js` needs `globalThis.crypto`, `performance` and `TextEncoder`, and throws without them. It needs nothing of Node's: when `fs` and `process` are missing it puts in stubs. `fs.writeSync` goes to `console.log`, so stdout and stderr reach the console, and every other `fs` call answers `ENOSYS` (`G:lib/wasm/wasm_exec.js`, lines 8 to 37).
- **Tests run under Node:** `go_js_wasm_exec` runs `node wasm_exec_node.js`, which puts Node's `fs`, `crypto` and the rest on `globalThis` before loading `wasm_exec.js`. The wiki runs tests with `GOOS=js GOARCH=wasm go test -exec="$(go env GOROOT)/lib/wasm/go_js_wasm_exec"`. Under Node there is no WebGPU and no DOM.

### Related facts

- `GOOS=wasip1` (since Go 1.21) targets WASI hosts, not browsers ([Go 1.21 release notes](https://go.dev/doc/go1.21)).
- `//go:wasmexport` (Go 1.24, [release notes](https://go.dev/doc/go1.24), [cmd/compile](https://pkg.go.dev/cmd/compile#hdr-WebAssembly_Directives)) also works on `js/wasm` (`G:src/syscall/js/js_test.go`). It lets JavaScript call Go functions without `js.FuncOf`, with scalar, pointer and string parameters.
- Go's linear memory starts at the data's end plus 1 MB and has no maximum (`G:src/cmd/link/internal/wasm/asm.go`, `writeMemorySec`). The runtime grows it as the heap grows (`G:src/runtime/mem_wasm.go`). Go 1.24 "significantly reduced" the initial size ([release notes](https://go.dev/doc/go1.24)).
- The wiki itself says the smallest `.wasm` is about 2 MB, that "10MB+ is common", and that gzip takes 2 MB to about 500 kB. Part 1 agrees.

## 3. The secure context

### What counts as one

[Secure Contexts](https://www.w3.org/TR/secure-contexts/) §3.1, §3.2 and §7.2 count these origins as potentially trustworthy:

- `https` and `wss`.
- Loopback addresses: `127.0.0.0/8` and `::1`.
- `localhost`, `localhost.` and `*.localhost`, where the browser resolves them to loopback.
- `file:`, which a browser "SHOULD" treat as trustworthy, but need not.
- Origins the user has configured as trustworthy. In Chrome that is `--unsafely-treat-insecure-origin-as-secure="http://host:port"` or `chrome://flags/#unsafely-treat-insecure-origin-as-secure` ([Chromium](https://www.chromium.org/Home/chromium-security/deprecating-powerful-features-on-insecure-origins/)).

### What needs one, and what an iframe must allow

| Feature | Secure context | Permissions Policy, or what gates it in an iframe | Source |
|---|---|---|---|
| WebGPU `navigator.gpu` | **Yes**, `[SecureContext]`, in workers too | None defined; the registry has no `webgpu` | [WebGPU](https://www.w3.org/TR/webgpu/#navigator-gpu) |
| `navigator.keyboard.getLayoutMap()` | **Yes**, `navigator.keyboard` is `[SecureContext]` | `keyboard-map`, default `'self'`; rejects with `SecurityError` | [Keyboard Lock](https://wicg.github.io/keyboard-lock/), [Keyboard Map](https://wicg.github.io/keyboard-map/#permissions-policy) |
| Pointer lock `requestPointerLock()` | No | No policy; a sandboxed iframe needs `allow-pointer-lock` | [Pointer Lock](https://w3c.github.io/pointerlock/) |
| Fullscreen `requestFullscreen()` | No | `fullscreen`, default `'self'` (`allow="fullscreen"` or `allowfullscreen`) | [Fullscreen](https://fullscreen.spec.whatwg.org/#permissions-policy-integration) |
| Gamepad `getGamepads()` | Not in the spec's IDL, but Firefox requires one | `gamepad`, default `*` | [Gamepad](https://w3c.github.io/gamepad/); Firefox: [Mozilla Hacks](https://hacks.mozilla.org/2020/07/securing-gamepad-api/) (a vendor blog) |
| Async clipboard `navigator.clipboard` | **Yes** | Registry lists `clipboard-read` and `clipboard-write` as proposed. Browsers' current enforcement is **[unconfirmed]** | [Clipboard API](https://w3c.github.io/clipboard-apis/) |
| Web Audio | No, except `audioWorklet` and `setSinkId` | `autoplay` governs starting sound | [Web Audio](https://webaudio.github.io/web-audio-api/) |
| `SharedArrayBuffer` (threads) | Yes, and cross-origin isolation: `Cross-Origin-Opener-Policy: same-origin` plus `Cross-Origin-Embedder-Policy: require-corp` or `credentialless` | `cross-origin-isolated` | [MDN](https://developer.mozilla.org/en-US/docs/Web/JavaScript/Reference/Global_Objects/SharedArrayBuffer) |

MDN's [list of features restricted to secure contexts](https://developer.mozilla.org/en-US/docs/Web/Security/Secure_Contexts/features_restricted_to_secure_contexts) agrees. Go's `js/wasm` runs every goroutine on one thread, so a cog game needs no `SharedArrayBuffer` and no isolation headers.

### What a development server must do

- **On the same machine:** serve on `http://localhost:<port>` or `http://127.0.0.1:<port>`. It is a secure context, needs no certificate, and gets WebGPU.
- **For another device** (a phone, or a second machine on the LAN): `http://<lan-ip>` is not secure, so `navigator.gpu` is `undefined`. Such testing needs one of these:
  - HTTPS with a certificate the device trusts.
  - The Chrome flag on that device.
  - A tunnel that the device reaches as `localhost`, such as `adb reverse` for Android.
- **Always:** serve `.wasm` as `application/wasm`. Go's `net/http` `FileServer` gets the type from `mime.TypeByExtension`, which knows `.wasm` (`G:src/mime/type.go`).

## 4. Hosting

### itch.io

From [Uploading HTML5 games](https://itch.io/docs/creators/html5) unless marked.

- **Upload:** a ZIP with `index.html` at its root, or a single self-contained `.html` file.
- **Limits of a ZIP's content:**
  - At most 1,000 files after extraction.
  - At most 500 MB extracted in all.
  - At most 200 MB for any single file.
  - At most 240 characters in a file name including its path.
  - Paths are case-sensitive.
- **Size of the ZIP itself:** that page gives none. The itch app's docs give 2 GB through the web uploader and 30 GB through butler ([quickstart](https://itch.io/docs/itch/integrating/quickstart.html)).
- **Compression:**
  - A file whose content is gzip is served with `content-encoding: gzip`.
  - A file whose name ends in `.br` is served with `content-encoding: br`, since brotli "can not be detected like gzip".
  - The CDN gzips `html, js, css, svg, wasm, wav, glb, pck` itself when they are uploaded uncompressed.
  - The `content-type` comes from the name with `.br` stripped, so an uploaded `main.wasm.br` is served brotli'd as `application/wasm`: 2.0 MB for cog's floor in part 1, against 2.8 MB gzipped. The page referring to it fetches `main.wasm.br`.
  - **[observed]** In a live check, an uncompressed `.wasm` from `html-classic.itch.zone` came back as `Content-Type: application/wasm` with `Content-Encoding: gzip`.
- **Headers:** the page offers no way for a game to set headers.
- **SharedArrayBuffer:** a "SharedArrayBuffer support" checkbox under Embed Options moves the game to `html.itch.zone` with COOP and COEP set, and loses what the old domain kept in `localStorage`. This comes from an itch admin's forum post ([itch.io forum](https://itch.io/t/2025776/sharedarraybuffer-enabled)), not the docs. cog does not need it (part 3).
- **The iframe** **[observed]**, the same across ten games:
  - It is `<iframe src="https://html-classic.itch.zone/html/<id>/index.html" allow="autoplay; fullscreen *; geolocation; microphone; camera; midi; monetization; xr-spatial-tracking; gamepad; gyroscope; accelerometer; xr; cross-origin-isolated; web-share" allowfullscreen>`.
  - It has no `sandbox` attribute.
  - Fullscreen, gamepads and autoplay are therefore allowed, and pointer lock works since nothing sandboxes it.
  - `keyboard-map` is absent, and it defaults to `'self'`. So `getLayoutMap()` is expected to reject with `SecurityError` in itch's cross-origin iframe (an inference from the spec, not tried). A game must cope with no layout map there.
  - The game's origin is `html-classic.itch.zone`, which is `https`, so WebGPU is available.
- **Embed options** on the same page: a set viewport size, click-to-launch in fullscreen, auto-start (which may mute audio until a click), a fullscreen button, scrollbars, and "Mobile friendly".

### GitHub Pages

- **Limits:** a published site is at most 1 GB, and there is a soft bandwidth limit of 100 GB a month ([GitHub Pages limits](https://docs.github.com/en/pages/getting-started-with-github-pages/github-pages-limits)). Git blocks any file over 100 MiB ([large files](https://docs.github.com/en/repositories/working-with-files/managing-large-files/about-large-files-on-github)).
- **MIME types:** they come from `mime-db`, with no custom types ([creating a site](https://docs.github.com/en/pages/getting-started-with-github-pages/creating-a-github-pages-site)). [`mime-db`](https://github.com/jshttp/mime-db) maps `wasm` to `application/wasm`.
- **Compression** **[observed]**: a `.wasm` came back gzipped, but brotli was not offered. The docs say nothing about compression.
- **Headers:** a site can set none, so COOP and COEP are impossible. cog does not need them.

### Newgrounds

- Newgrounds' own help pages refuse automated fetches, so nothing was confirmed from a primary source **[unconfirmed]**. A search snippet of [its help page](https://www.newgrounds.com/wiki/help-information/content-submission/games-and-movies) says an HTML5 game is a ZIP with `index.html` at its root, played in an iframe.
- A community wiki (not official) gives 3,000 MB for an HTML5 ZIP ([newgrounds.wiki.gg](https://newgrounds.wiki.gg/wiki/Submission_to_Newgrounds)).

### Hosts that let a game set headers

- [Cloudflare Pages](https://developers.cloudflare.com/pages/configuration/headers/) reads a `_headers` file in the output folder, with up to 100 rules.
- [Netlify](https://docs.netlify.com/manage/routing/headers/) reads `_headers`, or `[[headers]]` in `netlify.toml`, and ignores a `Content-Encoding` it sets itself.

What every host shown needs from a cog build is the same: `index.html`, `wasm_exec.js`, the `.wasm` and the resource files, with relative URLs so the game works under any path. Precompressing the `.wasm` as `.br` pays off on itch.io; elsewhere the host's own gzip applies.

## 5. A game's resource files

### What there is to serve

- **Plugins' `res` files:** `plugin.Resource` answers an absolute path under a plugin's `redist/<…>/res`, and `plugin.ResourceFS` the merged folder ([`libs/plugin/plugin.go`](../../../../libs/plugin/plugin.go)). Today the only `res` files in the repository are wgpunative's licence text, which a browser build does not carry, and uidemo's pictures; the only caller of `plugin.Resource` is host on Linux, for window icons. A browser has no file paths: `wasm_exec.js` answers every `fs` call with `ENOSYS` unless a `globalThis.fs` is given ([`lib/wasm/wasm_exec.js`](https://github.com/golang/go/blob/go1.27.4/lib/wasm/wasm_exec.js), lines 8 to 37), so in the browser only the `fs.FS` form, `NewResourceFS`, can work; a path from `plugin.Resource` cannot be opened. `libs/plugin/docs/design.md` leaves the browser out of scope until its map is drawn.
- **A game's own assets:** today bound as another read mount, such as an `embed.FS`, as `resourcefs_js.go`'s error says.

### Where they can be

**Fetched beside the page.** cogship lays the merged `res` tree next to `index.html` and the `.wasm`, and a `js` `NewResourceFS` answers an `fs.FS` whose `Open` fetches the file.
- Start: nothing is downloaded before `main`; each file costs one request when first opened, cached by the browser's HTTP cache after that, and requests run in parallel with each other and with the game.
- `fs.FS` is synchronous and `fetch` is not. A goroutine may block on a `fetch`: when no goroutine can run, the scheduler pauses for an async event (`beforeIdle`, [`src/runtime/lock_js.go`](https://github.com/golang/go/blob/go1.27.4/src/runtime/lock_js.go)), but a Go function called back from JavaScript must not: "calling any async JavaScript API, which requires the event loop, like fetch (http.Client), will cause an immediate deadlock" ([`src/syscall/js/func.go`](https://github.com/golang/go/blob/go1.27.4/src/syscall/js/func.go), `FuncOf`). An `Open` reached from a task the browser's frame callback runs directly would deadlock; one on a kernel worker would not. Which goroutine cog's main-thread tasks run on in the browser decides this.
- HTTP lists no folders, so `ReadDir` needs a manifest cogship writes beside the files.
- Fetch through `syscall/js`, not `net/http`, which adds 7.4 MB raw (part 1).
- A host's limit on the number of files counts each one (part 4).

**Embedded in the `.wasm`** with `//go:embed`.
- Start: every byte downloads before `main` runs, since the module is instantiated whole; it adds byte for byte to the `.wasm` (part 1), so PNGs and audio, already compressed, gain nothing from the server's compression.
- Memory: the embedded bytes are data segments, copied into the module's linear memory at instantiation and kept there for the whole run.
- Access is synchronous and needs no server, manifest or deadlock care: a game can do this today.
- Each change to an asset rebuilds and re-downloads the whole `.wasm`.

**Packed** in one archive (a zip, or a pack of cogship's) fetched beside the page.
- Start: one request instead of many, and a smaller count of files for a host's limit; the game waits for the pack, or for the pack holding what it needs first, before opening any file in it.
- Memory: the pack is copied into Go's memory (`js.CopyBytesToGo`) and held while it is read, as an embedded file is, unless read by HTTP range requests, which a host may or may not serve.
- `archive/zip` adds little, since `compress/flate` is already linked through render's `image/png` (part 1); stored, uncompressed entries suit already-compressed assets.

In short: embedding costs start time and memory and nothing else, and works now; fetching beside the page costs nothing at start but needs a manifest, a `syscall/js` fetch and care over which goroutine blocks; a pack sits between, trading request count for start time. A game can mix them: embed what the first frame needs, fetch or pack the rest.
