# A Go game under SDL3 on Android and iOS

Research for [cog#1178](https://github.com/dvoyni/cog/issues/1178), on the map [cog#1175](https://github.com/dvoyni/cog/issues/1175). Gathered 2026-12-05.

The question: how does a Go game run under SDL3 on Android and on iOS, with SDL3 and wgpu-native called through purego, and cgo on for those two targets alone? What does SDL replace of what the Android map, [cog#1158](https://github.com/dvoyni/cog/issues/1158), built on the gogpu fork, and what of it carries over?

Nothing here was run on a device. What was built or run on this machine is listed under [What was run](#what-was-run).

## Sources and versions

| Source | Version |
|---|---|
| SDL | `release-3.4.22`, the latest release (2026-12-01), commit [`4efb4a0`](https://github.com/libsdl-org/SDL/tree/4efb4a0d95e8187a77f2574d197e6843e483c5bf) |
| SDL's release assets | `SDL3-devel-3.4.22-android.zip` (the `.aar`) and `SDL3-3.4.22.dmg` (the `.xcframework`), downloaded and listed |
| purego | `v0.11.3` (2026-11-03), commit [`3fc0c5f`](https://github.com/ebitengine/purego/tree/3fc0c5fee75d22b9514d778832e130f2697698a8) |
| Go | [`go1.27.4`](https://github.com/golang/go/tree/go1.27.4) |
| golang/mobile | [`1141fba`](https://github.com/golang/mobile/tree/1141fba19917c1cb7abbe3fd785d0b301414fd4e) |
| wgpu-native | [`v29.0.1.1`](https://github.com/gfx-rs/wgpu-native/releases/tag/v29.0.1.1) (2026-06-23), the latest release; its Android and iOS zips downloaded and listed |
| Vulkan spec | `KhronosGroup/Vulkan-Docs` [`ec77e84`](https://github.com/KhronosGroup/Vulkan-Docs/blob/ec77e84a2a1d5c56f4fead970a1db9150ec39d1b/chapters/VK_KHR_surface/wsi.adoc) |
| Android NDK and build tools | NDK r29 (29.0.14206865), build-tools 37.0.0, `android-35` platform, as installed here |
| cog's Android work | the Android map's tickets and their resolution comments; its cog commits (`c64b5861` … `f12309a6`) are on the map's branch, not yet on `main`; the fork at `dvoyni/gogpu` `aed5f6f` |
| Prior research | feuds-26's [Packaging a Go NativeActivity APK without Gradle](https://github.com/dvoyni/feuds-26/blob/research/android-packaging/docs/research/android-packaging.md) |

`SDL:` below means `https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/`, and `SDLActivity.java` means `SDL:android-project/app/src/main/java/org/libsdl/app/SDLActivity.java`.

## Answer in short

**Android.**

- **A Go `-buildmode=c-shared` library named `libmain.so` that exports `SDL_main` is SDL's main library as it is.** SDLActivity's defaults load `libSDL3.so` and then `libmain.so`, and call the symbol `SDL_main` in the last one. So the game needs no Java of its own and no override of `getLibraries` or `getMainFunction`, unless it wants another library name. A scratch library built this way here exports `SDL_main` and calls SDL through purego, with no link against `libSDL3.so`.
- **SDL's Java classes come compiled in SDL's own `.aar`.** Its `classes.jar` holds every class, beside a `libSDL3.so` for each ABI. d8 turns that jar into `classes.dex` against `android.jar` alone. That is the only step the map's aapt2, zip, zipalign and apksigner build gains, and it needs no `javac`. The jar and the `.so` must come from the same release: SDLActivity refuses to start on any version mismatch, the micro version included.
- **`SDL_main` runs on a Java thread SDLActivity starts, called `SDLThread`, not on Android's UI thread.** It starts only once the surface exists and the activity is resumed and focused. The Go call stays on that thread for its whole length, so the kernel's main loop runs inside `SDL_main`, and `SDLThread` is cog's main thread there.
- **SDL reports the lifecycle only to an event watch, never to the queue.** The six application events (background, foreground, low memory, terminating) go to `SDL_AddEventWatch` or `SDL_SetEventFilter` callbacks. On Android they come on `SDLThread`, inside `SDL_PumpEvents`. SDL then blocks that pump while the app is in the background, unless a hint says otherwise.
- **The surface is the weak spot.** SDL sends no event when Android's surface is lost or comes back. For a Vulkan window, its UI thread does not wait for the game before releasing the `ANativeWindow`. The window pointer SDL exposes changes on every return. A GPU plugin learns of the loss from the surface errors and makes a new surface from the new pointer, as SDL's own GPU backend does.
- **Touch, the back key and the volume keys fit what input already publishes.** Touch arrives as SDL finger events at positions from 0 to 1, with a cancel. Back is `SDL_SCANCODE_AC_BACK`, and SDL's view consumes it, so the activity keeps running. The volume keys stay the system's.
- **SDL also brings what the map left open:** text input through an `InputConnection`, `SDL_OpenURL` and the safe area.
- **No project running Go under SDL3 on Android was found.** One under SDL2 does it this same way: go-sdl2's Android example, `//export SDL_main` in a c-shared library.

**iOS.**

- **A C `main` calls `SDL_RunApp(argc, argv, SDL_main, NULL)`, which hands the main thread to `UIApplicationMain`.** SDL then calls the given function on the main thread, once launching is done. The Go side is a `-buildmode=c-archive` linked into the app. Go has no c-shared mode for iOS, and SDL says `main` cannot sit in a dynamically loaded library. SDL3's `.xcframework` is a dynamic framework, embedded and signed.
- **SDL's classic polling loop is allowed on iOS; main callbacks are not required.** In that loop UIKit is served only inside SDL's event pump, though. The kernel's own loop parks the main thread in `WaitMainThread`, where UIKit gets no time. So on iOS, `Supervisor.TickMainThread` belongs in SDL's per-frame callback: main callbacks, or `SDL_SetiOSAnimationCallback`.
- **There are two ways to load wgpu-native.** Its release has a static `.a` for iOS, and a bare `.dylib` that Apple does not allow in an app as it is. One way is the dylib wrapped in a signed, embedded `.framework` and opened with `dlopen`. Apple allows `dlopen` of code inside the bundle. The other is the static library linked into the app, its function addresses handed to purego by a small cgo file. Neither was built here.
- **purego supports iOS arm64 with cgo on, structs by value and in callbacks included,** but nothing tests it on iOS. Its CI has a TODO for an iOS job, and relies on iOS's arm64 calling convention being macOS's.
- **No Go project under SDL2 or SDL3 on iOS was found.** go-sdl2 says it has no iOS support. The nearest precedent is Ebitengine, which calls purego on iOS from inside a gomobile c-archive.

**What carries over from the Android map:**

- what cog's own plugins learned: input's touch model, `KeyBrowserBack`, platform's suspend and resume events, gfx taking the surface's format, and the asset mount's index of the APK;
- the APK build, with d8 added.

**What SDL replaces:** the fork's NativeActivity bootstrap, input thread and surface hand-off.

## Android

### The Go library as SDL's main library

- **README-android** asks for "a shared library called "main"" ([SDL:docs/README-android.md#L96](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/docs/README-android.md#L96)). It needs SDK 35 or later to build and API 21 or later to run ([#L13-L19](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/docs/README-android.md#L13-L19)).
- **SDLActivity's defaults:**
  - `getLibraries()` answers `{"SDL3", "main"}` and must "at least contain "SDL3"" ([SDLActivity.java#L288-L304](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/android-project/app/src/main/java/org/libsdl/app/SDLActivity.java#L288-L304)).
  - `getMainSharedObject()` is `lib` plus the last entry plus `.so`, in the app's native library directory ([#L268-L277](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/android-project/app/src/main/java/org/libsdl/app/SDLActivity.java#L268-L277)).
  - `getMainFunction()` is `"SDL_main"` ([#L283-L285](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/android-project/app/src/main/java/org/libsdl/app/SDLActivity.java#L283-L285)).
  - `getArguments()` is empty.
- **How the libraries are loaded:**
  - Each listed library is loaded in order by `SDL.loadLibrary`, which falls back to `System.loadLibrary` when ReLinker is absent ([SDL.java#L44-L87](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/android-project/app/src/main/java/org/libsdl/app/SDL.java#L44-L87)).
  - `libSDL3.so`'s `JNI_OnLoad` registers the natives of SDLActivity, the input connection, the audio, controller and HID managers ([SDL:src/core/android/SDL_android.c#L578-L596](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/src/core/android/SDL_android.c#L578-L596)). So it is loaded by Java itself, first, and not only as a dependency of the game's library.
- **How `SDL_main` is called.** `nativeRunMain`:
  - opens the main library with `dlopen(path, RTLD_GLOBAL)`, retrying with the bare file name for libraries kept uncompressed in the APK;
  - finds the function with `dlsym`;
  - calls it through `SDL_RunApp(argc, argv, SDL_main, NULL)`, with `argv[0]` `"app_process"` ([SDL_android.c#L827-L924](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/src/core/android/SDL_android.c#L827-L924)).
- **What the export must be.** The function's type is `int SDL_main(int argc, char *argv[])` ([SDL:include/SDL3/SDL_main.h#L499](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/include/SDL3/SDL_main.h#L499)); `SDLCALL` is empty off Windows. A cgo `//export SDL_main` of `func SDL_main(argc C.int, argv **C.char) C.int` gives exactly that symbol (see [What was run](#what-was-run)).
  - SDL marks the main as ready from Java's side (`checkJNIReady`, [SDL_android.c#L598-L606](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/src/core/android/SDL_android.c#L598-L606)), so `SDL_Init` needs nothing more.
- **Renaming is optional.** A game whose library is not `libmain.so`, or whose function is not `SDL_main`, needs a subclass of SDLActivity that overrides `getLibraries` or `getMainFunction` ([README-android.md#L174-L198](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/docs/README-android.md#L174-L198)). With the defaults, the manifest names `org.libsdl.app.SDLActivity` itself, and the game ships no Java.
- **The Go library need not link against `libSDL3.so`.**
  - purego's `Dlopen` on Android is a real `dlopen` made through cgo ([purego:dlfcn_android.go#L20-L30](https://github.com/ebitengine/purego/blob/3fc0c5fee75d22b9514d778832e130f2697698a8/dlfcn_android.go#L20-L30)).
  - Bionic finds a library already loaded by its soname from API 23 on. SDL gives Android no soversion, so the name is `libSDL3.so` ([SDL:CMakeLists.txt#L4013-L4017](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/CMakeLists.txt#L4013-L4017)).
  - **Not verified:** that a `dlopen("libSDL3.so")` made from `libmain.so` resolves inside the app's linker namespace. That needs the device. The fork's goffi already makes the same kind of cgo `dlopen` on Android ([feuds-26#208](https://github.com/dvoyni/feuds-26/issues/208)).
  - Linking `-lSDL3` and resolving with `RTLD_DEFAULT` is the fallback.
- **Hints.** Hints can be set from the manifest, as `<meta-data android:name="SDL_ENV.<hint>" …>`, which SDLActivity turns into environment variables ([SDLActivity.java#L1362-L1388](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/android-project/app/src/main/java/org/libsdl/app/SDLActivity.java#L1362-L1388)). They can also be set from Go with `SDL_SetHint` before `SDL_Init`.

### SDL's Java classes and an APK without Gradle

- **The classes.** `org/libsdl/app/` holds:
  - HIDDevice, HIDDeviceBLESteamController, HIDDeviceManager and HIDDeviceUSB;
  - SDL, SDLActivity, SDLAudioManager, SDLControllerManager, SDLDummyEdit, SDLInputConnection, SDLSensorManager and SDLSurface;
  - package-private classes inside them, such as SDLMain, SDLClipboardHandler and the joystick, haptic and motion listeners.

  Their only imports are `android.*` and `java.*`, with no AndroidX. ReLinker is looked up by reflection, and is optional.
- **SDL's own release ships them compiled.**
  - `SDL3-devel-3.4.22-android.zip` holds `SDL3-3.4.22.aar`.
  - Its `classes.jar` (90 KB, Java 11 class files) holds every class above.
  - `prefab/modules/SDL3-shared/libs/android.arm64-v8a/libSDL3.so` (12 MB) sits beside it. Its `abi.json` says API 21 and NDK 28, and its LOAD segments are 16 KB aligned.
  - So cog can take both halves from the one archive, which keeps them at the same version.
- **The version check.**
  - SDLActivity compiles in `3.4.22` and compares it with `nativeGetVersion()`. On any difference it shows "SDL C/Java version mismatch" and does not start ([SDLActivity.java#L62-L64](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/android-project/app/src/main/java/org/libsdl/app/SDLActivity.java#L62-L64), [#L392-L401](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/android-project/app/src/main/java/org/libsdl/app/SDLActivity.java#L392-L401)).
  - A game pins SDL by one release, not by the Java and the native library separately.
- **SDL's own build without Gradle.** SDL builds its Android tests with CMake "without a dependency on gradle or Android Studio" ([README-android.md#L583-L658](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/docs/README-android.md#L583-L658)), in these steps:
  1. `aapt2 compile` and `aapt2 link -I android.jar` ([SDL:cmake/android/SdlAndroidFunctions.cmake#L57](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/cmake/android/SdlAndroidFunctions.cmake#L57), [#L111-L132](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/cmake/android/SdlAndroidFunctions.cmake#L111-L132));
  2. `javac` of the Java against `android.jar` ([SDL:CMakeLists.txt#L1589-L1605](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/CMakeLists.txt#L1589-L1605));
  3. `d8 … --lib android.jar` ([SDL:test/CMakeLists.txt#L806-L810](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/test/CMakeLists.txt#L806-L810));
  4. a zip of `classes.dex`, `lib/<abi>/*.so` and `assets/`;
  5. `zipalign -f 4`, then `apksigner sign` ([SdlAndroidFunctions.cmake#L175-L270](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/cmake/android/SdlAndroidFunctions.cmake#L175-L270)).

  It is the map's build plus one `d8` step. With the `.aar`'s jar, `javac` drops out too.
- **What changes in cog's build.** The map's APK is aapt2, a Go zip step that adds the `.so` stored, `zipalign -P 16` and apksigner, with `hasCode="false"` and so no DEX (feuds-26's packaging research, §1 and §8). Under SDL:
  - d8 turns the `.aar`'s `classes.jar` into `classes.dex`, which the zip step adds at the root;
  - the zip step adds `libSDL3.so` and `libwgpu_native.so` beside the game's `libmain.so`;
  - the manifest has `hasCode="true"` and names `org.libsdl.app.SDLActivity` in place of `android.app.NativeActivity`, with `android.app.lib_name` gone.
- **The manifest.** SDL's template activity ([SDL:android-project/app/src/main/AndroidManifest.xml#L81-L88](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/android-project/app/src/main/AndroidManifest.xml#L81-L88)) sets:
  - `launchMode="singleInstance"` and `alwaysRetainTaskState="true"`;
  - `configChanges` covering orientation, screen size, keyboard and locale;
  - `preferMinimalPostProcessing="true"`.

  The application element sets `enableOnBackInvokedCallback="false"` and `hardwareAccelerated="true"` (#L70-L75). The template has no `package` attribute, since Gradle's `namespace` gives it, and a relative activity name. SDL's own Gradle-less test manifest sets `package=` and the full class name ([SDL:test/android/cmake/AndroidManifest.xml.cmake](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/test/android/cmake/AndroidManifest.xml.cmake)), as cog's would. The map's `sensorLandscape`, `appCategory="game"`, `extractNativeLibs="false"` and targetSdk 35 still apply.
- **The template's build.gradle** compiles against SDK 35, with min SDK 21, target 35 and NDK 28.2 ([SDL:android-project/app/build.gradle#L9-L25](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/android-project/app/build.gradle#L9-L25)). Some of the manifest's attributes, such as `grammaticalGender` and `fontWeightAdjustment`, need a recent `android.jar` for `aapt2 link -I`. That is an inference, consistent with "SDK 35 or later".

### The thread SDL_main runs on

- **Which thread.**
  - SDLActivity runs `SDL_main` on `new Thread(new SDLMain(), "SDLThread")` ([SDLActivity.java#L864-L866](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/android-project/app/src/main/java/org/libsdl/app/SDLActivity.java#L864-L866)).
  - `SDLMain.run` raises the thread to `THREAD_PRIORITY_DISPLAY` and calls `nativeRunMain` ([#L2162-L2185](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/android-project/app/src/main/java/org/libsdl/app/SDLActivity.java#L2162-L2185)).
  - It is not the UI thread, which `onCreate` names "SDLActivity" (#L372).
- **When it starts.** The thread starts in `handleNativeState` only once the surface is ready, the activity has focus (or is in multi-window) and is resumed (#L858). So the first `SDL_main` call comes after the first surface exists.
- **SDL's main thread.** "On other platforms, the main thread is the one that calls SDL_Init(SDL_INIT_VIDEO)" ([SDL:include/SDL3/SDL_init.h](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/include/SDL3/SDL_init.h), `SDL_IsMainThread`). On Android that is `SDLThread`. `SDL_RunOnMainThread` queues work for that thread's next event pump, not for Android's UI thread.
  - What SDL itself must do on the UI thread, it posts there from Java: the title and window style through a `Handler`, showing the keyboard, the system back and toasts (#L993-L1117, #L1452-L1454, #L787, #L2027).
- **The Go side.** A cgo call from C into Go locks the goroutine to the calling thread for the call: "we must ensure that we stay on that M" ([go:src/runtime/cgocall.go#L325-L330](https://github.com/golang/go/blob/go1.27.4/src/runtime/cgocall.go#L325-L330)). So everything the exported `SDL_main` does before it returns runs on `SDLThread`, including the kernel's documented `for s.WaitMainThread() { s.TickMainThread() }` (`kernel/supervisor.go`). There `SDLThread` is cog's main thread.
- **Go's own main.**
  - In c-shared the Go runtime starts when the library is loaded, and `main.main` is never run ([go:src/runtime/proc.go#L285-L287](https://github.com/golang/go/blob/go1.27.4/src/runtime/proc.go#L285-L287)). The kernel's `func init() { runtime.LockOSThread() }` idiom does nothing useful there: package `init`s run on the runtime's own start-up thread ([go:src/runtime/libinit.go#L28-L48](https://github.com/golang/go/blob/go1.27.4/src/runtime/libinit.go#L28-L48)).
  - The game's entry on Android is the exported function, not `main`.
  - An exported call made before the runtime is ready waits for it ([go:src/runtime/cgo/gcc_libinit_unix.c#L41-L53](https://github.com/golang/go/blob/go1.27.4/src/runtime/cgo/gcc_libinit_unix.c#L41-L53)).
- **Other threads.** SDL calls that reach Java need a thread attached to the JVM, so README-android asks for threads made by SDL or set up with `Android_JNI_SetupThread()` ([README-android.md#L359-L373](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/docs/README-android.md#L359-L373)). A Go goroutine on another OS thread is neither. Keeping every SDL call in tasks pinned to the main thread, as platform already does, keeps them all on `SDLThread`.
- **When `SDL_main` returns,** `SDLMain.run` finishes the activity (#L2177-L2182).
  - The process is not exited then. At the next `onCreate`, SDLActivity calls `System.exit(0)` unless `SDL_HINT_ANDROID_ALLOW_RECREATE_ACTIVITY` is set (#L355-L366).
  - README-android: "Don't call exit() as it stops the activity badly" ([#L561-L573](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/docs/README-android.md#L561-L573)).
  - This differs from the fork, which exits at the finishing `onDestroy` ([#1144](https://github.com/dvoyni/cog/issues/1144)).

### The lifecycle and the surface

**What Java calls into SDL** (SDLActivity.java):

- `onPause` and `onResume` call `nativePause` and `nativeResume` through `handleNativeState` (#L503-L570, #L845-L875). In multi-window mode it is `onStop` and `onStart`.
- `onWindowFocusChanged` sends `SDL_EVENT_WINDOW_FOCUS_GAINED` or `_LOST` ([SDL_android.c#L1579-L1590](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/src/core/android/SDL_android.c#L1579-L1590)).
- `onTrimMemory` calls `nativeLowMemory`.
- `onDestroy` calls `nativeSendQuit()`, waits up to a second for `SDLThread`, then calls `nativeQuit()` (#L687-L722).
- **SDLSurface** ([SDL:…/SDLSurface.java#L104-L205](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/android-project/app/src/main/java/org/libsdl/app/SDLSurface.java#L104-L205)):
  - `surfaceCreated` calls `onNativeSurfaceCreated`.
  - `surfaceChanged` sets the size and resumes.
  - `surfaceDestroyed` forces the paused state, so `nativePause` is queued first, and then calls `onNativeSurfaceDestroyed`.

**What SDL turns that into:**

- **Pause, resume, low memory and quit are only queued from the UI thread** ([SDL_android.c#L944-L1001](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/src/core/android/SDL_android.c#L944-L1001)). `SDLThread` handles them in its next `SDL_PumpEvents` or `SDL_WaitEvent` ([SDL:src/events/SDL_events.c#L1519-L1521](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/src/events/SDL_events.c#L1519-L1521)). A pause and a resume queued together cancel each other.
- **Pause:**
  - Every window gets `SDL_EVENT_WINDOW_MINIMIZED`, queued, and the keyboard focus is cleared.
  - Then `SDL_EVENT_WILL_ENTER_BACKGROUND` and `SDL_EVENT_DID_ENTER_BACKGROUND` are sent ([SDL:src/video/SDL_video.c#L6227-L6248](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/src/video/SDL_video.c#L6227-L6248), [SDL:src/video/android/SDL_androidevents.c#L113-L137](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/src/video/android/SDL_androidevents.c#L113-L137)).
- **Resume** sends `WILL_ENTER_FOREGROUND` and `DID_ENTER_FOREGROUND`, then `SDL_EVENT_WINDOW_RESTORED` and the focus back (#L139-L157, `SDL_video.c#L6255-L6274`).
- **Destroy** flushes the queue and sends `SDL_EVENT_QUIT` and `SDL_EVENT_TERMINATING` (#L164-L177). Low memory sends `SDL_EVENT_LOW_MEMORY`.
- **The six application events are never queued:** "We won't actually queue this event, it needs to be handled in this call stack by an event watcher" ([SDL_events.c#L2006-L2031](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/src/events/SDL_events.c#L2006-L2031)).
  - The filter set with `SDL_SetEventFilter` and every `SDL_AddEventWatch` callback see them. `SDL_PollEvent` never does.
  - Each event's documentation says it "must be handled in a callback set with SDL_AddEventWatch()" ([SDL:include/SDL3/SDL_events.h#L92-L115](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/include/SDL3/SDL_events.h#L92-L115)).
  - README-android: "you must handle them in an event callback because the OS may not give you any processing time after the events are delivered" ([#L243-L305](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/docs/README-android.md#L243-L305)).
  - On Android these callbacks run on `SDLThread`, inside the pump. Focus, resize and touch are pushed from the UI thread, so a watch sees those on the UI thread.
- **Blocking on pause.**
  - `SDL_HINT_ANDROID_BLOCK_ON_PAUSE` is on by default. While paused, the pump waits with no timeout until a resume or quit comes, and SDL's own audio is paused ([SDL_androidevents.c#L90](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/src/video/android/SDL_androidevents.c#L90), [#L202-L234](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/src/video/android/SDL_androidevents.c#L202-L234)).
  - With the hint off, a pump that would not wait waits 100 ms while paused.
  - Either way, platform's `ProcessEvents`, a task pinned to the main thread, would hold that thread inside `SDL_PumpEvents` while the app is in the background. Every other pinned task waits behind it.
- **The surface.**
  - SDL exposes the `ANativeWindow` as `SDL_PROP_WINDOW_ANDROID_WINDOW_POINTER`. `SDL_PROP_WINDOW_ANDROID_SURFACE_POINTER` is the EGL surface ([SDL:include/SDL3/SDL_video.h#L1529-L1534](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/include/SDL3/SDL_video.h#L1529-L1534)).
  - `onNativeSurfaceCreated` sets the pointer anew. `onNativeSurfaceDestroyed` sets it to NULL and releases the window ([SDL_android.c#L1262-L1347](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/src/core/android/SDL_android.c#L1262-L1347)).
  - It waits for `SDLThread` only for an OpenGL window (#L1318-L1328). For a Vulkan window the UI thread goes on at once.
  - There is no SDL event for the surface itself: the game sees the minimize and the background events after the surface is gone, and the foreground events after the new one exists.
- **What the GPU side has to do.**
  - Vulkan: "vkCreateAndroidSurfaceKHR increments the ANativeWindow's reference count, and vkDestroySurfaceKHR will decrement it", and only one `VkSurfaceKHR` may exist for a window at a time ([Vulkan-Docs wsi.adoc#L107-L122](https://github.com/KhronosGroup/Vulkan-Docs/blob/ec77e84a2a1d5c56f4fead970a1db9150ec39d1b/chapters/VK_KHR_surface/wsi.adoc#L107-L122)). So SDL's release does not free memory under a swapchain still in use. Acquire and present fail instead.
  - SDL's own GPU backend handles this case. It notes "Android can destroy the surface at any time when the app goes into the background, even after successfully acquiring a swapchain texture and before presenting it". On `VK_ERROR_SURFACE_LOST_KHR` it destroys the surface and makes a new one from the current window pointer ([SDL:src/gpu/vulkan/SDL_gpu_vulkan.c#L10139-L10155](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/src/gpu/vulkan/SDL_gpu_vulkan.c#L10139-L10155), [#L10219-L10224](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/src/gpu/vulkan/SDL_gpu_vulkan.c#L10219-L10224), [#L10896-L10900](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/src/gpu/vulkan/SDL_gpu_vulkan.c#L10896-L10900)).
  - wgpu-native takes the window through `WGPUSurfaceSourceAndroidNativeWindow`, and answers `WGPUSurfaceGetCurrentTextureStatus_Lost` and `_Outdated` (`webgpu.h` in the v29.0.1.1 release). How Rust wgpu reports Android's loss through those is the GPU research's to find.
  - Only one surface per window also means the SDL window must not be made with `SDL_WINDOW_OPENGL`, or SDL makes an EGL surface on it ([SDL:src/video/android/SDL_androidwindow.c#L72-L93](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/src/video/android/SDL_androidwindow.c#L72-L93)).
- **Size and scale.**
  - "Android only supports one window", and `SDL_CreateWindow` waits until the activity is active ([SDL_androidwindow.c#L44-L60](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/src/video/android/SDL_androidwindow.c#L44-L60)).
  - The window's size is the surface's in pixels, and `SDL_EVENT_WINDOW_RESIZED` carries pixels ([SDL:src/video/android/SDL_androidvideo.c#L298-L299](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/src/video/android/SDL_androidvideo.c#L298-L299)).
  - The display's content scale is `densityDpi / 160` (`SDLSurface.java#L143-L155`, `SDL_androidvideo.c#L186-L208`), the fork's scale too. How `SDL_GetWindowDisplayScale` combines them was not traced.

**Against what platform publishes.** On the map's branch, platform publishes:

- `ApplicationSuspendedEvent` and `ApplicationResumedEvent`, from two window changes that name no window (cog `0d12546b`, [#1152](https://github.com/dvoyni/cog/issues/1152));
- a 0x0 resize while Android holds no native window.

SDL gives the same facts, with three differences:

- **The suspend comes earlier.** SDL suspends at `onPause`, so opening the recent apps and coming straight back is a suspend and a resume. On the device the fork's `onStop` took only the focus away then ([#1158's device record](https://github.com/dvoyni/cog/issues/1158#issuecomment-7434969867)).
- **The order inverts.** SDL queues the minimize, then calls the watch at once. A plugin that reports the suspend from its watch reports it before the queued minimize, while the device and platform's tests have the suspend after the 0x0 resize. Keeping platform's order means the plugin holds the suspend back until it has read the queue.
- **The native handle changes.** It changes on every return, and platform's `NativeHandle` is reported only at `WindowChangeOpened` (`plugins/platform/windowchange.go`). Today that does not matter, because the gogpu plugin's `CreateSurface` attaches to the surface the fork remakes itself. With separate window and GPU plugins, gfx makes the surface from the handle, so the new handle has to reach it.

### Touch, the back key and text

- **Touch.**
  - `SDLSurface.onTouch` makes finger positions run from 0 to 1 over the surface ([SDLSurface.java#L242-L330](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/android-project/app/src/main/java/org/libsdl/app/SDLSurface.java#L242-L330)).
  - `Android_OnTouch` turns actions into `SDL_EVENT_FINGER_DOWN`, `_MOTION`, `_UP` and `_CANCELED` ([SDL:src/video/android/SDL_androidtouch.c#L69-L109](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/src/video/android/SDL_androidtouch.c#L69-L109)). The finger ID is the pointer ID plus one.
  - `SDL_TouchFingerEvent` carries the touch and finger IDs, x and y from 0 to 1, dx and dy, pressure and the window ID ([SDL_events.h#L781-L794](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/include/SDL3/SDL_events.h#L781-L794)).
  - A stylus or an eraser goes to SDL's pen events, and a mouse to mouse events.
  - SDL marks no finger primary: the plugin keeps the first finger down itself, as input's model wants.
  - By default SDL also makes mouse events from touch (`SDL_HINT_TOUCH_MOUSE_EVENTS`, on). A plugin that maps fingers itself turns that hint off, or drops mouse events whose `which` is `SDL_TOUCH_MOUSEID`.
- **The back key.**
  - `AKEYCODE_BACK` is `SDL_SCANCODE_AC_BACK` ([SDL:src/video/android/SDL_androidkeyboard.c#L78](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/src/video/android/SDL_androidkeyboard.c#L78)), and README-android offers it "for any purpose" (#L573).
  - `handleKeyEvent`, the surface view's key listener, sends a key's down and up to SDL and answers handled ([SDLActivity.java#L1467-L1535](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/android-project/app/src/main/java/org/libsdl/app/SDLActivity.java#L1467-L1535)). So a back key press does not finish the activity.
  - The system's back runs in `onBackPressed` unless `SDL_HINT_ANDROID_TRAP_BACK_BUTTON` is set (#L723-L741). Which presses still reach it, such as the back gesture, wants the device.
  - The volume, camera and zoom keys are left to Android (`dispatchKeyEvent`, #L803-L823), as the fork leaves the volume keys.
- **Text input.**
  - `SDL_StartTextInput` shows the soft keyboard from the UI thread.
  - The IME commits through `SDLInputConnection` as `SDL_EVENT_TEXT_INPUT` ([SDL_androidkeyboard.c#L384-L455](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/src/video/android/SDL_androidkeyboard.c#L384-L455), [SDL_android.c#L1592-L1598](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/src/core/android/SDL_android.c#L1592-L1598)).
  - That is the "thin Java subclass with a hidden `EditText`" the Android map left open (feuds-26#204), already written.
- **URLs.** `SDL_OpenURL` is implemented on Android through JNI ([SDL:src/misc/android/SDL_sysurl.c#L28](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/src/misc/android/SDL_sysurl.c#L28)).
- **Safe area.**
  - From API 30, `onApplyWindowInsets` joins the system bar, gesture, tappable and cutout insets ([SDLSurface.java#L209-L234](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/android-project/app/src/main/java/org/libsdl/app/SDLSurface.java#L209-L234)).
  - The game reads the result with `SDL_GetWindowSafeArea` and is told of a change by `SDL_EVENT_WINDOW_SAFE_AREA_CHANGED`.
  - README-android: "As of Android 15, SDL windows cover the entire screen" ([#L326-L330](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/docs/README-android.md#L326-L330)).
- **Logs.** SDL's own log goes to logcat (`__android_log_write`, [SDL:src/SDL_log.c#L754](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/src/SDL_log.c#L754)). A Go game's standard log still goes to stderr, so the map's open item, a writer over `__android_log_write`, stays.

### Assets and paths

- **Assets.** `SDL_IOFromFile` with a relative path tries the internal storage path, then the APK's assets through `AAssetManager` ([SDL:src/io/SDL_iostream.c#L885-L956](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/src/io/SDL_iostream.c#L885-L956)). It does not list folders.
  - cog's `filesystemsandroid` lists from the APK's own zip directory and reads bytes through an `AAssetManager` it keeps (cog `f12309a6`, [#1173](https://github.com/dvoyni/cog/issues/1173)), so it keeps its own reader.
  - What changes is where it gets the activity: `SDL_GetAndroidActivity()`, a local JNI reference, and `SDL_GetAndroidJNIEnv()`, in place of the fork's `gogpu.CurrentAndroidActivity()` ([SDL:include/SDL3/SDL_system.h#L307-L351](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/include/SDL3/SDL_system.h#L307-L351)).
- **Paths.**
  - `SDL_GetAndroidInternalStoragePath()` is `Context.getFilesDir()`, the directory a game gives `NewDiskWriteFS` (#L440-L459).
  - The external storage and cache paths follow it (#L476-L522).
  - `SDL_GetBasePath` answers `"./"` on Android.

### Go's c-shared build on Android

- **Support.** c-shared is supported on android/arm64 ([go:src/internal/platform/supported.go#L179-L189](https://github.com/golang/go/blob/go1.27.4/src/internal/platform/supported.go#L179-L189)). Android always links externally with cgo (#L116-L118), so `CC` is the NDK's clang, as the map already builds.
- **Signals.** In c-shared "the Go runtime will initialize signals when the shared library is loaded". It installs only the synchronous signals and SIGPIPE, and passes faults in non-Go code on to the handlers already there ([go:src/os/signal/doc.go#L176-L202](https://github.com/golang/go/blob/go1.27.4/src/os/signal/doc.go#L176-L202)).
- **Issues.**
  - [golang/go#29674](https://github.com/golang/go/issues/29674), on Bionic's TLS layout, was fixed in Go 1.13.
  - Open and recent ones are narrow: [#82395](https://github.com/golang/go/issues/82395), missing AES detection in a non-dumpable process on Android 16; [#78480](https://github.com/golang/go/issues/78480), android/386, fixed.
  - None bears on an SDL-loaded library more than on the fork's NativeActivity one.
- **Precedent for c-shared on Android.** gomobile builds Android apps as c-shared ([golang/mobile:cmd/gomobile/build_androidapp.go#L72-L82](https://github.com/golang/mobile/blob/1141fba19917c1cb7abbe3fd785d0b301414fd4e/cmd/gomobile/build_androidapp.go#L72-L82)), as the map's fork does.
- **wgpu-native's Android library.**
  - `wgpu-android-aarch64-release.zip` holds `libwgpu_native.so` (10 MB) and a static `.a`.
  - The `.so` is built for API 21 with NDK r29. Its LOAD segments are 16 KB aligned, it needs only `libandroid`, `libdl`, `libm` and `libc`, and it has no SONAME.
  - Opened by its file name from the app's library directory, it needs none.

### Precedent

- **go-sdl2, SDL2 with cgo.**
  - Its README sends Android users to go-sdl2-examples' `examples/android`. That example is a c-shared library with `//export SDL_main` and `runtime.LockOSThread()`, built with `-extldflags=-Wl,-soname,…`. SDL is linked statically, so `getLibraries` names only the game's library, and the APK is built with Gradle.
  - Sources: [veandco/go-sdl2 README](https://github.com/veandco/go-sdl2#faq), [go-sdl2-examples `examples/android/main.go#L182-L184`](https://github.com/veandco/go-sdl2-examples/blob/f382722f5fa5ac94ae39ec344227f9f71edc56e5/examples/android/main.go#L182-L184).
- **The purego bindings of SDL3** support neither Android nor iOS:
  - [jupiterrider/purego-sdl3](https://github.com/jupiterrider/purego-sdl3/tree/8523da70a0417adda4233281ab44f5cc5b157d9b): "Only the above-mentioned operating systems" (macOS, Linux, FreeBSD and Windows). Its loader has no Android case.
  - [Zyko0/go-sdl3](https://github.com/Zyko0/go-sdl3/tree/0cfbcf583c36ccfa7b04e6a49f0fc50868251428): Windows, Linux, macOS and, experimentally, WebAssembly. Its `LoadLibrary` takes an explicit path.
- **No Go project under SDL3 on Android was found.**

## iOS

### main, SDL_RunApp and the Go archive

- **What SDL provides.**
  - On iOS, `SDL_main.h` defines `SDL_MAIN_NEEDED`: "SDL provides a main function that creates an application delegate and starts the application run loop" ([SDL:include/SDL3/SDL_main.h#L170-L177](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/include/SDL3/SDL_main.h#L170-L177)).
  - That main is `return SDL_RunApp(argc, argv, SDL_main, NULL);` ([SDL:include/SDL3/SDL_main_impl.h#L132-L136](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/include/SDL3/SDL_main_impl.h#L132-L136)).
  - A C file of the game's own can write the same line, naming a Go export as the function. `SDL_RunApp` is "called once, near startup, from the process's initial thread" ([SDL_main.h#L551-L582](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/include/SDL3/SDL_main.h#L551-L582)).
- **What `SDL_RunApp` does on iOS.**
  - It keeps the function and calls `UIApplicationMain` with SDL's scene delegate, or its application delegate before iOS 13 ([SDL:src/video/uikit/SDL_uikitappdelegate.m#L43-L64](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/src/video/uikit/SDL_uikitappdelegate.m#L43-L64)).
  - When the scene connects, or launching finishes, SDL schedules `postFinishLaunch` with a delay of 0 (#L460-L462, #L707-L708).
  - `postFinishLaunch` turns SDL's event pump on, calls the function on the main thread, and turns the pump off when it returns (#L549-L562, #L625-L645).
  - If it returns, SDL does not exit, "to support applications that do setup in their main function and then allow the Cocoa event loop to run" (#L641-L644).
- **The Go side.**
  - `GOOS=ios` supports c-archive but not c-shared ([go:src/internal/platform/supported.go#L157-L189](https://github.com/golang/go/blob/go1.27.4/src/internal/platform/supported.go#L157-L189)).
  - README-ios: "on Apple platforms, main() cannot be in a dynamically loaded library" ([SDL:docs/README-ios.md#L27](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/docs/README-ios.md#L27)).
  - So the game is a c-archive, linked into the app's executable beside the C `main`.
  - Building it takes `CGO_ENABLED=1` and a `CC` that runs Xcode's clang for the iPhone SDK. Go's own wrapper is [misc/ios/clangwrap.sh](https://github.com/golang/go/blob/go1.27.4/misc/ios/clangwrap.sh), and gomobile sets the same per target, device or simulator ([golang/mobile:cmd/gomobile/env.go#L224-L289](https://github.com/golang/mobile/blob/1141fba19917c1cb7abbe3fd785d0b301414fd4e/cmd/gomobile/env.go#L224-L289)).
  - The archive's runtime starts from a static constructor, before `main`, and finishes on a thread of its own. `main.main` is never run ([go:src/runtime/libinit.go#L28-L46](https://github.com/golang/go/blob/go1.27.4/src/runtime/libinit.go#L28-L46), [proc.go#L285-L287](https://github.com/golang/go/blob/go1.27.4/src/runtime/proc.go#L285-L287)).
  - An exported Go function called from `postFinishLaunch` runs on the iOS main thread for its whole call.
- **Go issues on iOS c-archives.**
  - [golang/go#60694](https://github.com/golang/go/issues/60694): Xcode 15's new linker crashed c-archives at start-up, and is fixed.
  - [#31022](https://github.com/golang/go/issues/31022): App Store submission needed `-w`, from the bitcode years.
  - Whether either still matters with today's Xcode was not checked.
- **SDL3's xcframework.**
  - `SDL3-3.4.22.dmg` holds `SDL3.xcframework`, with slices `ios-arm64`, `ios-arm64_x86_64-simulator`, `macos-arm64_x86_64`, `tvos-arm64` and `tvos-arm64_x86_64-simulator`.
  - Its iOS binary is a dynamic library (`MH_DYLIB`, install name `@rpath/SDL3.framework/SDL3`, iOS 11.0 minimum), linking only system libraries and frameworks.
  - README-ios: "select "Embed & Sign" for the SDL3.xcframework" ([#L36](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/docs/README-ios.md#L36)).
  - SDL publishes no static iOS library. Its CMake can build for iOS, but whether a static build works there was not checked.
- **Reaching SDL from Go.** The C `main` links SDL3.framework, so its symbols are in the process before Go calls anything. purego's `Dlsym(RTLD_DEFAULT, name)` searches every loaded image ([purego:dlfcn_darwin.go#L9](https://github.com/ebitengine/purego/blob/3fc0c5fee75d22b9514d778832e130f2697698a8/dlfcn_darwin.go#L9)), so it should find them. That was not tried on iOS.
- **Sizes.** Window sizes are in points, and `SDL_GetWindowSizeInPixels` gives pixels ([README-ios.md#L84-L94](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/docs/README-ios.md#L84-L94)). That matches platform's split of `Size` and `FramebufferSize`. iOS has one full-screen window (#L224-L225).

### The polling loop or main callbacks

- **The classic loop is allowed.** README-main-functions:
  - "iOS would rather you return from main() immediately and then it will let you know that it's time to update and draw the next frame of video", where Emscripten "absolutely requires this to function at all" ([SDL:docs/README-main-functions.md#L94-L99](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/docs/README-main-functions.md#L94-L99));
  - "The primary way we expect people to write SDL apps is still with SDL_main, and this is not intended to replace it" (#L116-L117).
- **How the classic loop keeps UIKit alive.** Inside `SDL_PumpEvents`, `UIKit_PumpEvents` runs the main run loop in the default and the tracking modes, for as long as it finds sources to handle ([SDL:src/video/uikit/SDL_uikitevents.m#L150-L179](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/src/video/uikit/SDL_uikitevents.m#L150-L179)). Touches, lifecycle callbacks and display changes reach the app only there.
- **Why that does not suit cog's loop.** cog's main loop parks in `WaitMainThread` on a Go channel between ticks (`kernel/supervisor.go`), and platform's `ProcessEvents` runs only when its kernel schedules it. While the main thread is parked, UIKit runs nothing: no touch, no lifecycle callback. If the game stops ticking in the background, it would never be told it has returned. A loop that waits in SDL instead would need the kernel's wake to reach SDL as well.
- **The two per-frame callbacks.**
  - **Main callbacks.** `SDL_EnterAppMainCallbacks(argc, argv, init, iterate, event, quit)` can be called from the function `SDL_RunApp` runs, without `SDL_main.h`'s macros ([SDL_main.h#L609](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/include/SDL3/SDL_main.h#L609)).
    - On iOS it starts a `CADisplayLink` and returns. Each frame `SDL_IterateMainCallbacks(true)` pumps events, hands each queued event to the event callback and calls the iterate callback ([SDL:src/main/ios/SDL_sysmain_callbacks.m#L45-L95](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/src/main/ios/SDL_sysmain_callbacks.m#L45-L95), [SDL:src/main/SDL_main_callbacks.c#L54-L136](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/src/main/SDL_main_callbacks.c#L54-L136)).
    - SDL drains the queue itself here, so platform's pump would read from what the event callback kept, not from `SDL_PollEvent`.
  - **The animation callback.** `SDL_SetiOSAnimationCallback(window, interval, callback, param)` runs the callback from the view controller's `CADisplayLink` ([SDL:include/SDL3/SDL_system.h#L243-L296](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/include/SDL3/SDL_system.h#L243-L296), [SDL:src/video/uikit/SDL_uikitviewcontroller.m#L159-L188](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/src/video/uikit/SDL_uikitviewcontroller.m#L159-L188)).
    - The function returns after setting it, and UIKit's own run loop runs between frames.
    - The queue stays the app's, so `ProcessEvents` can still poll it. README-ios gives this pattern for Game Center ([#L247-L285](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/docs/README-ios.md#L247-L285)).
- **Either way** the callback calls `Supervisor.TickMainThread`, which never waits, as the map's notes foresee. A pinned job made ready between frames then waits up to one display frame. Each callback is a fresh cgo call on the main thread.

### The lifecycle and Metal

- **Delivery.**
  - The six application events reach only the filter and the watches, as on Android ([SDL_events.c#L2006-L2031](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/src/events/SDL_events.c#L2006-L2031)).
  - They come from UIKit's callbacks: `applicationWillResignActive` gives WILL_ENTER_BACKGROUND, `applicationDidEnterBackground` DID_ENTER_BACKGROUND, `applicationWillEnterForeground` WILL_ENTER_FOREGROUND, `applicationDidBecomeActive` DID_ENTER_FOREGROUND, `applicationWillTerminate` TERMINATING and `applicationDidReceiveMemoryWarning` LOW_MEMORY ([SDL_events.h#L90-L113](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/include/SDL3/SDL_events.h#L90-L113)).
  - All of these run on the main thread, from the run loop: during a pump in the classic loop, or between display-link frames with the callbacks.
  - README-ios on terminating: "you have 5 seconds to save all your state or the app will be terminated" ([#L122-L178](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/docs/README-ios.md#L122-L178)).
- **Metal in the background.**
  - Apple: "If a Metal command queue tries to schedule command buffers after the app moves in the background, the system prevents those commands from executing", and "When your app is deactivated, stop sending work to Metal" ([Preparing your Metal app to run in the background](https://developer.apple.com/documentation/metal/preparing-your-metal-app-to-run-in-the-background)).
  - So the GPU side must stop submitting and presenting by the time the watch for WILL_ENTER_BACKGROUND returns, and the watch runs on the main thread. gfx's submit and present need not run there under wgpu, so the watch has to wait for them.
- **The surface.**
  - `SDL_Metal_CreateView(window)` gives a UIView backed by a `CAMetalLayer`, and `SDL_Metal_GetLayer` the layer. Both are main-thread calls ([SDL:include/SDL3/SDL_metal.h#L55-L103](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/include/SDL3/SDL_metal.h#L55-L103)).
  - The window is made with `SDL_WINDOW_METAL`.
  - wgpu-native takes the layer through `WGPUSurfaceSourceMetalLayer`.
  - On iOS the layer is not taken away in the background, unlike Android's window.
- **Touch and the screen.**
  - Touch is the same finger events, from the view's `touchesBegan` and the rest ([SDL:src/video/uikit/SDL_uikitview.m#L332-L432](https://github.com/libsdl-org/SDL/blob/4efb4a0d95e8187a77f2574d197e6843e483c5bf/src/video/uikit/SDL_uikitview.m#L332-L432)).
  - The safe area comes from `safeAreaInsetsDidChange`, read with `SDL_GetWindowSafeArea` (#L472-L479).
  - `SDL_HINT_IOS_HIDE_HOME_INDICATOR` sets the home indicator; by default it is dimmed in full screen.
  - iOS has no back key.

### Loading wgpu-native

- **The release.** wgpu-native v29.0.1.1's `ios-aarch64`, `ios-aarch64-simulator` and `ios-x86_64-simulator` zips each hold:
  - `include/webgpu/webgpu.h` and `wgpu.h`;
  - `lib/libwgpu_native.a` (34 MB for the device);
  - `lib/libwgpu_native.dylib` (7 MB).

  The crate builds both `cdylib` and `staticlib`. The dylib's install name is the CI runner's path, it targets iOS 10.0, and it links Metal, QuartzCore, Foundation, CoreFoundation, libobjc and libiconv.
- **Apple's rules.**
  - "iOS … support third-party frameworks but don't support third-party standalone dynamic libraries, which are those outside a framework bundle, typically with the .dylib filename extension" ([Placing content in a bundle](https://developer.apple.com/documentation/bundleresources/placing-content-in-a-bundle)).
  - Apple's developer support on `dlopen`: "there's no blanket prohibition against using dlopen", but "you can only use it to load a library that's part of the OS or embedded within your app (and correctly signed)" ([forum thread 130502](https://developer.apple.com/forums/thread/130502), [thread 711730](https://developer.apple.com/forums/thread/711730)). These are support answers, not App Review's.
  - App Review guideline 2.5.2 forbids downloading code, not loading what is in the bundle.
- **The first way: the dylib in a framework.**
  1. Wrap it in `wgpu_native.framework`, and set its install name to `@rpath/wgpu_native.framework/wgpu_native` with `install_name_tool -id`.
  2. Embed it in the app's `Frameworks/` and sign it.
  3. Open it with `purego.Dlopen` by its path inside the bundle.

  This is how SDL3.framework is already shipped, and it keeps purego's loading the same as on the desktop.
- **The second way: the static library linked into the app.**
  1. Link `libwgpu_native.a` and its system frameworks into the app's executable.
  2. Give purego each function's address from a small cgo file, as `uintptr(unsafe.Pointer(C.wgpuCreateInstance))`.

  purego takes its own C function addresses that way ([purego:internal/cgo/syscall_cgo_unix.go#L49](https://github.com/ebitengine/purego/blob/3fc0c5fee75d22b9514d778832e130f2697698a8/internal/cgo/syscall_cgo_unix.go#L49)). Naming each function in C also makes the linker keep it.
  - That file names every wgpu function cog calls, so it would be generated from the list the binding registers.
  - `Dlsym(RTLD_DEFAULT, …)` on a statically linked symbol is not a reliable alternative: the linker drops archive members nothing references, and may hide or strip exports. That is standard linker behaviour, not checked here.
- **Precedent for the static way.** cogentcore/webgpu links wgpu-native's static library with cgo for `ios,arm64` (`#cgo ios,arm64 LDFLAGS: -L${SRCDIR}/lib/ios/arm64 -lwgpu_native`, [wgpu/wgpu.go#L22-L29](https://github.com/cogentcore/webgpu/blob/834052c4/wgpu/wgpu.go#L22-L29)), with cgo bindings rather than purego. The archived rajveermalviya/go-webgpu, its source, ships iOS static libraries too.

### purego on iOS arm64

- **Tier and cgo.**
  - purego's README lists "iOS: amd64, arm64" and "Android: amd64, arm64" in Tier 1, with the note "These architectures require CGO_ENABLED=1 to compile" ([purego:README.md#L27-L57](https://github.com/ebitengine/purego/blob/3fc0c5fee75d22b9514d778832e130f2697698a8/README.md#L27-L57)). Neither carries the notes that limit structs.
  - Without cgo on iOS the build fails on purpose ([purego:is_ios.go#L4-L13](https://github.com/ebitengine/purego/blob/3fc0c5fee75d22b9514d778832e130f2697698a8/is_ios.go#L4-L13)), and `internal/fakecgo` is not used there.
- **Structs by value.**
  - `RegisterFunc` allows them on android, darwin, ios, linux and windows on amd64 and arm64 ([purego:func.go#L71](https://github.com/ebitengine/purego/blob/3fc0c5fee75d22b9514d778832e130f2697698a8/func.go#L71), [#L654-L665](https://github.com/ebitengine/purego/blob/3fc0c5fee75d22b9514d778832e130f2697698a8/func.go#L654-L665)).
  - "On Apple ARM64 platforms (macOS and iOS), purego handles proper alignment of struct arguments when passing them on the stack" (#L106-L110).
  - `isDarwin` covers `ios` too (#L683), so iOS takes macOS's arm64 paths in `struct_arm64.go`.
- **Callbacks.**
  - `NewCallback` is built for darwin (which covers ios), freebsd, linux on arm64 among others, and netbsd ([purego:syscall_unix.go#L4](https://github.com/ebitengine/purego/blob/3fc0c5fee75d22b9514d778832e130f2697698a8/syscall_unix.go#L4)).
  - Struct arguments and results in callbacks are allowed on android, darwin, ios and linux on amd64 and arm64 ([func.go#L670-L679](https://github.com/ebitengine/purego/blob/3fc0c5fee75d22b9514d778832e130f2697698a8/func.go#L670-L679)). That is v0.11's "Support structs as arguments and return values in callbacks".
  - At most 2000 callbacks are kept, never freed ([syscall_unix.go#L22-L44](https://github.com/ebitengine/purego/blob/3fc0c5fee75d22b9514d778832e130f2697698a8/syscall_unix.go#L22-L44)).
- **Testing.**
  - "TODO: Add an iOS job that runs the test suite on the iOS Simulator … Deprioritized because the iOS arm64 ABI matches macOS arm64" ([purego:.github/workflows/test.yml#L408-L414](https://github.com/ebitengine/purego/blob/3fc0c5fee75d22b9514d778832e130f2697698a8/.github/workflows/test.yml#L408-L414)).
  - Android is tested on amd64 only (#L342-L346).
  - So purego's struct and callback support holds by code on iOS arm64 and is tested only through macOS arm64. On Android arm64 it is tested through linux/arm64.
- **Precedent.** Ebitengine v2.10.6 calls `purego.Dlopen` and `purego.Dlsym` on iOS, and uses `purego/objc`, inside a gomobile c-archive ([ebiten:internal/ui/ui_ios.go#L48](https://github.com/hajimehoshi/ebiten/blob/v2.10.6/internal/ui/ui_ios.go#L48), [#L101-L125](https://github.com/hajimehoshi/ebiten/blob/v2.10.6/internal/ui/ui_ios.go#L101-L125)).

### Precedent

- **Go under SDL on iOS.** go-sdl2: "There is currently no support for iOS yet" ([README](https://github.com/veandco/go-sdl2#faq)). The two purego SDL3 bindings name no iOS either. No Go project under SDL2 or SDL3 on iOS was found.
- **Go as a c-archive on iOS.** gomobile's `bind` builds c-archives and makes an xcframework of them ([golang/mobile:cmd/gomobile/bind_iosapp.go#L273-L288](https://github.com/golang/mobile/blob/1141fba19917c1cb7abbe3fd785d0b301414fd4e/cmd/gomobile/bind_iosapp.go#L273-L288), [#L378-L379](https://github.com/golang/mobile/blob/1141fba19917c1cb7abbe3fd785d0b301414fd4e/cmd/gomobile/bind_iosapp.go#L378-L379)). Ebitengine's mobile builds use a fork of it.

## What the Android map built, and what of it carries over

The map's work is in two places:

- the fork, `dvoyni/gogpu` `aed5f6f`;
- cog, on the map's branch (`c64b5861` to `f12309a6`).

| What | Built for the map | Under SDL3 |
|---|---|---|
| **Entry point** | A C `ANativeActivity_onCreate` in the fork starts `main.main`, found with `dlsym`, on a locked goroutine; `hasCode="false"` ([#1144](https://github.com/dvoyni/cog/issues/1144)) | **Replaced.** SDLActivity loads `libSDL3.so` and `libmain.so` and calls `SDL_main` on `SDLThread`, so the game exports `SDL_main` in place of a `main`. The APK gains `classes.dex` from SDL's `.aar` and `hasCode="true"`. The rule that the main thread is a thread of its own, not the UI thread, carries over. |
| **Surface format** | gfx takes the first format the surface offers, BGRA8Unorm before RGBA8Unorm; Android's Vulkan offers only RGBA8Unorm (cog `c64b5861`, [#1146](https://github.com/dvoyni/cog/issues/1146), [#1148](https://github.com/dvoyni/cog/issues/1148)). An opaque window takes Inherit where the surface offers no Opaque, which the moto g06 needed (fork `139ae43`) | **gfx's choice carries over as it is**, since it is in gfx. The alpha mode fallback was the fork's, so a wgpu-native GPU plugin has to choose from the surface's capabilities in the same way. |
| **Surface coming and going** | The fork makes the surface at the native window's arrival and releases it after an acknowledgement. `onNativeWindowDestroyed` waits up to 2 s; a frame between acquire and present keeps its surface until its `EndFrame` (fork `139ae43`, `aed5f6f`, [#1145](https://github.com/dvoyni/cog/issues/1145), [#1172](https://github.com/dvoyni/cog/issues/1172)) | **Replaced, with a gap.** SDL waits for nothing on a Vulkan window and sends no surface event. The Vulkan surface keeps its own reference to the window, so a frame in flight fails rather than crashes. The GPU plugin makes a new surface from the window pointer SDL gives after the return. Platform has no change that carries a new `NativeHandle`. |
| **Suspend and resume** | `ApplicationSuspendedEvent` and `ApplicationResumedEvent`, in order with the window changes, from the fork's `onStop` and `onStart` (cog `0d12546b`, [#1152](https://github.com/dvoyni/cog/issues/1152)) | **Platform's events carry over;** only their source changes, to SDL's background and foreground events in an event watch. SDL's suspend comes at `onPause`, which is earlier, and its watch runs before the queued minimize, so the documented order needs the plugin's care. SDL blocks its pump while paused by default. |
| **Touch** | The fork reads the input queue on its own thread, giving each finger an ID with the first primary (#1147). The gogpu plugin reports the primary finger or stylus as touch through `Change.PointerKind`, and a cancel as the leave alone, from which input makes up the release (cog `992e4bbf`, [#1150](https://github.com/dvoyni/cog/issues/1150)); the finger mouse and ui's long press ([#1156](https://github.com/dvoyni/cog/issues/1156), [#1157](https://github.com/dvoyni/cog/issues/1157)) | **input's and ui's side carries over whole.** The fork's input thread is replaced by SDL's finger events, which include a cancel. The window plugin keeps the first finger down itself and turns positions from 0 to 1 into points. SDL's mouse made from touch is turned off or dropped. |
| **Back key** | The fork reports `AKEYCODE_BACK` as handled `KeyBrowserBack`, and the volume keys stay the system's; input has `KeyBrowserBack` (cog `fa9b1f77`, [#1151](https://github.com/dvoyni/cog/issues/1151)) | **Carries over.** The source is `SDL_SCANCODE_AC_BACK`. SDL's view consumes back and leaves the volume keys to Android, as the fork did. |
| **Assets and data path** | `filesystemsandroid`'s asset mount, indexed from the APK's zip directory and read through a kept `AAssetManager`, and `InternalDataPath`, both from the fork's `CurrentAndroidActivity` (cog `f12309a6`, [#1173](https://github.com/dvoyni/cog/issues/1173)) | **The mount carries over; its source of the activity changes** to `SDL_GetAndroidActivity` and `SDL_GetAndroidJNIEnv`. The data path is `SDL_GetAndroidInternalStoragePath`. The adapter imports no fork then. |
| **APK build** | aapt2, a Go zip step adding the `.so` stored, `zipalign -P 16`, apksigner; NDK r29's clang for c-shared ([#1158](https://github.com/dvoyni/cog/issues/1158)) | **Carries over, plus one d8 step,** with `libSDL3.so` and `libwgpu_native.so` added beside the game's library. |
| **Gamepads** | The gamepad plugin builds for Android and finds none (#1153) | Unchanged: gamepads through SDL are out of the map's scope. |
| **Left open by the map** | Text input and URLs, logcat, the safe area | **SDL brings text input** (`SDL_StartTextInput` with its `InputConnection`), **`SDL_OpenURL` and `SDL_GetWindowSafeArea`.** Go's log to logcat stays open. |

## What was run

On this machine, Windows, with Go 1.27.4, NDK r29 and build-tools 37.0.0:

- **A scratch Go library** with `//export SDL_main` that loads `libSDL3.so` and registers `SDL_GetVersion` through purego v0.11.3:
  - It was built with `GOOS=android GOARCH=arm64 CGO_ENABLED=1`, `CC` the NDK's `clang.exe --target=aarch64-linux-android29`, `-buildmode=c-shared -ldflags=-extldflags=-Wl,-soname,libmain.so`.
  - `llvm-nm -D` shows `SDL_main` defined and exported.
  - `llvm-readelf -d` shows `libmain.so` as its SONAME, and only `liblog`, `libdl` and `libc` as needed, so no link against `libSDL3.so`.
  - Its LOAD segments are 16 KB aligned.
  - It was not run on a device.
- **d8** (`com.android.tools.r8.D8 --release --min-api 29 --lib android-35/android.jar`) turned the `.aar`'s `classes.jar` into a 94 KB `classes.dex` with no warning.
- **The release archives were listed and inspected:**
  - SDL's `.aar`: classes, `libSDL3.so` alignment and `abi.json`;
  - SDL's `.dmg`: the xcframework's slices and the Mach-O type;
  - wgpu-native's Android and iOS zips: the files, and the `.so`'s alignment, needed libraries and SONAME.
- **iOS:** nothing was built, since it needs macOS and Xcode.

## Gaps and questions for the spec

- **Not verified, needs a device.**
  - purego's `dlopen("libSDL3.so")` from `libmain.so` within the app's linker namespace.
  - The whole APK: SDLActivity starting `SDL_main`, the lifecycle trips, touch and back.
  - Which back presses reach `onBackPressed`.
- **Not verified, needs a Mac.**
  - The c-archive with a C `main` and SDL3.xcframework.
  - purego reaching SDL through `RTLD_DEFAULT`.
  - Either way of loading wgpu-native.
  - Whether golang/go#31022 or #60694 still bite.
- **A new native handle.** Platform reports a window's `NativeHandle` only when it opens. On Android, SDL's window pointer changes on every return, and gfx has to make a new surface from it.
- **Blocking on pause.** SDL's default blocks the pump, and so the main thread, while the app is in the background. With the hint off, the pump waits 100 ms per call instead. The spec says which, and what the kernel's other pinned tasks do meanwhile.
- **The order of suspend against the minimize,** when the suspend comes from a watch and the minimize from the queue.
- **Metal in the background.** On iOS the watch for WILL_ENTER_BACKGROUND runs on the main thread and must not return while gfx may still submit or present from another thread.
- **The iOS loop.** cog's `WaitMainThread` loop gives UIKit no time. The spec picks main callbacks, where SDL drains the queue into the event callback, or the animation callback, where the queue stays the app's.
- **The entry point per target.**
  - The desktop's `main` cannot be the entry on Android or iOS. There the game's entry is an exported C function: `SDL_main` on Android, and whatever the C `main` names on iOS.
  - Where that export lives, in the game or in a small cgo package cog ships, is for the spec.
- **Shipping on iOS.** wgpu-native's iOS dylib is not shippable as it is: it has to be wrapped in a framework, or the static library linked in instead.
