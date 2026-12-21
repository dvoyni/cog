# cog

Before any work, if there is an `AGENTS.local.md` beside this file, read and follow it. In a git worktree, where what git ignores is missing, look for it at the root of the main checkout, the first that `git worktree list` names.

Read and follow `AGENT-RULES.md`, beside this file: this folder's rules.

## What this is

cog is a C game engine for standalone games on desktop, mobile and the web. A game includes its public header, `include/cog.h`, which includes one header per api under `include/cog/plugins/` and the registry's, math's and the tests' under `include/cog/`, or those of them it uses, and links one of its libraries, static or dynamic, with its own toolchain. Zig builds the libraries for six platforms: Windows, Linux, macOS, iOS, Android and the web. Its modules are core, math, platform, gfx, audio and scene, under `src/<module>/`.

Prior art, read when a design or a port needs it:

- the Go engine on `main` at `6986f91c`: `git show 6986f91c:<path>`;
- v1, under `_legacy/` at the `v1-final` tag: `git show v1-final:_legacy/<path>`, or `git worktree add ../cog_v1 v1-final` for the whole tree.

## The contract

Three docs under `docs/` are the contract the code is built to:

- `spec-v0.1.0.md` frames the build: the order, the test seams and the release gate. It restates no decision: where it and the other two disagree, they win and the spec is corrected.
- `api.md` is the headers under `include/cog/`, a section each, written by hand in its order. A change to a header changes `api.md` in the same commit, and a change to `api.md` changes the headers in the same commit. `zig build check-headers` compares each section with its own header; when their difference changes on purpose, `zig build check-headers -Dupdate-api-diff` rewrites `tests/headers/api.diff`, which that commit carries too.
- `architecture.md` is the behaviour the tests check. Before adding a file, read its Repository section, where each kind of code goes; before changing the build, its Build section.

Where code and the docs disagree, the docs win: change the code, or change the doc in the same commit as the code.

## Working in the code

- A module's code is its implementations': `src/<module>/` holds `api.h`, how other modules reach its api, and a folder per implementation, `src/<module>/builtin/` and later `headless/` and a store's, each with its OS folders under it. core's top keeps two more, outside every implementation: the registry, `plugin.c` and `builtins.c`, which calls core's builtin by name through `core/builtin/core.h`, and `promises.h`, which `api.h` includes; platform's top keeps one, `run.c`, `cog_run` and `cog_test_run`, which call the registered platform's `run` and `test_run`. A private header keeps its name under `builtin/` and is included by that path, `"core/builtin/core.h"`; no implementation's folder is on the include path. core, platform, gfx, audio, ecs, scene and ui have moved so; the other modules move one at a time, their code at `src/<module>/` until then.
- `build.zig`'s `sources` names each source file under `src/`, grouped by module, then by implementation, `test_programs` each test file under `tests/<module>/`, those through the api alone, and under `tests/<module>/builtin/`, those that read a builtin's private header, directly or through a helper, with those helpers, in one program per module, and `cogtool_tests` each under `tests/cogtool/`: a new file is added there, or it is not built. `cogtool`'s own files under `tools/cogtool/` are named in `addCogtool`, which its tests' program shares, all but `main.c`.
- An implementation adds a `stubs.c`, `src/<module>/<implementation>/stubs.c`, while it has unimplemented functions: each a one-line stub, one per line at column 0, since `check-headers` parses that file, and `build.zig`'s `sources` names it. Once the module is an api, its plugin constructor puts each stub in its struct, so no field is NULL, and a stub is named so that its field's name ends it, `tween_timeline_skip` for `timeline_skip`, which `check-headers` calls it through. Implementing a function moves it out of `stubs.c` into a real source, and the last one out deletes the file. A function some systems implement before others stays stubbed for the rest in an OS directory's `stubs.c`, such as `src/platform/builtin/windows/stubs.c`, which `check-headers` reads only for its targets.

## Commands

The build needs exactly Zig 0.17.1. On a fresh checkout nothing else is set up: the first build fetches wgpu-native for its target, so it needs the network. `zig build --help` lists every step and option.

- `zig build` builds `libcog.a`, and the dynamic library where the target has one, into `zig-out/lib`. Its options:
  - `-Dtarget=<triple>`, one target per run: `aarch64-macos`, `aarch64-ios`, `aarch64-ios-simulator`, `x86_64-linux-gnu`, `aarch64-linux-gnu`, `x86_64-windows-gnu`, `aarch64-windows-gnu`, `aarch64-linux-android`, `x86_64-linux-android` or `wasm32-wasi`; the host when left out. The oldest OS version is filled in when the triple leaves it out.
  - `-Doptimize=Debug|ReleaseFast|ReleaseSmall`; Debug when left out.
  - `-Dsingle-thread` builds the web's single-thread mode natively; the web always has it.
  - `-Dsdk=<path>` builds the Apple targets against that SDK instead of the one `xcrun` finds, which needs Xcode.
  - `-Dndk=<path to the NDK>` builds the Android targets against that NDK's sysroot; without it, `ANDROID_NDK_HOME`, then `ANDROID_NDK_ROOT`, names it.
- `zig build test` builds every module's test program and runs it on the host; `-Dtest-filter=<text>` runs only the tests whose names contain it. With a foreign `-Dtarget` the programs build and their runs fail, "unable to execute binaries from the target", but for `wasm32-wasi`: there `node tests/web/runner.js` runs each in Playwright's Chromium, as `test-web` below needs, headed on Linux, so under `xvfb-run` there, and headless elsewhere. CI's Linux job runs it in Debug and ReleaseSmall. For an Android target `tests/android/runner.c` runs each on the device adb sees, through `adb shell`, from a folder of its own under `-Dandroid-test-folder=<path>`, `/data/local/tmp/cog` when left out; adb comes from `PATH`, else the platform-tools of the SDK `ANDROID_HOME` or `ANDROID_SDK_ROOT` names, and `ANDROID_SERIAL` names the device where several are attached. CI's Linux job runs it on an x86_64 emulator in both thread modes. For `aarch64-ios-simulator` `tests/ios/runner.c` runs each in the booted Simulator through `xcrun simctl spawn`, a device booted headless with `xcrun simctl boot`, as the runner says where none is; where a spawned process gets no Metal, or `COG_SIMULATOR_APP` is set, it runs each as an app instead, bundled with the host's `cogtool` and started with `xcrun simctl launch`. CI's macOS job runs it in both thread modes. `-Dkcov` runs them under kcov, their children forked so that it counts them, merges the report into `zig-out/kcov/kcov-merged/cobertura.xml`, as CI's Linux job does for Codecov, and without a filter checks it; it needs kcov, so Linux.
- `zig build test-apk -Dtarget=<an Android triple>` bundles every example as an APK with the host's `cogtool bundle android`, which needs the Android SDK's build-tools 35 or later, its platform 35 and a JDK, as Commands' `dex` finds them, with its launcher icons, locked to landscape and signed with a release key the JDK's `keytool` makes in the build's cache; then `tests/android/runner.c` takes each in turn on the device adb sees: installs it, starts it, waits for cog's start line in logcat, and where the runner declares errors for its example for it to end by itself, stops it, fails on any error it logged but those the runner declares for its example, and uninstalls it. CI's Linux job runs it on its x86_64 emulator.
- `zig build test-web` builds the games in `tests/web/` and the minimal example for `wasm32-wasi` at `-Doptimize`, whatever `-Dtarget` says, into `zig-out/web-tests/<name>/`, checks they import nothing from WASI, and runs them with `node tests/web/smoke.js` in Playwright's Chromium, headless and muted; it also builds the test programs in `tests/web/programs/` and checks `tests/web/runner.js` on them, so on Linux it needs a display too. It needs node, and Playwright and its Chromium installed where `NODE_PATH` and `PLAYWRIGHT_BROWSERS_PATH` point, as CI's Linux job installs them. CI's Linux job runs it in Debug and ReleaseSmall; the suite below leaves it out, since it needs both.
- `zig build check-headers` checks the headers against `api.md`, C11, C++ and the libraries.
- `zig build check-wgpu` checks that `libcog.a` carries wgpu-native and the dynamic library hides it.
- `zig build check-vendor` checks the vendored libraries' internal linkage, and that Linux's binaries need glibc's libraries alone, since cog loads X11, xkbcommon, Wayland, libdecor and D-Bus at run time, and `zig build check-web` the web's `libcog.a` for WASI imports. Both read the libraries with `llvm-nm`, else `nm`: macOS's reads them all, and on Linux CI installs llvm.
- `zig build check-plugins` links a program composed of every builtin but audio against `libcog.a` and checks it holds none of audio's or miniaudio's symbols, read with `llvm-nm`, else `nm`, as `check-vendor` reads them. The web's linked program needs llvm-nm 19 or later, which it finds as `llvm-nm-19` first, since an older one reads only its exports; a Windows program has no symbol table, so it reads the publics of the program's PDB with `llvm-pdbutil`. CI's Linux job installs llvm and llvm-19 for them.
- `zig build zip check-zip -Dtarget=<triple> -Doptimize=<Debug or the release mode>` packs `zig-out/cog-<version>-<target>-<debug|release>.zip` and checks it, linking a program with its README's lines. The release mode is ReleaseFast, and ReleaseSmall for `wasm32-wasi`. It needs the host's `zip` and `unzip`.
- `zig build tools-zip check-tools-zip` packs `cogtool` for each desktop host into `zig-out/cog-tools-<version>-<host>.zip` and checks them, whatever `-Dtarget` and `-Doptimize` say, running the one for this host. It needs the host's `zip` and `unzip`. `zig build` installs `cogtool` into `zig-out/bin` where the target is a desktop host, and `zig build test` runs its tests there.
- `zig build dex` rebuilds Android's `src/platform/builtin/android/classes.dex` from `CogActivity.java`, which a change to that source commits with it. It needs JDK 25, through `JAVA_HOME` or else `PATH`, and an Android SDK with build-tools 37.0.0 and platform 35, through `ANDROID_HOME` or `ANDROID_SDK_ROOT`, and refuses another JDK. CI's Linux job runs it and fails where the dex differs from the committed one.
- `zig build examples` builds every example under `examples/` for `-Dtarget` into `zig-out/examples/<name>/`, beside the files it ships: its `files/` as they are and its `data/` packed into `data.pack`; `zig build run-<name>` builds one for the host and runs it there, such as `zig build run-minimal`, its saves kept in `.zig-cache/examples-home`.
- `zig build bench-sprites` runs v0.2.0's proof on the host, outside the suite: `bench/sprites/` in ReleaseFast, on the world against this tree's library and on v0.1.0's node API against the library its tag builds, which `git archive` takes from this repository, from C and from Go through cgo, one after another, each printing, for 100, 1000 and 10 000 sprites, its calls into cog a frame, their most, and its update's and its frame's time. It needs Go on `PATH` and a C compiler for cgo, and the tag `v0.1.0` fetched.
- `zig build bench-ui` runs UI's proof on the host the same way, outside the suite: `bench/ui/` in ReleaseFast against this tree's library, from C and from Go through cgo, one after the other, each printing, for Go's screen of 408 elements, that screen with a list of 1000 rows that scrolls, still, and that list turned by the wheel, its calls into cog a frame, their most, `ui_api->update`'s mean and least time, layout's time alone, as Go's 56 µs is measured, its mean and least, and its least with each text's measures stood in, as Go's were, the entities a frame uploads to scene's mirror, their most and the bytes, and its frame's time. Its `uploads.c` reads the uploads through scene's private header, and its `layout.c` times `ui_layout` over what each update gathered through ui's. It needs Go on `PATH` and a C compiler for cgo.

## The suite

The suite is what CI runs (`.github/workflows/ci.yml`), and it passes before work is handed over. On a Mac, for the host:

```sh
zig build install test check-headers check-wgpu check-vendor check-plugins check-web examples run-minimal run-files
zig build install test check-headers check-wgpu check-vendor check-plugins run-files -Doptimize=ReleaseFast
zig build test check-headers check-wgpu examples run-files -Dsingle-thread
zig build test -Doptimize=ReleaseSmall
```

Then every zip, as CI's Linux and macOS jobs build them, with an NDK passed or set as Commands says, the tools zips first:

```sh
zig build tools-zip check-tools-zip
for target in x86_64-linux-gnu aarch64-linux-gnu x86_64-windows-gnu aarch64-windows-gnu aarch64-linux-android x86_64-linux-android wasm32-wasi; do
  release=ReleaseFast
  if [ "$target" = wasm32-wasi ]; then release=ReleaseSmall; fi
  for optimize in Debug "$release"; do
    zig build zip check-zip check-headers check-vendor check-plugins examples -Dtarget="$target" -Doptimize="$optimize"
  done
done
for target in aarch64-macos aarch64-ios aarch64-ios-simulator; do
  for optimize in Debug ReleaseFast; do
    zig build zip check-zip check-vendor check-plugins examples -Dtarget="$target" -Doptimize="$optimize"
  done
done
```

Then every test program in the Simulator, in both thread modes, on a device booted with no window, `xcrun simctl boot <device>`:

```sh
zig build test -Dtarget=aarch64-ios-simulator
zig build test -Dtarget=aarch64-ios-simulator -Dsingle-thread
```

Then the minimal example, bundled by `cogtool bundle ios --simulator`, starts in a Simulator device of the script's own, booted with no window and deleted after:

```sh
zig build examples -Dtarget=aarch64-ios-simulator
tests/build/simulator_app.sh zig-out/bin/cogtool zig-out/examples/minimal zig-out/cog-*-ios-aarch64-simulator-debug.zip
```

Then Apple clang links a program with the macOS zips' README lines, and with the iOS zips' for the device's SDK and the Simulator's, and compiles `cog.h` as C++:

```sh
for zip in zig-out/cog-*-macos-aarch64-*.zip; do tests/build/zip_links.sh "$zip" cc clang; done
for zip in zig-out/cog-*-ios-aarch64-debug.zip zig-out/cog-*-ios-aarch64-release.zip; do RUN=none tests/build/zip_links.sh "$zip" cc "xcrun --sdk iphoneos clang -target arm64-apple-ios15.0"; done
for zip in zig-out/cog-*-ios-aarch64-simulator-*.zip; do RUN=none tests/build/zip_links.sh "$zip" cc "xcrun --sdk iphonesimulator clang -target arm64-apple-ios15.0-simulator"; done
clang++ -std=c++11 -Wall -Wextra -Wpedantic -Werror -Iinclude -fsyntax-only tests/headers/cxx.cpp
```

What a Mac cannot run, the Linux and Windows tests on their own machines and the zips' links with gcc, MSVC and `zig cc` on Linux, CI runs on every push.
