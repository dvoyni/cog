# Spec: host on Android, over NativeActivity and wgpu-native on Vulkan

Status: a spec, nothing built. Once built, what it decides moves into host's,
wgpunative's and libs/plugin's designs and guides, and this file goes. From
[cog on Android](https://github.com/dvoyni/cog/issues/1348); it builds on
platform's [spec-close-orientation-handles.md](../../platform/docs/spec-close-orientation-handles.md),
whose close request, kernel quit and terminate, native handle, orientation,
low memory and filesystems it uses. What host needs of Android, call by
call, is the [Android research](https://github.com/dvoyni/cog/blob/research/android/plugins/host/docs/research/android.md).

## Problem Statement

A cog game ran on an Android phone only through gogpu, which was dropped on
2026-12-07. host, which implements platform's and input's seams on the
desktop, and wgpunative, which draws through wgpu-native, do not build for
Android, and nothing makes an APK. feuds-26's Android port waits on it.

## Solution

host gains an Android file set beside Win32, AppKit, X11 and Wayland, over
NativeActivity and a thin Java subclass; wgpunative carries wgpu-native for
android/arm64 and draws on Vulkan; cogship builds a signed APK and runs a
test package on a device. Everything the gogpu map reached on the moto g06
comes back: drawing, the lifecycle, touch and back, logs in logcat, typing,
URLs, the safe area, the APK's assets and the data path; and with it
orientation, a hardware keyboard, low memory and the app's end.

## User Stories

1. As a game developer, I want `GOOS=android GOARCH=arm64 go tool cogship -o dist -app "My Game" -id com.example.mygame ./mygame` to make a signed APK, so that I ship to Android with the tool I ship to the desktop with.
2. As a game developer, I want no Gradle and no Android Studio project, so that my build stays Go's.
3. As a game developer, I want cogship to find the SDK, NDK and JDK from flags or the usual variables, so that it works on my machine and on CI.
4. As a game developer, I want an error naming what is missing and the `sdkmanager` package that gives it, so that I can fix my toolchain.
5. As a game developer, I want to set the minimum and target SDK, so that I can follow the store's targets later.
6. As a game developer, I want to give my icon as several PNG files and have the missing launcher sizes made, so that it looks sharp at every density.
7. As a game developer, I want cog's icon when I give none, so that a first build has one.
8. As a game developer, I want to set my version and my permissions, so that installs update and my network code works.
9. As a game developer, I want to choose landscape, portrait or any for the launch, so that my game never turns as it opens.
10. As a game developer, I want every plugin's libraries and resource files in the APK, so that wgpu-native and my game's files are there.
11. As a game developer, I want my game's files read through the same resource filesystem as on the desktop, so that my code does not change.
12. As a game developer, I want `NewWriteFS("saves")` to keep my saves in the app's private data, so that they survive restarts and updates.
13. As a player, I want the game drawn full screen through Vulkan, so that it looks as it does on the desktop.
14. As a player, I want the game to survive going home, locking and coming back, so that I never lose a session to the launcher.
15. As a game developer, I want suspend and resume in order with the window's size and its native handle, so that I pause and save at the right moment.
16. As a player, I want my first finger to drive the pointer, so that taps and drags work on buttons made for a mouse.
17. As a player, I want back to reach the game as a key, so that it closes a menu instead of leaving the app.
18. As a player, I want the volume keys to stay the phone's, so that I can turn the sound down.
19. As a player, I want to type into a field with the on-screen keyboard, so that I can name my save.
20. As a player with a hardware keyboard, I want its keys and typed text, dead keys included, in my layout, so that a keyboard works as on the desktop.
21. As a game developer, I want key labels from the keyboard's layout, so that shortcut hints show the right letters.
22. As a game developer, I want to open a URL in the browser, so that I can link to my store page.
23. As a game developer, I want the safe area to keep my interface clear of the cutout and the bars, so that nothing is hidden.
24. As a game developer, I want the keyboard's covered area, so that the edited field stays visible.
25. As a game developer, I want the phone's turns reported as orientation events, resizes and safe areas, so that my layout follows.
26. As a game developer, I want to lock the orientation at run time, so that a match stays landscape.
27. As a game developer, I want my logs in logcat, so that I can read them with `adb logcat`.
28. As a game developer, I want launch arguments through the intent, so that my debug flags work from `am start`.
29. As a game developer, I want a swipe-away to reach me as a forced close request, so that I save before the app ends.
30. As a game developer, I want low memory reported, so that I can free caches.
31. As a game developer, I want the app to end when my game ends, so that the next launch starts it afresh.
32. As a player, I want an activity the system recreates to carry on where it was, so that a settings change never restarts my game.
33. As a cog maintainer, I want platformtest's suite and its allocation gates to run on the device, so that host on Android meets the desktop's bar.
34. As a cog maintainer, I want real taps, keys, text, turns and lifecycle changes checked over adb, so that the C and Java paths are tested too.
35. As a cog maintainer, I want CI to build and vet Android and check host's Java class, so that a desktop change cannot break Android unnoticed.

## Implementation Decisions

### Constraints

- arm64, API 29 and up, Vulkan only. cgo is on for Android builds alone, in
  `_android` files; desktop builds stay at `CGO_ENABLED=0`. Go builds
  `_linux` files for Android, so host's X11 and Wayland files take
  `!android`, and only the evdev key table's widens to it.
- host's own rules hold: no allocation per event in the pump and the input
  path, every window and input call in platform's `ProcessEvents` and
  input's `ProcessInput`.

### The entry point and the threads

- A C `ANativeActivity_onCreate` sets the callback table. At the first in
  the process it runs `main.main`, found with `dlsym`, on a goroutine locked
  to its thread, which is the kernel's main thread; never again, as Android
  never unloads the library. Not `android_native_app_glue`. At that first
  call host sets `time.Local` and `os.TempDir`'s variable, which Android
  leaves wrong, and turns the launch intent's string-array extra `cog.args`
  into `os.Args`.
- C holds the entry point and its table, the logcat constructor, every JNI
  call, and a motion reader per event; everything else is Go through cgo.
  A pointer handed to a cgo call is package storage, never a local.
- Java's main thread and an input thread of host's own, with its own
  `ALooper`, append pointer-free records to one slice under one mutex; the
  pump swaps it and decodes, as Win32's does. The handled answer is given on
  the input thread: back and every key input names handled, every motion
  handled, any other key the system's.
- Waits: `onNativeWindowDestroyed` waits, holding no lock, at most 2 s for
  `ReleaseNativeHandle`, then returns and logs that the surface was still
  held; the input queue's created and destroyed wait for the input thread;
  `onDestroy` waits only for the activity's mutex. Nothing waits for a frame;
  the kernel's thread never waits on Java's.
- Logs: fd 1 and 2 go to logcat under `CogLog`, stdout at INFO and stderr at
  WARN, a line over 4000 bytes cut, from a C constructor that runs as the
  library loads, in a file with no `//export`.

### The window and its lifecycle

- One window. It opens with an empty native handle and a zero size, and its
  first handle comes through `WindowChangeNativeHandle`. Android's handle is
  `WindowSystemAndroid`, `Window` the `ANativeWindow*`, `Display` 0, host
  holding its own reference until `ReleaseNativeHandle`. Size is read at the
  window's creation and resize, at `onContentRectChanged` and at
  `onConfigurationChanged`, a resize reported only when it differs; the
  scale is the density over 160. Title, size asked, fullscreen, hiding and
  the cursor have no counterpart and are limits.
- `onStop` and `onStart` publish suspend and resume in order with the
  window's changes: the 0x0 resize, then the suspend; the resume, then the
  size. The handle empties at `onNativeWindowDestroyed` and returns at
  `onNativeWindowCreated`.
- Turns: the activity handles its configuration changes, so a turn is no
  relaunch. The Java class reports the display's rotation from
  `onConfigurationChanged`; host makes the orientation event's flag and
  `Reversed` of it. `SetOrientations` is one `setRequestedOrientation`,
  `userLandscape`, `userPortrait` or `fullUser`, posted to Java's thread;
  zero calls nothing.
- Safe area: the window less `displayCutout` and the visible `systemBars`,
  without the gesture zones or a hidden status bar, from the Java class's
  `OnApplyWindowInsetsListener`; the keyboard's insets are the covered area.
- Low memory: `LowMemoryEvent` from `onLowMemory`, and from `onTrimMemory` at
  `TRIM_MEMORY_BACKGROUND` and above.
- The end: an `onDestroy` with `isFinishing()` the game did not ask for, such
  as a swipe-away, is a forced close request; host holds `onDestroy` until
  the application terminates or its deadline passes. When `main.main`
  returns, host calls `ANativeActivity_finish`, and at that finishing
  `onDestroy`, which publishes no request, ends the process with exit 0.
- Recreation: host keeps for the process its records and input thread, the
  VM, the data path, the asset manager (a global reference from the
  application context's `getAssets()`), the Java class's natives registered
  once, and its method IDs. Per activity it swaps the activity pointer and
  its own global reference to the Java activity under the activity's mutex,
  holds a finish or JNI call made while none lives for the next, and makes
  its requests again on the new one: the keyboard shown, the orientations.
  The covered area falls to zero until the new insets. A game sees an
  ordinary trip to the background.

### Input

- Touch and stylus: the first finger or stylus drives its window's pointer as
  touch, through `Change.PointerKind`; other fingers are dropped; a system
  gesture's cancel is the touch's leave.
- Back is `KeyBrowserBack`, handled. The manifest's
  `enableOnBackInvokedCallback="false"` keeps it a key at target 35 and above.
- Keys: a physical key by its scan code through host's evdev table, keeping
  its place; a key with none by its key code through a table at US places;
  a key in neither is not reported. Repeat is a repeat count above zero;
  modifiers come from held keys, the meta state read only at a focus gain.
- Text and labels: `KeyCharacterMap` through JNI on the input thread,
  attached once, keeping the pending dead key; a key-down's character is
  typed text while a field is edited. `Label` is the unshifted character of
  the last physical keyboard's map, or the virtual keyboard's;
  `LayoutChangedEvent` when a keyboard comes, goes or changes layout.
- The on-screen keyboard: the Java class's hidden 1×1 `EditText`, suggestions
  off, disabled while hidden; its edits reach the game as typed text and
  `KeyBackspace` presses, the diff done in Java so Go copies bytes;
  composition stays out. host binds platform's on-screen keyboard socket.
- URLs: platform's URL socket over `Intent.ACTION_VIEW` through JNI, an
  `ActivityNotFoundException` answered as an error.

### The Java class

- A subclass of NativeActivity in host's package, its source beside a
  committed `classes.dex` in host's redist tree under `android/lib`, rebuilt
  by `go generate` with `javac` and `d8`; CI checks the two agree. It holds
  the hidden field and its show and hide, the insets listener, the rotation
  report, `onTrimMemory`, `setRequestedOrientation`, `ACTION_VIEW` and the
  keyboard's device listener. C loads it through the activity's class loader
  and registers its natives once.

### Assets and the data path

- A public Android-only subpackage of host holds the activity's state: the
  asset manager's global reference, the APK's path, the internal data path,
  and an `fs.FS` over the APK's assets, its names, sizes and listings read
  once from the APK's zip directory and only a file's bytes through the asset
  manager. platform's filesystems' Android files call it: `NewResourceFS`
  reads the APK's `assets/`, and `NewWriteFS` resolves a relative folder
  against the data path and refuses an absolute one.

### wgpunative

- wgpu-native for android/arm64 in wgpunative's redist tree, from our fork's
  `v29.0.1.1-cog.3` release, `wgpu-android-aarch64-release.zip`, as the other
  systems' come. purego loads it, with cgo on. The surface comes from wgpu's
  Android native window source; the surface takes the format it offers
  (RGBA8Unorm), and an opaque window takes Inherit, which is all it offers.
  The swapchain's extent after a rotation is watched on the device; a
  stretched picture is wgpunative's to fix.

### cogship

- Under `GOOS=android`, `-app` and `-id` make `<-o>/<name>.apk`, both
  required. It builds the game `-buildmode=c-shared` with a soname, `CC` and
  `CXX` the NDK's `clang.exe` and `clang++.exe` with
  `--target=aarch64-linux-android<min-sdk>` unless set. It only builds;
  install and launch stay in the guide.
- Into the APK: every `lib/*.so` stored in `lib/arm64-v8a/` beside the game's
  `lib<name>.so`; each `lib/*.dex` at the root as `classes.dex`,
  `classes2.dex` and on, setting `hasCode="true"`; the merged `res` folder as
  `assets/`, each entry written by cogship with forward slashes and stored;
  a `bin` folder ignored. In a shipped Android build `plugin.Library`
  answers the bare file name, and `plugin.Resource` and `plugin.Program` an
  error pointing at `NewResourceFS`.
- The manifest: `package` from `-id`, `label` from `-app`;
  `-android-min-sdk` (29 by default, below refused) and
  `-android-target-sdk` (35 by default, below the min refused); host's
  subclass as the activity and the game's library as `android.app.lib_name`;
  `singleTask`, exported, the launcher intent; the full `configChanges`,
  `fontWeightAdjustment` and `grammaticalGender` included; the fullscreen
  no-title theme; `appCategory="game"`; `extractNativeLibs="false"`;
  `enableOnBackInvokedCallback="false"`; `screenOrientation` from
  `-android-orientation landscape|portrait|any` (`userLandscape`,
  `userPortrait`, `fullUser`; `any` by default).
- The game's choices: `-version` as `versionName`, `versionCode` the build
  time in minutes; `-permission`, repeated; `-icon`, repeated, square PNGs
  (an `.icns` ignored here), Android's five launcher sizes (48, 72, 96, 144,
  192) each taken from a file of that size, scaled down from the smallest
  larger one with x/image's Catmull-Rom, or up from the largest with a
  warning; cogship's own copy of `cog-icon.png` without any. `-icon` and
  `-version` are refused for other systems until their issues land.
- Packing: aapt2 links the manifest and the compiled icons; cogship copies
  its output with `archive/zip` and adds the libraries, the dex files and the
  assets; then `zipalign -P 16` and `apksigner`. The debug key
  `~/.android/debug.keystore`, alias `androiddebugkey`, password `android`,
  made with `keytool` when missing, is the only key.
- The toolchain: `-android-sdk`, else `ANDROID_HOME`, else an error naming
  both; `-android-ndk`, else `ANDROID_NDK_HOME`, else the newest under the
  SDK's `ndk`; `-jdk`, else `JAVA_HOME`, else `java` and `keytool` on
  `PATH`; the newest build-tools; `android.jar` of the target SDK.
- `-test`: `go tool cogship -test ./pkg` builds the package's test binary
  c-shared, packs it as a game, installs and launches it with the test flags
  in `cog.args`, streams its output from logcat, and exits 0 on `PASS`, 1 on
  `FAIL`, and 2, showing logcat's tail, when the process ends with neither.
  Whether `go test -c` takes `-buildmode=c-shared` is checked first.

## Testing Decisions

- A good test drives a public seam with an event shaped as the system's and
  checks what platform and input publish; none reads host's private state.
- **platformtest on the device:** an Android driver feeds records shaped
  exactly as Java's thread and the input thread append them: key, button as
  touch, motion, cross, focus, close request, text, suspend and resume, an
  activity destroyed and created; `SwitchLayout` and `Minimize` answer
  `Unsupported`. The suite and its allocation gates run on the moto g06
  through `cogship -test`. platformtest's coverage turns its Android limits
  into these tests.
- **`plugins/host/androidtest`,** the one new seam, run on the PC and skipped
  when adb sees no device: it ships a test game with cogship, drives it over
  adb and reads what it logs: a tap; back; home and return; `input text`;
  `input keyevent` for keys with no scan code, and volume unreported; a turn
  through `user_rotation` with rotation lock off; a URL; "Don't keep
  activities" and a return (skipped with a message if nothing is recreated);
  a task removed through `cmd activity`, giving a forced close request and
  the process gone; the game closing its window, the process gone and a
  launch starting it anew; `am send-trim-memory` giving `LowMemoryEvent`.
- **By eye on the device:** the safe area's pixels, no black frame after a
  return, a hardware keyboard's places, a German layout's labels and text, a
  dead key, Shift and Ctrl.
- **cogship:** its tests with its test game build an APK and check its
  entries, skipped without an Android SDK; icon scaling and manifest writing
  are tested without one.
- **CI:** a job cross-builds and vets android/arm64 with cgo over host,
  wgpunative, platform and filesystems, ships the test game into an APK, and
  rebuilds host's `classes.dex` against the committed one; desktop builds
  unchanged. No device in CI ([#1360](https://github.com/dvoyni/cog/issues/1360)):
  the suite and the checks run by hand on the moto g06 before a change to
  host's Android code is handed over. host's and wgpunative's rules gain
  android/arm64 with cgo.

## Out of Scope

- GLES, API 28 and older, 32-bit devices.
- Store release: an AAB and release signing.
- Gamepad play on Android.
- IME composition, gestures beyond the first finger and ui's long press.
- iOS and the browser.
- Touch latency ([#1364](https://github.com/dvoyni/cog/issues/1364)), measured once cog draws there.
- An emulator in CI ([#1360](https://github.com/dvoyni/cog/issues/1360)).
- `-icon` and `-version` on other systems ([#1357](https://github.com/dvoyni/cog/issues/1357), [#1358](https://github.com/dvoyni/cog/issues/1358), [#1359](https://github.com/dvoyni/cog/issues/1359)).

## Further Notes

- Toolchain on Windows: `CC` and `CXX` are NDK r29's `clang.exe` and
  `clang++.exe` with `--target`, never the `.cmd` wrappers, which cmd.exe's
  command-line limit breaks.
- Test device: a moto g06, Android 15, Mali-G52 MC2, 1640×720 at 60 Hz,
  density 280.
- Prior art: the gogpu fork's Android platform at `dvoyni/gogpu` e4b57a5,
  gomobile's `app`, SDL3's Android, and the gogpu map's device record and
  run-through.
- Decided in the map's tickets, each holding its detail: the research,
  [the surface](https://github.com/dvoyni/cog/issues/1350),
  [assets and data](https://github.com/dvoyni/cog/issues/1351),
  [shipping](https://github.com/dvoyni/cog/issues/1352),
  [testing](https://github.com/dvoyni/cog/issues/1353),
  [orientation](https://github.com/dvoyni/cog/issues/1356),
  [recreation](https://github.com/dvoyni/cog/issues/1361),
  [the app's end](https://github.com/dvoyni/cog/issues/1362),
  [the hardware keyboard](https://github.com/dvoyni/cog/issues/1363).
