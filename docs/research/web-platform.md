# The web build: threads, WASI imports, webgpu.h in cog.js, sound and files

Research for [Web research: the threading notes, a wasm32-wasi module with no WASI imports, and webgpu.h over the browser's WebGPU in cog.js](https://github.com/dvoyni/cog/issues/1428), on the map [cog v0.1.0: the C engine of the design docs, on desktop, mobile and the web](https://github.com/dvoyni/cog/issues/1426). Dated 2026-12-11. It checks [architecture.md](../architecture.md) and [api.md](../api.md) at `03ee7f8b`.

**[observed]** marks what an experiment on this machine showed on 2026-12-11 and no document states. **[inferred]** marks what follows from the cited sources but was not tested. **[unconfirmed]** marks what no primary source settled.

## Summary

**The threading notes** ([Threads on web](../architecture.md#threads-on-web)):

- *DOM input, WebAudio and the canvas's WebGPU context live on the main thread; no `OffscreenCanvas`:* confirmed for input and WebGPU, partly right for WebAudio. DOM nodes and gamepads exist only in `Window`. WebGPU works on the main thread and in workers; a worker can draw to a canvas only through `OffscreenCanvas`, which the single-threaded build does not need. Every Web Audio interface is `Window`-only, so the main thread controls audio. But the browser renders audio on a separate rendering thread, and `AudioWorklet` code runs there.
- *The main thread cannot block:* confirmed. Window agents are created unable to block, and `Atomics.wait` throws on the main thread in Chrome and Firefox [observed].
- *`SharedArrayBuffer` only on cross-origin isolated pages:* partly right. Isolation needs COOP `same-origin` and COEP `require-corp` or `credentialless`; Safari has no `credentialless`. Without isolation the `SharedArrayBuffer` global is removed and shared memory cannot be posted to a worker. Shared memory itself can still be created.
- *Many hosts cannot set the headers:* partly right. GitHub Pages cannot. Netlify and Cloudflare Pages can. itch.io has an opt-in option with caveats. Chrome 137+ adds `Document-Isolation-Policy`, desktop only.
- *A module with shared memory is refused where `SharedArrayBuffer` is unavailable:* wrong. On a page without the headers, Chrome 159 and Firefox 162 compile and instantiate such a module and run atomics on the main thread [observed]. WebKit's source says the same. What fails is posting the memory to a worker (`DataCloneError`). A threaded build fails when it starts workers, not when it loads.
- *`crossOriginIsolated` picks a build:* confirmed. It exists on `Window` and in workers since Chrome 87, Firefox 72 and Safari 15.2.

**No WASI imports** ([Build](../architecture.md#build)):

- Confirmed for release builds with Zig 0.17.1. A reactor using `malloc`/`free`, `memcpy`/`strlen`, `sinf`/`sqrtf` and `vsnprintf` imports nothing. It is 26,860 bytes at `-Os`.
- What adds an import: `time` and `clock_gettime` (`clock_time_get`); `printf`, `fputs(stderr)` and `assert` without `NDEBUG` (`fd_write`, `fd_seek`, `fd_close`); `exit` (`proc_exit`); `getenv`; `fopen` (10 imports); `arc4random` (`random_get`); and the command model's `_start` (`proc_exit`, plus `args_get` for `main(argc, argv)`). `abort` traps and imports nothing.
- Debug builds differ. At `-O0`, Zig's UBSan runtime pulls in 29 WASI imports and the stack protector pulls in `random_get`. `-fsanitize-trap=undefined -fno-stack-protector` removes them all.
- `wasm32-freestanding` with our own libc is not smaller for the same features: 21,359 bytes with `stb_sprintf`, against 19,726 for `wasm32-wasi` with the same printf. The size follows the printf, not WASI. Zig's compiler_rt covers `mem*`, `strlen` and most float math, but not `malloc`, `str*` beyond `strlen`, `qsort`, `strto*`, printf, `powf` or `atan2f`.
- Risk: Zig 0.18 drops wasi-libc (merged on master on 2026-10-04), and Zig's own libc does not cover WASI or stdio yet. The Build section's plan holds only on Zig 0.17.x.

**webgpu.h in cog.js** ([Build](../architecture.md#build), [api.md's gfx](../api.md#gfx)):

- Prior art: Emscripten's `library_webgpu.js` (2020 to 2025) was removed in Emscripten 4.0.18 in favour of Dawn's emdawnwebgpu, which still needs Emscripten. Without Emscripten, Odin's `wgpu.js` implements wgpu-native's webgpu.h in 3,506 lines of JS. Rust's wgpu calls WebGPU through wasm-bindgen, not webgpu.h.
- gfx needs about 81 of upstream webgpu.h's 202 functions: 62 that do work and 19 releases. Measured against prior art, that is about 1,500 to 2,000 lines of JS [inferred].
- Handles cross as integer ids into a JS table. Structs cross as wasm32 C layouts that cog.js reads at offsets generated from the header. Callbacks cross as function-table indices, which needs `--export-table`.
- Async calls: cog.js queues every promise result and delivers it from `wgpuInstanceProcessEvents`, which the frame loop calls. Nothing waits, so no Asyncify. A timed `wgpuInstanceWaitAny` cannot exist without Asyncify or JSPI.
- Differences that touch gfx: upstream webgpu.h has no canvas surface; canvases take no sRGB format; there is no present call; an adapter makes one device only; mapped ranges live outside wasm memory; `copyExternalImageToTexture` is outside webgpu.h. And wgpu-native panics in `GetCompilationInfo`, async pipeline creation, `ReadMappedRange`, `WaitAny` and every `SetLabel`, so gfx must stay in the part both implement.

**Sound and files** ([Audio](../architecture.md#audio), [Files](../architecture.md#files)):

- Streamed sounds have three paths. A media element on a Blob URL through `MediaElementAudioSourceNode`: least code, the browser decodes, timing is loose. An `AudioWorklet` fed with PCM that wasm decodes and posts without shared memory: same decoders as native, but decoding takes main-thread time and stalls cause gaps. WebCodecs `AudioDecoder`: the browser decodes with sample control, but cog needs an Ogg demuxer. Chrome 159 and Firefox 162 report Ogg Vorbis and MP3 as playable by `<audio>`, accept both in `AudioDecoder`, and decoded Vorbis packets through it [observed]. The worklet path depends only on cog's own decoders. Safari 18.4 added Ogg Vorbis, and its `AudioDecoder` source lists `vorbis` and `mp3`; neither was tested.
- `decodeAudioData` decodes a whole file to float32 at the context's rate. A 3-minute stereo track at 48 kHz is about 69 MB, not 35.
- `PannerNode` pans in 3D. Its `inverse` and `exponential` models ignore `maxDistance`, unlike miniaudio's; only `linear` matches. Computing the distance gain in C and using the panner only for direction gives one curve everywhere.
- `fetch` gives the read-only file system asynchronous reads with status codes, streamed bodies and CORS. It cannot list directories, and it cannot read `file://`.
- For the read-write one: `localStorage` is synchronous, strings only, 5 MiB and main-thread only. IndexedDB is asynchronous, stores binary, has a large quota and works everywhere. OPFS is asynchronous on the main thread, replaces a file atomically on close, is synchronous only in workers, and gained `createWritable` in Safari 26. Best-effort data can be evicted; Safari deletes script-written data after 7 days without a user interaction; storage inside a portal's iframe is partitioned.

## Sources and versions

| Source | Version |
|---|---|
| Specs | [WebGPU](https://gpuweb.github.io/gpuweb/) at gpuweb/gpuweb `e868a14`, [HTML](https://html.spec.whatwg.org/) at `a42b611`, [Web Audio](https://webaudio.github.io/web-audio-api/) at `42e974a`, [WebAssembly threads proposal](https://github.com/WebAssembly/threads/blob/cc535ada1aa21cfaa3cabf3ac73b89acef78a0a0/proposals/threads/Overview.md) and its [JS API](https://webassembly.github.io/threads/js-api/) at `cc535ad`, [WebAssembly JS API](https://webassembly.github.io/spec/js-api/) at `c92c47a`, [WebCodecs](https://w3c.github.io/webcodecs/) and its [Vorbis](https://w3c.github.io/webcodecs/vorbis_codec_registration.html) and [MP3](https://w3c.github.io/webcodecs/mp3_codec_registration.html) registrations at `e3e611c`, [File System](https://fs.spec.whatwg.org/) at `d76d345`, [Storage](https://storage.spec.whatwg.org/) at `115691c`, [Indexed DB](https://w3c.github.io/IndexedDB/) at `f9f83f1`, [Fetch](https://fetch.spec.whatwg.org/) at `17f00b7`, [DOM](https://dom.spec.whatwg.org/) at `c970de8`, [Gamepad](https://w3c.github.io/gamepad/) at `ee8c1dd` |
| Browser support data | [MDN browser-compat-data](https://github.com/mdn/browser-compat-data/tree/v8.1.13) 8.1.13 (the package's `data.json`) |
| Browsers run | Headless Chrome 159.0 and Firefox 162.0 with throwaway profiles, on macOS 26.7.3, Apple silicon |
| Toolchain | Zig 0.17.1 (Homebrew), Node 26.15.0, Apple gzip 479 |
| Prior art | Emscripten `d7524bf`, Dawn `38bc46f`, webgpu-headers `a1dc774`, wgpu-native v29.0.1.1, Odin `f1e0e90`, wgpu v31.0.1, miniaudio `877ea4a` (0.11.26), stb `2186693` |
| Browser source | WebKit `29893cf`, Firefox `98c13f2` |

Spec links below point at the living documents; the commits are what was read.

## 1. Threads on web

### 1.1 Each claim

| Claim in [Threads on web](../architecture.md#threads-on-web) | Verdict | Evidence |
|---|---|---|
| DOM input lives on the browser's main thread | Confirmed | `Node` is [`[Exposed=Window]`](https://dom.spec.whatwg.org/#interface-node), so events on elements reach only the main thread. `navigator.getGamepads()` is [`[Exposed=Window]`](https://w3c.github.io/gamepad/#extensions-to-the-navigator-interface) too. |
| The canvas's WebGPU context lives there, and no `OffscreenCanvas` is needed | Confirmed for the single-threaded build | WebGPU interfaces are [`[Exposed=(Window, Worker), SecureContext]`](https://gpuweb.github.io/gpuweb/#navigator-gpu), and `navigator.gpu` is on both `Navigator` and `WorkerNavigator`. A [`GPUCanvasContext`](https://gpuweb.github.io/gpuweb/#canvas-context) comes from an `HTMLCanvasElement` or an `OffscreenCanvas`. A worker can draw to a page's canvas only through an `OffscreenCanvas`, usually one made by `transferControlToOffscreen()`. So the main thread needs no `OffscreenCanvas`; a threaded build that renders in a worker would. `navigator.gpu` is present in a page and in a worker in Chrome 159 and Firefox 162 [observed]. |
| WebAudio lives there | Partly right | Every Web Audio interface, `AudioContext` included, is [`[Exposed=Window]`](https://webaudio.github.io/web-audio-api/#AudioContext), so only the main thread controls the graph. But the spec requires a [control thread and a rendering thread](https://webaudio.github.io/web-audio-api/#control-thread-and-rendering-thread): the audio is computed on the rendering thread, "a real-time, callback-based audio thread". [`AudioWorklet`](https://webaudio.github.io/web-audio-api/#AudioWorklet-concepts) runs "JavaScript or WebAssembly code" on that rendering thread. |
| The browser's main thread cannot block | Confirmed | HTML creates similar-origin window agents with [[CanBlock]] false: "Only shared and dedicated worker agents allow the use of JavaScript `Atomics` APIs to potentially block" ([HTML](https://html.spec.whatwg.org/multipage/webappapis.html#integration-with-the-javascript-agent-formalism)). In wasm, `memory.atomic.wait32` behaves as `Atomics.wait` on the web ([threads Overview](https://github.com/WebAssembly/threads/blob/cc535ada1aa21cfaa3cabf3ac73b89acef78a0a0/proposals/threads/Overview.md#wait)), so it fails there too. `Atomics.wait` throws `TypeError` on the main thread in Chrome 159 and Firefox 162 and returns `"timed-out"` in a worker [observed]. `Atomics.waitAsync` exists: Chrome 90, Firefox 145, Safari 16.4 (BCD). |
| Workers share wasm memory through `SharedArrayBuffer`, which needs cross-origin isolation (COOP and COEP) | Partly right | Sharing does need isolation: serializing a `SharedArrayBuffer` throws `DataCloneError` unless the [cross-origin isolated capability](https://html.spec.whatwg.org/multipage/structured-data.html#structuredserializeinternal) is true. Without isolation, HTML also [deletes the `SharedArrayBuffer` global](https://html.spec.whatwg.org/multipage/webappapis.html#creating-a-new-javascript-realm). But the same passage notes that "Web developers can still get at the constructor through `new WebAssembly.Memory({ shared:true, initial:0, maximum:0 }).buffer.constructor`". COEP is [compatible with isolation](https://html.spec.whatwg.org/multipage/browsers.html#coep) when it is `require-corp` or `credentialless`. `credentialless` is in Chrome 96 and Firefox 119, not in Safari (BCD). |
| Many hosts and portals cannot set the headers | Partly right | GitHub Pages sets no custom headers ([cog's browser-serving research](https://github.com/dvoyni/cog/blob/research/browser-serving/plugins/platform/docs/research/browser-serving.md)); Netlify and Cloudflare Pages take a `_headers` file (same source). itch.io has an opt-in "SharedArrayBuffer support" option ([itch.io admin post, 2022](https://itch.io/t/2025776/sharedarraybuffer-enabled)): the game moves to `html.itch.zone` with COEP `require-corp`, the itch.io game page gets COEP `credentialless`, other iframes on the page stop working, and saves in local storage are lost with the domain change. With no `credentialless` in Safari, that page cannot be isolated there [inferred]. In an iframe, isolation also needs the `cross-origin-isolated` permission, whose [default allowlist is `'self'`](https://html.spec.whatwg.org/multipage/infrastructure.html#policy-controlled-features). Chrome 137 (desktop) and Chrome Android 146 add [`Document-Isolation-Policy`](https://developer.chrome.com/blog/document-isolation-policy), which isolates one document "eliminating the need for embedded iframes to support COEP"; Firefox and Safari lack it (BCD). |
| A threaded module declares shared memory, and the browser refuses to instantiate it without `SharedArrayBuffer` | Wrong | On a page without COOP and COEP, Chrome 159 and Firefox 162 create `new WebAssembly.Memory({shared: true})`, compile and instantiate a module that imports it, and run `i32.atomic.load` on the main thread [observed]. Firefox defines the global only "if shared memory may be used and structured-cloned", and notes that "the SharedArrayBuffer constructor can still be reached through Web Assembly" ([nsGlobalWindowOuter.cpp](https://github.com/mozilla-firefox/firefox/blob/98c13f22ed4f055a0e2ab9b80bc7debc1a2d9d68/dom/base/nsGlobalWindowOuter.cpp#L2077-L2084)); its shared-memory switch is a process-wide pref ([XPCJSContext.cpp](https://github.com/mozilla-firefox/firefox/blob/98c13f22ed4f055a0e2ab9b80bc7debc1a2d9d68/js/xpconnect/src/XPCJSContext.cpp#L1009-L1010)). WebKit: "we can create SharedArrayBuffer through wasm shared memory. But we cannot send SharedArrayBuffer to the other workers, so it is not effective" ([WebAssemblyMemoryConstructor.cpp](https://github.com/WebKit/WebKit/blob/29893cfccee396b00d8892604a4a722227b522f9/Source/JavaScriptCore/wasm/js/WebAssemblyMemoryConstructor.cpp#L131-L146)). What fails is `worker.postMessage(memory)`. |
| `cog.js` picks a build by checking `crossOriginIsolated` | Confirmed | [`crossOriginIsolated`](https://html.spec.whatwg.org/multipage/webappapis.html#dom-crossoriginisolated) is on the `WindowOrWorkerGlobalScope` mixin and returns the cross-origin isolated capability. Chrome 87, Firefox 72, Safari 15.2 (BCD). |

Browser support for WebGPU itself, from BCD: Chrome and Edge 113 on Windows, macOS and ChromeOS, and 144 on Linux with Intel Gen12+ GPUs only; Chrome Android 121; Safari 26 on macOS and iOS; Firefox 141 on Windows, 145 on macOS Tahoe on Apple silicon, 147 on older macOS on Apple silicon, not on Linux, Intel Macs or Android. Worker support matches in each browser. `OffscreenCanvas` came earlier everywhere: Chrome 69, Firefox 105, Safari 16.4.

### 1.2 The browser probe

A Node server on `127.0.0.1` (a secure context) served one test page three ways: with no headers, with COOP `same-origin` and COEP `require-corp`, and with COOP `same-origin` and COEP `credentialless`. Headless Chrome 159 and Firefox 162 loaded it, each with a new throwaway profile. The page posted its findings back to the server. The shared-memory part uses two hand-assembled modules:

```js
// (module (import "env" "memory" (memory 1 1 shared))
//         (func (export "load") (result i32) i32.const 0 i32.atomic.load))
const importShared = new Uint8Array([0, 97, 115, 109, 1, 0, 0, 0,
  1, 5, 1, 0x60, 0, 1, 0x7f,
  2, 16, 1, 3, 101, 110, 118, 6, 109, 101, 109, 111, 114, 121, 2, 3, 1, 1,
  3, 2, 1, 0,
  7, 8, 1, 4, 108, 111, 97, 100, 0, 0,
  10, 10, 1, 8, 0, 0x41, 0, 0xfe, 0x10, 2, 0, 0x0b]);
// (module (memory (export "m") 1 1 shared))
const ownShared = new Uint8Array([0, 97, 115, 109, 1, 0, 0, 0, 5, 4, 1, 3, 1, 1, 7, 5, 1, 1, 109, 2, 0]);
```

Results [observed]. "Isolated" means either COEP value; both gave the same results in both browsers.

| Check | Chrome, no headers | Chrome, isolated | Firefox, no headers | Firefox, isolated |
|---|---|---|---|---|
| `crossOriginIsolated` | false | true | false | true |
| `typeof SharedArrayBuffer` | `undefined` | `function` | `undefined` | `function` |
| `new WebAssembly.Memory({initial: 1, maximum: 1, shared: true})` | `SharedArrayBuffer` | same | `SharedArrayBuffer` | same |
| validate, compile, instantiate `importShared`, call `load()` | ok, 0 | ok, 0 | ok, 0 | ok, 0 |
| instantiate `ownShared` | ok | ok | ok | ok |
| `worker.postMessage({mem})` | `DataCloneError` (1) | ok | `DataCloneError` (2) | ok |
| `Atomics.wait` on the main thread | `TypeError` (3) | same | `TypeError` (4) | same |
| `Atomics.wait` in a worker, on its own shared memory | `"timed-out"` | same | `"timed-out"` | same |
| `navigator.gpu` in the page and in a worker | yes, yes | yes, yes | yes, yes | yes, yes |

1. "Failed to execute 'postMessage' on 'Worker': SharedArrayBuffer transfer requires self.crossOriginIsolated."
2. "The WebAssembly.Memory object cannot be serialized. The Cross-Origin-Opener-Policy and Cross-Origin-Embedder-Policy HTTP headers can be used to enable this."
3. "Atomics.wait cannot be called in this context"
4. "waiting is not allowed on this thread"

Safari was not run: it has no headless mode.

### 1.3 What it means for cog

- The single-threaded build fits the browser as designed. Only the WebAudio sentence needs care: the main thread drives audio, but mixing runs on the browser's audio thread.
- A threaded build must check `crossOriginIsolated` before it starts workers. It will not fail earlier.
- For the later threaded build: one build might serve both kinds of page, starting no workers where `crossOriginIsolated` is false [inferred]. Its single-thread path would have to avoid every wait, since `memory.atomic.wait32` fails on the main thread. Shared memory also needs a declared maximum. Whether a second, single-threaded build is still worth it can wait for that release.

## 2. A wasm32-wasi module with no WASI imports

### 2.1 The module

`base.c` exports five functions over `malloc`/`free`, `memcpy`/`strlen`, `sinf`/`sqrtf` and `vsnprintf`, from the libc that `zig cc` links for `wasm32-wasi`: wasi-libc, with some functions replaced by Zig's own and its compiler_rt. Each `PROBE_*` macro adds one function that calls something that may need WASI.

<details><summary><code>base.c</code></summary>

```c
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(PROBE_TIME) || defined(PROBE_CLOCK)
#include <time.h>
#endif
#ifdef PROBE_ASSERT
#include <assert.h>
#endif

#define EXPORT(name) __attribute__((export_name(name)))

EXPORT("buf_alloc") void *buf_alloc(size_t n) { return malloc(n); }
EXPORT("buf_free") void buf_free(void *p) { free(p); }

EXPORT("copy_str") size_t copy_str(char *dst, const char *src) {
    size_t n = strlen(src);
    memcpy(dst, src, n + 1);
    return n;
}

EXPORT("wave") float wave(float x) { return sinf(x) * sqrtf(x); }

static int format_v(char *dst, size_t cap, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(dst, cap, fmt, ap);
    va_end(ap);
    return n;
}

EXPORT("format") int format(char *dst, size_t cap, int i, double d, const char *s) {
    return format_v(dst, cap, "%d %.3f %s %x %p", i, d, s, (unsigned)i, (void *)dst);
}

#ifdef PROBE_TIME
EXPORT("probe") long long probe(void) { return (long long)time(NULL); }
#endif
#ifdef PROBE_CLOCK
EXPORT("probe") long long probe(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000000000LL + ts.tv_nsec;
}
#endif
#ifdef PROBE_ABORT
EXPORT("probe") void probe(void) { abort(); }
#endif
#ifdef PROBE_PRINTF
EXPORT("probe") void probe(void) { printf("hello %d\n", 42); }
#endif
#ifdef PROBE_FPUTS
EXPORT("probe") void probe(void) { fputs("hello\n", stderr); }
#endif
#ifdef PROBE_EXIT
EXPORT("probe") void probe(void) { exit(1); }
#endif
#ifdef PROBE_ASSERT
EXPORT("probe") void probe(int x) { assert(x != 0); }
#endif
#ifdef PROBE_GETENV
EXPORT("probe") const char *probe(void) { return getenv("HOME"); }
#endif
#ifdef PROBE_FOPEN
EXPORT("probe") void *probe(const char *path) { return fopen(path, "rb"); }
#endif
#ifdef PROBE_RAND
EXPORT("probe") int probe(void) { return rand(); }
#endif
#ifdef PROBE_ARC4
EXPORT("probe") unsigned probe(void) { return arc4random(); }
#endif
#ifdef PROBE_STRERROR
EXPORT("probe") const char *probe(int e) { return strerror(e); }
#endif
#ifdef PROBE_QSORT
static int cmp(const void *a, const void *b) { return *(const int *)a - *(const int *)b; }
EXPORT("probe") void probe(int *v, size_t n) { qsort(v, n, sizeof(int), cmp); }
#endif
#ifdef PROBE_STRTOD
EXPORT("probe") double probe(const char *s) { return strtod(s, NULL); }
#endif
```

</details>

Imports were listed with Node's `WebAssembly.Module.imports`:

```js
// imports.mjs <file.wasm>...
import { readFileSync, statSync } from 'node:fs';
import { basename } from 'node:path';
for (const path of process.argv.slice(2)) {
  const mod = new WebAssembly.Module(readFileSync(path));
  const imports = WebAssembly.Module.imports(mod).map(i => `${i.module}.${i.name} (${i.kind})`);
  const exports = WebAssembly.Module.exports(mod).map(e => `${e.name} (${e.kind})`);
  console.log(`${basename(path)}: ${statSync(path).size} bytes`);
  console.log(`  imports: ${imports.length ? imports.join(', ') : '(none)'}`);
  console.log(`  exports: ${exports.join(', ')}`);
}
```

`run-base.mjs` instantiates a module with an empty import object, calls `_initialize` if present, then every export, and prints the memory size. `funcsizes.mjs` reads the code and `name` sections and prints each function's body size. `features.mjs` prints the `target_features` section.

### 2.2 Commands and output

Lines starting with `##` and `#` are labels added here. In steps 2, 3 and 5, each module's output is joined on one line, shortened to its import names, with `wasi_snapshot_preview1.` dropped. `$STB` is the directory that holds `stb_sprintf.h`.

```
$ zig version
0.17.1
$ node --version
v26.15.0

## 1. reactor, -Os
$ zig cc --target=wasm32-wasi -mexec-model=reactor -Os -o base.wasm base.c
base.wasm: 26860 bytes
  imports: (none)
  exports: memory (memory), _initialize (function), buf_alloc (function), buf_free (function), copy_str (function), wave (function), format (function)
copy_str -> 3 "cog"
wave(2) -> 1.2859406471252441  expected 1.2859407027403122
format -> 25 "42 3.142 cog 2a 0x1020010"
memory pages: 259

## 2. one probe at a time: zig cc --target=wasm32-wasi -mexec-model=reactor -Os -DPROBE_<X> -o probe_<X>.wasm base.c
probe_TIME.wasm: 27054 bytes      imports: clock_time_get
probe_CLOCK.wasm: 27162 bytes     imports: clock_time_get
probe_ABORT.wasm: 26884 bytes     imports: (none)
probe_PRINTF.wasm: 28104 bytes    imports: fd_close, fd_fdstat_get, fd_seek, fd_write
probe_FPUTS.wasm: 28138 bytes     imports: fd_close, fd_seek, fd_write
probe_EXIT.wasm: 27417 bytes      imports: proc_exit
probe_ASSERT.wasm: 26872 bytes    imports: (none)
probe_GETENV.wasm: 27958 bytes    imports: environ_get, environ_sizes_get, proc_exit
probe_FOPEN.wasm: 31698 bytes     imports: fd_close, fd_fdstat_get, fd_fdstat_set_flags, fd_prestat_get, fd_prestat_dir_name, fd_read, fd_seek, fd_write, path_open, proc_exit
probe_RAND.wasm: 27001 bytes      imports: (none)
probe_ARC4.wasm: 28817 bytes      imports: random_get
probe_STRERROR.wasm: 26880 bytes  imports: (none)
probe_QSORT.wasm: 30819 bytes     imports: (none)
probe_STRTOD.wasm: 41099 bytes    imports: (none)
$ zig cc --target=wasm32-wasi -mexec-model=reactor -Os -UNDEBUG -DPROBE_ASSERT -o probe_ASSERT_ndebug_off.wasm base.c
probe_ASSERT_ndebug_off.wasm: 27997 bytes
  imports: fd_close, fd_seek, fd_write

## 3. optimization levels and the debug runtime: zig cc --target=wasm32-wasi -mexec-model=reactor <O> -o base<O>.wasm base.c
base-O0.wasm: 1451236 bytes
  imports: fd_close, clock_res_get, clock_time_get, fd_fdstat_get, fd_filestat_get, fd_filestat_set_size, fd_filestat_set_times, fd_pread, fd_prestat_get, fd_prestat_dir_name, fd_pwrite, fd_read, fd_seek, fd_write, path_create_directory, path_filestat_get, path_filestat_set_times, path_link, path_open, path_readlink, path_remove_directory, path_rename, path_symlink, path_unlink_file, proc_exit, random_get, poll_oneoff, fd_sync, fd_readdir
base-O2.wasm: 935344 bytes
  imports: (none)
base-Os.wasm: 26860 bytes
  imports: (none)
$ zig cc --target=wasm32-wasi -mexec-model=reactor -O0 -fno-sanitize=undefined -o base-O0-nosan.wasm base.c
base-O0-nosan.wasm: 952861 bytes
  imports: random_get
$ zig cc --target=wasm32-wasi -mexec-model=reactor -O0 -fsanitize-trap=undefined -fno-stack-protector -o base-O0-trap-nossp.wasm base.c
base-O0-trap-nossp.wasm: 935397 bytes
  imports: (none)

## 4. command vs reactor for the game's main()
$ zig cc --target=wasm32-wasi -Os -o cmd_void.wasm main_cmd.c
cmd_void.wasm: 263 bytes
  imports: wasi_snapshot_preview1.proc_exit (function)
$ zig cc --target=wasm32-wasi -Os -DWITH_ARGS -o cmd_args.wasm main_cmd.c
cmd_args.wasm: 1343 bytes
  imports: wasi_snapshot_preview1.args_get (function), wasi_snapshot_preview1.args_sizes_get (function), wasi_snapshot_preview1.proc_exit (function)
$ zig cc --target=wasm32-wasi -mexec-model=reactor -Os -Wl,--export=__main_void -o rx_entry.wasm cog_entry.c main_cmd.c
rx_entry.wasm: 174 bytes
  imports: (none)
  exports: memory (memory), _initialize (function), __main_void (function), frame (function)
$ zig cc --target=wasm32-wasi -mexec-model=reactor -Os -DWITH_ARGS -Wl,--export=__main_void -o rx_entry_args.wasm cog_entry.c main_cmd.c
rx_entry_args.wasm: 198 bytes
  imports: (none)
  exports: memory (memory), _initialize (function), __main_void (function), frame (function)

## 5. wasm32-freestanding
$ zig cc --target=wasm32-freestanding -Os -Wl,--no-entry -o free_decl.wasm free_decl.c
undefined symbol: malloc
undefined symbol: free
undefined symbol: vsnprintf
$ zig cc --target=wasm32-freestanding -Os -Wl,--no-entry -lc -o free_lc.wasm free_decl.c
error: unable to provide libc for target "wasm32-freestanding-none"
$ zig cc --target=wasm32-freestanding -Os -Wl,--no-entry -o free_mini.wasm free_decl.c mini_libc.c
free_mini.wasm: 10893 bytes
  imports: (none)
  exports: memory (memory), buf_alloc (function), buf_free (function), copy_str (function), wave (function), format (function)
copy_str -> 3 "cog"
wave(2) -> 1.2859406471252441  expected 1.2859407027403122
format -> 24 "42 3.142 cog 2a 0x100df8"
memory pages: 17
$ zig cc --target=wasm32-freestanding -Os -Wl,--no-entry -I $STB -o free_stbsp.wasm free_decl.c mini_alloc.c stbsp_libc.c
free_stbsp.wasm: 21359 bytes
  imports: (none)
$ zig cc --target=wasm32-wasi -mexec-model=reactor -Os -Dvsnprintf=cog_vsnprintf -I $STB -o wasi_stbsp.wasm base.c stbsp_libc.c
wasi_stbsp.wasm: 19726 bytes
  imports: (none)
freestanding: libc symbols left undefined by compiler_rt:
malloc free calloc realloc strcmp strncmp strchr strrchr strstr strcpy strncpy strnlen qsort bsearch strtod strtof strtol strtoul atoi abs vsnprintf snprintf powf asinf acosf atanf atan2f pow atan2 ldexpf frexpf

## 6. sizes (raw and gzip -9)
base.wasm         26860  13640
wasi_stbsp.wasm   19726  11364
free_stbsp.wasm   21359  11880
free_mini.wasm    10893   6853

## 7. code size by function, -O2 -g0 (names kept)
# zig cc --target=wasm32-wasi -mexec-model=reactor -O2 -g0 -o base-O2-g0.wasm base.c
functions: 45, code bytes: 23735
     9645 printf_core
     4299 compiler_rt.rem_pio2_large.rem_pio2_large
     1415 __multf3
     1242 compiler_rt.addf3.add_f128
     1188 compiler_rt.sin.sin_f32
      668 pop_arg
      401 compiler_rt.rem_pio2f.rem_pio2f
      375 heap.BrkAllocator.alloc
      373 vfprintf
      345 wcrtomb
      336 math.ldexp.ldexp__func_29
      307 c.math.frexpl
      299 __lttf2
      272 __extenddftf2
      249 __fwritex
      192 c.malloc.free
      192 sn_write
      ...
# zig cc --target=wasm32-freestanding -O2 -g0 -Wl,--no-entry -o free_mini-O2-g0.wasm free_decl.c mini_libc.c
functions: 18, code bytes: 15152
     6570 vsnprintf
     4299 compiler_rt.rem_pio2_large.rem_pio2_large
     1188 compiler_rt.sin.sin_f32
     1024 emit
      409 memcpy
      401 compiler_rt.rem_pio2f.rem_pio2f
      342 compiler_rt.sqrt.sqrtf
      ...

## 8. default CPU features, and initial memory in 64 KiB pages
+bulk-memory-opt +call-indirect-overlong +extended-const +multivalue +mutable-globals +nontrapping-fptoint +sign-ext
# base.wasm
memory pages: 259
# zig cc --target=wasm32-wasi -mexec-model=reactor -Os -Wl,-z,stack-size=1048576 -o base-stack1m.wasm base.c
memory pages: 19
```

`main_cmd.c` stands for a game's `main()`:

```c
// The game's main() as cog expects it: set callbacks, call cog_run(), return.
// On web cog_run returns at once. Built as a WASI command (_start) and as a reactor.
#include <stdio.h>

#define EXPORT(name) __attribute__((export_name(name)))

static int frames;
EXPORT("frame") int frame(void) { return ++frames; }   // stands in for the browser-driven frame

static void cog_run(void) {}   // stub: on web it returns at once

#ifdef WITH_ARGS
int main(int argc, char **argv) { (void)argc; (void)argv; cog_run(); return 0; }
#else
int main(void) { cog_run(); return 0; }
#endif
```

`free_decl.c` is `base.c`'s five exports with `malloc`, `free`, `memcpy`, `strlen`, `sinf`, `sqrtf` and `vsnprintf` declared instead of included. The symbol list in step 5 comes from a file that takes the address of 61 common libc functions. `mini_alloc.c` is the allocator half of `mini_libc.c`. `stbsp_libc.c` defines `vsnprintf` with `stbsp_vsnprintf` from `stb_sprintf.h` 1.10, taken from the stb repository's [`deprecated/` folder](https://github.com/nothings/stb/blob/21866938dc8288aec83f31bb02e655a0d3847cd7/deprecated/stb_sprintf.h); newer versions moved to a repository of their own in October 2026.

<details><summary><code>mini_libc.c</code>: our own minimal libc for the test</summary>

```c
// Just enough libc for free_decl.c on wasm32-freestanding: malloc/free and
// vsnprintf. memcpy, strlen, sinf and sqrtf come from Zig's compiler_rt.
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>

// ---- malloc/free: power-of-two size classes, an 8-byte header, bump allocation.
extern unsigned char __heap_base;
static uintptr_t heap_top, heap_end;
static void *free_lists[32];

static void *bump(size_t n) {
    if (!heap_top) {
        heap_top = (uintptr_t)&__heap_base;
        heap_end = __builtin_wasm_memory_size(0) * 65536;
    }
    heap_top = (heap_top + 15) & ~(uintptr_t)15;
    if (heap_top + n > heap_end) {
        size_t pages = (heap_top + n - heap_end + 65535) / 65536;
        if (__builtin_wasm_memory_grow(0, pages) == (size_t)-1) return NULL;
        heap_end += pages * 65536;
    }
    void *p = (void *)heap_top;
    heap_top += n;
    return p;
}

void *malloc(size_t n) {
    unsigned c = 4;
    while (((size_t)1 << c) < n + 8) c++;
    if (c > 31) return NULL;
    uint32_t *h = free_lists[c];
    if (h) free_lists[c] = *(void **)(h + 2);
    else if (!(h = bump((size_t)1 << c))) return NULL;
    h[0] = c;
    return h + 2;
}

void free(void *p) {
    if (!p) return;
    uint32_t *h = (uint32_t *)p - 2;
    *(void **)p = free_lists[h[0]];
    free_lists[h[0]] = h;
}

// ---- vsnprintf: %d %i %u %x %X %o %c %s %p %f %%, flags - 0 + space, width,
// precision, and the h hh l ll z j t length modifiers.
typedef struct { char *dst; size_t cap, len; } out_t;
static void put(out_t *o, char c) { if (o->len + 1 < o->cap) o->dst[o->len] = c; o->len++; }
static void pad(out_t *o, char c, int n) { while (n-- > 0) put(o, c); }

static void emit(out_t *o, const char *s, int n, int width, int left, char padc, char sign) {
    int total = n + (sign != 0);
    if (!left && padc == ' ') pad(o, ' ', width - total);
    if (sign) put(o, sign);
    if (!left && padc == '0') pad(o, '0', width - total);
    for (int i = 0; i < n; i++) put(o, s[i]);
    if (left) pad(o, ' ', width - total);
}

static int utoa(char *end, unsigned long long v, unsigned base, int upper, int prec) {
    const char *digits = upper ? "0123456789ABCDEF" : "0123456789abcdef";
    char *p = end;
    do { *--p = digits[v % base]; v /= base; } while (v);
    while (end - p < prec) *--p = '0';
    return (int)(end - p);
}

int vsnprintf(char *dst, size_t cap, const char *fmt, va_list ap) {
    out_t o = {dst, cap, 0};
    char buf[64];
    for (; *fmt; fmt++) {
        if (*fmt != '%') { put(&o, *fmt); continue; }
        int left = 0, plus = 0, space = 0, width = 0, prec = -1, lng = 0;
        char padc = ' ';
        for (;; fmt++) {
            if (fmt[1] == '-') left = 1;
            else if (fmt[1] == '0') padc = '0';
            else if (fmt[1] == '+') plus = 1;
            else if (fmt[1] == ' ') space = 1;
            else break;
        }
        fmt++;
        if (*fmt == '*') { width = va_arg(ap, int); fmt++; }
        else while (*fmt >= '0' && *fmt <= '9') width = width * 10 + (*fmt++ - '0');
        if (*fmt == '.') {
            fmt++; prec = 0;
            if (*fmt == '*') { prec = va_arg(ap, int); fmt++; }
            else while (*fmt >= '0' && *fmt <= '9') prec = prec * 10 + (*fmt++ - '0');
        }
        while (*fmt == 'h' || *fmt == 'l' || *fmt == 'z' || *fmt == 'j' || *fmt == 't') {
            if (*fmt == 'l' || *fmt == 'j') lng++;
            else if (*fmt == 'z' || *fmt == 't') lng = sizeof(size_t) == 8 ? 2 : 0;
            fmt++;
        }
        char *end = buf + sizeof buf, sign = 0;
        unsigned long long u;
        int n;
        switch (*fmt) {
        case 'd': case 'i': {
            long long v = lng >= 2 ? va_arg(ap, long long) : lng ? va_arg(ap, long) : va_arg(ap, int);
            sign = v < 0 ? '-' : plus ? '+' : space ? ' ' : 0;
            u = v < 0 ? 0ULL - (unsigned long long)v : (unsigned long long)v;
            n = utoa(end, u, 10, 0, prec);
            emit(&o, end - n, n, width, left, prec >= 0 ? ' ' : padc, sign);
            break;
        }
        case 'u': case 'x': case 'X': case 'o':
            u = lng >= 2 ? va_arg(ap, unsigned long long) : lng ? va_arg(ap, unsigned long) : va_arg(ap, unsigned);
            n = utoa(end, u, *fmt == 'u' ? 10 : *fmt == 'o' ? 8 : 16, *fmt == 'X', prec);
            emit(&o, end - n, n, width, left, prec >= 0 ? ' ' : padc, 0);
            break;
        case 'p':
            n = utoa(end, (uintptr_t)va_arg(ap, void *), 16, 0, 0);
            *(end - n - 1) = 'x'; *(end - n - 2) = '0';
            emit(&o, end - n - 2, n + 2, width, left, ' ', 0);
            break;
        case 'c': buf[0] = (char)va_arg(ap, int); emit(&o, buf, 1, width, left, ' ', 0); break;
        case 's': {
            const char *s = va_arg(ap, const char *);
            if (!s) s = "(null)";
            for (n = 0; s[n] && (prec < 0 || n < prec); n++) {}
            emit(&o, s, n, width, left, ' ', 0);
            break;
        }
        case 'f': case 'F': case 'e': case 'g': {
            double v = va_arg(ap, double);
            if (prec < 0) prec = 6;
            if (prec > 17) prec = 17;
            sign = v < 0 ? '-' : plus ? '+' : space ? ' ' : 0;
            if (v < 0) v = -v;
            if (v != v) { emit(&o, "nan", 3, width, left, ' ', sign); break; }
            if (v > 1.8e19) { emit(&o, "inf", 3, width, left, ' ', sign); break; }
            double scale = 1;
            for (int i = 0; i < prec; i++) scale *= 10;
            v = v * scale + 0.5;
            unsigned long long whole = (unsigned long long)(v / scale);
            unsigned long long frac = (unsigned long long)(v - (double)whole * scale);
            char *p = end;
            if (prec) { p -= utoa(p, frac, 10, 0, prec); *--p = '.'; }
            p -= utoa(p, whole, 10, 0, 0);
            emit(&o, p, (int)(end - p), width, left, padc, sign);
            break;
        }
        case '%': put(&o, '%'); break;
        default: put(&o, '%'); if (*fmt) put(&o, *fmt); else fmt--; break;
        }
    }
    if (cap) dst[o.len < cap ? o.len : cap - 1] = 0;
    return (int)o.len;
}
```

</details>

### 2.3 What pulls an import in

| Call | Imports from `wasi_snapshot_preview1` | Why |
|---|---|---|
| `malloc`, `free`, `memcpy`, `strlen`, `sinf`, `sqrtf`, `vsnprintf` | none | In Zig 0.17.1, `malloc` is Zig's own, built on `std.heap.WasmAllocator` with `memory.grow` ([lib/c/malloc.zig](https://codeberg.org/ziglang/zig/src/tag/0.17.1/lib/c/malloc.zig)). `vsnprintf` writes to a string, never to a file. |
| `rand`, `qsort`, `strtod`, `strerror` | none | Pure computation. |
| `abort` | none | wasi-libc traps: "wasm doesn't support signals, so just trap" ([abort.c](https://codeberg.org/ziglang/zig/src/tag/0.17.1/lib/libc/wasi/libc-bottom-half/sources/abort.c)). |
| `assert` | none at `-Os`; `fd_write`, `fd_seek`, `fd_close` without `NDEBUG` | `zig cc` defines `NDEBUG` when optimizing [observed with `-E -dM`]. Otherwise `__assert_fail` calls `fprintf(stderr, ...)` then `abort()` ([assert.c](https://codeberg.org/ziglang/zig/src/tag/0.17.1/lib/libc/musl/src/exit/assert.c)). |
| `time`, `clock_gettime` | `clock_time_get` | |
| `printf` | `fd_write`, `fd_seek`, `fd_close`, `fd_fdstat_get` | stdout. |
| `fputs(..., stderr)` | `fd_write`, `fd_seek`, `fd_close` | |
| `exit` | `proc_exit` | |
| `getenv` | `environ_get`, `environ_sizes_get`, `proc_exit` | |
| `fopen` | 10, among them `path_open` and the preopen calls `fd_prestat_get` and `fd_prestat_dir_name` | |
| `arc4random` | `random_get` | |
| The command model's `_start` | `proc_exit`; also `args_get` and `args_sizes_get` when `main` takes `argc, argv` | `_start` runs constructors, `main`, then destructors, and calls `__wasi_proc_exit(r)` when `main` returns non-zero ([crt1-command.c](https://codeberg.org/ziglang/zig/src/tag/0.17.1/lib/libc/wasi/libc-bottom-half/crt/crt1-command.c)). |
| Debug `-O0`, default flags | 29 | Zig's UBSan runtime, "enabled by default when compiling in Debug mode" ([Zig 0.14.0 notes](https://ziglang.org/download/0.14.0/release-notes.html#UBSan-Runtime)), prints through Zig's standard library, which links file and clock calls. |
| `-fstack-protector`, on at `-O0` | `random_get` | A constructor seeds the canary with `__wasi_random_get` ([__stack_chk_fail.c](https://codeberg.org/ziglang/zig/src/tag/0.17.1/lib/libc/musl/src/env/__stack_chk_fail.c)). |

So the Build section's expectation holds for release builds: the linker drops what is not called. cog must still avoid `time`, `clock_gettime`, stdio, `exit`, `getenv` and `arc4random` on the web, and take time, randomness and logging from `cog.js` imports instead: `performance.now()`, `crypto.getRandomValues()` and `console.log`.

### 2.4 Debug builds

A debug web build either passes `-fsanitize-trap=undefined -fno-stack-protector`, or `cog.js` stubs the WASI calls. In `build.zig` the flags are the module options `sanitize_c = .trap` and `stack_protector = false` ([Module.zig](https://codeberg.org/ziglang/zig/src/tag/0.17.1/lib/std/Build/Module.zig)). With `.trap`, undefined behaviour still stops the program, as a wasm trap with no message ([Zig 0.15.1 notes](https://ziglang.org/download/0.15.1/release-notes.html)). `-O2` keeps DWARF, so its 935 KB is mostly debug sections; the code section is 23.8 KB.

Two smaller findings:

- `zig cc` reserves a 16 MiB stack on `wasm32-wasi`, so the module starts with 259 pages (16.2 MiB). `-Wl,-z,stack-size=1048576` brings it to 19 pages. On `wasm32-freestanding` the default is 1 MiB [observed].
- Zig 0.17.1's default CPU for wasm32 is `lime1`: bulk-memory-opt, call-indirect-overlong, extended-const, multivalue, mutable-globals, nontrapping-fptoint and sign-ext. The newest of these, extended-const, needs Safari 17.4 (BCD), older than any WebGPU browser.

### 2.5 The game's `main()` on the web

architecture.md has the game write a normal `main()` that calls `cog_run()`, which returns at once on the web ([Main loop](../architecture.md#main-loop)). The reactor model fits this:

- A command's `_start` imports `proc_exit` and runs destructors when `main` returns, while the game is still meant to run ([crt1-command.c](https://codeberg.org/ziglang/zig/src/tag/0.17.1/lib/libc/wasi/libc-bottom-half/crt/crt1-command.c)).
- A reactor exports `_initialize`, which only runs constructors ([crt1-reactor.c](https://codeberg.org/ziglang/zig/src/tag/0.17.1/lib/libc/wasi/libc-bottom-half/crt/crt1-reactor.c)). `cog.js` calls `_initialize()`, then `main`.
- Clang renames `main` on wasm by its signature: `__main_void` or `__main_argc_argv`. wasi-libc's own weak `__main_void` fetches the arguments through `args_get`. `zig cc` rejects `--export-if-defined`, so a small weak shim in cog makes `__main_void` exist for either signature and pass no arguments:

```c
// cog_entry.c: the game's strong main() wins over these weak definitions,
// and these win over wasi-libc's, so no args_get import appears.
int __main_void(void);
int __main_argc_argv(int argc, char **argv);
__attribute__((weak)) int __main_argc_argv(int argc, char **argv) { (void)argc; (void)argv; return __main_void(); }
__attribute__((weak)) int __main_void(void) { static char *argv[] = {0}; return __main_argc_argv(0, argv); }
```

Linked with `-Wl,--export=__main_void`, both kinds of `main` give a module with no imports (step 4 above).

### 2.6 wasm32-freestanding with our own libc

- `zig cc` gives no libc there: `-lc` fails with `unable to provide libc for target "wasm32-freestanding-none"`.
- compiler_rt resolves `memcpy`, `memset`, `memmove`, `memcmp`, `strlen`, `sinf`, `cosf`, `tanf`, `sqrtf`, `expf`, `exp2f`, `logf`, `log2f`, `log10f`, `fmodf`, `floorf`, `ceilf`, `truncf`, `roundf`, `fabsf`, `fminf`, `fmaxf` and their double versions. Our libc would add the allocator, `strcmp` and the other `str*` functions, `qsort`, `bsearch`, `strto*`, `atoi`, `abs`, the printf family, `powf`, `asinf`, `acosf`, `atanf`, `atan2f`, `ldexpf` and `frexpf` (step 5). `stb_vorbis`, for one, calls `qsort`, `pow` and `ldexp` ([stb_vorbis.c](https://github.com/nothings/stb/blob/21866938dc8288aec83f31bb02e655a0d3847cd7/stb_vorbis.c)).
- Size depends on the printf, not on WASI. musl's printf costs about 16 KB of the wasi module's 23.7 KB of code at `-O2`: `printf_core`, `pop_arg` and the stdio plumbing, plus 128-bit `long double` software floats (`__multf3`, `add_f128`, ...), since musl formats every float as `long double` and wasm32's `long double` is 128 bits. With `stb_sprintf` on both, wasi is even smaller (19,726 against 21,359 bytes). One reason: freestanding C does not treat `sqrtf` and `memcpy` as builtins, so they become calls into compiler_rt (342 and 409 bytes at `-O2`) instead of inline `f32.sqrt` and `memory.copy`.
- A deliberately small printf gets the module to 10,893 bytes, at the cost of correct float formatting and maintenance.

### 2.7 Zig 0.18 drops wasi-libc

- The Zig 0.17.0 notes: "starting with Zig 0.18.0, instead of distributing third party WASI libc code, Zig will provide libc for WASI targets via zig libc" ([notes](https://ziglang.org/download/0.17.0/release-notes.html#WASI-libc)).
- [PR #36633](https://codeberg.org/ziglang/zig/pulls/36633), "remove support for wasi-libc", was merged on master on 2026-10-04. Its plan for libc on WASI is [issue #35379](https://codeberg.org/ziglang/zig/issues/35379), "Define a distinct Zig libc ABI", still open.
- On master at `483e4e36` (2026-12-11), `lib/libc` has no `wasi` directory and `lib/libc/include` has no wasm headers, while 0.17.1 ships `wasm-wasi-musl`. Zig's own libc in `lib/c` has string, stdlib, math and malloc files but no stdio, so no `vsnprintf` [observed through the Codeberg API].
- What Zig 0.18 will do for `wasm32-wasi -lc` was not tested [unconfirmed].

## 3. webgpu.h over the browser's WebGPU in cog.js

### 3.1 Prior art

| Project | What it is | State |
|---|---|---|
| Emscripten `library_webgpu.js` | webgpu.h on browser WebGPU, for Emscripten builds. Added on 2020-01-24 ("Add support for webgpu.h-on-WebGPU", [028f737](https://github.com/emscripten-core/emscripten/commit/028f737232)). Renamed `src/lib/libwebgpu.js` in January 2025. Its last version is 2,909 lines with about 145 functions, plus a 536-line struct-offset table. | `-sUSE_WEBGPU` was deprecated in 4.0.10 (2025-06-07) "in favor of the external port Emdawnwebgpu, a fork of Emscripten's original bindings", and removed in 4.0.18 (2025-10-24) ([ChangeLog](https://github.com/emscripten-core/emscripten/blob/d7524bf62e09ac8f53f2bb2f1cf0936823323edd/ChangeLog.md#L820-L826), [removal](https://github.com/emscripten-core/emscripten/commit/29bf9361bf)). |
| Dawn's emdawnwebgpu | "Dawn's implementation of webgpu.h for Emscripten (on top of the WebGPU JS API)" ([README](https://github.com/google/dawn/blob/38bc46f4838df646a8c419d9f0dba93f7eeb4cd0/src/emdawnwebgpu/README.md)). Used with `--use-port=emdawnwebgpu`. `library_webgpu.js` is 2,813 lines of JS; `webgpu.cpp` is 2,218 lines of C++ for reference counts, futures and events. | Maintained. It relies on Emscripten's JS library system, its heap views and `malloc`. "Core parts of webgpu.h ... are considered stable APIs"; Dawn- and Emscripten-specific parts are not. |
| Odin `vendor:wgpu` | [`wgpu.js`](https://github.com/odin-lang/Odin/blob/f1e0e90c96f83e53b2262117dcf765bb65974f51/vendor/wgpu/wgpu.js): wgpu-native's webgpu.h (v29.0.1.1) on browser WebGPU for Odin's own `js_wasm32` target, no Emscripten. 3,506 lines, 136 functions, 17 KB gzipped. | Maintained. Needs `--export-table` for callbacks and exported `wgpu_alloc`/`wgpu_free` for mapping and strings ([doc.odin](https://github.com/odin-lang/Odin/blob/f1e0e90c96f83e53b2262117dcf765bb65974f51/vendor/wgpu/doc.odin)). It ignores callback modes (`// TODO: callback mode?`) and calls every callback as soon as the promise settles; `wgpuInstanceProcessEvents` and `wgpuInstanceWaitAny` only warn. |
| wgpu (Rust) | Its [WebGPU backend](https://github.com/gfx-rs/wgpu/blob/v31.0.1/wgpu/src/backend/webgpu.rs) calls the browser through wasm-bindgen and web-sys; 4,844 lines. Not webgpu.h. | Maintained. Mapped ranges are copied into the wasm heap (`temporary_mapping`); promises become Rust futures. |
| Mach (Zig) | Its platform page lists the browser as "WebGPU not working" ([Mach](https://machengine.org/about/platforms/)). | No working prior art. |

### 3.2 The part of webgpu.h gfx needs

Upstream `webgpu.h` has 202 functions: 23 `AddRef`, 23 `Release`, 21 `SetLabel`, 5 `FreeMembers` and about 130 others. Reading [api.md's gfx](../api.md#gfx) and [Graphics (gfx)](../architecture.md#graphics-gfx), gfx needs about 81:

- **Start and device:** `wgpuCreateInstance`, `wgpuInstanceRequestAdapter`, `wgpuInstanceProcessEvents`, `wgpuAdapterGetLimits`, `wgpuAdapterHasFeature`, `wgpuAdapterGetInfo` (platform info's GPU fields), `wgpuAdapterInfoFreeMembers`, `wgpuAdapterRequestDevice` with its device-lost and uncaptured-error callbacks, `wgpuDeviceGetQueue`, `wgpuDeviceGetLimits`, `wgpuDeviceHasFeature` (`cog_gfx_is_format_supported`), `wgpuDeviceDestroy`, `wgpuDevicePushErrorScope`, `wgpuDevicePopErrorScope`.
- **Surface:** `wgpuSurfaceGetCapabilities`, `wgpuSurfaceCapabilitiesFreeMembers`, `wgpuSurfaceConfigure`, `wgpuSurfaceUnconfigure`, `wgpuSurfaceGetCurrentTexture`, `wgpuSurfacePresent`.
- **Buffers and readback:** `wgpuDeviceCreateBuffer`, `wgpuBufferDestroy`, `wgpuQueueWriteBuffer`, `wgpuBufferMapAsync`, `wgpuBufferGetConstMappedRange`, `wgpuBufferUnmap`.
- **Textures and samplers:** `wgpuDeviceCreateTexture`, `wgpuTextureCreateView`, `wgpuTextureDestroy`, `wgpuQueueWriteTexture`, `wgpuDeviceCreateSampler`.
- **Shaders and pipelines:** `wgpuDeviceCreateShaderModule`, `wgpuShaderModuleGetCompilationInfo` (web only, see 3.5), `wgpuDeviceCreateBindGroupLayout`, `wgpuDeviceCreatePipelineLayout`, `wgpuDeviceCreateRenderPipeline`, `wgpuDeviceCreateComputePipeline`, `wgpuDeviceCreateBindGroup`.
- **Commands:** `wgpuDeviceCreateCommandEncoder`, `wgpuCommandEncoderBeginRenderPass`, `wgpuCommandEncoderBeginComputePass`, `wgpuCommandEncoderCopyBufferToBuffer`, `wgpuCommandEncoderCopyTextureToBuffer` (readback), `wgpuCommandEncoderCopyTextureToTexture` (atlas pages), `wgpuCommandEncoderFinish`, `wgpuQueueSubmit`.
- **Render pass:** `SetPipeline`, `SetBindGroup`, `SetVertexBuffer`, `SetIndexBuffer`, `SetViewport`, `SetScissorRect`, `Draw`, `DrawIndexed`, `DrawIndirect`, `DrawIndexedIndirect`, `End`.
- **Compute pass:** `SetPipeline`, `SetBindGroup`, `DispatchWorkgroups`, `DispatchWorkgroupsIndirect`, `End`.
- **Release** for the 19 object types gfx creates. No `AddRef`, no `SetLabel`.

That is 62 working functions, about half of webgpu.h's, plus 19 releases. Mip generation and atlas borders reuse passes and copies.

Size, measured on the prior art by summing each library's entries for these functions [inferred]:

- Emscripten's last `libwebgpu.js`: 58 of the 81 have entries there, 1,145 lines; its shared helpers and enum tables are 794 more lines. Its releases were generated.
- emdawnwebgpu: 45 have JS entries, 779 lines, over 1,342 lines of JS helpers; the async functions and releases live in its C++.
- Odin: about 26 lines per function, helpers included.

So cog.js's WebGPU part is about 1,500 to 2,000 lines of JS, and 10 to 15 KB gzipped before minification [inferred]. Struct offsets and enum tables are best generated, not typed (3.3).

### 3.3 How handles, structs, strings and callbacks cross

- **Handles.** `WGPUBuffer` and the rest are opaque pointers to C. `cog.js` returns a small non-zero integer that indexes a JS table of objects; `Release` deletes the entry. C never dereferences it. emdawnwebgpu does the same, keyed by a pointer to its C++ object (`WebGPU.Internals.jsObjects[ptr]`, [library_webgpu.js](https://github.com/google/dawn/blob/38bc46f4838df646a8c419d9f0dba93f7eeb4cd0/third_party/emdawnwebgpu/pkg/webgpu/src/library_webgpu.js#L119-L162)). Without `AddRef`, no reference count is needed.
- **Structs.** Descriptors stay in wasm memory. `cog.js` reads their fields with a `DataView` at wasm32 C offsets: 4-byte pointers and `size_t`, 8-aligned `uint64_t`, `nextInChain` chains, `WGPUStringView` as pointer and length. The offsets must match the header exactly. Emscripten generated a JSON table for this, and Odin keeps a hand-written `sizes` table. For cog, a build step can compile a C file of `offsetof` values, or read the machine-readable `webgpu.yml` that upstream publishes for "bindings into other languages" ([README](https://github.com/webgpu-native/webgpu-headers/blob/a1dc77409bb2b8bd80540cbf4b8db219e123e909/README.md)). The same file gives the enum values that map to WebGPU's strings, such as `bgra8unorm`.
- **Bulk data.** `writeBuffer` and `writeTexture` take an [`AllowSharedBufferSource`](https://gpuweb.github.io/gpuweb/#gpuqueue), so `cog.js` passes a view of wasm memory and the browser copies once. `getMappedRange()` returns a JS `ArrayBuffer` outside wasm memory ([spec](https://gpuweb.github.io/gpuweb/#dom-gpubuffer-getmappedrange)), so reading back costs a copy into wasm memory. emdawnwebgpu's `GetConstMappedRange` allocates with `_memalign`, copies, and frees on unmap ([library_webgpu.js](https://github.com/google/dawn/blob/38bc46f4838df646a8c419d9f0dba93f7eeb4cd0/third_party/emdawnwebgpu/pkg/webgpu/src/library_webgpu.js#L1017-L1038)). `cog.js` needs an exported allocator for that, as Odin's does.
- **Strings.** `WGPUStringView` is decoded with `TextDecoder` from wasm memory; WGSL sources and labels cross this way.
- **Calls into JS and callbacks.** With `zig cc`, `-Wl,--import-symbols` turns gfx's undefined `wgpu*` functions into `env` imports, and `import_module`/`import_name` attributes name other imports explicitly. `-Wl,--export-table` exports `__indirect_function_table`, through which `cog.js` calls a C callback pointer with its two userdata values. In `build.zig` these are `import_symbols` and `export_table` on the compile step. Checked [observed]:

```
$ zig cc --target=wasm32-wasi -mexec-model=reactor -Os -Wl,--import-symbols -Wl,--export-table -o imports_demo.wasm imports_demo.c
imports: env.wgpuQueueSubmit, cog.now_ms, cog.request_adapter
exports: memory:memory, _initialize:function, __indirect_function_table:table, frame:function, start:function, status:function
wgpuQueueSubmit(queue=7, count=1, commands@16777212)
frame -> number
status right after start: -1
status after the event loop turned: 1
```

<details><summary><code>imports_demo.c</code></summary>

```c
// How gfx's webgpu.h calls become imports that cog.js provides, and how a
// callback pointer reaches JS as a table index.
#include <stddef.h>
#include <stdint.h>

typedef struct WGPUQueueImpl *WGPUQueue;
typedef struct WGPUCommandBufferImpl *WGPUCommandBuffer;

// Plain declaration: with -Wl,--allow-undefined it becomes an "env" import.
void wgpuQueueSubmit(WGPUQueue queue, size_t commandCount, WGPUCommandBuffer const *commands);

// Explicit module and name, so no --allow-undefined is needed.
__attribute__((import_module("cog"), import_name("now_ms"))) double cog_web_now_ms(void);

typedef void (*done_fn)(int status, void *userdata);
__attribute__((import_module("cog"), import_name("request_adapter"))) void cog_web_request_adapter(done_fn fn, void *userdata);

static int adapter_status = -1;
static void on_adapter(int status, void *userdata) { (void)userdata; adapter_status = status; }

__attribute__((export_name("frame"))) double frame(WGPUQueue q, WGPUCommandBuffer cb) {
    wgpuQueueSubmit(q, 1, &cb);
    return cog_web_now_ms();
}
__attribute__((export_name("start"))) void start(void) { cog_web_request_adapter(on_adapter, NULL); }
__attribute__((export_name("status"))) int status(void) { return adapter_status; }
```

</details>

Here the fake `request_adapter` answered one macrotask later through `__indirect_function_table.get(fn)(1, userdata)`, as a resolved promise would.

### 3.4 Asynchronous calls in a module that never blocks

The browser's asynchronous calls return promises: `requestAdapter`, `requestDevice`, `mapAsync`, `popErrorScope`, `getCompilationInfo`, `createRenderPipelineAsync`, `onSubmittedWorkDone`, and the `device.lost` attribute ([WebGPU IDL](https://gpuweb.github.io/gpuweb/#gpuadapter)). Uncaptured errors arrive as an event. A promise's callbacks run only once the JS stack is empty ([HTML: clean up after running script](https://html.spec.whatwg.org/multipage/webappapis.html#clean-up-after-running-script)), so in the single-threaded build no result can arrive while C code runs. Each result arrives in a later task, after control has returned to the browser.

webgpu.h matches this with futures and three callback modes ([Asynchronous Operations](https://github.com/webgpu-native/webgpu-headers/blob/a1dc77409bb2b8bd80540cbf4b8db219e123e909/doc/articles/Asynchronous%20Operations.md)). `WaitAnyOnly` fires only inside `wgpuInstanceWaitAny`. `AllowProcessEvents` also fires inside `wgpuInstanceProcessEvents`, "a non-blocking operation". `AllowSpontaneous` may fire at any time. A timed wait needs `WGPUInstanceFeatureName_TimedWaitAny`; emdawnwebgpu supports it only with Asyncify or JSPI ([webgpu.cpp](https://github.com/google/dawn/blob/38bc46f4838df646a8c419d9f0dba93f7eeb4cd0/third_party/emdawnwebgpu/pkg/webgpu/src/webgpu.cpp#L1640-L1650)), and wgpu-native not at all.

The design that fits:

- gfx passes `WGPUCallbackMode_AllowProcessEvents` for every asynchronous call.
- When a promise settles, `cog.js` records the callback pointer, the userdata and the result in a queue. `wgpuInstanceProcessEvents` drains that queue through the function table. The main loop calls it once per frame, before rendering, natively and on the web. emdawnwebgpu's `ProcessEvents` works the same way ([webgpu.cpp](https://github.com/google/dawn/blob/38bc46f4838df646a8c419d9f0dba93f7eeb4cd0/third_party/emdawnwebgpu/pkg/webgpu/src/webgpu.cpp#L509-L546)).
- Callbacks only write gfx's own state, such as "device ready" or "readback ready". They never call game code, matching "The engine makes no progress callbacks" ([Jobs](../architecture.md#jobs)).
- gfx must accept a callback during the call itself: wgpu-native calls the `requestAdapter` and `requestDevice` callbacks before returning, with a null future ([lib.rs](https://github.com/gfx-rs/wgpu-native/blob/v29.0.1.1/src/lib.rs#L2849-L2931)). It ignores the mode and runs other callbacks while polling ([lib.rs](https://github.com/gfx-rs/wgpu-native/blob/v29.0.1.1/src/lib.rs#L1020-L1075): `// TODO: Properly handle futures.`).
- Nothing ever waits, so the module needs neither Asyncify nor JSPI.

Per call:

| Call | On the web | In cog |
|---|---|---|
| `requestAdapter`, `requestDevice` | Two promises, some frames after the window appears. An adapter makes one device only: "upon a successful `requestDevice()` call, the adapter's [[state]] changes to "consumed"" ([spec](https://gpuweb.github.io/gpuweb/#adapter)). | Window creation becomes a short state machine: canvas, adapter, device, configure. Render starts when the device is ready; updates run meanwhile. |
| `mapAsync` | Promise. | Matches the polled `cog_gfx_readback`: the callback marks it ready, then gfx copies the range into wasm memory and unmaps. |
| `device.lost` | Promise, reason `"destroyed"` or `"unknown"`. | The callback starts recovery, which must request a new adapter, then a device. |
| `popErrorScope` | Promise of an error or null. | Push before creating a shader or pipeline, pop after; log the message. |
| `getCompilationInfo` | Promise of messages with line and column. | Web only: gives file-and-line errors directly. wgpu-native panics here (3.5). |
| Uncaptured errors | `uncapturederror` event. | Logged; no mode. |

### 3.5 Where upstream webgpu.h, wgpu-native and the browser differ

Upstream webgpu.h at `a1dc774` (2026-09-29) has no tags or releases. wgpu-native v29.0.1.1 pins it at `673658b` (2026-05-07), nine commits behind; those commits only add features and enum values. Upstream's README still says "wgpu-native does not yet implement the stable version of this header". Dawn generates its own `webgpu.h` with Dawn and Emscripten extensions; emdawnwebgpu's canvas source, `WGPUEmscriptenSurfaceSourceCanvasHTMLSelector`, is one of them.

| Area | Upstream webgpu.h | Browser | wgpu-native v29.0.1.1 | Consequence for gfx |
|---|---|---|---|---|
| Canvas surface | No canvas source in `webgpu.h`; [Surfaces](https://github.com/webgpu-native/webgpu-headers/blob/a1dc77409bb2b8bd80540cbf4b8db219e123e909/doc/articles/Surfaces.md) mentions an Emscripten one | `canvas.getContext("webgpu")` | Native windows | The web build creates the surface through a `cog.js` import. |
| Surface formats | Any the surface reports | Only `bgra8unorm`, `rgba8unorm`, `rgba16float`; sRGB only through `viewFormats` and an sRGB view ([spec](https://gpuweb.github.io/gpuweb/#supported-context-formats)) | Reports `*Srgb` formats | On the web, `cog_gfx_get_screen_format` is BGRA8 or RGBA8 unless gfx renders through an sRGB view. |
| Present | `wgpuSurfacePresent` | None; the browser shows the texture at its next rendering update ([spec](https://gpuweb.github.io/gpuweb/#abstract-opdef-updating-the-rendering-of-a-webgpu-canvas)) | Yes | `wgpuSurfacePresent` is a no-op in `cog.js`. |
| Present mode | Fifo, Mailbox, ... | None | Yes | Web frames follow `requestAnimationFrame`. |
| Adapter reuse | Not in the header, which defers to the WebGPU spec | One device per adapter | No such check in its source | Device recovery requests a new adapter. |
| Mapped ranges | `GetConstMappedRange` returns a pointer; `ReadMappedRange` copies | JS `ArrayBuffer` | `GetConstMappedRange` works; `ReadMappedRange` and `WriteMappedRange` are `unimplemented!` ([lib.rs](https://github.com/gfx-rs/wgpu-native/blob/v29.0.1.1/src/lib.rs#L707-L725)) | Use `GetConstMappedRange`; `cog.js` allocates and copies. |
| Futures and modes | Futures, three modes, `WaitAny` | Promises | Null futures, modes ignored, `wgpuInstanceWaitAny` unimplemented | Callbacks plus `ProcessEvents` only (3.4). |
| Shader errors | `wgpuShaderModuleGetCompilationInfo` | `getCompilationInfo()` | Unimplemented, panics ([unimplemented.rs](https://github.com/gfx-rs/wgpu-native/blob/v29.0.1.1/src/unimplemented.rs)) | Error scopes on both; compilation info only on the web, behind a check. |
| Async pipelines | `wgpuDeviceCreateRenderPipelineAsync` | `createRenderPipelineAsync()` | Unimplemented, panics | Synchronous creation only. |
| Labels | `SetLabel` on every object | `label` attribute | Every `SetLabel` panics | Labels only in descriptors. |
| Lost future, map state, adapter info from a device | `wgpuDeviceGetLostFuture`, `wgpuBufferGetMapState`, `wgpuDeviceGetAdapterInfo` | Yes | Unimplemented | Not used. |
| Images | No entry point | `copyExternalImageToTexture` from an `ImageBitmap` ([spec](https://gpuweb.github.io/gpuweb/#dom-gpuqueue-copyexternalimagetotexture)) | None | Browser decoding through `createImageBitmap` ([External libraries](../architecture.md#external-libraries)) needs a `cog.js` import outside webgpu.h. |
| Features | Enum values | Strings, requested in `requiredFeatures` | Enum values | Compressed formats must be requested at `requestDevice` to be usable. |
| Native extras | — | — | `wgpuDevicePoll`, `wgpuSetLogCallback`, immediates, `WGPUNativeSType` chains in `wgpu.h` | Native-only code stays outside the shared subset. |

## 4. Sound

### 4.1 Decoded sounds: `decodeAudioData`

- [`decodeAudioData`](https://webaudio.github.io/web-audio-api/#dom-baseaudiocontext-decodeaudiodata) takes a whole file in "any of the formats supported by the `<audio>` element", detaches the `ArrayBuffer`, decodes on another thread and resamples to the context's rate. It cannot stream.
- It cannot take wasm memory's buffer. Chrome: "Cannot decode detached ArrayBuffer". Firefox: "Buffer argument can't be a detached buffer" [observed]. `cog.js` copies the file out with `slice()` first.
- The result is float32 per channel at the context's rate. A 3-minute stereo track at 48 kHz is 180 × 48,000 × 2 × 4 = 69 MB. [Audio](../architecture.md#audio) says "35 MB or more decoded", which is the 16-bit figure.
- The Firefox test fixtures `small-shot.ogg` (Vorbis, 3,072 frames) and `small-shot.mp3` decoded in both browsers; Ogg became 13,252 frames at 48 kHz [observed].

### 4.2 Streamed sounds: three ways

| | Media element on a Blob URL | `AudioWorklet` fed by wasm | WebCodecs `AudioDecoder` |
|---|---|---|---|
| How | `new Audio(URL.createObjectURL(new Blob([bytes])))`, then `createMediaElementSource`, then the voice's gain and panner | The C decoder (`stb_vorbis`, miniaudio's MP3) decodes chunks on the main thread; `port.postMessage(pcm, [pcm.buffer])` transfers them to an [`AudioWorkletProcessor`](https://webaudio.github.io/web-audio-api/#AudioWorklet-concepts) that plays from a queue | Demux Ogg into Vorbis packets, `decoder.decode(new EncodedAudioChunk(...))`, then copy each `AudioData` into `AudioBuffer`s scheduled back to back, or into a worklet |
| Who decodes | The browser, off the main thread | cog, on the main thread | The browser, off the main thread |
| Formats | What `<audio>` plays (4.3) | Whatever cog compiles in: the same as native | What the browser's `AudioDecoder` supports (4.3) |
| Pitch | `playbackRate` with `preservesPitch = false` ([HTML](https://html.spec.whatwg.org/multipage/media.html#dom-media-preservespitch); Chrome 86, Firefox 101, Safari 17.2) | cog resamples | `playbackRate` on each `AudioBufferSourceNode` |
| Loops and timing | `loop` attribute; start and seam timing belong to the media pipeline [unconfirmed how exact] | Sample-exact | Sample-exact if chunks are scheduled exactly |
| Main-thread cost | Almost none | Decoding, inside the frame budget | Demuxing and copies |
| Risk | Least control; one media pipeline per voice | A stalled main thread starves the worklet, so it needs a deep queue (hundreds of ms); hidden tabs throttle frames | Ogg demuxing, Xiph-laced headers, chunk scheduling; no Firefox for Android |
| Code | Smallest | Worklet script, queue, decoder in wasm | Demuxer and scheduler |

Notes:

- The Blob URL is same-origin, so the media element source is never silenced as cross-origin. Its node then behaves like any other source ([MediaElementAudioSourceNode](https://webaudio.github.io/web-audio-api/#MediaElementAudioSourceNode)).
- Without shared memory, the worklet gets PCM only through its `MessagePort`. Decoding inside the worklet, with a second small wasm module, would keep the main thread free but run the decoder on the real-time thread [inferred, untested].
- WebCodecs Vorbis needs a `description` "in Xiph extradata format": the lacing count and sizes, then the identification, comment and setup headers ([Vorbis registration](https://w3c.github.io/webcodecs/vorbis_codec_registration.html)). MP3 takes frames and no description ([MP3 registration](https://w3c.github.io/webcodecs/mp3_codec_registration.html)). Both registrations say implementers need not support the codec.
- In Chrome 159 and Firefox 162, `AudioDecoder.isConfigSupported` is true for `vorbis` (with or without a description), `mp3`, `opus`, `flac`, `mp4a.40.2` and `pcm-s16`. Both decoded the fixture's four Vorbis packets to its 3,072 frames [observed].

### 4.3 Codec support

| | Chrome 159 | Firefox 162 | Safari |
|---|---|---|---|
| `canPlayType('audio/ogg; codecs="vorbis"')` | probably | probably | Ogg container with Vorbis and Opus since Safari 18.4, on macOS 15.4 and iOS 18.4 ([WebKit](https://webkit.org/blog/16574/webkit-features-in-safari-18-4/)) |
| `canPlayType('audio/mpeg')` | probably | maybe | not checked [unconfirmed] |
| `decodeAudioData`, Ogg Vorbis | ok | ok | Its file reader maps `kAudioFileOggType` to `audio/ogg` and decodes through AVFoundation ([AudioFileReaderCocoa.mm](https://github.com/WebKit/WebKit/blob/29893cfccee396b00d8892604a4a722227b522f9/Source/WebCore/platform/audio/cocoa/AudioFileReaderCocoa.mm#L215-L262)), so 18.4+ probably decodes it [inferred] |
| `decodeAudioData`, MP3 | ok | ok | The same reader maps `kAudioFileMP3Type` to `audio/mpeg` (same lines) [inferred] |
| `AudioDecoder` | since 94 | since 130, desktop only | since 26; its source maps `mp3`, `opus`, `flac`, `vorbis` (description required), AAC and PCM ([AudioDecoderCocoa.cpp](https://github.com/WebKit/WebKit/blob/29893cfccee396b00d8892604a4a722227b522f9/Source/WebCore/platform/audio/cocoa/AudioDecoderCocoa.cpp#L200-L230)); whether the OS decodes Vorbis is untested |

Chrome and Firefox columns are [observed] on macOS. Version numbers are from BCD.

### 4.4 3D panning

- A spatial voice is a `PannerNode` after its gain; the listener is `context.listener`. `panningModel` is `"equalpower"` (default) or `"HRTF"` ([spec](https://webaudio.github.io/web-audio-api/#enumdef-panningmodeltype)).
- Firefox has no `AudioListener.positionX` and `forwardX` parameters; it takes `setPosition()` and `setOrientation()` instead (BCD, and [observed] in Firefox 162). `PannerNode.positionX` exists everywhere.
- Distance: the [spec's models](https://webaudio.github.io/web-audio-api/#enumdef-distancemodeltype) differ from miniaudio's. WebAudio's `linear` clamps the distance to [`refDistance`, `maxDistance`]. Its `inverse` and `exponential` clamp it only below `refDistance`, so they keep falling past `maxDistance`. miniaudio clamps all three to [min, max] ([miniaudio.h](https://github.com/mackron/miniaudio/blob/877ea4a7c2601c7b0f2a44e83dfac42e6470fea6/miniaudio.h#L51863-L51888)), and its default is `inverse` with `maxDistance = FLT_MAX` ([miniaudio.h](https://github.com/mackron/miniaudio/blob/877ea4a7c2601c7b0f2a44e83dfac42e6470fea6/miniaudio.h#L52258-L52265)).
- api.md says `max_distance` means "no further attenuation beyond here". Only `linear` gives that on both. Otherwise, cog computes the distance gain in C, shared with native, sets it on a `GainNode`, and sets the panner's `rolloffFactor` to 0 so it only pans by direction.

### 4.5 Starting and suspending

- An `AudioContext` may stay suspended until its global has sticky activation ([allowed to start](https://webaudio.github.io/web-audio-api/#allowed-to-start)). This matches "Voices started before that begin at the first input".
- Hidden pages get fewer rendering opportunities ([HTML](https://html.spec.whatwg.org/multipage/webappapis.html#rendering-opportunity)), so frames slow or stop. The audio thread does not stop by itself; `cog.js` suspends the context when the tab is hidden, matching the Suspend lifecycle.

## 5. Files

### 5.1 Read-only: `fetch`

- [`fetch()`](https://fetch.spec.whatwg.org/#fetch-method) exists on `Window` and in workers and is asynchronous only, which fits "Every operation is asynchronous".
- A 404 is an ordinary response with `status` 404; network failures reject. The index file still saves a request per missing file ([Files](../architecture.md#files)).
- `response.body` streams, so `cog.js` can copy chunks straight into a wasm buffer sized from the index, with no second full copy in JS. With `Content-Encoding`, `Content-Length` is the compressed size, so the index's size is the one to trust.
- Relative URLs resolve against the page, matching "Web: The page's URL". Assets on another origin need CORS.
- No listing and no metadata calls exist; the index answers those.
- `file://` does not work: "unfortunate as it is, `file:` URLs are left as an exercise for the reader. When in doubt, return a network error" ([Fetch](https://fetch.spec.whatwg.org/#scheme-fetch)). A game is served over HTTP even locally; `localhost` is a secure context, which WebGPU needs.

### 5.2 Read-write: browser storage

| | `localStorage` | IndexedDB | OPFS |
|---|---|---|---|
| API | Synchronous `getItem`/`setItem` of strings ([HTML](https://html.spec.whatwg.org/multipage/webstorage.html#the-storage-interface)) | Asynchronous requests in transactions; values are structured clones, so `ArrayBuffer` works ([Indexed DB](https://w3c.github.io/IndexedDB/#factory-interface)) | Files and directories from `navigator.storage.getDirectory()`. On the main thread: `getFile()` to read, `createWritable()` to write, both asynchronous. Synchronous `createSyncAccessHandle()` only in dedicated workers ([File System](https://fs.spec.whatwg.org/#api-filesystemfilehandle-createsyncaccesshandle)) |
| Where | `[Exposed=Window]`: main thread only | `Window` and workers | `Window` and workers |
| Binary | No: base64 or similar, larger | Yes | Yes |
| Limit | 5 MiB per origin in the [Storage](https://storage.spec.whatwg.org/#registered-storage-endpoints) spec; `QuotaExceededError` when full ([MDN](https://developer.mozilla.org/en-US/docs/Web/API/Storage_API/Storage_quotas_and_eviction_criteria)) | Shared origin quota: Chrome up to 60% of the disk; Firefox the smaller of 10% of the disk and 10 GiB when best-effort; Safari about 60% for browser apps ([MDN](https://developer.mozilla.org/en-US/docs/Web/API/Storage_API/Storage_quotas_and_eviction_criteria)) | Same quota as IndexedDB |
| Writes | Immediate | Committed with the transaction | A writable stream writes to a temporary file that replaces the file on `close()`; "the file will either contain its old contents or ... whatever data was written" ([File System](https://fs.spec.whatwg.org/#api-filesystemfilehandle-createwritable)) |
| Support | Everywhere | Everywhere | `getDirectory` Chrome 86, Firefox 111, Safari 15.2; `createWritable` Chrome 86, Firefox 111, Safari 26 (BCD) |

All three worked in headless Chrome 159 and Firefox 162: an `ArrayBuffer` round-trip through IndexedDB, an OPFS write and read on the main thread, and `createSyncAccessHandle` only in the worker [observed]. Firefox's throwaway profile reported a quota of exactly 10 GiB, its group limit [observed].

For cog's [read-write disk file system](../architecture.md#files), "keys or the database named after the app" fits either IndexedDB or OPFS:

- **IndexedDB:** one database named after the app, one object store keyed by path, `ArrayBuffer` values. A listing is a key range over the path prefix.
- **OPFS:** one directory named after the app, real subdirectories, and atomic replacement on close, which suits saves. Every WebGPU browser has `createWritable`, since Safari 26 is also Safari's first WebGPU release.
- **`localStorage`:** too small and string-only for saves; fine for a few settings.

### 5.3 Eviction and partitioning

- Best-effort data can be evicted under storage pressure, least recently used origin first, all of an origin's data at once. `navigator.storage.persist()` asks to be exempt; Safari and most Chromium browsers decide from the user's engagement ([MDN](https://developer.mozilla.org/en-US/docs/Web/API/Storage_API/Storage_quotas_and_eviction_criteria)).
- Safari: "If an origin has no user interaction, such as click or tap, in the last seven days of browser use, its data created from script will be deleted" (same page). A game played often is safe; one opened once a month may lose its saves.
- A game inside a portal's cross-site iframe gets storage partitioned by the top-level site: Chrome since 115 ([Storage Partitioning](https://privacysandbox.google.com/cookies/storage-partitioning)). The same game on two portals has two sets of saves, and itch.io's isolated CDN domain splits them again (1.1).

## Open questions

1. **Safari, on a device:** `decodeAudioData` and `canPlayType` with Ogg Vorbis, `AudioDecoder` with `vorbis`, a media element source on a Blob URL, and shared memory without isolation on Safari 26 for macOS and iOS. Only WebKit's source was read.
2. **Zig 0.18:** wasi-libc is gone on master and Zig's own libc has no stdio yet. Pin Zig 0.17.x, bring a wasi-sdk sysroot (if Zig keeps a way to pass one; the PR asks whether to), or move to `wasm32-freestanding` with our own libc and a vendored printf? Worth deciding before the first web build.
3. **Streamed sounds on the web:** media element, `AudioWorklet` fed by wasm, or WebCodecs (4.2)? It also decides whether `stb_vorbis` and the MP3 decoder ship in `game.wasm`.
4. **The 3D falloff curve:** api.md does not name one. Linear on both, or a gain computed in C with the panner only panning (4.4)?
5. **Image decoding on the web:** `createImageBitmap` then `copyExternalImageToTexture` is outside webgpu.h, and atlases copy each sprite's edges into its padding, which needs the pixels on the CPU or a GPU pass. Or `stb_image` ships in `game.wasm` too?
6. **The window's device on the web:** [Window](../architecture.md#window) says the device and surface are created together with the window. On the web they arrive some frames later, and again after device loss. Should the doc say rendering starts once they arrive?
7. **cog.js's WebGPU binding:** webgpu.h's subset (3.2), with offsets and enums generated from `webgpu.yml`, or a smaller interface of gfx's own on the web? The second skips the struct translation but gives gfx two backends.
8. **The screen format on the web:** BGRA8 or RGBA8 with an sRGB view, or unmanaged gamma? It changes what `cog_gfx_get_screen_format` returns.
9. **Debug web builds:** `sanitize_c = .trap` with `stack_protector = false`, or WASI stubs in `cog.js` so the full UBSan messages work?
10. **The read-write file system on the web:** IndexedDB or OPFS, and whether cog asks for `persist()`.
11. **The later threaded build:** since shared memory loads without isolation, can one threaded build replace the single-threaded one where `crossOriginIsolated` is false (1.3)?
