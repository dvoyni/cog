# PROTOTYPE: a Go c-archive under SDL3 with a wgpu-native surface on iOS

This is throwaway code for [iOS spike: SDL3 and wgpu-native from a Go c-archive on a device](https://github.com/dvoyni/cog/issues/1182), under the map [cog without gogpu](https://github.com/dvoyni/cog/issues/1175). It lives only on the branch `prototype/ios-sdl3-wgpu-native`, which starts from `prototype/sdl3-wgpu-native-windows`.

**It ran on the iOS Simulator, not on a device.** No device was connected, and nothing on this Mac could sign for one (see *Prerequisites*). The Simulator is arm64 and runs on the Mac's GPU through Metal. The Go, purego, SDL and wgpu-native code paths are the device's, with the same Apple arm64 ABI. Frame pacing and Metal's background rules are not the device's.

**The answer.** A Go c-archive runs under SDL3 on iOS. Its export is the function `SDL_RunApp` calls as the app's main, and it runs on the main thread. It opens a window with `SDL_WINDOW_METAL`, makes a Metal view and layer, and clears and presents a wgpu-native surface on Metal from a Go loop that polls with `SDL_PollEvent`. The app was sent to the background twice and brought back, and presenting resumed both times. There were no errors. The Go polling loop worked as it is: neither main callbacks nor `SDL_SetiOSAnimationCallback` was needed.

## What the program does

- `app/main.c` is the app's `main`: `return SDL_RunApp(argc, argv, SpikeMain, NULL);`.
- `main.go` (`//go:build ios`) is built as a c-archive. It exports `SpikeMain`, which:
  - finds every SDL3 and wgpu-native function with `purego.Dlsym(purego.RTLD_DEFAULT, name)` and registers it with `purego.RegisterFunc`;
  - opens one window, makes an `SDL_MetalView` and its `CAMetalLayer`, and makes a wgpu-native surface from the layer (`WGPUSurfaceSourceMetalLayer`);
  - requests an adapter and a device, configures the surface (BGRA8Unorm, Fifo), and adds an event watch;
  - loops forever: it drains `SDL_PollEvent`, then clears and presents. The colour changes each second: red, green, blue, yellow, magenta, cyan.
- It logs to stdout, which `simctl launch --console-pty` captures:
  - once a second: the beats, the frames, and the acquire and present statuses;
  - every window event, and every lifecycle event the watch sees, with its thread.
- From `WILL_ENTER_BACKGROUND` to `DID_ENTER_FOREGROUND` it stops drawing and sleeps 16 ms a beat, as Apple asks of a Metal app. With `SPIKE_KEEP_DRAWING=1` in its environment it keeps drawing instead.
- cgo is used only for the export and for the thread ids (`pthread_threadid_np`, `pthread_main_np`).

## Prerequisites found

| | Found |
|---|---|
| Mac | Apple M2 Pro, macOS 26.6.2 |
| Xcode | `xcodebuild -version`: Xcode 27.2, build 27B52. iPhoneOS27.2 and iPhoneSimulator27.2 SDKs. Go 1.27.4, purego v0.11.0 |
| Device | `xcrun devicectl list devices`: `No devices found.` |
| Signing | `security find-identity -v -p codesigning`: `0 valid identities found`. No `~/Library/MobileDevice/Provisioning Profiles` and no `~/Library/Developer/Xcode/UserData/Provisioning Profiles` |
| Simulator | `xcrun simctl list runtimes`: no runtime at all, so no Simulator either |

The iOS 27.2 Simulator runtime (24B8117, 8.32 GB) was downloaded with `xcodebuild -downloadPlatform iOS`, a component of Xcode. No account, certificate, profile or system setting was created or changed. A Simulator was created and booted:

```
xcrun simctl create "cog-spike iPhone 17" com.apple.CoreSimulator.SimDeviceType.iPhone-17 com.apple.CoreSimulator.SimRuntime.iOS-27-2
xcrun simctl boot <udid> && xcrun simctl bootstatus <udid> -b
```

## Artifacts

- SDL3: `SDL3-3.4.22.dmg` from `release-3.4.22`, mounted with `hdiutil attach -nobrowse -readonly`, and `SDL3.xcframework` copied out. The app uses the slices `ios-arm64_x86_64-simulator` and `ios-arm64`.
- wgpu-native v29.0.1.1: `wgpu-ios-aarch64-simulator-release.zip` and `wgpu-ios-aarch64-release.zip`. The app uses `lib/libwgpu_native.a`. The simulator dylib targets iOS 14.0, and its install name is still the CI runner's path.

## Build, link and sign

`build.sh <sim|device> <SDL3.xcframework> <wgpu-native dir> <out dir> [forceload|plain|stripped]` does it all. These are its steps, for the Simulator:

```sh
sysroot=$(xcrun --sdk iphonesimulator --show-sdk-path)
clang=$(xcrun --sdk iphonesimulator --find clang)
triple=arm64-apple-ios15.0-simulator          # device: arm64-apple-ios15.0 with the iphoneos SDK

# 1. The Go c-archive (also writes libspike.h)
GOOS=ios GOARCH=arm64 CGO_ENABLED=1 \
  CC="$clang -isysroot $sysroot -target $triple" \
  CGO_CFLAGS="-isysroot $sysroot -target $triple" CGO_LDFLAGS="-isysroot $sysroot -target $triple" \
  go build -buildmode=c-archive -o libspike.a ./plugins/platform/prototype-ios-sdl3-wgpunative

# 2. The executable
$clang -isysroot $sysroot -target $triple -O2 -o Spike.app/Spike app/main.c libspike.a \
  -F SDL3.xcframework/ios-arm64_x86_64-simulator -framework SDL3 \
  -Wl,-force_load,wgpu/lib/libwgpu_native.a \
  -framework Metal -framework QuartzCore -framework UIKit -framework Foundation \
  -framework CoreFoundation -framework Security -lobjc -liconv -lresolv \
  -Wl,-rpath,@executable_path/Frameworks

# 3. The bundle: Info.plist from app/Info.plist.in (CFBundleSupportedPlatforms iPhoneSimulator,
#    MinimumOSVersion 15.0, UILaunchScreen), PkgInfo, and SDL3.framework copied into
#    Spike.app/Frameworks without Headers, Modules and CMake

# 4. Signing: ad hoc, which the Simulator accepts; the framework first, then the app
codesign --force --sign - --timestamp=none Spike.app/Frameworks/SDL3.framework
codesign --force --sign - --timestamp=none Spike.app
```

- The c-archive built and linked the first time, for both the Simulator and the device, with no warnings. Neither the Xcode 15 linker crash ([golang/go#60694](https://github.com/golang/go/issues/60694)) nor any platform mismatch appeared.
- The executable's `LC_BUILD_VERSION` is platform 7 (iOS Simulator), minos 15.0.
- **The device build** (`build.sh device …`) builds, links and signs ad hoc. All 228 `wgpu*` symbols are kept, and the executable is 13.6 MB. It was not installed: there is no device, and a device refuses an ad hoc signature. `SIGN_IDENTITY` names a real identity once one exists.

## How wgpu-native was reached: the static library, through `Dlsym(RTLD_DEFAULT)`

The static library is linked into the app's executable, and purego finds its symbols with `Dlsym(RTLD_DEFAULT, …)`. That worked. No framework around the dylib was needed, so that way was not tried.

| Link | Executable | `wgpu*` exports (`nm -gU`) | At run time |
|---|---|---|---|
| `libwgpu_native.a` as a plain archive (`plain`) | 2.1 MB | 0 | Fails; see below |
| `-Wl,-force_load,libwgpu_native.a` (`forceload`, the default) | 13.4 MB | 228 | All 24 symbols found; ran |
| `-force_load` and `-Wl,-dead_strip` | 2.2 MB | 0 | Would fail like `plain` |
| `-force_load`, `-dead_strip` and `-Wl,-exported_symbol,_wgpu*` (`stripped`) | 9.2 MB | 228, and nothing else exported | All 24 found; ran |
| `-force_load`, `-dead_strip` and `-Wl,-export_dynamic` | 12.6 MB | 228 of 7538 exports | not run |

- **The plain link.** Nothing references wgpu-native, so the linker takes no member from the archive. The run failed verbatim:

  ```
  [spike   0.149s] SDL3: Dlsym(RTLD_DEFAULT) found all 12 symbols
  [spike   0.292s] FAIL: wgpu-native: Dlsym(RTLD_DEFAULT) found 0 of 24 symbols; missing:
    wgpuAdapterGetInfo: dlsym(RTLD_DEFAULT, wgpuAdapterGetInfo): symbol not found
    …
    wgpuTextureViewRelease: dlsym(RTLD_DEFAULT, wgpuTextureViewRelease): symbol not found
  ```

  The whole log is in `run-sim-plain-link-console.log`.
- **`-force_load` fixes it.** The executable's global symbols are in its export trie, and `dlsym` finds them there.
- **Dead stripping.** Xcode links an app with `DEAD_CODE_STRIPPING=YES` by default, and `-dead_strip` removes the force-loaded symbols again. Exporting `_wgpu*` keeps exactly wgpu-native's API and strips the rest: 9.2 MB in place of 13.4 MB.
- So in an Xcode project the linker flags are `-force_load <libwgpu_native.a>` and `-exported_symbol _wgpu*`, or dead stripping turned off. The research's alternative, a cgo file that names each function's address, would need neither flag. It was not needed.

## How SDL3 was reached

`SDL3.framework` is linked by the C `main` (`-framework SDL3`, `@rpath/SDL3.framework/SDL3`), embedded in `Spike.app/Frameworks` and signed. dyld loads it before Go runs. `Dlsym(RTLD_DEFAULT, …)` found all 12 SDL functions, with no `Dlopen`.

## purego on iOS arm64

Everything held, on the Simulator's arm64, which has the device's ABI:

- **Structs by value to C.** These calls take structs by value through `RegisterFunc`, and none crashed:
  - `wgpuInstanceRequestAdapter` and `wgpuAdapterRequestDevice` take a 40-byte `…CallbackInfo`, passed as a pointer to a copy. Both callbacks fired, with `userdata1` and `userdata2` intact (`0xc0ffee01 0xc0ffee02`).
  - `wgpuAdapterInfoFreeMembers` takes a 96-byte struct, and `wgpuSurfaceCapabilitiesFreeMembers` a 64-byte one. The desktop spike skipped the latter.
- **Callbacks with a struct argument.** The adapter, device, device-lost and uncaptured-error callbacks are `purego.NewCallback`s that take `WGPUStringView message` as a Go struct, `func(status uint32, a uintptr, message stringView, ud1, ud2 uintptr)`.
  - The two userdata words after the struct arrived right: `adapter callback: status 1, message "", userdata 0xc0ffee01 0xc0ffee02 (want 0xc0ffee01 0xc0ffee02)`.
  - So the 16-byte struct took its two registers as it should.
- **SDL's event watch** is a `NewCallback` too, called by SDL on the main thread from inside UIKit's callbacks.
- Every callback ran on the main thread, inside the purego call that caused it or inside SDL's pump.

## Adapter and surface

- Adapter: `"Apple iOS simulator GPU"`, backend Metal (5), type 1 (DiscreteGPU). Vendor, architecture and description are empty.
- Window: 402×874 points, 1206×2622 px, from `SDL_GetWindowSizeInPixels` with `SDL_WINDOW_HIGH_PIXEL_DENSITY`. The video driver is `uikit`.
- Surface formats: BGRA8UnormSrgb (0x1C), BGRA8Unorm (0x1B), RGBA16Float (0x28).
- Present modes: **Fifo only**. The desktop Mac had Fifo and Immediate.
- Alpha modes: Opaque and Unpremultiplied.
- Usages: CopySrc | RenderAttachment (0x11).
- Configured as BGRA8Unorm, Fifo, Opaque by default, once. No Outdated or Lost status came, so it was never reconfigured.

## Frame pacing and statuses

- **Pacing.** In the foreground, Fifo did not pace the loop to a display rate on the Simulator. It ran 67 to 154 beats a second, about 95 on average, and every beat drew a frame. On iOS Fifo blocks in `nextDrawable` on the layer's drawable pool, and the Simulator's pool is not tied to a vsync. **The device's pacing is unknown.**
- **Statuses.** Every acquire answered SuccessOptimal (1) and every present Success (1), in every run, before and after each background. No Timeout, Outdated, Lost, Suboptimal or Occluded came. The desktop's Occluded problem did not occur.
- **Errors.** None: no uncaptured error and no device lost.
- In the main run, 3 176 frames were drawn and presented in 3 622 beats over 52 s, foreground and background.

## The lifecycle: backgrounded and brought back

`run-sim.sh <udid> Spike.app <out>` launches the app with `simctl launch --console-pty` and lets it run 15 s. Then, twice, it launches `com.apple.Preferences`, waits 8 s, launches the spike again (which brings the running process to the front), and waits 8 s. It takes a screenshot of the Simulator's screen at each step. The main run's console is `run-sim-console.log`, its harness times are `run-sim-marks.log`, and its screenshots are in `screenshots/`.

Each cycle saw this, every event on the main thread, the same thread as `SpikeMain` (`pthread_main_np` 1):

```
WATCH WINDOW_MINIMIZED, WATCH WINDOW_FOCUS_LOST
WATCH lifecycle WILL_ENTER_BACKGROUND   ×2      ← Settings launched; drawing paused here
POLL  WINDOW_MINIMIZED, WINDOW_FOCUS_LOST
WATCH lifecycle DID_ENTER_BACKGROUND    ×2      ← 0.85 s later in the 2nd cycle, 4.6 to 16 s in the 1st
(the process is suspended: no beats until brought back)
WATCH lifecycle WILL_ENTER_FOREGROUND   ×2      ← the spike launched again
WATCH lifecycle DID_ENTER_FOREGROUND            ← 0.4 s later; drawing resumed here
WATCH WINDOW_RESTORED, WATCH WINDOW_FOCUS_GAINED
WATCH lifecycle DID_ENTER_FOREGROUND            ← the second copy
POLL  WINDOW_RESTORED, WINDOW_FOCUS_GAINED
```

- **Lifecycle events reach only the watch,** never `SDL_PollEvent`, as the research said. The window events reach both.
- **Every lifecycle event comes twice,** each with timestamp 0. Under a scene, SDL 3.4.22 sends them from its scene delegate ([SDL_uikitappdelegate.m#L485-L515](https://github.com/libsdl-org/SDL/blob/release-3.4.22/src/video/uikit/SDL_uikitappdelegate.m#L485-L515)) and again from its `UIApplication…Notification` observers ([SDL_uikitevents.m#L58-L103](https://github.com/libsdl-org/SDL/blob/release-3.4.22/src/video/uikit/SDL_uikitevents.m#L58-L103)). A platform plugin must treat them as idempotent.
- **Between the background events the process ran on.** From `WILL_ENTER_BACKGROUND` to `DID_ENTER_BACKGROUND` the Go loop kept beating, about 57 a second with its 16 ms sleep. Shortly after `DID_ENTER_BACKGROUND` the process was suspended: the logs have a gap until `WILL_ENTER_FOREGROUND`, 3.3 s in the first cycle and 8 s in the second. No event came at the suspension. The Go runtime, its threads and the loop came back as they were.
- **Presenting resumed both times,** from the first beat after `DID_ENTER_FOREGROUND`: 100 and 93 frames in the partial second after each return, then 69 to 154 a second, all SuccessOptimal and Success. The surface needed no reconfiguring.
- **Kept drawing in the background** (`SPIKE_KEEP_DRAWING=1`, `run-sim-keep-drawing-console.log`). On the Simulator, acquire and present went on succeeding at about 120 a second between `WILL_ENTER_BACKGROUND` and `DID_ENTER_BACKGROUND`, 4.6 s and 1 s. Then the process was suspended mid-loop. It resumed with no error, device loss or bad status. The Simulator does not enforce Metal's background rule ("the system prevents those commands from executing"), so this says nothing about a device. A device run must check it.
- **Screenshots** of the Simulator's screen (`screenshots/`): `1-foreground` yellow, `2-background1` Settings, `3-foreground1` cyan, `4-background2` Settings, `5-foreground2` blue. Each shows the live colour of its second, and the "◀ Settings" back link shows the app was brought back.

## The loop

- The Go loop worked as it is, holding the main thread forever inside `SpikeMain`.
- Inside `SDL_PollEvent`, SDL's `UIKit_PumpEvents` runs the main run loop. That was enough for UIKit to launch the window, deliver every lifecycle callback, and suspend and resume the app.
- Main callbacks (`SDL_EnterAppMainCallbacks`) and `SDL_SetiOSAnimationCallback` were not needed. Their case is cog's kernel, which parks the main thread on a Go channel between ticks rather than pumping SDL, as `sdl3-mobile.md` says.

## What failed, verbatim

- `xcrun devicectl list devices`: `No devices found.`
- `security find-identity -v -p codesigning`: `0 valid identities found`.
- The plain archive link, at run time: `dlsym(RTLD_DEFAULT, wgpuCreateInstance): symbol not found`, and the same for all 24 functions (above).
- UIKit's console messages, harmless here:
  - `You need UIApplicationSupportsIndirectInputEvents in your Info.plist for mouse support`
  - `Unbalanced calls to begin/end appearance transitions for <SDL_uikitviewcontroller: 0x…>.`, twice at start
- My first run labelled some window events wrongly. My table had 0x214 as SAFE_AREA_CHANGED, when it is DISPLAY_SCALE_CHANGED, and 0x215 is SAFE_AREA_CHANGED. The table was fixed from SDL's headers before the runs recorded here.
- In an early run, killing the `simctl launch --console-pty` process delivered `SDL_EVENT_QUIT` to the app's poll. SDL turns the signal into QUIT, and the app went on running. `run-sim.sh` uses `simctl terminate` instead.
- `UIStatusBarHidden` in Info.plist did not hide the status bar; SDL's view controller decides that. It was not looked into.

## Left for a device

- Fifo's pacing on a real display, and whether ProMotion's 120 Hz needs `CAMetalLayer` or display-link settings.
- Metal's refusal of background work: what `wgpuSurfaceGetCurrentTexture`, submit and present answer when called after `WILL_ENTER_BACKGROUND`.
- Signing with a real team and embedding a signed `SDL3.framework` for a device install. The device build links already.
- Whether the iPhoneOS-SDK `-force_load` and `-exported_symbol` link behaves as on the Simulator at run time. It links the same.
