# Shipping SDL3 and wgpu-native beside a desktop game on Windows, Linux and macOS

Research for [cog#1219](https://github.com/dvoyni/cog/issues/1219), on the map [cog#1175](https://github.com/dvoyni/cog/issues/1175). Gathered 2026-12-05.

The question: how do SDL3 and wgpu-native ship beside a desktop cog game on Windows, Linux and macOS, so that the SDL3 binding's `Load(path)` and the wgpu-native backend find them? That means where each build comes from, how a game pins a version and checks it at `Load`, where the files lie beside the executable or inside a macOS `.app`, how the system's loader treats them, how a macOS `.app` carrying them is signed and notarized, and how other Go games lay this out.

This file reports facts. It does not design the plugins or the build: that is [cog#1222](https://github.com/dvoyni/cog/issues/1222).

## Sources and versions

| Source | Version | Role |
|---|---|---|
| `libsdl-org/SDL` | [`release-3.4.22`](https://github.com/libsdl-org/SDL/releases/tag/release-3.4.22) (2026-12-01), the newest SDL3 release | release assets, `docs/`, CMake options, the Xcode project, the release workflow |
| `gfx-rs/wgpu-native` | [v29.0.1.1](https://github.com/gfx-rs/wgpu-native/releases/tag/v29.0.1.1) (2026-06-23), the newest release | `wgpuGetVersion`, `.github/workflows/cd.yml`, the release assets |
| `ebitengine/purego` | v0.11.0, the version cog's `go.mod` requires | `Dlopen` on Linux and macOS |
| Go | 1.27.4, `$GOROOT/src` | `os.Executable`, `syscall.LoadLibrary`, the linker's Mach-O signing |
| Steam Runtime | sniper `3.0.20261021.266025` (public stable) and `3.0.20261110.268881` (container runtime beta); steamrt4 `4.0.20261110.268882` | package manifests on [repo.steampowered.com](https://repo.steampowered.com/); the [Steam Linux Runtime guide for game developers](https://gitlab.steamos.cloud/steamrt/steam-runtime-tools/-/blob/main/docs/slr-for-game-developers.md) |
| Distributions | Launchpad API (Ubuntu), sources.debian.org API (Debian), mdapi.fedoraproject.org (Fedora), read 2026-12-05 | which releases carry SDL3, and their glibc |
| Apple | [Placing content in a bundle](https://developer.apple.com/documentation/bundleresources/placing-content-in-a-bundle), [Creating distribution-signed code for macOS](https://developer.apple.com/documentation/xcode/creating-distribution-signed-code-for-the-mac), [Notarizing macOS software before distribution](https://developer.apple.com/documentation/security/notarizing-macos-software-before-distribution), [Customizing the notarization workflow](https://developer.apple.com/documentation/security/customizing-the-notarization-workflow), [Hardened Runtime](https://developer.apple.com/documentation/security/hardened-runtime), [Disable Library Validation entitlement](https://developer.apple.com/documentation/bundleresources/entitlements/com.apple.security.cs.disable-library-validation); dyld's `dlopen(3)` at [`dyld-1378`](https://github.com/apple-oss-distributions/dyld/blob/dyld-1378/doc/man/man3/dlopen.3) | bundle layout, signing, notarization, dyld's search |
| Microsoft | [Dynamic-link library search order](https://learn.microsoft.com/en-us/windows/win32/dlls/dynamic-link-library-search-order), [Determine which DLLs to redistribute](https://learn.microsoft.com/en-us/cpp/windows/determining-which-dlls-to-redistribute), [Smart App Control](https://learn.microsoft.com/en-us/windows/apps/develop/smart-app-control/overview), [Sign your app for Smart App Control](https://learn.microsoft.com/en-us/windows/apps/develop/smart-app-control/code-signing-for-smart-app-control) | the loader, the Visual C++ runtime, signing |
| Linux | [`dlopen(3)`](https://man7.org/linux/man-pages/man3/dlopen.3.html) | the loader's search |
| Precedent | [Ebitengine install](https://ebitengine.org/en/documents/install.html) and [Steam](https://ebitengine.org/en/documents/steam.html) docs; `Zyko0/go-sdl3` [`0cfbcf5`](https://github.com/Zyko0/go-sdl3/tree/0cfbcf583c36ccfa7b04e6a49f0fc50868251428); `gen2brain/raylib-go` [`6cc63e3`](https://github.com/gen2brain/raylib-go/tree/6cc63e3d20ff10bdd7268dae94fc6ede2f35abca); cog's `plugins/storefrontsteam` | how Go games lay native libraries out |
| cog | `main` at [`0bb5f97`](https://github.com/dvoyni/cog/tree/0bb5f97d99025dbd53dc1f88b14cdc0678bccfdb) | `go.mod`, `plugins/storefrontsteam` |

Citation prefixes:

- `S:` is `https://github.com/libsdl-org/SDL/blob/release-3.4.22/`
- `N:` is `https://github.com/gfx-rs/wgpu-native/blob/v29.0.1.1/`
- `P:` is `https://github.com/ebitengine/purego/blob/v0.11.0/`
- `Z:` is `https://github.com/Zyko0/go-sdl3/blob/0cfbcf583c36ccfa7b04e6a49f0fc50868251428/`
- `C:` is `https://github.com/dvoyni/cog/blob/0bb5f97d99025dbd53dc1f88b14cdc0678bccfdb/`
- `GO:` is `$GOROOT/src/` of Go 1.27.4

How it was checked. SDL's `SDL3-3.4.22-win32-x64.zip`, `…-win32-arm64.zip` and `SDL3-3.4.22.dmg` were downloaded. The `.dmg` was unpacked on Windows by a script that reads its UDIF block table and inflates the zlib blocks; the Mach-O files in it were found by their universal-binary header. Mach-O install names, dependencies, deployment targets and `LC_RPATH`s were read with `llvm-objdump --macho`, and code signatures by a script reading the signature blob's code directory (its flags and team identifier). PE imports were read with `objdump -p` and `llvm-readobj --coff-imports`, and the Authenticode certificate table with `llvm-readobj --file-headers`. wgpu-native's macOS, Linux and Windows x64 MSVC release zips were read the same way. The Steam Runtime's package lists are the `*.manifest.dpkg` files beside each image. Nothing was run on Linux or macOS for this note; the runs cited are the [SDL3 and wgpu-native spike's](https://github.com/dvoyni/cog/issues/1181).

wgpu-native's assets per target, their sizes, glibc floor and Windows imports were already read in [wgpu-native-purego.md, *Artifacts*](../../../gfx/docs/research/wgpu-native-purego.md#artifacts), and are not repeated here.

## Answer in short

1. **SDL3's builds.**
   - **Windows:** the release ships `SDL3.dll` alone for x64 (2.9 MB) and arm64 (2.8 MB). It imports only Windows' own DLLs, no Visual C++ runtime.
   - **macOS:** the `.dmg` holds `SDL3.xcframework`, whose `macos-arm64_x86_64` slice is a universal `SDL3.framework` (about 5.2 MB of code). Its install name is `@rpath/SDL3.framework/Versions/A/SDL3`, its floor macOS 10.13 on x64 and 11.0 on arm64, and it is signed ad hoc, with no team.
   - **Linux:** SDL publishes no binary. Four sources exist:
     - a build of our own in the Steam Runtime's sniper SDK container (glibc 2.31; this is how go-sdl3 builds the `.so` the spike used);
     - one in the newer steamrt4 SDK (glibc 2.41);
     - the Steam Runtime's own `libSDL3.so.0` (3.4.20 in both sniper and steamrt4, but only when Steam launches the game in that runtime);
     - distribution packages. These are too thin to rely on: Ubuntu from 25.04 (none in 24.04 LTS), Debian 13 (3.2.10), and Fedora from 42 onward, all with glibc 2.41 or newer.
   - **What it needs on Linux:** SDL links only glibc and opens the rest with `dlopen` by soname:
     - X11 needs `libX11.so.6`;
     - Wayland needs `libwayland-client.so.0`, `libwayland-egl.so.1`, `libwayland-cursor.so.0` and `libxkbcommon.so.0`;
     - `libdecor-0.so.0` (window decorations on GNOME) and the X extensions are optional.
   - wgpu-native's Linux library needs glibc 2.28 and `libgcc_s.so.1`, and opens `libvulkan.so.1` at run time.
2. **Pinning.**
   - **At build time:** a game pins SDL by its release tag and wgpu-native by our fork's tag. GitHub records a SHA-256 digest for every release asset, so the build can check each download.
   - **At `Load`, SDL:** `SDL_GetVersion()` answers `major*1000000 + minor*1000 + micro` (3.4.22 is `3004022`). SDL3 is backward compatible across minor and micro versions, so the check is "major 3 and at least the version the binding was written against", not equality. A player's `SDL3_DYNAMIC_API` can swap in another SDL, which the same check covers.
   - **At `Load`, wgpu-native:** `wgpuGetVersion()` packs the first four numeric parts of the release tag into the bytes of a `uint32` (v29.0.1.1 is `0x1D000101`). The check is equality. A fork tag with a suffix such as `-cog.1` would encode as 0 in that part, so our fork's tags must stay four numbers.
3. **Finding them.**
   - **Windows and Linux:** the libraries lie beside the executable. `Load` is given `filepath.Join(filepath.Dir(exe), name)`, `exe` being `os.Executable()` with symlinks resolved, as `storefrontsteam` already does. With a full path, neither loader searches for the library itself.
     - On Windows, the library's own dependencies are still searched by name: the executable's folder first, then the system. So an app-local `vcruntime140.dll` beside the executable serves the MSVC build of wgpu-native, whose dependency it is.
     - On Linux, SDL's and wgpu-native's dependencies are system sonames, so no `$ORIGIN` rpath is needed.
   - **macOS:** `SDL3.framework` and `libwgpu_native.dylib` go in `Contents/Frameworks/`, and `Load` is given `<exe dir>/../Frameworks/SDL3.framework/SDL3` and `<exe dir>/../Frameworks/libwgpu_native.dylib`.
     - dyld does not search for a full path. A program signed with entitlements may use only full paths.
     - The install names stay as shipped, since nothing links against these libraries, and a Go binary that opens them with purego needs no `LC_RPATH`.
     - The framework is already universal. wgpu-native ships per architecture, so its two dylibs are joined with `lipo`, as are the `amd64` and `arm64` Go binaries.
4. **Signing.**
   - **macOS:** a notarized `.app` signs every piece with a Developer ID Application identity and a secure timestamp, from the inside out: the framework, the dylib, then the app with the hardened runtime on.
     - SDL's framework (ad hoc), wgpu-native's dylib (ad hoc, linker-signed) and the Go binary (the Go linker signs `darwin/arm64` ad hoc) are all re-signed.
     - Re-signing them under the game's own team also satisfies the hardened runtime's library validation, so no `disable-library-validation` entitlement is needed.
     - The app is zipped with `ditto`, submitted with `xcrun notarytool submit --wait`, and stapled.
   - **Windows:** signing does not gate loading by default. Smart App Control, where it is on, blocks unknown unsigned binaries, and `SDL3.dll` and `wgpu_native.dll` as released carry no Authenticode signature, so a game signing its executable signs them too.
5. **Precedent.**
   - Ebitengine ships no native library on the desktop: it is pure Go and opens only the OS's own libraries. Its Steam guide builds a `.app` with `lipo` and notarizes it.
   - `Zyko0/go-sdl3` and `gen2brain/raylib-go` embed their shared libraries in the Go binary and write them to a temporary folder to load. go-sdl3 also offers loading by a path. Its Linux `.so` is built in the Steam Runtime sniper SDK container.
   - cog's own `storefrontsteam` looks beside the executable, then by name. Inside a macOS `.app` that is `Contents/MacOS/`, where Apple places helper tools, not dylibs.

## 1. SDL3's builds

### Windows and macOS

`release-3.4.22`'s assets, as read:

| Asset | What it holds | Architectures | Floor and dependencies | Signature |
|---|---|---|---|---|
| `SDL3-3.4.22-win32-x64.zip` (1.2 MB) | `SDL3.dll` 2,876,416 bytes, `README.md`, `INSTALL.md`, `LICENSE.txt` | x64 | Imports `KERNEL32`, `USER32`, `GDI32`, `ADVAPI32`, `SHELL32`, `ole32`, `OLEAUT32`, `IMM32`, `WINMM`, `VERSION`, `SETUPAPI`: Windows' own DLLs, no `VCRUNTIME140.dll` or UCRT | none (certificate table empty) |
| `SDL3-3.4.22-win32-arm64.zip` (1.1 MB) | `SDL3.dll` 2,831,872 bytes | arm64 | the same imports | none |
| `SDL3-3.4.22.dmg` (28.6 MB) | `SDL3.xcframework` with macOS, iOS and tvOS slices, `share/cmake`, docs | macOS slice `macos-arm64_x86_64`: universal | install name `@rpath/SDL3.framework/Versions/A/SDL3`; macOS 10.13 (x64), 11.0 (arm64); links only system frameworks and `/usr/lib` dylibs; its own `LC_RPATH`s are `@executable_path/../Frameworks` and `@loader_path/Frameworks` | ad hoc, identifier `org.libsdl.SDL3`, no team |
| `SDL3-devel-3.4.22-VC.zip`, `…-mingw.zip` | headers, import libraries, the same DLLs, `.pdb` | x86, x64, arm64 (VC); x86, x64 (mingw) | | |

Notes:

- **Windows.** The x64 DLL is built with MSBuild from `VisualC/SDL/SDL.vcxproj`, the arm64 one with CMake and `-DSDL_SHARED=ON -DSDL_STATIC=OFF` (S:build-scripts/release-info.json:59-90). The asset's `INSTALL.md` says to "replace an existing 64-bit SDL3.dll with the one included here", that is, to put it beside the program.
- **macOS.** The `.dmg` is made by `hdiutil create` from `build/SDL3.xcframework` (S:Xcode/SDL/SDL.xcodeproj/project.pbxproj:2883), and the framework by `xcodebuild archive … BUILD_LIBRARY_FOR_DISTRIBUTION=YES` for each platform, joined by `xcodebuild -create-xcframework` (S:Xcode/SDL/SDL.xcodeproj/project.pbxproj:2901). The project sets `DYLIB_INSTALL_NAME_BASE = "@rpath"` and `MACOSX_DEPLOYMENT_TARGET = 10.13` (S:Xcode/SDL/SDL.xcodeproj/project.pbxproj:3164-3166, 3199), and its release workflow has no signing step (S:.github/workflows/release.yml). The ad hoc signature read in the binary matches. SDL's own advice for a shipped Mac program is a `.app` with "the SDL framework into the Contents/Frameworks folder" (S:docs/README-macos.md:127-132). The framework's code is 2.8 MB for x64 and 2.4 MB for arm64; the `.dmg` also carries a dSYM, which a game does not ship.
- **No Linux binary.** The release has none, and SDL's README for Linux covers only building (S:docs/README-linux.md).

### Linux: where a build comes from

| Source | SDL version | glibc floor | X11 and Wayland | Applies when |
|---|---|---|---|---|
| Our own CI, in the sniper SDK container `registry.gitlab.steamos.cloud/steamrt/sniper/sdk` (amd64 and `…/sdk/arm64`) | any tag we pin | 2.31 (sniper's `libc6 2.31-13+deb11u14`, Debian 11) | both, with libdecor: the SDK has `libx11-dev 1.7.2`, `libwayland-dev 1.18.0`, `wayland-protocols 1.20`, `libxkbcommon-dev 1.0.3`, `libdecor-0-dev 0.2.2`, `libegl-dev`, `cmake 3.25.1`, `ninja-build` | always; the `.so` ships with the game |
| Our own CI, in the steamrt4 SDK container | any tag we pin | 2.41 (Debian 13); amd64 and arm64 images exist | the same, newer | always, but excludes Ubuntu 24.04, Debian 12 and older |
| Our own CI, in `manylinux_2_28` (AlmaLinux 8), as wgpu-native builds | any tag we pin | 2.28, as wgpu-native | not checked: whether its packages give Wayland, libdecor and xkbcommon headers new enough | always |
| Steam Runtime 3 "sniper" | `libsdl3-0 3.4.18` (stable), `3.4.20` (beta), at `/usr/lib/x86_64-linux-gnu/libSDL3.so.0` in the container | 2.31 | both; the runtime has `libdecor-0-0 0.2.2`, `libwayland-client0 1.18.0`, `libxkbcommon0 1.0.3`, `libx11-6 1.7.2` | only when Steam launches the game with "Steam Linux Runtime 3.0 (sniper)" chosen in Steamworks |
| Steam Runtime 4 "steamrt4" | `libsdl3-0 3.4.20`, amd64 and arm64 | 2.41 | both; `libdecor-0-0 0.2.2`, `libwayland-client0 1.23.1`, `libxkbcommon0 1.7.0` | only when Steam launches the game with "Steam Linux Runtime 4.0" chosen |
| Ubuntu `libsdl3-0` | 25.04 plucky 3.2.8; 25.10 questing 3.2.20; 26.04 LTS resolute 3.4.2; 26.10 stonking 3.4.14; 27.04 tenacious 3.4.20 (3.4.22 proposed); **none in 24.04 LTS noble** | 2.41, 2.42, 2.43, 2.44 | both | only on those releases, and only if the player installs it |
| Debian `libsdl3-0` | 13 trixie 3.2.10; forky and sid 3.4.22; **none in 12 bookworm** | 2.41 (trixie) | both | the same |
| Fedora `SDL3` | from Fedora 42, whose SDL2 became `sdl2-compat` over SDL3 ([change](https://fedoraproject.org/wiki/Changes/SDL2onSDL3)); 44: 3.4.22, 45: 3.4.18 | 2.41 and newer (44: 2.43, 45: 2.44) | both | the same |

What this means:

- **Distribution packages cannot be the only source.** The two current long-term releases most players run, Ubuntu 24.04 and Debian 12, have no SDL3, and those that do carry versions from 3.2.8 to 3.4.22.
- **The Steam Runtime's SDL serves only Steam launches.** It is recent and kept up to date (3.4.18 to 3.4.20 in November 2026), but a game started outside Steam, or from another store, does not get it. Valve's guide asks games to "avoid bundling libraries with your game if they are also available in the Steam Runtime", to compile in the runtime's SDK container, and to load libraries by "versioned SONAME" such as `libvulkan.so.1` ([SLR guide, *Shared libraries* and *Build environment*](https://gitlab.steamos.cloud/steamrt/steam-runtime-tools/-/blob/main/docs/slr-for-game-developers.md)). It now recommends steamrt4 for new games in one place and sniper in another; the Steamworks default is still scout.
- **A build of our own in the sniper SDK** is what `Zyko0/go-sdl3` does for its Linux `.so` (Z:.github/workflows/build-sdl.yml:38-77, plain `cmake -DSDL_SHARED=ON -DSDL_STATIC=OFF`), and that `.so` (3.4.0) ran the spike on X11 and Wayland under WSLg. Its glibc floor, 2.31, is above wgpu-native's 2.28, so the pair's floor is 2.31: Ubuntu 20.04, Debian 11 and newer.

### What SDL3 opens at run time on Linux

"By default SDL will only link against glibc, the rest of the features will be enabled dynamically at runtime" (S:docs/README-linux.md:4-9). The CMake options that make it so are on by default: `SDL_DEPS_SHARED` (S:CMakeLists.txt:228), `SDL_X11_SHARED` (S:CMakeLists.txt:335), `SDL_WAYLAND_SHARED` (S:CMakeLists.txt:350) and `SDL_WAYLAND_LIBDECOR_SHARED` (S:CMakeLists.txt:352). Each library is then opened by the soname found at build time (S:cmake/sdlchecks.cmake:360-367, 695-703, 747-750).

| Driver | Opened, and needed for the driver to start | Opened if present |
|---|---|---|
| X11 | `libX11.so.6`: the driver starts when libX11's base symbols load (S:src/video/x11/SDL_x11dyn.c:242-249) | `libXext`, `libXcursor`, `libXi`, `libXfixes`, `libXrandr`, `libXss`, `libXtst`, each turning on a feature |
| Wayland | `libwayland-client.so.0`, `libwayland-egl.so.1`, `libwayland-cursor.so.0`, `libxkbcommon.so.0` (S:src/video/wayland/SDL_waylanddyn.c:195-199: "All required symbols loaded, only libdecor is optional") | `libdecor-0.so.0`, unless `SDL_HINT_VIDEO_WAYLAND_ALLOW_LIBDECOR` turns it off (S:src/video/wayland/SDL_waylanddyn.c:89-91); without it a GNOME window has no decorations |

The build needs the development headers of each, with `wayland-client >= 1.18` and `xkbcommon >= 0.5.0` (S:cmake/sdlchecks.cmake:645), and the versions found at build time set which features exist, libdecor's in particular (S:cmake/sdlchecks.cmake:722-756). SDL 3.4 also records these sonames in an ELF `.note.dlopen` section (S:src/video/wayland/SDL_waylanddyn.c:30-70), which packaging tools can read. The game ships none of them: they come from the player's system, or the Steam Runtime's container.

wgpu-native's Linux library needs `libc.so.6`, `libm.so.6`, `libpthread.so.0`, `libdl.so.2`, `libgcc_s.so.1` and `ld-linux-x86-64.so.2` (read from its `DT_NEEDED`), all on every glibc system. It has no `DT_SONAME`, so the file name is the game's to choose. It opens the Vulkan loader, `libvulkan.so.1`, at run time.

The Go executable itself, at `CGO_ENABLED=0` with purego, imports `dlopen`, `dlsym`, `dlerror` and `dlclose` from `libdl.so.2` (P:dlfcn_nocgo_linux.go:11-19), so it is a dynamically linked glibc program and needs no glibc of a particular version beyond what those four symbols need. It does not run on a musl system (*inferred*: musl has no `libdl.so.2` or glibc's loader).

## 2. Pinning

### At build time

- **SDL on Windows and macOS:** the release asset by tag, `https://github.com/libsdl-org/SDL/releases/download/release-<v>/SDL3-<v>-win32-<arch>.zip` and `SDL3-<v>.dmg`, as `Zyko0/go-sdl3`'s workflow fetches it (Z:.github/workflows/build-sdl.yml:28-30). SDL signs only its source archives (`.tar.gz.sig`, `.zip.sig`). GitHub's release API answers a `digest` for every asset, `sha256:274a51d0…f417` for `SDL3-3.4.22-win32-x64.zip`, so a build can record and check one per file.
- **SDL on Linux:** our own build from the `release-<v>` tag in a pinned SDK container image, or the Steam Runtime's, whose version Valve moves.
- **wgpu-native:** our fork's release by tag, with the asset names of upstream's workflow, `wgpu-<os>-<arch>[-msvc|-gnu]-release.zip` (N:.github/workflows/cd.yml). The fork, `dvoyni/wgpu-native`, did not exist on GitHub on 2026-12-05.
- **SDL's versioning.** Since 3.2.0, an even minor and micro is a stable release, and "programs built against SDL 3.2.x should work fine with SDL 3.4.x, but programs built against SDL 3.4.x may not work with 3.2.x"; odd numbers are prereleases, "not guaranteed to be backwards-compatible with each other" (S:docs/README-versions.md:3-44).

### At `Load`

- **SDL.** `int SDL_GetVersion(void)` answers "the version of the linked library", safe "at any time, even before SDL_Init()", since 3.2.0 (S:include/SDL3/SDL_version.h:140-160). Its value is `SDL_VERSIONNUM(major, minor, patch)`, `major*1000000 + minor*1000 + patch` (S:include/SDL3/SDL_version.h:78-79). `SDL_GetRevision()` answers the source revision as a string, for a log line (S:include/SDL3/SDL_version.h:189). Given SDL's compatibility rule, a check that holds for every source above is:
  - major 3;
  - a version at least the one whose functions the binding calls.

  A newer SDL from the Steam Runtime or a distribution passes. `Load` already resolves every symbol ([cog#1184](https://github.com/dvoyni/cog/issues/1184)), so an older SDL lacking one fails there too; the version check names the cause.
- **SDL can be replaced under the game.** SDL's dynamic API lets a player point `SDL3_DYNAMIC_API` at another `libSDL3.so.0` and have the shipped SDL forward every call to it (S:docs/README-dynapi.md:68). This exists so a newer SDL can serve an old game. The version check at `Load` sees the replacing library's version.
- **wgpu-native.** `uint32_t wgpuGetVersion(void)` (N:ffi/wgpu.h:1496) "take[s] the string of WGPU_NATIVE_VERSION, strip[s] any leading v's, split[s] on dots, and map[s] the first 4 parts to the bytes of an uint32, consuming MSB first" (N:src/logging.rs:5-25); a part that does not parse as a number counts as 0. The release workflow sets `WGPU_NATIVE_VERSION` from the pushed tag (N:.github/workflows/cd.yml:58-59, 180-181, 235-236, 299-300). So:
  - v29.0.1.1 answers `0x1D000101`;
  - a build without the variable answers 0;
  - a tag such as `v29.0.1.1-cog.1` answers `0x1D000100`;
  - a fifth part is dropped.

  The binding is written against one release's `webgpu.h` and `wgpu.h`, so the check is equality. For the answer to tell our fork's builds apart, the fork's tags stay four numbers.

## 3. Finding them

### The paths

`os.Executable` "returns the path name for the executable that started the current process … If a symlink was used to start the process, depending on the operating system, the result might be the symlink or the path it pointed to. If a stable result is needed, path/filepath.EvalSymlinks might help" (GO:os/executable.go:7-17). `storefrontsteam` already resolves it with `filepath.EvalSymlinks`, looks beside the result, and falls back to the bare name (C:plugins/storefrontsteam/library.go:10-31).

| System | Layout | Paths for `Load` |
|---|---|---|
| Windows | `MyGame\mygame.exe`, `SDL3.dll`, `wgpu_native.dll`, and `vcruntime140.dll` when the MSVC wgpu-native is used and the Visual C++ Redistributable may be missing | `<exe dir>\SDL3.dll`, `<exe dir>\wgpu_native.dll` |
| Linux | `MyGame/mygame`, `libSDL3.so.0`, `libwgpu_native.so` | `<exe dir>/libSDL3.so.0`, `<exe dir>/libwgpu_native.so` |
| macOS | `MyGame.app/Contents/`: `Info.plist`, `MacOS/mygame`, `Frameworks/SDL3.framework/`, `Frameworks/libwgpu_native.dylib`, `Resources/` | `<exe dir>/../Frameworks/SDL3.framework/SDL3`, `<exe dir>/../Frameworks/libwgpu_native.dylib` |

### Windows

- **The loader.** purego's `Dlopen` "is not available on Windows"; it points to `LoadLibrary`, `LoadLibraryEx` and `NewLazyDLL` in `golang.org/x/sys/windows` (P:dlfcn.go:28-39). Go's `syscall.LoadLibrary` calls `LoadLibraryW` (GO:syscall/zsyscall_windows.go:915-925), which `storefrontsteam` uses.
- **A full path is not searched.** "You can control the specific location from which any given DLL is loaded by specifying a full path." But "if a DLL has dependencies, then the system searches for the dependent DLLs as if they were loaded by using only their module names. That's true even if the first DLL was loaded by specifying a full path" ([search order](https://learn.microsoft.com/en-us/windows/win32/dlls/dynamic-link-library-search-order)).
- **The standard order for an unpackaged app,** with safe DLL search mode on, as it is by default:
  1. DLL redirection, API sets, side-by-side manifests, the loaded-module list and the known DLLs;
  2. "the folder from which the application loaded";
  3. the system folders;
  4. the current folder;
  5. `PATH`.

  `LoadLibraryEx` with `LOAD_WITH_ALTERED_SEARCH_PATH` and a full path searches the loaded DLL's folder in place of the application's. Its `LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR` flag adds the DLL's folder "only for dependencies of the DLL to be loaded" (same page).
- **What each DLL depends on.**
  - `SDL3.dll` depends only on system DLLs, all found in the system folder.
  - The MSVC `wgpu_native.dll` also imports `VCRUNTIME140.dll` and the UCRT's `api-ms-win-crt-*` sets. The UCRT "is a system component in Windows 10 and later". `vcruntime140.dll` comes from the Visual C++ Redistributable, which Microsoft recommends installing centrally, though "you may use these libraries for local deployment, by installing them in the same directory as your application" ([which DLLs to redistribute](https://learn.microsoft.com/en-us/cpp/windows/determining-which-dlls-to-redistribute)).
  - So a `vcruntime140.dll` beside the executable is found as a dependency, through step 2.
  - x64 has a GNU build without that import. arm64 has only MSVC (see [wgpu-native-purego.md](../../../gfx/docs/research/wgpu-native-purego.md#artifacts)).
- **Go itself** needs Windows 10 or newer (Go's [minimum requirements](https://go.dev/wiki/MinimumRequirements)), so the UCRT is always present.

### Linux

- **purego's `Dlopen`** calls the system's `dlopen` (P:dlfcn.go:28-46). "If path contains a slash ("/"), then it is interpreted as a (relative or absolute) pathname" and nothing is searched.
- **A bare name searches,** in order:
  1. the `DT_RPATH` of "the shared library or executable from which dlopen() is called", unless it also has a `DT_RUNPATH`;
  2. `LD_LIBRARY_PATH`;
  3. that object's `DT_RUNPATH`;
  4. `/etc/ld.so.cache`;
  5. `/lib` and `/usr/lib` ([dlopen(3)](https://man7.org/linux/man-pages/man3/dlopen.3.html)).

  With purego at `CGO_ENABLED=0` the caller is the Go executable, which carries no rpath.
- **No `$ORIGIN` is needed.** `$ORIGIN` only matters for a library's own dependencies loaded through its rpath. SDL's dependencies are opened by soname from the system (section 1), and wgpu-native's are glibc and `libgcc_s`. Neither library needs anything shipped beside it.
- **Steam's runtime.**
  - Inside a Steam Linux Runtime container, a bare `libSDL3.so.0` finds the runtime's copy through `ld.so.cache`.
  - A full path beside the executable loads the game's own copy instead, which Valve's guide discourages for libraries the runtime has.
  - The guide asks for the versioned soname, `libSDL3.so.0`, never `libSDL3.so` or `libSDL3.so.0.4.20` ([SLR guide, *Shared libraries*](https://gitlab.steamos.cloud/steamrt/steam-runtime-tools/-/blob/main/docs/slr-for-game-developers.md)).
  - wgpu-native is not in any runtime, so it always lies beside the executable.

### macOS

- **Where code goes.** Apple's table places "framework, dynamic library" in `Contents/Frameworks/` and "main executable" and "help app, helper tool" in `Contents/MacOS/`, and warns that "if you put content in the wrong location, you may encounter hard-to-debug code signing and distribution problems … incorrectly placed code might work during day-to-day development, but might cause problems during notarization" ([Placing content in a bundle](https://developer.apple.com/documentation/bundleresources/placing-content-in-a-bundle)). SDL says the same of its framework (S:docs/README-macos.md:131-132).
- **The framework's shape.** A macOS framework holds `Versions/A/`, a `Versions/Current -> A` symlink and root symlinks through `Versions/Current`. "The framework's root must contain only the `Versions` directory and symlinks … Doing so causes code-signing problems" (same page). It is copied with `ditto`, "because `ditto` preserves symlinks, which are critical to the structure of Mac frameworks" ([Creating distribution-signed code](https://developer.apple.com/documentation/xcode/creating-distribution-signed-code-for-the-mac)). The macOS slice of SDL's xcframework is such a framework.
- **dyld does not search a full path.** "In general, dyld does not search for dylibs. Dylibs are specified via a full path." For a path with a slash that is no framework path, dyld looks in `DYLD_LIBRARY_PATH` with the leaf name, if set, then tries the path as given. A framework path is tried as given after `DYLD_FRAMEWORK_PATH`. And: "If the main executable is a set[ug]id binary or codesigned with entitlements, then all environment variables are ignored, and only a full path can be used" (dyld's [`dlopen(3)`](https://github.com/apple-oss-distributions/dyld/blob/dyld-1378/doc/man/man3/dlopen.3), *SEARCHING*). Under the hardened runtime, `DYLD_` variables are read only with the "Allow DYLD environment variables" entitlement ([entitlement](https://developer.apple.com/documentation/bundleresources/entitlements/com.apple.security.cs.allow-dyld-environment-variables)).
- **So the path given to `Load` is absolute,** built from `os.Executable()`:
  - SDL: `<exe dir>/../Frameworks/SDL3.framework/SDL3`, the root symlink to `Versions/Current/SDL3`, or `Versions/A/SDL3` directly;
  - wgpu-native: `<exe dir>/../Frameworks/libwgpu_native.dylib`.

  purego's `Dlopen` on macOS calls `dlopen` in `libSystem.B.dylib` (P:dlfcn_darwin.go:16-20).
- **Install names and rpaths need no change.**
  - An install name is how other images that link against a library name it. SDL's (`@rpath/SDL3.framework/Versions/A/SDL3`) and wgpu-native's (`@rpath/libwgpu_native.dylib`) are both `@rpath`-relative, and neither library links against the other or against anything outside the system.
  - The Go executable links against neither. It opens them by full path, so it needs no `LC_RPATH`. (*Inferred* from the load commands read; the spike ran `Spike.app` with the libraries passed by path.)
- **Universal binaries.**
  - SDL's macOS framework is already universal: x86_64 and arm64.
  - wgpu-native ships `wgpu-macos-x86_64-release.zip` and `wgpu-macos-aarch64-release.zip` separately, with floors 10.13 and 11.0. They are joined with `lipo -create` into one `libwgpu_native.dylib`.
  - The Go executable is built for `amd64` and `arm64` and joined the same way, as Ebitengine's guide does ([Steam](https://ebitengine.org/en/documents/steam.html)).
  - The app's floor is Go's: Go 1.27, which cog's `go.mod` names, "requires macOS 13 Ventura or later" ([Go 1.27 release notes](https://go.dev/doc/go1.27)). That is above SDL's and wgpu-native's floors, so `LSMinimumSystemVersion` is 13.0.
- **Why an `.app`.** The spike found that a bare binary run from a terminal opens behind the active app, and every acquire answers Occluded, while the same binary in a minimal `Spike.app` started with `open` presents normally ([spike](https://github.com/dvoyni/cog/issues/1181), [pacing](https://github.com/dvoyni/cog/issues/1199)).

## 4. Signing

### macOS

What notarization asks ([Notarizing macOS software](https://developer.apple.com/documentation/security/notarizing-macos-software-before-distribution)):

- "Enable code-signing for all of the executables you distribute";
- "Use a 'Developer ID' application … certificate … (Don't use a Mac Distribution, ad hoc, Apple Developer, or local development certificate.)";
- "Enable the Hardened Runtime capability for your app and command line targets";
- "Include a secure timestamp";
- no `com.apple.security.get-task-allow`;
- linked against the macOS 10.9 SDK or later.

"Beginning in macOS 10.15, all software built after June 1, 2019, and distributed with Developer ID must be notarized."

What each piece carries today:

| Piece | Signature as shipped | Re-signed for a notarized `.app` |
|---|---|---|
| `SDL3.framework` (from the `.dmg`) | ad hoc, identifier `org.libsdl.SDL3`, no team | yes |
| `libwgpu_native.dylib` (from the release zip) | ad hoc and linker-signed (code-directory flags `0x20002`), no team | yes, after `lipo` |
| the Go executable | `darwin/arm64` only: the Go linker signs ad hoc (`NeedCodeSign` is darwin and arm64, GO:cmd/link/internal/ld/lib.go:302-304; GO:cmd/link/internal/ld/macho.go:1514-1596); `amd64` unsigned | yes, after `lipo`, as the bundle's main executable |

How, per Apple's guide for products built outside Xcode ([Creating distribution-signed code](https://developer.apple.com/documentation/xcode/creating-distribution-signed-code-for-the-mac)):

1. **Inside out.** "Sign code from the inside out. That is, if component A depends on component B, sign B before you sign A." Here: `SDL3.framework`, `libwgpu_native.dylib`, then the `.app`.
2. **Each with Developer ID and a timestamp.** `codesign -s "Developer ID Application" -f --timestamp`, adding `-o runtime` for a main executable, "If you're signing a main executable for Developer ID distribution, add the `-o runtime` option to enable the Hardened Runtime." `-f` replaces the existing ad hoc signature. "Don't apply entitlements to library code."
3. **Never `--deep`.** "Don't pass the `--deep` option to `codesign` when you sign code."
4. **Zip and submit.** "Because you can't upload the `.app` bundle directly to the notary service, you'll need to create a compressed archive containing the app": `ditto -c -k --keepParent MyGame.app MyGame.zip`, then `xcrun notarytool submit MyGame.zip --keychain-profile … --wait` ([Customizing the notarization workflow](https://developer.apple.com/documentation/security/customizing-the-notarization-workflow)). "The notary service generates a ticket for the top-level file that you specify, as well as for each nested file." The ticket is then stapled to the app with `xcrun stapler staple`. A `.dmg` or flat package can be notarized in place of a zip.

Library validation:

- "The Hardened Runtime enables library validation by default. This security-hardening feature prevents a program from loading frameworks, plug-ins, or libraries unless they're either signed by Apple or signed with the same Team ID as the main executable" ([Disable Library Validation](https://developer.apple.com/documentation/bundleresources/entitlements/com.apple.security.cs.disable-library-validation)).
- SDL's and wgpu-native's ad hoc signatures carry no team, so a hardened app could not load them as shipped. Re-signed with the game's Developer ID, as step 2 does anyway, they carry its team and load.
- The entitlement that disables the check is not needed, and Apple warns that "Gatekeeper runs extra security checks on programs that have it disabled".

Other entitlements:

- "Shared libraries, frameworks, and in-process plug-ins inherit the entitlements of their host executable" ([Hardened Runtime](https://developer.apple.com/documentation/security/hardened-runtime)).
- Neither the Go runtime nor purego writes code at run time: purego's callbacks are a fixed table of assembled trampolines (P:zcallback_arm64.s, P:zcallback_amd64.s). So *inferred*: the game needs neither `allow-jit` nor `allow-unsigned-executable-memory`.
- What SDL and wgpu-native need under the hardened runtime was not tested; neither documents an entitlement.

### Windows

- **Loading is not gated by a signature** in Windows' default configuration: nothing in the DLL search order depends on one ([search order](https://learn.microsoft.com/en-us/windows/win32/dlls/dynamic-link-library-search-order)).
- **Neither DLL is signed.** `SDL3.dll` (x64 and arm64) and `wgpu_native.dll` (x64 MSVC) as released have an empty Authenticode certificate table.
- **Smart App Control,** on Windows 11 where it is in enforcement mode, "allows apps and binaries to run only if they're likely to be safe … unknown, unsigned code are blocked by default". A binary the service cannot judge may still run "if it is signed with a certificate issued by a certificate authority (CA) within the Trusted Root Program" ([Smart App Control](https://learn.microsoft.com/en-us/windows/apps/develop/smart-app-control/overview)). Microsoft names Artifact Signing (formerly Trusted Signing) and `signtool` as ways to sign ([signing for Smart App Control](https://learn.microsoft.com/en-us/windows/apps/develop/smart-app-control/code-signing-for-smart-app-control)).
- So a game that signs its executable signs `SDL3.dll` and `wgpu_native.dll` with the same certificate. Whether Smart App Control judges a DLL loaded by `LoadLibrary` the same way as an executable was not tested here.

## 5. Precedent

| Project | Native libraries on the desktop | Where they lie | How they are loaded |
|---|---|---|---|
| Ebitengine v2.10 | none of its own: "desktop builds (Windows, macOS, Linux, and FreeBSD) use pure Go. No C compiler or development headers are required"; on Linux it loads the system's `libX11` and `libGL` ([install](https://ebitengine.org/en/documents/install.html)) | Steamworks' DLL is "separately download[ed] and include[d]"; on macOS a `.app` with `Contents/MacOS/<binary>`, `Contents/Resources/icon.icns` and an `Info.plist` with `LSMinimumSystemVersion`; the binary is a `lipo` of `amd64` and `arm64`, notarized with the `notarize` Go library, zipped with `ditto -c -k --keepParent` ([Steam](https://ebitengine.org/en/documents/steam.html)) | the OS's libraries by name |
| `Zyko0/go-sdl3` | SDL3 for Windows, Linux and macOS, amd64 and arm64 | embedded in the Go module, gzipped, per OS and architecture | `binsdl.Load()` writes the library to a temporary folder and loads it from there, removing it at `Unload` (Z:bin/binsdl/library_notjs.go); or `sdl.LoadLibrary(sdl.Path())`, `SDL3.dll`, `libSDL3.so.0` or `libSDL3.dylib` "if the library is installed or if the location is known (e.g: same folder)" (Z:README.md). Windows' DLL is the release asset, Linux's is built in the sniper SDK container, macOS's is a CMake-built `libSDL3.dylib` per architecture, not the framework (Z:.github/workflows/build-sdl.yml) |
| `gen2brain/raylib-go` | raylib, at `CGO_ENABLED=0` through purego | embedded for Linux, macOS and Windows on amd64 and arm64; the `extlib` tag loads the system's instead ([README](https://github.com/gen2brain/raylib-go/blob/6cc63e3d20ff10bdd7268dae94fc6ede2f35abca/README.md#purego-without-cgo)) | unpacked to a temporary folder; on Linux and macOS the file is removed after loading, on Windows when the library is closed ([embed_unix.go](https://github.com/gen2brain/raylib-go/blob/6cc63e3d20ff10bdd7268dae94fc6ede2f35abca/raylib/embed_unix.go), [embed_windows.go](https://github.com/gen2brain/raylib-go/blob/6cc63e3d20ff10bdd7268dae94fc6ede2f35abca/raylib/embed_windows.go)) |
| cog's `storefrontsteam` | Steamworks' `steam_api64.dll`, `libsteam_api.so`, `libsteam_api.dylib`, kept in `redist/` for a game's build to copy (C:plugins/storefrontsteam/doc.go:6-9) | beside the executable | the executable's folder, symlinks resolved, then the bare name; `syscall.LoadLibrary` on Windows, `purego.Dlopen(path, RTLD_NOW\|RTLD_GLOBAL)` elsewhere (C:plugins/storefrontsteam/library.go:10-31, C:plugins/storefrontsteam/library_windows.go, C:plugins/storefrontsteam/library_unix.go) |

What the precedent shows, for the design to weigh:

- **Beside the executable, then by name** is the layout cog already uses, and matches Windows' and Linux's loaders.
- **Inside a macOS `.app`, "beside the executable" is `Contents/MacOS/`,** which Apple's table reserves for the main executable and helper tools. Dylibs and frameworks go in `Contents/Frameworks/`. That applies to `storefrontsteam`'s `libsteam_api.dylib` as much as to SDL and wgpu-native.
- **Embedding and unpacking to a temporary folder** spares the game a layout, but *inferred*:
  - it writes code to disk at every start;
  - on macOS the unpacked library carries whatever signature it was embedded with, so it would have to be signed with the game's team before embedding to pass library validation;
  - the notary service would see it only as data inside the executable.

  Neither project documents notarizing it.

## Gaps

- **Our fork's releases do not exist yet.** `dvoyni/wgpu-native` answered 404 on 2026-12-05. Its asset names, tags and whether its tags stay four numbers (for `wgpuGetVersion`) are assumed from upstream's `cd.yml`.
- **SDL built in `manylinux_2_28` was not tried.** Whether AlmaLinux 8's packages give Wayland, libdecor and xkbcommon headers new enough for SDL 3.4, to bring SDL's floor down to wgpu-native's 2.28, is unknown. The sniper SDK is known to work, at 2.31.
- **Which Linux SDL to prefer under Steam is a design choice.**
  - Valve asks games not to bundle a library the runtime has, so a Steam build might try `libSDL3.so.0` by name first.
  - A build for other stores must ship its own.
  - Whether one binary does both (by name first, beside the executable second, or the reverse), and how a game's `Config` says so, is for [cog#1222](https://github.com/dvoyni/cog/issues/1222).
- **Development runs.**
  - `go run`, `go test` and a binary run from the source tree have no `.app` and no libraries beside them.
  - Where `Load` looks then (a `Config` path, an environment variable, the bare name with `DYLD_LIBRARY_PATH` or `LD_LIBRARY_PATH`) is not settled here.
  - On macOS a binary signed with entitlements ignores those variables, but a development binary is not.
- **Hardened runtime with SDL and wgpu-native was not run.** No signed, notarized `.app` was built for this note. That neither library needs an entitlement, and that the Go binary needs none, is *inferred*.
- **Signing and notarizing off a Mac** was not researched. `codesign` and `stapler` are macOS tools. Apple offers the notary service over a web API ([Customizing the notarization workflow](https://developer.apple.com/documentation/security/customizing-the-notarization-workflow)), and `llvm-lipo` can join binaries elsewhere. Whether a CI without a Mac can sign is open.
- **Smart App Control and DLLs.** Whether an unsigned DLL loaded by a signed executable is blocked in enforcement mode was not tested.
- **The Visual C++ runtime on Windows.**
  - The MSVC wgpu-native needs `vcruntime140.dll`. A game can ship it app-local, require the Redistributable, use the x64 GNU build, or have our fork's CI link the C runtime statically.
  - Static linking is *inferred* to be possible with Rust's `crt-static` target feature, and was not tried.
  - Arm64 has no GNU build.
