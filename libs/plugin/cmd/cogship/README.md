# cogship

`github.com/dvoyni/cog/libs/plugin/cmd/cogship` builds a game with every
plugin's `redist` tree laid beside its executable, a Windows executable
holding its icon and version, or into a macOS `.app` or an Android APK,
where
[`libs/plugin`](../..)'s `Library`, `Resource` and `Program` find each file in
a build tagged `cogship`. A game ships through it; `go run`, `go test` and the
debugger need no step, reading each tree where it is.

## Taking it

A game takes cogship through its `go.mod`'s `tool` directive, so it runs the
version of cog the game requires:

```sh
go get -tool github.com/dvoyni/cog/libs/plugin/cmd/cogship
```

## Building a game

```sh
go tool cogship -o dist ./mygame
go tool cogship -o dist ./mygame -- -trimpath
```

- **The executable:** `go build -tags cogship` of the command, for the `GOOS`
  and `GOARCH` of the environment, as `go build` takes them, into the folder
  `-o` names. The flags after `--` are passed on to `go build`, and to the
  `go list` that finds the plugins; a `-tags` among them is kept beside
  `cogship`.
- **The plugins:** every package the command imports whose folder holds
  `redist/` contributes its tree, whether it is cog's or another module's.
- **The trees:** each tree's `all`, `<GOOS>` and `<GOOS>_<GOARCH>` folders are
  copied into the folder `-o` names, keeping each file's path under its kind
  folder, `lib`, `res` or `bin`: `res/licenses/wgpu-native.txt` lands at
  `dist/licenses/wgpu-native.txt`. A file from `bin` gets mode `0755`, every
  other `0644`.
- **What fails:** two files for one place, from two platform folders, two
  kinds or two plugins; a symbolic link; and two paths differing only in case.
  Each is an error naming the files, and then nothing is built or copied.
- **It never signs** an executable.

## A Windows executable's icon and version

```sh
GOOS=windows go tool cogship -o dist -icon icon.png -version 1.2.0 ./mygame
```

Under `GOOS=windows`, for `GOARCH` 386, amd64 or arm64, the executable holds
an icon, which Explorer, the taskbar and host's windows show, so a game sets
none at run time, and, with `-version`, a version resource, which Explorer's
properties show. cogship writes them into a `.syso`,
`cogship_windows_<GOARCH>.syso`, in the command's folder, where `go build`
links it, and removes it after the build, whether it built or not; it needs
no tool beside Go.

- **The icon:** an `.ico` among the `-icon` files is taken as it is, its
  images and their entries; otherwise cogship makes one of eight PNG images,
  16, 20, 24, 32, 40, 48, 64 and 256 px, the small and large icons at 100,
  125, 150 and 200 percent and Explorer's largest: each the file of that
  size, else one scaled down from the smallest larger file with Catmull-Rom,
  else one scaled up from the largest, with a warning that it may look
  blurred. An `.icns` is ignored here, and without a PNG the executable
  carries cog's own icon. Two `.ico`, and one that is none, are an error.
- **The console:** the executable opens none, as `-H=windowsgui` is joined
  before the linker flags of the last `-ldflags` after `--`, the one `go
  build` takes, unless those flags give a `-H` of their own.
  `-windows-show-console` keeps the console, with the game's stdout and
  stderr in it, for a build that should show what it prints; it is refused
  for any other `GOOS`.
- **The version:** `FileVersion` and `ProductVersion` are `-version` as it
  is given, and the fixed file and product versions, which Explorer shows
  as the file version, the numbers it begins with, up to four, the rest 0:
  `1.2.3-beta` gives 1.2.3.0. A number over 65535, the most Windows holds,
  is an error. Without `-version` the executable has no version resource.
- **What fails:** a file already in the `.syso`'s place, which a cogship
  stopped while it built leaves, to be removed by hand, and a `.syso` of an
  imported package holding resources, such as one a resource tool made,
  since Go's linker takes the resources from one `.syso` alone. Each is an
  error naming the file, and then nothing is built.

| Flag | Default | Says |
|---|---|---|
| `-icon` | cog's icon | a square PNG the icon is made from, repeated for each size given, or an `.ico` taken as it is |
| `-version` | none | the version resource's `FileVersion` and `ProductVersion`, and the numbers its fixed versions take |
| `-windows-show-console` | off | a console opened beside the game, with its stdout and stderr in it |

`-name` and `-category` are refused for a Windows executable.

## A Linux executable's desktop entry and icon

```sh
GOOS=linux go tool cogship -o dist -icon icon-1024.png -version 1.2.3 -category Game ./mygame
```

Under `GOOS=linux`, cogship lays a desktop entry and the game's icon beside
the executable, each named after it, as host knows the game's windows by
the executable's file name, their app ID on Wayland and their `WM_CLASS`
on X11. A game on wgpunative gets:

```
dist/
  mygame                                   the game
  mygame.desktop                           the desktop entry
  icons/hicolor/16x16/apps/mygame.png      the icon, at 16, 24, 32, 48,
  ...                                      64, 128, 256 and 512 px
  icons/hicolor/512x512/apps/mygame.png
  libwgpu_native.so                        wgpunative's lib
  licenses/wgpu-native.txt                 wgpunative's res
```

- **The desktop entry:** an application named, run and drawn by the
  executable's name: `Name`, `Exec` and `Icon`; its `Categories` from
  `-category`, with `AudioVideo` before `Audio` and `Video`; and with
  `-version`, `X-Cog-Version`, as the Desktop Entry Specification has no
  key of an application's version, its own `Version` being the
  specification's. A packager or a launcher installs it under
  `share/applications`, with `icons/` under `share/icons`, and sets `Exec`
  to where it installs the executable.
- **The icon:** each size made from the square PNGs `-icon` gives, as an
  APK's launcher icons are: the file of that size, else one scaled down
  from the smallest larger file with Catmull-Rom, else one scaled up from
  the largest, with a warning that it may look blurred; an `.icns` or an
  `.ico` is ignored. Without a PNG, the game carries cog's own icon. host reads the
  icon beside the executable and gives it to every window, as
  [its guide](../../../../plugins/host/docs/README.md#the-windows-icon-on-linux)
  says.
- **What fails:** a category of another name, a file that is no PNG or
  not square, two files of one size, a res file in the place of the
  desktop entry or of an icon, and `-name`, which a Linux executable does
  not take. Each is an error, and then nothing is built.

| Flag | Default | Says |
|---|---|---|
| `-icon` | cog's icon | a square PNG the icon is made from, repeated for each size given |
| `-version` | none | `X-Cog-Version`, written as it is given |
| `-category` | `Game` | one of the Desktop Menu Specification's main categories: `AudioVideo`, `Audio`, `Video`, `Development`, `Education`, `Game`, `Graphics`, `Network`, `Office`, `Science`, `Settings`, `System` or `Utility` |

## Building a macOS .app

```sh
GOOS=darwin GOARCH=arm64 go tool cogship -o dist -app "My Game" -id com.example.mygame ./mygame
```

`-app NAME` builds the game into `<-o>/<NAME>.app`, for `GOOS` darwin and
`GOARCH` arm64 alone, Apple silicon being the only Mac cog runs on. `-id IDENTIFIER`, which `-app`
requires, is the game's identifier in reverse domain order: two or more words
joined by dots, each an ASCII letter followed by ASCII letters and digits, a
form macOS, iOS and Android each accept. The executable is named `NAME`,
beside an `Info.plist` naming it and giving `IDENTIFIER` as its bundle
identifier, an icon, and each tree's kind folders in
the `.app`'s three folders: `lib` to `Contents/Frameworks`, `res` to
`Contents/Resources` and `bin` to `Contents/MacOS`, where `libs/plugin` finds
them. A game on wgpunative gets:

```
dist/My Game.app/
  Contents/
    Info.plist                     "My Game" and com.example.mygame
    MacOS/
      My Game                      the game
    Frameworks/
      libwgpu_native.dylib         wgpunative's lib
    Resources/
      AppIcon.icns                 the icon
      licenses/wgpu-native.txt     wgpunative's res
```

- **The Info.plist:** the executable's name; the bundle identifier; the
  display name, `CFBundleName` and `CFBundleDisplayName`; the package type
  `APPL`; the version, `CFBundleShortVersionString`, with `-version`; the
  build, `CFBundleVersion`, always the build time in minutes, so it never
  goes down; the icon, `CFBundleIconFile`; the category,
  `LSApplicationCategoryType`; the lowest macOS, `LSMinimumSystemVersion`;
  high-resolution drawing; then each `-macos-plist`, in the order given.
- **The icon:** `Contents/Resources/AppIcon.icns`. An `.icns` among the
  `-icon` files is copied as it is, the PNGs beside it ignored; otherwise
  cogship writes one, with no `iconutil`, of ten PNG images, 16, 32, 64,
  128, 256, 512 and 1024 px, as `iconutil` lays an iconset's sizes and their
  2x: each the file of that size, else one scaled down from the smallest
  larger file with Catmull-Rom, else one scaled up from the largest, with a
  warning that it may look blurred. An `.ico` is ignored here. Without a
  PNG, the `.app` carries cog's own icon. A res file of the icon's name is an error naming both.

| Flag | Default | Says |
|---|---|---|
| `-name` | `-app`'s | the name players see: `CFBundleName` and `CFBundleDisplayName` |
| `-version` | none | `CFBundleShortVersionString`, written as it is given |
| `-category` | `games` | one of Apple's categories, written after `public.app-category.`: `business`, `developer-tools`, `education`, `entertainment`, `finance`, `games`, `action-games`, `adventure-games`, `arcade-games`, `board-games`, `card-games`, `casino-games`, `dice-games`, `educational-games`, `family-games`, `kids-games`, `music-games`, `puzzle-games`, `racing-games`, `role-playing-games`, `simulation-games`, `sports-games`, `strategy-games`, `trivia-games`, `word-games`, `graphics-design`, `healthcare-fitness`, `lifestyle`, `medical`, `music`, `news`, `photography`, `productivity`, `reference`, `social-networking`, `sports`, `travel`, `utilities`, `video` or `weather` |
| `-icon` | cog's icon | a square PNG the icon is made from, repeated for each size given, or an `.icns` taken as it is |
| `-macos-min` | 13.0 | the lowest macOS the game runs on, `major.minor` or `major.minor.patch`, 13.0 or later, the lowest a Go build runs on |
| `-macos-plist` | none | `KEY=VALUE`, another key of the `Info.plist`, repeated for each: its value a string, or, beginning with `<`, a plist element written as it is, `-macos-plist 'LSArchitecturePriority=<array><string>arm64</string></array>'` |

cogship signs nothing, so an `.app` that is to run under the
hardened runtime or be notarized is signed and notarized after it, as
[wgpunative's guide](../../../../plugins/wgpunative/docs/README.md#macos-the-app)
shows. A `GOOS` other than darwin and android, darwin with a `GOARCH` other than
arm64, a `NAME` that is no file name, such as one with a
`/`, `-app` without `-id` or `-id` without `-app`, and an identifier of
another form, such as one with a `-` or `_`, are each an error, and then
nothing is built; so are a category of another name, a minimum below 13.0
or of another form, a `-macos-plist` of no key, of a key cogship writes or
given twice, and a value beginning with `<` that is not one well-formed XML
element. The `-macos-` flags are refused but for an `.app`, and `-name`,
`-version`, `-category` and `-icon` for a folder, but `-version` and `-icon`
for a Windows executable's, and all of them but `-name` for a Linux
executable's.

## Building an Android APK

```sh
GOOS=android GOARCH=arm64 go tool cogship -o dist -app "My Game" -id com.example.mygame ./mygame
```

Under `GOOS=android`, for `GOARCH` arm64 alone, `-app` and `-id` are
required, since an Android game ships in an APK alone: cogship builds
`<-o>/<NAME>.apk`, signed with the debug key. It only builds, but for
`-test`, which runs a package's tests; installing and launching a game stay
with adb:

```sh
adb install -r "dist/My Game.apk"
adb shell am start -n com.example.mygame/com.dvoyni.cog.HostActivity
```

The activity is host's, `com.dvoyni.cog.HostActivity`, as its tree carries
its Java class: an APK of a game that, unlike every cog game, carries no
dex is started as `com.example.mygame/android.app.NativeActivity`.

- **The library:** `go build -buildmode=c-shared -tags cogship` of the
  command, with cgo on, named `lib<command>.so` after the command's folder,
  as `go build` names an executable, `./mygame` giving `libmygame.so`, its
  soname set through `-extldflags`, so the flags after `--` give no
  `-extldflags` of their own. `CC` and `CXX` are the NDK's `clang` and
  `clang++` with `--target=aarch64-linux-android<min-sdk>`, unless the
  environment sets them.
- **The trees:** every `.so` at the top of each tree's `lib` folder is stored
  in the APK's `lib/arm64-v8a/`, beside the game's library, where Android's
  dynamic linker finds it by its bare name, which `plugin.Library` answers in
  such a build. A library in a folder under `lib`, or named as the game's, is
  an error. Every file of the trees' `res` folders is stored in the APK's
  `assets/`, merged as beside an executable, where platform's
  `filesystems.NewResourceFS` reads it: `plugin.Resource` answers an error
  there, as no folder holds it. Every `.dex` at the top of a tree's `lib`,
  such as host's Java class, is stored at the APK's root as `classes.dex`,
  `classes2.dex` and on, in the order of the packages; one in a folder
  under `lib` is an error. The other files of `lib`, such as a dex's Java
  source, and the trees' `bin`, are not in the APK.
- **The manifest:** `package` from `-id`, `label` from `-name`, else
  `-app`, and its
  activity loading the game's library: with a dex in the APK, which then
  has Java code (`hasCode="true"`), host's `com.dvoyni.cog.HostActivity`,
  a subclass of the framework's `NativeActivity`; with none, the
  framework's `NativeActivity` itself (`hasCode="false"`). It is
  `singleTask`, exported, the
  launcher's; every configuration change handled in place, so a turn never
  relaunches the game; the fullscreen theme with no title; the app category
  from `-category`; libraries loaded from the APK unextracted; and back kept a key
  (`enableOnBackInvokedCallback="false"`); its icon the launcher icons.
- **The launcher icons:** Android's five sizes, 48, 72, 96, 144 and 192 px,
  each made from the square PNGs `-icon` gives: the file of that size, else
  one scaled down from the smallest larger file with Catmull-Rom, else one
  scaled up from the largest, with a warning that it may look blurred. An
  `.icns` or an `.ico` is ignored here. Without a PNG, the APK carries cog's
  own icon. A
  file that is no PNG or not square, and two files of one size, are an
  error, and then nothing is built.
- **Packing:** aapt2 compiles the launcher icons and links them with the
  manifest, cogship adds the libraries, the dex files and the assets stored,
  `zipalign -P 16` aligns the libraries to 16 KiB pages, and apksigner signs the APK
  with the debug key, `~/.android/debug.keystore`, alias `androiddebugkey`,
  password `android`, made with keytool when missing, as Android Studio makes
  it: the one key cogship signs with.

| Flag | Default | Says |
|---|---|---|
| `-android-min-sdk` | 29 | the lowest API level the APK installs on, 29 or more, and the compilers' `--target` |
| `-android-target-sdk` | 35 | the API level the APK targets, the minimum or more; at 36 and up back rests on an opt-out Android calls temporary |
| `-android-orientation` | `any` | the orientations it launches in, each following the rotation lock: `landscape` (`userLandscape`), `portrait` (`userPortrait`) or `any` (`fullUser`) |
| `-name` | `-app`'s | the `label`, the name players see |
| `-version` | none | `versionName`; `versionCode` is always the build time in minutes, so an update never goes down |
| `-category` | `game` | the `appCategory`, one of Android's: `accessibility`, `audio`, `game`, `image`, `maps`, `news`, `productivity`, `social` or `video` |
| `-permission` | none | a permission the APK asks for, `android.permission.INTERNET`, repeated for each |
| `-icon` | cog's icon | a square PNG the launcher icons are made from, repeated for each size given |
| `-android-sdk` | `ANDROID_HOME` | the SDK, whose newest build-tools give aapt2, zipalign and apksigner, and whose `platforms/android-<target>/android.jar` is linked against |
| `-android-ndk` | `ANDROID_NDK_HOME`, else the newest under the SDK's `ndk` | the NDK, whose clang builds the library |
| `-jdk` | `JAVA_HOME`, else `java` and `keytool` on `PATH` | the JDK that runs apksigner and keytool |

A missing SDK, NDK, build-tools, `android.jar` or JDK is an error naming
where cogship looked and the `sdkmanager` package that gives it, and then
nothing is built, as with a minimum below 29, a target below the minimum, an
orientation or a category of another name, or another `GOARCH`. The
`-android-` flags, `-permission`, `-jdk` and `-test` are refused for any
other `GOOS`.

## Running tests on an Android device

```sh
GOOS=android GOARCH=arm64 go tool cogship -test ./plugins/host
GOOS=android GOARCH=arm64 go tool cogship -test ./plugins/host -test.v -test.run TestPlatformSuite
```

`-test`, under `GOOS=android` alone, builds the package's tests as `go test
-c -buildmode=c-shared` builds them, into an APK as it builds a game's, and
runs them on the device adb sees, `ANDROID_SERIAL` choosing among several.
The flags between the package and `--` are the test binary's, given as `go
test -c`'s binary takes them, `-test.v` and not `-v`; the flags after `--`
are the build's, as for a game. The device's screen is on and unlocked,
since the tests run in host's activity, which the package's tests import.

- **The APK:** named `<package>.test` and identified as
  `com.dvoyni.cog.test.<package>`, unless `-app` and `-id` name it; built in
  a temporary folder unless `-o` names one, and left installed for the next
  run.
- **The run:** adb from the SDK's `platform-tools` installs it, launches it
  with the test flags, `-test.timeout=10m` first unless they give one, and
  streams what the test binary prints from logcat, where host logs it under
  `CogLog`.
- **The exit:** 0 when the binary printed `PASS`, 1 when it printed `FAIL`,
  and 2 when its process ended with neither, as at a crash or a timeout's
  panic, with logcat's last 60 lines since the launch shown. The binary may
  end before host has sent its last lines to logcat: its exit with 0 or 1,
  as Android records it, then answers as `PASS` or `FAIL`, saying so.
