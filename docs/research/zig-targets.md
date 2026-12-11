# Building cog with zig cc for six targets, and prebuilt wgpu-native

2026-12-11. Research for [Build research: prebuilt wgpu-native for every target, linked statically by zig cc, and what Apple's SDK and Android's NDK add](https://github.com/dvoyni/cog/issues/1427), on the map [cog v0.1.0: the C engine of the design docs](https://github.com/dvoyni/cog/issues/1426). It checks the [Build](https://github.com/dvoyni/cog/blob/03ee7f8b/docs/architecture.md#build) and [External libraries](https://github.com/dvoyni/cog/blob/03ee7f8b/docs/architecture.md#external-libraries) sections of architecture.md.

## Summary

**The question.** One Mac with zig 0.17.1 builds all six targets. A test program linked statically against prebuilt wgpu-native for macOS, iOS (device and simulator), Linux (x86_64 and arm64), Windows x86_64 and Android arm64. A web probe built for `wasm32-wasi`. The macOS build ran on this Mac. The iOS Simulator build ran in the Simulator. Both found a Metal adapter. The Linux, Windows, Android and iOS device builds were linked but not run, as no such system was at hand. A Linux or Windows machine should build the other four, which was not tried. It cannot build the Apple two: Apple's licence allows its SDKs on Apple hardware only.

**wgpu-native.**
- Every release zip of upstream (v29.0.1.1) and of our fork (v29.0.1.1-cog.3) holds a static library beside the shared one: `lib/libwgpu_native.a` on Linux, macOS, iOS, Android and Windows GNU, and `lib/wgpu_native.lib` on Windows MSVC.
- The targets are Windows x86_64 (GNU and MSVC), Windows arm64 (MSVC only) and Windows i686 (MSVC), Linux x86_64 and arm64, macOS arm64 and x86_64, iOS device arm64 and simulator arm64 and x86_64, and Android arm64, armv7, i686 and x86_64. The fork adds a universal macOS build.
- **A GNU build exists for Windows x86_64 only.** Windows arm64 has an MSVC build alone. zig's GNU target cannot link an MSVC library: Rust's compiler-builtins clash with zig's compiler-rt, and the MSVC C runtime's `_fltused` and `type_info` are missing.
- zig cc needs these to link, checked with all 228 functions of `webgpu.h` and `wgpu.h`:
  - macOS and iOS: `-framework Metal -framework QuartzCore -framework Foundation`, plus SDK paths.
  - Linux: `-lunwind`.
  - Windows GNU: `-lws2_32 -luserenv -lunwind`.
  - Android: `-landroid -lunwind`, plus the NDK sysroot.
- `-lunwind` makes zig build LLVM's libunwind from source and link it statically. The outputs need no `libgcc_s`, no MinGW DLL and no libc++.
- The fork's CI builds the same 15 Rust targets as upstream. Only Windows arm64 GNU is missing. Rust's `aarch64-pc-windows-gnullvm` is a Tier 2 target with host tools. wgpu-native compiles no C for its target and imports Windows functions through raw-dylib. So one more matrix entry should build it, but it was not built here.

**Each target's SDK.**
- **macOS:** zig ships macOS libc headers and a `libSystem` stub, so plain C needs no SDK. Frameworks do. With `-target` given, zig does not look for the SDK, so a build passes `-F<sdk>/System/Library/Frameworks -L<sdk>/usr/lib`, with `-iframework` for headers. `--sysroot` alone does not find frameworks.
- **iOS:** zig ships no iOS libc. A build needs a libc file written by `zig libc -target aarch64-ios` on a Mac (it calls `xcrun`), passed as `ZIG_LIBC` or `setLibCFile`. It also needs `-F` and `-L`, and `-iframework <sdk>/System/Library/SubFrameworks` for UIKit's headers. Zig ranks `aarch64-ios` Tier 3.
- **From another system:** the Xcode and Apple SDKs Agreement allows its software only on Apple-branded computers. So Apple targets build on a Mac.
- **Android:** zig needs the NDK's sysroot alone, not its compilers: the headers (22 MB) and one API level's start files and stub libraries (1 MB). A hand-written libc file gives them, with `cc_dir` set to `crt_dir`. `zig libc -target aarch64-linux-android` prints the macOS SDK's paths, so it is no help.
- **Linux:** zig ships glibc and Linux kernel headers. It does not ship X11, Wayland or xkbcommon headers. cog would vendor them, with `wayland-scanner`'s output committed, as castholm's SDL package does.
- **Windows:** zig ships MinGW-w64, and nothing else is needed.
- **Web:** a probe calling `malloc`, `memcpy`, `sinf` and `sqrtf` imports nothing from WASI. `printf` adds four WASI imports.

**Languages besides C.**
- `zig cc` compiles Objective-C with ARC and blocks. A probe ran on macOS with AppKit and in the iOS Simulator with UIKit.
- On Android, JNI from C can open a URL with framework classes alone. Typed text cannot arrive without Java: an IME types only into a View whose `onCreateInputConnection` returns a connection, and NativeActivity's view returns none.
- Insets can be read by polling over JNI, but a callback when they change needs a class. JNI cannot implement a Java interface, and Android does not implement `DefineClass`.
- So cog needs a Java class, as the Go engine had. A game's build needs no JDK or d8 if cog commits the compiled `classes.dex`, as the Go engine did. Packing an APK the way cogship did still runs `apksigner`, a Java program.

**Zig itself.**
- Pin 0.17.1, the newest release (2026-11-02). `build.zig.zon`'s `minimum_zig_version` is advisory only, so build.zig should check the version itself and CI should install exactly that one.
- Each minor release, about two a year, breaks build.zig and package rules. 0.15 removed the old way of declaring a root module. 0.16 moved fetched packages into `zig-pkg/` and rejected packages without a fingerprint. 0.17 split build.zig into its own process and renamed several `std.Build` functions.
- A C library becomes a package either from source or prebuilt:
  - From source, upstream's tarball is a dependency, compiled with `addCSourceFiles` and consumed with `linkLibrary`.
  - Prebuilt, a release zip is a `url` and `hash` dependency. The experiment built all five native targets this way, each zip fetched lazily only when its target was built.

## How the experiments ran

- **Machine:** macOS 26.7.3 on an Apple M2 Pro.
- **Zig:** 0.17.1 from Homebrew, `/opt/homebrew/bin/zig`.
- **Xcode:** 27.2, with the MacOSX 27.2, iPhoneOS 27.2 and iPhoneSimulator 27.2 SDKs, and the iOS 27.2 Simulator runtime.
- **Android:** no NDK in `~/Library/Android/sdk`, and no `ANDROID_*` variables. The only NDK on this Mac is r27c (27.2.12479018), inside Unity 6000.3.29f1 at `/Applications/Unity/Hub/Editor/6000.3.29f1/PlaybackEngines/AndroidPlayer/NDK`, beside build-tools 36.0.0 and OpenJDK 17.0.21. It was used read-only. `adb devices` listed no device.
- **No Windows or Linux system**, no Wine, no emulator and no container runtime. So those builds were linked, inspected with `llvm-objdump`, and not run.
- **Downloads:** the release zips the tests needed (about 170 MB), each in its own folder. The fork's zips were used for linking, as cog would use them. Upstream's macOS and Windows GNU zips were also linked and gave the same results.

The test program, `wgpu_version.c`:

```c
#include <stdio.h>
#include <webgpu/webgpu.h>
#include <webgpu/wgpu.h>

static void print_view(const char *label, WGPUStringView s) {
    printf("  %s: %.*s\n", label, (int)(s.data ? s.length : 0), s.data ? s.data : "");
}

int main(void) {
    uint32_t v = wgpuGetVersion();
    printf("wgpuGetVersion: 0x%08X (%u.%u.%u.%u)\n", v,
           (v >> 24) & 0xFF, (v >> 16) & 0xFF, (v >> 8) & 0xFF, v & 0xFF);
    WGPUInstance instance = wgpuCreateInstance(NULL);
    printf("wgpuCreateInstance: %s\n", instance ? "ok" : "NULL");
    if (!instance) return 1;
    WGPUAdapter adapters[8];
    size_t n = wgpuInstanceEnumerateAdapters(instance, NULL, NULL);
    if (n > 8) n = 8;
    wgpuInstanceEnumerateAdapters(instance, NULL, adapters);
    printf("adapters: %zu\n", n);
    for (size_t i = 0; i < n; i++) {
        WGPUAdapterInfo info = {0};
        if (wgpuAdapterGetInfo(adapters[i], &info) == WGPUStatus_Success) {
            print_view("device", info.device);
            printf("  backendType: %d\n", (int)info.backendType);
            wgpuAdapterInfoFreeMembers(info);
        }
        wgpuAdapterRelease(adapters[i]);
    }
    wgpuInstanceRelease(instance);
    return 0;
}
```

A second program, `wgpu_allfuncs.c`, takes the address of every function the two headers declare, 228 in all. It was generated from the headers, so a link pulls in every object that defines an exported function.

In the commands below, `W` is an extracted zip, `SDK`, `IOS` and `SIM` are `xcrun --sdk macosx|iphoneos|iphonesimulator --show-sdk-path`, and `SR` is the NDK's `toolchains/llvm/prebuilt/darwin-x86_64/sysroot`.

## 1. Prebuilt wgpu-native

### 1.1 What the releases hold

Upstream's latest release is [v29.0.1.1](https://github.com/gfx-rs/wgpu-native/releases/tag/v29.0.1.1), of 2026-06-23. It has 31 assets: a `commit-sha` file, and a debug and a release zip for 15 targets. Our fork's [v29.0.1.1-cog.3](https://github.com/dvoyni/wgpu-native/releases/tag/v29.0.1.1-cog.3), of 2026-12-06, has the same 31 plus `wgpu-macos-universal-{debug,release}.zip`.

Every zip holds `include/webgpu/webgpu.h`, `include/webgpu/wgpu.h`, `wgpu-native-meta/webgpu.yml`, the shared library and the static library. The crate builds both kinds ([`crate-type = ["cdylib", "staticlib"]`](https://github.com/gfx-rs/wgpu-native/blob/v29.0.1.1/Cargo.toml#L41-L42)), and the [Makefile's `package` target](https://github.com/gfx-rs/wgpu-native/blob/v29.0.1.1/Makefile#L50-L95) copies both into the debug and the release zip.

| cog's target | Release zip | Static library in it (size in the fork's zip) | Links with zig cc's default ABI |
|---|---|---|---|
| Windows x86_64 | `wgpu-windows-x86_64-gnu-release.zip` | `lib/libwgpu_native.a` (37.5 MB) | yes |
| Windows x86_64 | `wgpu-windows-x86_64-msvc-release.zip` | `lib/wgpu_native.lib` (54.8 MB) | no, MSVC |
| Windows arm64 | `wgpu-windows-aarch64-msvc-release.zip` | `lib/wgpu_native.lib` (52.2 MB) | no, MSVC, and there is no GNU zip |
| Linux x86_64 | `wgpu-linux-x86_64-release.zip` | `lib/libwgpu_native.a` (52.0 MB) | yes |
| Linux arm64 | `wgpu-linux-aarch64-release.zip` | `lib/libwgpu_native.a` (51.7 MB) | yes |
| macOS arm64 | `wgpu-macos-aarch64-release.zip` | `lib/libwgpu_native.a` (34.4 MB) | yes |
| iOS device | `wgpu-ios-aarch64-release.zip` | `lib/libwgpu_native.a` (34.1 MB) | yes |
| iOS simulator, arm64 | `wgpu-ios-aarch64-simulator-release.zip` | `lib/libwgpu_native.a` (34.1 MB) | yes |
| Android arm64 | `wgpu-android-aarch64-release.zip` | `lib/libwgpu_native.a` (54.0 MB) | yes |

Not tested here: macOS x86_64, the fork's universal macOS zip, the iOS x86_64 simulator, Android armv7, i686 and x86_64, and Windows i686.

- The release text says so: "The Windows builds are built using MSVC on all architectures and GNU on x64" ([upstream](https://github.com/gfx-rs/wgpu-native/releases/tag/v29.0.1.1), [fork](https://github.com/dvoyni/wgpu-native/releases/tag/v29.0.1.1-cog.3)).
- The Linux builds run in a `manylinux_2_28` container ([fork cd.yml](https://github.com/dvoyni/wgpu-native/blob/v29.0.1.1-cog.3/.github/workflows/cd.yml#L236-L297)). The `.so` asks for at most `GLIBC_2.28`, and needs `libgcc_s.so.1` for unwinding.
- The Android builds link at API 21 with NDK r29 ([fork cd.yml](https://github.com/dvoyni/wgpu-native/blob/v29.0.1.1-cog.3/.github/workflows/cd.yml#L36), [L156](https://github.com/dvoyni/wgpu-native/blob/v29.0.1.1-cog.3/.github/workflows/cd.yml#L156)).
- The Windows headers in the zips have CRLF line ends. They are otherwise the same as the others.
- The debug zips are four to five times larger. A shipped game would link the release library.

### 1.2 The fork's workflow

The fork's [`cd.yml`](https://github.com/dvoyni/wgpu-native/blob/v29.0.1.1-cog.3/.github/workflows/cd.yml) runs on a `v*` tag or by hand. It has a job per system:

- **ios** on `macos-latest`: `aarch64-apple-ios`, `aarch64-apple-ios-sim`, `x86_64-apple-ios`.
- **android** on `ubuntu-latest` with NDK r29: `i686`, `x86_64`, `aarch64` and `armv7` Android.
- **linux** in `quay.io/pypa/manylinux_2_28_*`: `x86_64-unknown-linux-gnu` and `aarch64-unknown-linux-gnu`, the latter under QEMU.
- **windows** on `windows-latest`: `x86_64-pc-windows-msvc`, `i686-pc-windows-msvc` and `aarch64-pc-windows-msvc` with `+crt-static`, and `x86_64-pc-windows-gnu` on the `stable-gnu` toolchain ([L298-L360](https://github.com/dvoyni/wgpu-native/blob/v29.0.1.1-cog.3/.github/workflows/cd.yml#L298-L360)).
- **macos** on `macos-latest`: `x86_64-apple-darwin` and `aarch64-apple-darwin`.
- **macos-universal**: joins the two macOS builds with `lipo`, the static library included ([L413-L448](https://github.com/dvoyni/wgpu-native/blob/v29.0.1.1-cog.3/.github/workflows/cd.yml#L413-L448)).

Each job runs `make package`, so every zip already carries its static library. The 15 Rust targets are exactly [upstream's](https://github.com/gfx-rs/wgpu-native/blob/v29.0.1.1/.github/workflows/cd.yml). On top of upstream, the fork has [11 commits](https://github.com/dvoyni/wgpu-native/compare/v29.0.1.1...v29.0.1.1-cog.3): a device loss reported instead of aborting, a command buffer released without a submit freed, `wgpuSurfaceUnconfigure` unconfiguring wgpu-core's surface, wgpu 29.0.3 from `dvoyni/wgpu-rs`, and the CD changes above.

### 1.3 Windows: GNU or MSVC

- zig cc targets MinGW by default. `-target x86_64-windows` and `-target aarch64-windows` both define `__MINGW32__`.
- `-target x86_64-windows-msvc` fails on this Mac with `unable to provide libc for target "x86_64-windows...-msvc"`, `info: zig can provide libc for related target x86_64-windows-gnu`. An MSVC build would need Visual C++ and the Windows SDK on a Windows host, as [castholm's SDL package](https://github.com/castholm/SDL/blob/90c9a9dcfa4fb086d5d0f671dfc71d9bf2650352/README.md#L77) also says.
- **An MSVC library with zig's GNU target fails.** Linking `wgpu_native.lib` with `-target x86_64-windows-gnu` stops at four duplicate symbols: `.weak.__divti3.default`, and the same for `__extenddftf2`, `__udivti3` and `__umodti3`. Rust's `compiler_builtins` and zig's compiler-rt both define them. `aarch64-windows-gnu` with the arm64 MSVC library fails the same way.
- zig cc accepts none of `-Wl,--allow-multiple-definition`, `-Wl,/force:multiple`, `-Wl,-z,muldefs` or `-fno-compiler-rt` for COFF.
- After deleting 195 `compiler_builtins` members from a copy of the library, the duplicates went away and the link missed `_fltused` and ``const type_info::`vftable'`` instead. Both come from the MSVC C runtime, which zig does not have.
- So Windows arm64 needs a GNU-style build of wgpu-native that does not exist yet.

### 1.4 Can the fork's CI build what upstream lacks

The only missing library for zig's default ABI is Windows arm64 GNU. The evidence that one more job would build it:

- Rust's [platform support](https://doc.rust-lang.org/nightly/rustc/platform-support.html) lists `aarch64-pc-windows-gnullvm`, "ARM64 MinGW (Windows 10+), LLVM ABI", as Tier 2 with host tools, so `rustup target add` gives its standard library.
- [Its page](https://doc.rust-lang.org/nightly/rustc/platform-support/windows-gnullvm.html) says the target uses the UCRT and LLVM tools. It needs "an LLVM-based C toolchain, for example, llvm-mingw or MSYS2 with CLANG* environment, with static libunwind library available". zig supplies libunwind at our end, as for `x86_64-pc-windows-gnu` below.
- wgpu-native compiles no C for its target. Neither upstream's nor the fork's `Cargo.lock` has the `cc` crate ([upstream](https://github.com/gfx-rs/wgpu-native/blob/v29.0.1.1/Cargo.lock)); `bindgen` runs on the build host only.
- Windows functions come through `windows` 0.62.2 and `windows-link` 0.2.1. The `link!` macro of `windows-link` declares them `kind = "raw-dylib"` ([source](https://github.com/microsoft/windows-rs/blob/aa3011378184e1ea0bdf80217bce87fae1b1d6e3/crates/libs/link/src/lib.rs#L17-L37)), so no MinGW import library is needed. The GNU archive indeed carries import stubs for its DLLs: members such as `user32.dlls…` (472), `kernel32.dlls…` (413) and `opengl32.dlls…` (355).
- GitHub offers `windows-11-arm` runners to public repositories ([runner list](https://docs.github.com/en/actions/reference/runners/github-hosted-runners)). A job could also cross-build on `windows-latest`.
- The Makefile also builds the `cdylib`, which needs a linker such as llvm-mingw's `aarch64-w64-mingw32-clang`.
- Not tried here: Homebrew's Rust 1.100.1 has no standard library for that target, and building wgpu-native means running its dependencies' build scripts.

If Windows arm64 is not built natively, Windows 11 on Arm runs x64 programs under emulation ([Microsoft](https://learn.microsoft.com/en-us/windows/arm/apps-on-arm-x86-emulation)).

### 1.5 Link test results

Each line first linked with no extra flags, to collect the missing symbols. Then it linked with the flags shown.

| `-target` | Extra flags | Missing without them | Result |
|---|---|---|---|
| `aarch64-macos.13.0` | `-F$SDK/System/Library/Frameworks -L$SDK/usr/lib -framework Metal -framework QuartzCore -framework Foundation` | 46: the objc runtime (`_objc_msgSend`, `_class_addMethod`, `_sel_registerName`…), `_MTLCopyAllDevices` from Metal, `_NSKeyValueChangeNewKey` from Foundation | linked and **ran**: `wgpuGetVersion: 0x1D000101 (29.0.1.1)`, `wgpuCreateInstance: ok`, one adapter, `Apple M2 Pro`, backend 5 (Metal) |
| `aarch64-ios.15.0` | `ZIG_LIBC=ios.txt`, `-F$IOS/System/Library/Frameworks -L$IOS/usr/lib`, the same three frameworks | without the libc file, 234: every libSystem symbol, `_malloc` and `_printf` included | linked |
| `aarch64-ios.15.0-simulator` | the same with the simulator SDK and `ios-sim.txt` | as above | linked and **ran** in the iOS 27.2 Simulator: version 29.0.1.1, `Apple iOS simulator GPU`, backend 5 |
| `x86_64-linux-gnu.2.28` | `-lunwind` | 14 `_Unwind_*` | linked; needs `libc.so.6`, `libm.so.6`, `libpthread.so.0`, `libdl.so.2`, at most `GLIBC_2.28` |
| `aarch64-linux-gnu.2.28` | `-lunwind` | the same 14 | linked; same needs |
| `x86_64-windows-gnu` | `-lws2_32 -luserenv -lunwind` | 37: Winsock (`WSAStartup`, `getaddrinfo`, `closesocket`…), `GetUserProfileDirectoryW`, `_Unwind_*` and `_GCC_specific_handler` | linked; imports only system DLLs and the UCRT's `api-ms-win-crt-*` |
| `aarch64-linux-android.29` | `ZIG_LIBC=android-29.txt -L$SR/usr/lib/aarch64-linux-android/29 -landroid -lunwind`, and `-shared -fPIC` or `-dynamic` | `ANativeWindow_setBuffersGeometry` and 14 `_Unwind_*` | linked as a shared library and as an executable; needs `libandroid.so`, `libc.so`, `libm.so`, `libdl.so` |

`wgpu_allfuncs.c` linked on all seven of these targets with the same flags, and ran on macOS: `228 functions, version 0x1D000101`.

Notes on the flags:

- **Apple.** The shared library of the same release links QuartzCore, Metal, Foundation, CoreFoundation, libobjc and libiconv (`otool -L`). For the static library zig needs only Metal and Foundation; CoreFoundation and libobjc come through Foundation. Upstream's own example links CoreFoundation, QuartzCore and Metal ([CMake](https://github.com/gfx-rs/wgpu-native/blob/v29.0.1.1/examples/framework/CMakeLists.txt#L15-L23)), which leaves `_NSKeyValueChangeNewKey` undefined under zig. QuartzCore adds no symbol at link time: the archive has no `_OBJC_CLASS_$_CAMetalLayer` reference, only `objc2_quartz_core`'s cached class, which objc2 looks up by name at run time. QuartzCore is kept so that the class is loaded when the lookup runs.
- **Linux and Android.** zig turns `-lunwind`, `-lgcc_eh` and `-lgcc_s` into its own LLVM libunwind, built from source and linked statically ([`src/target.zig`](https://codeberg.org/ziglang/zig/src/tag/0.17.1/src/target.zig#L388-L408)). With `-lgcc_s` the Linux output still needs no `libgcc_s.so.1`. zig adds `libc`, `libm`, `libdl` and `libpthread` itself.
- **Linux glibc.** Without a version, zig 0.17.1 assumes glibc 2.31 and the output asks for `GLIBC_2.30`. `.2.28` matches wgpu-native.
- **Windows.** Every other DLL the library calls comes from the import stubs it carries (1.4). So only `ws2_32` and `userenv` are named. zig ships their import libraries with MinGW-w64.
- **Unwinding.** `_GCC_specific_handler` is libgcc's SEH personality routine, which Rust's `x86_64-pc-windows-gnu` uses. zig's libunwind resolved it. Whether a Rust panic unwinds correctly through it was not tested.
- **The MinGW library has no compiler-rt clash.** No duplicate symbols appeared on Linux, macOS, iOS, Android or Windows GNU.

Commands, macOS and iOS:

```sh
zig cc -target aarch64-macos.13.0 -F$SDK/System/Library/Frameworks -L$SDK/usr/lib \
  -I$W/include wgpu_version.c $W/lib/libwgpu_native.a \
  -framework Metal -framework QuartzCore -framework Foundation -o wgpu-macos

zig libc -target aarch64-ios > ios.txt
ZIG_LIBC=ios.txt zig cc -target aarch64-ios.15.0 -F$IOS/System/Library/Frameworks -L$IOS/usr/lib \
  -I$W/include wgpu_version.c $W/lib/libwgpu_native.a \
  -framework Metal -framework QuartzCore -framework Foundation -o wgpu-ios

zig libc -target aarch64-ios-simulator > ios-sim.txt
ZIG_LIBC=ios-sim.txt zig cc -target aarch64-ios.15.0-simulator -F$SIM/System/Library/Frameworks \
  -L$SIM/usr/lib -I$W/include wgpu_version.c $W/lib/libwgpu_native.a \
  -framework Metal -framework QuartzCore -framework Foundation -o wgpu-ios-sim
xcrun simctl spawn <udid> ./wgpu-ios-sim    # a temporary iPhone 18 Pro device, deleted afterwards
```

Linux, Windows and Android:

```sh
zig cc -target x86_64-linux-gnu.2.28 -I$W/include wgpu_version.c $W/lib/libwgpu_native.a -lunwind -o wgpu-linux
zig cc -target x86_64-windows-gnu -I$W/include wgpu_version.c $W/lib/libwgpu_native.a \
  -lws2_32 -luserenv -lunwind -o wgpu-win.exe
ZIG_LIBC=android-29.txt zig cc -target aarch64-linux-android.29 -shared -fPIC \
  -L$SR/usr/lib/aarch64-linux-android/29 -I$W/include wgpu_version.c $W/lib/libwgpu_native.a \
  -landroid -lunwind -o libwgputest.so
```

**Size.** A static link keeps only what is reached. Built with `-O2 -s`, the test is 2.8 MB on macOS, against a 6.9 MB dylib, and 3.3 MB on Linux, against a 9.3 MB `.so`. The Windows test is 10.6 MB, against a 13.9 MB DLL. A real engine reaches more of wgpu-native than this test.

## 2. What each target needs beyond zig

### 2.1 macOS

- **No SDK for plain C.** zig ships macOS libc headers (`lib/libc/include/any-darwin-any`, the objc runtime headers included) and a `libSystem.tbd` stub (`lib/libc/darwin`). A C file using `printf`, `pthread` and `dlopen` linked for `aarch64-macos` and `x86_64-macos` with no SDK.
- **The SDK for frameworks.** `#include <CoreFoundation/CoreFoundation.h>` is not found without it, and `-framework` fails with `unable to find system framework ... searched paths: none`.
- **With `-target` given, zig does not use the SDK:**

  | Flags with `-target aarch64-macos` | Frameworks found |
  |---|---|
  | none | no |
  | `--sysroot $SDK` | no |
  | `-isysroot $SDK` | no |
  | `-F$SDK/System/Library/Frameworks -L$SDK/usr/lib` | yes |
  | `--sysroot $SDK -F/System/Library/Frameworks -L/usr/lib` | yes |
  | no `-target` (native) | yes |

  Only a native target makes zig run `xcrun --show-sdk-path` and add the framework paths ([`NativePaths.zig`](https://codeberg.org/ziglang/zig/src/tag/0.17.1/lib/std/zig/system/NativePaths.zig#L118), [`darwin.zig`](https://codeberg.org/ziglang/zig/src/tag/0.17.1/lib/std/zig/system/darwin.zig#L33-L60)). castholm's SDL build asks for the same three paths for a non-native macOS target ([README](https://github.com/castholm/SDL/blob/90c9a9dcfa4fb086d5d0f671dfc71d9bf2650352/README.md#L96-L104)).
- **`-iframework` for headers.** Framework headers found through `-F` are not system headers. The Objective-C probe gave 121 deprecation warnings from the SDK until `-iframework` was added.
- **Deployment target.** Without a version, zig 0.17.1 writes `minos 15.0`. `-target aarch64-macos.13.0` writes 13.0, the Go engine's minimum. wgpu-native's macOS builds target 10.13.

### 2.2 iOS

- **No iOS libc in zig.** `stdio.h` is not found without the SDK. With `-isystem $IOS/usr/include` it compiles, but every libSystem symbol stays undefined.
- **Why.** Unless a libc installation is set, zig links its own `libSystem.tbd` ([`Compilation.zig`](https://codeberg.org/ziglang/zig/src/tag/0.17.1/src/Compilation.zig#L2427-L2462)), and that stub lists only macOS and Mac Catalyst. `-L$IOS/usr/lib` does not change this. The macOS links also used zig's stub, current version 1359, not the SDK's 1359.40.3.
- **The fix is a libc file.** On a Mac, `zig libc -target aarch64-ios` finds the iPhoneOS SDK through `xcrun` and prints `include_dir`, `sys_include_dir`, `crt_dir` and `darwin_sdk_dir`. zig cc takes the file as `ZIG_LIBC`; zig build takes it from `Compile.setLibCFile` or `--libc`. Frameworks and libobjc still need `-F` and `-L`.
- **UIKit headers.** Xcode 27.2's `UIKit/UIKitDefines.h` includes `UIUtilities/UIDefines.h`, which lives in `System/Library/SubFrameworks`. Apple's clang adds that folder with `-internal-iframework`; zig does not, so a build passes `-iframework $IOS/System/Library/SubFrameworks`.
- **Deployment target.** Without a version, zig writes `minos 18.0`. `aarch64-ios.15.0` writes 15.0.
- **arm64e stubs.** In Xcode 27.2's SDKs most `.tbd` documents list only `arm64e`, not `arm64`. zig 0.17.1 matches `arm64e` entries for `aarch64` on purpose ([`Dylib.zig`](https://codeberg.org/ziglang/zig/src/tag/0.17.1/src/link/MachO/Dylib.zig#L698-L719)), so this SDK links. An older zig may not.
- **Tier 3.** [Zig 0.17.0's support table](https://ziglang.org/download/0.17.0/release-notes.html#Support-Table) puts `aarch64-ios` in Tier 3, without libc and without CI. `aarch64-macos`, `aarch64-linux`, `x86_64-windows`, `aarch64-windows` and `wasm32-wasi` are Tier 2, and `x86_64-linux` Tier 1. [Tier 3](https://ziglang.org/download/0.17.0/release-notes.html#Tier-System) means only that the compiler, through LLVM, and the linker produce output.

### 2.3 Apple's SDK from another system

zig's Mach-O linker runs on any host, so a copied SDK would technically work. The [Xcode and Apple SDKs Agreement](https://www.apple.com/legal/sla/docs/xcode.pdf) (EA2002, 06/08/2026) forbids it:

- "Use of Apple Software ... is authorized only for execution on an Apple-branded product running macOS" (the important note on page 1).
- §2.2.A allows installing "a reasonable number of copies of the Apple Software on Apple-branded computers".
- §2.7 says the grants do not permit you "to install, use or run the Apple Software or Apple Services on any non-Apple-branded computer or device".

castholm's SDL package refuses macOS cross-builds from Windows and Linux for this reason ([README](https://github.com/castholm/SDL/blob/90c9a9dcfa4fb086d5d0f671dfc71d9bf2650352/README.md#L94)). The libc file for iOS also comes from `xcrun`, which is a Mac tool.

### 2.4 Android's NDK

- **No Bionic in zig.** zig ships no Android libc. It needs the NDK sysroot:
  - the headers, `sysroot/usr/include` (22 MB in r27c);
  - one API level's start files and stub libraries, `sysroot/usr/lib/aarch64-linux-android/29`, with `crtbegin_dynamic.o`, `crtbegin_so.o`, `crtend_*.o`, `libc.so`, `libm.so`, `libdl.so`, `libandroid.so`, `liblog.so`, `libvulkan.so` and others (1 MB).
- **What zig replaces.** The NDK's clang, lld, libc++ and libunwind are not used. The whole NDK is 2.4 GB.
- **No usable `zig libc` for Android.** `zig libc -target aarch64-linux-android` printed the macOS SDK's paths. The libc file was written by hand:

  ```
  include_dir=$SR/usr/include
  sys_include_dir=$SR/usr/include/aarch64-linux-android
  cc_dir=$SR/usr/lib/aarch64-linux-android/29
  crt_dir=$SR/usr/lib/aarch64-linux-android/29
  msvc_lib_dir=
  kernel32_lib_dir=
  darwin_sdk_dir=
  ```

  zig 0.17 renamed `gcc_dir` to `cc_dir` and made it required on Linux targets. Its notes say Android users "will likely want to set `cc_dir` to the same path as `crt_dir`" ([zig libc](https://ziglang.org/download/0.17.0/release-notes.html#zig-libc)). A missing `cc_dir` or `kernel32_lib_dir` fails with `ParseError`. zig knows Android's start-file names ([`LibCInstallation.zig`](https://codeberg.org/ziglang/zig/src/tag/0.17.1/lib/std/zig/LibCInstallation.zig#L747-L762)).
- **`-L` for other libraries.** The libc file serves libc, libm and libdl only. `-landroid` without `-L` fails with `unable to find dynamic system library "android" ... searched paths: none`.
- **Static unless told.** zig cc linked an executable `-static` against `crtbegin_static.o` unless it got `-dynamic` or linked a shared library. The game is a shared library (`-shared -fPIC`), so this matters only for test executables.
- **16 KB pages.** zig's output aligns LOAD segments to 64 KiB (`2**16`), and RELRO fills its own segment. Google Play asks apps targeting API 35 to support 16 KB pages, refusing updates that do not from February 1, 2027, and checks for LOAD alignment of at least `2**14` ([Android](https://developer.android.com/guide/practices/page-sizes)).

### 2.5 Linux: X11, Wayland and xkbcommon

zig ships glibc headers and Linux kernel headers: `linux/input.h` and `dlfcn.h` were found. `X11/Xlib.h`, `wayland-client.h` and `xkbcommon/xkbcommon.h` were not found for `x86_64-linux-gnu`. Code that loads those libraries at run time still needs their headers to compile. There are two ways:

- **Vendor them**, as [castholm/SDL_linux_deps](https://github.com/castholm/SDL_linux_deps) does for SDL. Its [`vendor.sh`](https://github.com/castholm/SDL_linux_deps/blob/86b2445cce38b014efeebcb0f3752aff623602fc/vendor.sh#L158-L200) copies pinned headers from libX11, xorgproto, libxkbcommon and wayland. It writes `wayland-version.h` from its template, and commits `wayland-scanner client-header` and `private-code` output for each protocol XML. It also records each library's soname, such as `libX11.so.6` and `libxkbcommon.so.0`.
- **Build `wayland-scanner` for the host** at build time from [allyourcodebase/wayland](https://github.com/allyourcodebase/wayland/blob/28cfee8ed8a9c030e3c9e7c2a21f993b8eed3e6b/README.md), which needs Zig 0.17.0.

No `.so` is needed at link time for libraries loaded with `dlopen`.

### 2.6 Windows

zig ships MinGW-w64's headers, CRT and import libraries. 0.17 distributes commit `31bd54ab` ([notes](https://ziglang.org/download/0.17.0/release-notes.html#MinGW-w64)). The Windows test needed nothing else. Its imports are system DLLs only: `KERNEL32`, `USERENV`, `WS2_32`, `gdi32`, `user32`, `ntdll`, `oleaut32`, `opengl32`, `setupapi`, `combase`, `rpcrt4`, `bcryptprimitives`, and the UCRT's `api-ms-win-*` sets, which Windows 10 and later include. D3D12, DXGI and Vulkan are loaded at run time and are not imported.

### 2.7 The web

architecture.md asks the first web build to confirm there are no WASI imports. A probe calling `malloc`, `free`, `memcpy`, `strlen`, `sinf` and `sqrtf`, with one import of our own:

```sh
zig cc -target wasm32-wasi -O2 -s -mexec-model=reactor webprobe.c -o webprobe.wasm
```

- It imports only `{"module":"cog","name":"log"}` and exports `memory`, `_initialize` and `run`. Stripped, it is 10 KB.
- It ran under Node: `cog.log: ran`, `run(1000) = -28.736…`.
- A function calling `printf` imports `fd_close`, `fd_fdstat_get`, `fd_seek` and `fd_write` from `wasi_snapshot_preview1`.
- So the plan holds for this probe: no file or console calls, no WASI imports.

## 3. Languages besides C

### 3.1 Objective-C

`zig cc` compiles `.m` files with its Clang 22 frontend ([zig cc](https://ziglang.org/download/0.17.0/release-notes.html#zig-cc)). zig build knows the language too: `std.Build.Module.CSourceLanguage` has `objective_c` and `objective_cpp`. The probe declared a class with a `copy` property, built a string, called a block, and touched the UI framework: `[NSApplication class]` on macOS and `[[UIDevice currentDevice] systemName]` on iOS.

```sh
zig cc -target aarch64-macos -fobjc-arc -iframework $SDK/System/Library/Frameworks \
  -F$SDK/System/Library/Frameworks -L$SDK/usr/lib probe.m -framework Foundation -framework AppKit -o probe-macos
ZIG_LIBC=ios-sim.txt zig cc -target aarch64-ios-simulator -fobjc-arc \
  -iframework $SIM/System/Library/Frameworks -iframework $SIM/System/Library/SubFrameworks \
  -F$SIM/System/Library/Frameworks -L$SIM/usr/lib probe.m -framework Foundation -framework UIKit -o probe-ios-sim
```

- macOS printed `hello from Objective-C`, `block got 42`, `NSApplication class: found`.
- The Simulator printed the same with `UIDevice: iOS`.
- The device build (`aarch64-ios`, `ios.txt`) linked.

Objective-C needs the Apple SDK's framework headers, so it builds on a Mac. That costs nothing extra, since Apple targets build on a Mac anyway.

### 3.2 Android: what NativeActivity and JNI from C cannot do

The Go engine's NativeActivity subclass, [`HostActivity.java`](https://github.com/dvoyni/cog/blob/6986f91c/plugins/host/redist/android/lib/HostActivity.java), held a hidden `EditText` for the soft keyboard, an insets listener, `openURL`, rotation reports, `onTrimMemory` and `requestOrientations` ([host's design](https://github.com/dvoyni/cog/blob/6986f91c/plugins/host/docs/design.md#android-the-java-class)). For the three asked about:

| Need | From C over JNI, with no Java class | Why |
|---|---|---|
| Typed text from the soft keyboard | **no** | An IME types into the focused View's `InputConnection`. `View.onCreateInputConnection` "returns null, since it doesn't support input methods" by default ([View.java](https://android.googlesource.com/platform/frameworks/base/+/1cdfff555f4a21f71ccc978290e2e212e2f8b168/core/java/android/view/View.java#17463)). NativeActivity's `NativeContentView` overrides nothing ([NativeActivity.java](https://android.googlesource.com/platform/frameworks/base/+/1cdfff555f4a21f71ccc978290e2e212e2f8b168/core/java/android/app/NativeActivity.java#113)). `ANativeActivity_showSoftInput` only calls `InputMethodManager.showSoftInput` on that view ([NDK header](https://android.googlesource.com/platform/frameworks/native/+/4f463a6b1de9198963dc6aff74154a504ba3f8f6/include/android/native_activity.h#301), [Java side](https://android.googlesource.com/platform/frameworks/base/+/1cdfff555f4a21f71ccc978290e2e212e2f8b168/core/java/android/app/NativeActivity.java#329)). The Go engine found that it "types nothing" ([design](https://github.com/dvoyni/cog/blob/6986f91c/plugins/host/docs/design.md#android-the-on-screen-keyboard-and-typing)). Google's GameTextInput has the app write a Java `InputEnabledTextView extends View` that overrides `onCreateInputConnection` ([docs](https://developer.android.com/games/agdk/add-support-for-text-input)). |
| Window insets: reading them | yes, by polling | `View.getRootWindowInsets()` (API 23) and `WindowInsets.getInsets(int)` (API 30) are framework methods C can call; levels from `platforms/android-35/data/api-versions.xml`. "Don't access the Android UI toolkit from outside the UI thread" ([threads](https://developer.android.com/guide/components/processes-and-threads)), so the polling belongs in NativeActivity's callbacks, which run on that thread. |
| Window insets: being told when they change | **no** | `View.OnApplyWindowInsetsListener` is an interface, so a listener is a class. JNI's `RegisterNatives` binds methods a class already declares `native`. Android does not implement `DefineClass`: "Android does not use Java bytecodes or class files" ([JNI tips](https://developer.android.com/ndk/guides/jni-tips)). NativeActivity's own `onContentRectChanged` reports the content view's rectangle only ([NativeActivity.java](https://android.googlesource.com/platform/frameworks/base/+/1cdfff555f4a21f71ccc978290e2e212e2f8b168/core/java/android/app/NativeActivity.java#301)). Apps targeting API 35 are drawn edge to edge and "must handle insets" ([Android 15](https://developer.android.com/about/versions/15/behavior-changes-15#edge-to-edge)). |
| Opening a URL | yes | `new Intent(Intent.ACTION_VIEW, Uri.parse(url))` and `Activity.startActivity` are framework classes and methods. `FindClass` on an attached native thread uses the system class loader, which "does not know about your application's classes" but finds the framework's ([JNI tips](https://developer.android.com/ndk/guides/jni-tips)). Not run on a device here. |

So cog's Android platform code needs Java for text input and for inset changes. It does not need Java for URLs.

GameActivity is not a way around this. It is itself a Java class in an AAR, "a derived class of `AppCompatActivity`", shipped with "a JAR file for Java code" ([GameActivity](https://developer.android.com/games/agdk/game-activity)).

`InMemoryDexClassLoader` (API 26) loads classes from a dex buffer at run time ([reference](https://developer.android.com/reference/dalvik/system/InMemoryDexClassLoader)). It could carry listener classes inside the game's library while the manifest names the framework's NativeActivity. The dex must still be built once. Not tried.

### 3.3 Does a build need a JDK and d8

- **For the Java class: only when the Java changes.** A Java class reaches the APK as dex. The Go engine committed `classes.dex` beside `HostActivity.java`, rebuilt by `go generate` with `javac --release 11` against `android.jar` API 35 and d8 of build-tools 37.0.0, JDK 25 pinned, and checked by CI ([design](https://github.com/dvoyni/cog/blob/6986f91c/plugins/host/docs/design.md#android-the-java-class)). With the dex committed, a game's machine never compiles Java.
- **How small that step is.** A probe subclass of NativeActivity with an anonymous insets listener compiled with Unity's JDK 17 and d8 36.0.0 into a 2,032-byte `classes.dex`, in about 1.5 s. The listener became its own class, `ProbeActivity$1`.

  ```sh
  javac --release 11 -classpath $ANDROID_SDK/platforms/android-35/android.jar -d classes ProbeActivity.java
  d8 --release --min-api 29 --lib $ANDROID_SDK/platforms/android-35/android.jar --output dex classes/**/*.class
  ```

- **For the APK: yes, as cogship packed it.** cogship used `aapt2` and `zipalign`, which are native programs, and `apksigner` and `keytool`, which run on Java ([cogship](https://github.com/dvoyni/cog/blob/6986f91c/libs/plugin/cmd/cogship/README.md#building-an-android-apk)). In build-tools 36.0.0, `apksigner` and `d8` are shell scripts that run `apksigner.jar` and `d8.jar`. So packing an APK needs a JDK or JRE unless cog signs APKs itself. That belongs to "Shipping a game", which the map has not decided.

## 4. Zig itself

### 4.1 Which version to pin

| Release | Date |
|---|---|
| 0.14.0 | 2025-03-05 |
| 0.15.1 | 2025-08-19 |
| 0.15.2 | 2025-10-11 |
| 0.16.0 | 2026-04-13 |
| 0.17.0 | 2026-10-01 |
| 0.17.1 | 2026-11-02 |

Dates are from [ziglang.org/download/index.json](https://ziglang.org/download/index.json); master is `0.18.0-dev.1708`. The project [moved from GitHub to Codeberg](https://ziglang.org/news/migrating-from-github-to-codeberg/), so tags after 0.15.2 are on [Codeberg](https://codeberg.org/ziglang/zig) only. 0.17.1 has no notes of its own: the index points it at 0.17.0's. It holds [209 commits over 0.17.0](https://codeberg.org/ziglang/zig/compare/0.17.0...0.17.1), among them reading the Darwin SDK version and fetching pending lazy dependencies.

- **Pin 0.17.1 exactly.** It is the newest release and the one installed here. Every experiment above used it.
- **The ecosystem is there.** castholm's SDL needs 0.17.0 (`minimum_zig_version`), as do allyourcodebase's wayland and libxkbcommon. allyourcodebase's zlib has already moved its main branch to 0.18.0-dev.
- **The pin needs enforcing.** `build.zig.zon`'s `minimum_zig_version` "is currently advisory only; the compiler does not yet do anything with this version" ([build.zig.zon.md](https://codeberg.org/ziglang/zig/src/tag/0.17.1/doc/build.zig.zon.md)). A comptime check in build.zig works; with the version set to 0.16.0 it stopped the build with `error: this build needs Zig 0.16.0, found 0.17.1`:

  ```zig
  const builtin = @import("builtin");
  comptime {
      const want = std.SemanticVersion{ .major = 0, .minor = 17, .patch = 1 };
      if (builtin.zig_version.order(want) != .eq)
          @compileError(std.fmt.comptimePrint("this build needs Zig {f}, found {f}", .{ want, builtin.zig_version }));
  }
  ```

  CI would install the same version, for example with [`mlugg/setup-zig`](https://github.com/mlugg/setup-zig).
- **Editor support.** 0.17.0's split of build.zig into its own process "prevents the ZLS project from working with 0.17.0" ([Build Server Protocol](https://ziglang.org/download/0.17.0/release-notes.html#Build-Server-Protocol)). That affects editing build.zig, not cog's C.

### 4.2 How much build.zig and build.zig.zon change

| Release | build.zig API | build.zig.zon and fetching |
|---|---|---|
| [0.14.0](https://ziglang.org/download/0.14.0/release-notes.html#Creating-Artifacts-from-Existing-Modules) | `addExecutable` and friends take a `root_module` made by `b.createModule`; the old fields are deprecated; `addLibrary` added | [new hash format](https://ziglang.org/download/0.14.0/release-notes.html#New-Package-Hash-Format): `name` must be a bare identifier, a `fingerprint` field identifies the package |
| [0.15.1](https://ziglang.org/download/0.15.1/release-notes.html#Removed-Deprecated-Implicit-Root-Module) | the deprecated `root_source_file`, `target` and `optimize` fields of `addExecutable` are removed, so 0.13-style build.zig fails | none |
| [0.16.0](https://ziglang.org/download/0.16.0/release-notes.html#IO-as-an-Interface) | all I/O in std takes an `Io` instance | [packages fetched into `zig-pkg/`](https://ziglang.org/download/0.16.0/release-notes.html#Fetch-Packages-Into-Project-Local-Directory) beside build.zig, the global cache keeping `.tar.gz` copies; packages without `fingerprint`, or with a string `name`, fail; legacy hashes removed; [`--fork=<path>`](https://ziglang.org/download/0.16.0/release-notes.html#Ability-to-Override-Packages-Locally) overrides a package |
| [0.17.0](https://ziglang.org/download/0.17.0/release-notes.html#Build-System) | build.zig runs in a [separate configurer process](https://ziglang.org/download/0.17.0/release-notes.html#Separate-the-Maker-Process-from-the-Configurer-Process); `b.build_root` → `b.root`; `addFileArg`, `addOutputFileArg` and five more → `…Arg2`; `findProgram` split; cache reworked; build runner override removed | [package management moved from the compiler into the build system](https://ziglang.org/download/0.17.0/release-notes.html#Package-Management); `--pkg-path` and `ZIG_LOCAL_PKG_DIR`; `zig fetch` fetches globally unless `--save`; [`dependencyLazy`](https://ziglang.org/download/0.17.0/release-notes.html#Lazy-Dependency-Ergonomic-Enhancements); libc files: `gcc_dir` → `cc_dir` |

Each of these four minor releases broke build scripts or package manifests. Packages follow: allyourcodebase's zlib took commits for 0.15.2, 0.16.0-dev and 0.18.0-dev within a year ([history](https://github.com/allyourcodebase/zlib/commits/main)). [Zig's roadmap](https://ziglang.org/download/0.17.0/release-notes.html#Roadmap) still lists completing the build system, "in particular Package Management", before 1.0. cog should expect a build.zig migration with each zig upgrade, and upgrade on purpose.

### 4.3 C libraries as Zig packages

**From source.** [allyourcodebase/zlib](https://github.com/allyourcodebase/zlib/blob/0042c0a6a4f069a2a4347e2b473d7e3dcdd4c08d/build.zig) is the usual shape:

- its [`build.zig.zon`](https://github.com/allyourcodebase/zlib/blob/0042c0a6a4f069a2a4347e2b473d7e3dcdd4c08d/build.zig.zon) names upstream's release tarball as a dependency, by `url` and `hash`;
- its build.zig takes `b.dependency("zlib", .{})`, makes `b.addLibrary(.{ .linkage = .static, .root_module = b.createModule(.{ .target, .optimize, .link_libc = true }) })`, adds `root_module.addCSourceFiles(.{ .root = upstream.path(""), .files = …, .flags = … })`, and installs its headers with `installHeadersDirectory`;
- a consumer writes `exe.root_module.linkLibrary(b.dependency("zlib", .{ .target = target, .optimize = optimize }).artifact("z"))`, which also adds the installed headers.

miniaudio, stb_vorbis and stb_image are single files. They can be vendored in cog's tree, or taken the same way from pinned upstream tarballs.

**Prebuilt wgpu-native, tried.**

- `zig fetch` takes a release zip as a package. Fetching `https://github.com/dvoyni/wgpu-native/releases/download/v29.0.1.1-cog.3/wgpu-macos-aarch64-release.zip` gave `N-V-__8AAINLfQLAW92igQtn6L5aQUiZx2YJCXQSRXDhGxJy`, the same hash as fetching the local copy. "N-V" marks a package with no `build.zig.zon`.
- The first `zig fetch` took 54 s of CPU, as 0.17 builds its package manager from source on first use.
- A test project declared five such zips as lazy dependencies:

  ```zig
  .wgpu_macos_aarch64 = .{
      .url = "https://github.com/dvoyni/wgpu-native/releases/download/v29.0.1.1-cog.3/wgpu-macos-aarch64-release.zip",
      .hash = "N-V-__8AAINLfQLAW92igQtn6L5aQUiZx2YJCXQSRXDhGxJy",
      .lazy = true,
  },
  // and wgpu_linux_x86_64, wgpu_ios_aarch64_simulator, wgpu_android_aarch64, wgpu_windows_x86_64_gnu
  ```

- Its build.zig picks the zip for the target and links it:

  ```zig
  const wgpu = try b.dependencyLazy(dep_name, .{});
  const mod = b.createModule(.{ .target = target, .optimize = optimize, .link_libc = true });
  mod.addCSourceFile(.{ .file = b.path("main.c") });
  mod.addIncludePath(wgpu.path("include"));
  mod.addObjectFile(wgpu.path("lib/libwgpu_native.a"));
  // Apple: addSystemFrameworkPath / addLibraryPath from -Dsdk, linkFramework("Metal"), …
  // Linux and Android: linkSystemLibrary("unwind"); Windows: ws2_32, userenv, unwind
  const exe = b.addExecutable(.{ .name = "wgpu-version", .root_module = mod });
  if (libc_file) |p| exe.setLibCFile(.{ .cwd_relative = p }); // iOS and Android
  ```

- Results:
  - `zig build` for the host fetched only the macOS zip into `zig-pkg/`, and the program ran.
  - `-Dtarget=x86_64-linux-gnu.2.28`, `x86_64-windows-gnu`, `aarch64-ios-simulator` (with `-Dsdk` and `-Dlibc`) and `aarch64-linux-android.29` (with the sysroot and the libc file) each logged `info: fetching lazy dependency N-V-…` for its own zip only, and each produced its executable.
- So a game fetching cog would download only its target's wgpu-native.

## What this changes in architecture.md and the map

- **Windows ABI** says Build assumes a GNU wgpu-native "from memory". One exists for x86_64. None exists for arm64, upstream or fork. This needs a decision: build `aarch64-pc-windows-gnullvm` in the fork's CI, ship x64 to Windows on Arm under emulation, or leave Windows arm64 out of v0.1.0.
- **Cross-compiled** says all targets build from one machine, with Apple as the exception. More precisely: one Mac builds all six. Another system builds four, since Apple's licence keeps its SDK on Apple hardware. Android needs the NDK's sysroot beside zig. iOS needs a libc file that `zig libc` writes on a Mac.
- **Statically linked** holds. Each test output depends on system libraries alone. zig adds its own libunwind on Linux, Windows and Android, so no `libgcc_s` or MinGW DLL ships.
- **No Rust toolchain** holds for every target but Windows arm64.
- **Platform code**, Android: NativeActivity alone cannot take typed text or report inset changes, so cog's Android code needs a Java class. This answers part of [Platform code beyond C](https://github.com/dvoyni/cog/issues/1434). A committed dex keeps the JDK and d8 out of a game's build. APK signing with `apksigner` still needs Java, which bears on "Shipping a game".
- **Platform code**, Apple: Objective-C compiles with zig cc and needs nothing a Mac build does not already have.
- **Web libc** holds for a probe: no WASI imports without file or console calls.
- **New decisions:**
  - the Zig version and how it is enforced (0.17.1, checked in build.zig and CI);
  - minimum OS versions per target, since zig's defaults are macOS 15.0, iOS 18.0 and glibc 2.31, while wgpu-native's Linux build needs glibc 2.28, and the Go engine used macOS 13.0 and Android API 29;
  - how a developer provides Apple SDK paths and the NDK sysroot to build.zig.

## Open questions

1. Windows arm64: which of the three options above.
2. The Linux, Windows, Android and iOS device builds were linked, not run. A first run on each should create an instance and enumerate adapters. On Windows it should also check that a Rust panic unwinds through zig's libunwind (`_GCC_specific_handler`).
3. Android insets: whether polling `getRootWindowInsets()` from NativeActivity's main-thread callbacks sees the soft keyboard at all under edge-to-edge (API 35 and later), or whether only a listener does. The Go engine used a listener. Untested here, as there was no device.
4. Whether cog may keep the NDK sysroot subset (about 23 MB) in its tree, under the NDK's licence, or whether each developer installs an NDK.
5. Whether Windows x86_64 should also use a `gnullvm` build for symmetry with arm64. Upstream builds `x86_64-pc-windows-gnu`, which links fine.
6. Whether cog targets Intel Macs. Upstream has `macos-x86_64`, and the fork a universal zip. zig's Mach-O linker reading a fat `.a` was not tested.
7. Signing: macOS notarization and iOS code signing of zig-linked binaries were not tried. zig signed its arm64 outputs ad hoc (`flags=0x20002(adhoc,linker-signed)`), which the Simulator accepted.
