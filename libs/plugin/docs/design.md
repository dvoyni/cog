# plugin: design

`github.com/dvoyni/cog/libs/plugin` lets a plugin find the files it carries
in its `redist` tree, and `cmd/cogship` builds a game with every such tree
laid beside its executable.

Status: `Library`, `Resource` and `Program` are built
([#1338](https://github.com/dvoyni/cog/issues/1338)), cogship builds a
game into a folder ([#1340](https://github.com/dvoyni/cog/issues/1340)),
wgpunative carries wgpu-native in its own tree
([#1339](https://github.com/dvoyni/cog/issues/1339)), steamworkshop
carries Steam's library in its own tree
([#1341](https://github.com/dvoyni/cog/issues/1341)), once steamworkshop
became a plugin, as the root `AGENT-RULES.md` asks of all code that
implements a socket ([#1337](https://github.com/dvoyni/cog/issues/1337)),
cogship builds a macOS `.app`
([#1343](https://github.com/dvoyni/cog/issues/1343)), `ResourceFS`
reads a plugin's resource files as one filesystem, for platform's
resource filesystem ([#1371](https://github.com/dvoyni/cog/issues/1371)),
and cogship builds a signed Android APK
([#1373](https://github.com/dvoyni/cog/issues/1373)) with launcher icons
from `-icon` ([#1374](https://github.com/dvoyni/cog/issues/1374)) and the
res files in its assets ([#1382](https://github.com/dvoyni/cog/issues/1382))
and the trees' dex files at its root
([#1379](https://github.com/dvoyni/cog/issues/1379)), for the map
[cog on Android](https://github.com/dvoyni/cog/issues/1348), and runs a
package's tests on an Android device with `-test`
([#1387](https://github.com/dvoyni/cog/issues/1387)), and gives an `.app`
its icon, version, name, category, lowest macOS and any other key of its
`Info.plist` ([#1357](https://github.com/dvoyni/cog/issues/1357)), and
lays a desktop entry and an icon beside a Linux executable, which host
gives every window ([#1359](https://github.com/dvoyni/cog/issues/1359)).

## Problem

- A plugin over a native library needs that library as a real file at run
  time, and may need other real files: a licence notice a player must be
  able to read, a helper program it starts.
- A game should get its plugins' files beside its executable with no script
  of its own, and `go run`, `go test` and the debugger should work with no
  step at all.

## The rule

Added to the root `AGENT-RULES.md`:

> What a plugin carries as files beside the game is in its own folder,
> `plugins/<plugin>/redist/`, in plain files: in `all/` for every system,
> `<GOOS>/` for one system, and `<GOOS>_<GOARCH>/` for one system and
> architecture, each holding `lib/` for libraries, `res/` for any other file
> and `bin/` for programs. What it carries there and what it embeds is the
> plugin's choice. cogship guarantees the tree reaches the executable, and a
> plugin finds each file with `plugin.Library`, `plugin.Resource` or
> `plugin.Program`, never by a path of its own.

## The tree

```
plugins/wgpunative/redist/
  all/res/licenses/wgpu-native.txt
  darwin_arm64/lib/libwgpu_native.dylib
  linux_amd64/lib/libwgpu_native.so
  linux_arm64/lib/libwgpu_native.so
  windows_amd64/lib/wgpu_native.dll
  windows_arm64/lib/wgpu_native.dll
```

- **Platform folders:** `all`, then `<GOOS>`, then `<GOOS>_<GOARCH>`, Go's own
  names. A build takes the three that match it. A path held by two of them is
  an error.
- **Kind folders:** `lib`, `res` and `bin`, under each platform folder. Under
  a kind, any tree of folders and files.
- **Plain files,** committed as they are: no `.gz`, no LFS, which the module
  proxy would hand out as pointers.
- **What a Go module cannot carry, the tree cannot hold:** symbolic links, so
  no macOS framework with `Versions/Current`, and two paths differing only in
  case. A file's permissions are not carried either: the module cache holds
  every file read-only, without the executable bit.

## The library

```go
func Library(p kernel.Plugin, path string) (string, error)
func Resource(p kernel.Plugin, path string) (string, error)
func Program(p kernel.Plugin, path string) (string, error)
```

Each answers the absolute path of the file at `path` under the kind's folder
of `p`'s tree, `"wgpu_native.dll"` or `"licenses/wgpu-native.txt"`, or an
error naming the plugin, the kind, the path and every folder looked in. It
never logs, prints or panics. Where it looks is fixed by how the game was
built, not searched for.

```go
func ResourceFS(p kernel.Plugin) (fs.FS, error)
```

`ResourceFS` answers every file under `p`'s res folders as one `fs.FS`,
looking where `Resource` looks, for platform's `filesystems.NewResourceFS`,
through which a game reads its own files. A build tagged `cogship` reads the
folder the table below gives for `res`. Any other build merges the three res
folders it takes, through the lookup `Resource` makes: a file held by one is
opened, a file held by two of them is an error when opened, a folder held by
several lists what each holds, and a path held by none is `fs.ErrNotExist`,
naming every folder looked in. Where `Resource` would answer that nothing can be
found, a `-trimpath` build or a source folder not on this machine,
`ResourceFS` answers that error itself.

### Built by cogship

cogship builds with the tag `cogship`, under which `p` names no folder: every
plugin's tree was merged by cogship beside the executable, and a path names
one file.

| Executable | `lib` | `res` | `bin` |
|---|---|---|---|
| Windows, Linux, or macOS outside an `.app` | its folder | its folder | its folder |
| macOS, in `<name>.app/Contents/MacOS/` | `Contents/Frameworks/` | `Contents/Resources/` | `Contents/MacOS/` |
| Android, a library in an APK | the APK's `lib/arm64-v8a/` | the APK's `assets/` | none |

The executable's path is `os.Executable`, its symbolic links resolved. On
Android, where the APK holds the files, `Library` answers the bare file name,
which the dynamic linker finds among the APK's libraries, and `Resource` and
`Program` answer an error pointing at platform's
`filesystems.NewResourceFS`, which reads a resource file there from the
APK's assets, as `ResourceFS` does: no folder holds them.

### Any other build

`go run`, `go test`, the debugger and a plain `go build` read the tree where
it is, in the plugin's own folder: in the module cache, or in a checkout that
`go.work` or a `replace` names.

- **The folder** is that of the source file one of `p`'s methods was compiled
  from, found through `reflect` and `runtime.FuncForPC`, skipping the
  wrappers Go generates, whose file is `<autogenerated>`.
- **Looked in:** `redist/<GOOS>_<GOARCH>/<kind>/`, `redist/<GOOS>/<kind>/`
  and `redist/all/<kind>/` under it.
- **A program** cannot run from the module cache, which drops its executable
  bit. `Program` copies it once to
  `os.UserCacheDir()/cog/bin-<hash>/<path>`, the hash the first 12 hex digits
  of the SHA-256 of its bytes, marks it executable and answers that copy.
  The copy stands alone, so a program finds nothing by its own folder: its
  caller runs it in the working directory it needs.
- **What it cannot do,** each answered by an error that says so:
  - a build made with `-trimpath`, whose file names hold no folder;
  - an executable run where its source is not, such as one copied to another
    machine. A game is shipped through cogship.

## cogship

A command, `libs/plugin/cmd/cogship`, which a game takes through go.mod's
`tool` directive, so it is cog's own version:

```
go get -tool github.com/dvoyni/cog/libs/plugin/cmd/cogship
go tool cogship -o dist ./mygame
go tool cogship -o dist -app "My Game" -id com.example.mygame ./mygame
GOOS=android GOARCH=arm64 go tool cogship -o dist -app "My Game" -id com.example.mygame ./mygame
```

1. **The plugins:** `go list -deps -tags cogship` of the package, for the
   target `GOOS` and `GOARCH` of the environment, as `go build` takes them.
   Every package in the list whose folder holds `redist/` contributes its
   tree, whether it is cog's or another module's.
2. **The executable:** `go build -tags cogship`, with any flags after `--`
   passed on, such as `-trimpath`, into the folder `-o` names.
   The same flags go to the `go list` of step 1, so that it lists what the
   build imports, and a `-tags` among them is joined with `cogship` into one.
   For Windows it holds an icon and a version, as *A Windows executable's
   icon and version* says.
   With `-app` on macOS, it goes into `<-o>/<name>.app/Contents/MacOS/`,
   named `<name>`, beside a `Contents/Info.plist` and an icon, as *An .app's
   Info.plist and icon* says. `-app` requires `-id`, which is given only with it: the game's
   identifier in reverse domain order, two or more words joined by dots,
   each an ASCII letter followed by ASCII letters and digits, the form macOS,
   iOS and Android each accept, so that a game's one identifier serves its
   later packages too. `-app` for another `GOOS`, or for a `GOARCH` other
   than arm64, Apple silicon being the only Mac cog runs on, or with a name
   that is no file name, and an identifier of another form, are errors.
3. **The trees:** each package's `all`, `<GOOS>` and `<GOOS>_<GOARCH>`
   folders, copied by kind to the places the table above gives, keeping
   their paths under the kind. The table is one function, in
   `libs/plugin/internal/redisttree`, that both cogship and the library call.
   - Two files for one place, from two platform folders or two plugins, is
     an error naming both, and nothing is copied.
   - A symbolic link, or two paths differing only in case, is an error.
   - A file from `bin` gets mode `0755`, every other `0644`.
4. **It never signs** an executable or an `.app`. Signing and notarizing an
   `.app` are later work.

### A Windows executable's icon and version

Under `GOOS=windows`, for `386`, `amd64` and `arm64`, whose COFF machines
and image-relative relocations cogship knows, the executable always holds an
icon, and, with `-version`, a version resource, in US English. Windows has
no `-app`: the flags apply to the folder's executable.

- **How they reach the build:** a COFF object, `.syso`, that cogship writes
  in Go, with no resource compiler: one `.rsrc` section holding the
  resource directory, by type, number and language, the data entries, each
  relocated to the image as `ADDR32NB`, and the data. It is written into the
  command's folder as `cogship_windows_<GOARCH>.syso`, whose name keeps it
  to that build, before `go build`, and removed after it, whether it built
  or not. `go build -overlay` cannot carry it, since the build packs a
  `.syso` from the package's folder on disk. A file already in its place,
  which a cogship stopped while it built leaves, is an error naming it, to
  be removed by hand. Go's linker takes the resources from one `.syso`
  alone, so a `.syso` of an imported package holding a `.rsrc` section, as
  a resource tool writes, is an error naming it; nothing is built for
  either.
- **The icon:** images numbered from 1 and their group numbered 1, which
  Explorer and the taskbar show and host's window class loads, Windows
  taking its small icon from the group, so a game sets no icon at run time.
  An `.ico` among the `-icon` files gives its images and their entries as
  they are, checked only for its header, an image, and each image within
  the file; the PNGs beside it are ignored, and two `.ico` are an error.
  Otherwise the images are PNGs of 16, 20, 24, 32, 40, 48, 64 and 256 px,
  the small and large icons at 100, 125, 150 and 200 percent and Explorer's
  largest, each made as an APK's launcher icons are, from the PNGs `-icon`
  gives, else cog's icon. An `.icns` is ignored.
- **The console:** none, `-H=windowsgui` joined before the linker flags of
  the last `-ldflags` after `--`, the one `go build` takes, so a `-H` of the
  game's own wins, since the linker takes the last; `-windows-show-console`,
  refused for any other `GOOS`, keeps the console, with the game's stdout
  and stderr in it.
- **The version:** a `VS_VERSIONINFO` whose `FileVersion` and
  `ProductVersion` strings are `-version` as it is given, its translation
  US English in Unicode, and whose fixed file and product versions are the
  dot-separated numbers `-version` begins with, up to four, the rest 0,
  `1.2.3-beta` giving 1.2.3.0, and none 0.0.0.0; a number over 65535 is an
  error. Without `-version` there is no version resource.

### An .app's Info.plist and icon

- **The Info.plist:** `CFBundleExecutable` the executable's name;
  `CFBundleIdentifier` from `-id`; `CFBundleName` and `CFBundleDisplayName`
  from `-name`, else `-app`; `CFBundlePackageType` `APPL`;
  `CFBundleShortVersionString` from `-version`, its form unchecked, and
  none without it; `CFBundleVersion` the build time in minutes, as an APK's
  `versionCode`, so it never goes down; `CFBundleInfoDictionaryVersion`
  `6.0`; `CFBundleIconFile` `AppIcon`; `LSApplicationCategoryType` from
  `-category`, one of Apple's categories given without its
  `public.app-category.`, `games` by default; `LSMinimumSystemVersion` from
  `-macos-min`, `major.minor` or `major.minor.patch`, 13.0 by default and
  below refused, as Go's linker writes 13.0 into every darwin executable;
  `NSHighResolutionCapable`; then each `-macos-plist KEY=VALUE`, repeated,
  in its order: its value a string, or, where it begins with `<`, a plist
  element written as it is, checked to be one well-formed XML element. A
  `-macos-plist` of no key, of a key cogship writes, or given twice is an
  error.
- **The icon:** `Contents/Resources/AppIcon.icns`. An `.icns` among the
  `-icon` files is copied as it is, checked only for its `icns` header and
  a length that is the file's; the PNGs beside it are ignored, and two
  `.icns` are an error. An `.ico` is ignored. Otherwise cogship writes one in Go, with no
  `iconutil`, which Windows and Linux lack: the header, then ten chunks,
  each a PNG, in the order `iconutil` writes them: `icp4` 16, `icp5` 32,
  `ic11` 32 (16 at 2x), `ic12` 64 (32 at 2x), `ic07` 128, `ic13` 256 (128 at
  2x), `ic08` 256, `ic14` 512 (256 at 2x), `ic09` 512 and `ic10` 1024 px
  (512 at 2x), each size made as an APK's launcher icons are, from the PNGs
  `-icon` gives, else cog's icon, 1024 px. A res file of the icon's place is
  an error naming both, as two files for one place are.
- **Where the flags apply:** `-name`, `-version`, `-category` and `-icon`
  are an `.app`'s and an APK's, each in its own terms, and refused for a
  folder, but `-version` and `-icon` for a Windows executable's, and all
  of them but `-name` for a Linux executable's, as *A Linux executable's
  desktop entry and icon* says; the `-macos-` flags are refused but for an
  `.app`.

### A Linux executable's desktop entry and icon

Under `GOOS=linux`, beside the executable, named `<name>` after the
command as `go build` names it, cogship lays two things, made from the
flags or by default, and checked before anything is built:

- **The desktop entry,** `<name>.desktop`: `Type` `Application`; `Name`,
  `Exec` and `Icon` the executable's name, `Exec` quoted and its `%`
  doubled as the Desktop Entry Specification asks; `Categories` from
  `-category`, one of the Desktop Menu Specification's main categories,
  `Game` by default, `AudioVideo;` written before `Audio` and `Video`, as
  it asks; and with `-version`, `X-Cog-Version`, the specification having
  no key of an application's version, its `Version` being its own. Each
  value escaped as a desktop entry's string. Its name is the app ID host
  gives every window, Wayland's `app_id` and X11's `WM_CLASS`, which a
  desktop matches an installed entry by.
- **The icon,** `icons/hicolor/<size>x<size>/apps/<name>.png` at 16, 24,
  32, 48, 64, 128, 256 and 512 px, each made as an APK's launcher icons
  are, from the PNGs `-icon` gives, else cog's icon, an `.icns` or an `.ico` ignored:
  the hicolor theme's layout, so a packager installs `icons/` under
  `share/icons` as it is. host reads it at start through
  `plugin.Resource` and gives it to every window, `_NET_WM_ICON` on X11
  and `xdg-toplevel-icon-v1` on Wayland.
- **What fails:** a category of another name, a PNG that is none or not
  square or of another's size, a res file in the place of the entry or of
  an icon, an error naming both, and `-name`.

### An Android APK

Under `GOOS=android`, for `arm64` alone, `-app` and `-id` make
`<-o>/<name>.apk`, both required, since Android has no folder form; the
`-android-` flags, `-permission`, `-jdk` and `-test` are refused for any
other `GOOS`. It only builds: installing
and launching a game stay with adb, in cogship's guide, and `-test` alone
installs and runs a package's tests, as *Tests on an Android device* says.

- **The library:** the command built `-buildmode=c-shared` with cgo on,
  named `lib<command>.so` after the command's folder, as `go build` names an
  executable, with that soname through `-extldflags`, since Go's linker sets
  none; `CC` and `CXX` the NDK's `clang` and `clang++` (`clang.exe`, never
  the `.cmd` wrappers, which cmd.exe's command-line limit breaks) with
  `--target=aarch64-linux-android<min-sdk>`, unless set.
- **The trees:** every `.so` at the top of a tree's `lib` stored in
  `lib/arm64-v8a/`, beside the game's library; one in a folder under `lib`,
  which Android loads nothing from, or named as the game's, is an error.
  Every file of the trees' `res` folders, merged as beside an executable, is
  stored in `assets/`, each entry named by cogship with forward slashes,
  where Android's asset manager reads it in place and platform's
  `filesystems.NewResourceFS` answers it. Every `.dex` at the top of a
  tree's `lib`, such as host's compiled Java class, is stored at the APK's
  root as `classes.dex`, `classes2.dex` and on, in the order of the
  packages, as Android loads an APK's code; one in a folder under `lib` is
  an error. Any other file of `lib`, such as a dex's Java source, and the
  `bin` folders, stay out of the APK.
- **The manifest:** `package` from `-id`, `label` from `-name`, else
  `-app`;
  `minSdkVersion` from `-android-min-sdk` (29 by default, below refused) and
  `targetSdkVersion` from `-android-target-sdk` (35 by default, below the
  minimum refused); `versionName` from `-version`, and `versionCode` the
  build time in minutes, so it never goes down; a `uses-permission` for each
  `-permission`. The application has the launcher icons as its icon, Java
  code (`hasCode="true"`) when the APK holds a dex and none
  (`hasCode="false"`) otherwise, its `appCategory` from `-category`, one of
  Android's nine, `game` by default, libraries loaded
  unextracted from the APK, back kept a key
  (`enableOnBackInvokedCallback="false"`) and the fullscreen theme with no
  title. Its activity is host's `NativeActivity` subclass,
  `com.dvoyni.cog.HostActivity`, a name cogship holds, when the APK holds a
  dex, since host's tree carries every cog game's, and the framework's
  `NativeActivity` otherwise; its
  `android.app.lib_name` the game's library, `singleTask`, exported, the
  launcher's, handling every configuration change Android 15 has in place,
  `fontWeightAdjustment` and `grammaticalGender` included, its
  `screenOrientation` from `-android-orientation`: `landscape`, `portrait`
  or `any`, written `userLandscape`, `userPortrait` and `fullUser`, so each
  follows the rotation lock. Text is escaped for XML and for aapt2, which
  reads a backslash and quotes as escapes and a leading `@` or `?` as a
  reference.
- **The launcher icons:** Android's five sizes, 48, 72, 96, 144 and 192 px,
  as `mipmap-<density>/ic_launcher.png`, each made from the square PNGs
  `-icon` gives, repeated: the file of that size, else one scaled down from
  the smallest larger file with x/image's Catmull-Rom, else one scaled up
  from the largest with a warning. An `.icns` or an `.ico` is ignored here. Without a
  PNG, cogship's own copy of cog's `cog-icon.png`, embedded, is the source:
  1024 px, rendered from `cog-icon.svg`, `cog-icon-white.svg` on black with
  a margin.
  A file that is no PNG or not square, and two files of one size, are an
  error, and nothing is built.
- **Packing:** aapt2 compiles the launcher icons and links them and the
  manifest against the target SDK's `android.jar`; cogship copies its output with `archive/zip` and adds the
  libraries, the dex files and the assets, stored; `zipalign -P 16` aligns the libraries to
  16 KiB pages; and
  apksigner, run as `java -jar apksigner.jar`, signs with the debug key,
  `~/.android/debug.keystore`, alias `androiddebugkey`, password `android`,
  made with keytool when missing: the only key.
- **The toolchain:** `-android-sdk`, else `ANDROID_HOME`, else an error
  naming both; `-android-ndk`, else `ANDROID_NDK_HOME`, else the newest under
  the SDK's `ndk`; `-jdk`, else `JAVA_HOME`, else `java` and `keytool` on
  `PATH`; the newest build-tools under the SDK; `android.jar` of the target
  SDK. A missing part is an error naming where cogship looked and the
  `sdkmanager` package that gives it, and nothing is built.

### Tests on an Android device

`-test`, under `GOOS=android` alone, builds the package's test binary in
place of a command, `go test -c -buildmode=c-shared`, which Go takes for
android/arm64 as it takes `go build`'s, the binary exporting `main.main`
for host's entry point to run. It packs it into an APK as a game's, named
`<package>.test` and identified as `com.dvoyni.cog.test.<package>` unless
`-app` and `-id` name it, in a temporary folder unless `-o` names one. The
tests run in host's activity, so a package whose tests import no plugin
carrying a dex is an error. It then:

- installs the APK with `adb install -r`, adb the SDK's `platform-tools`',
  on the device adb sees, `ANDROID_SERIAL` choosing among several;
- launches host's activity with the flags between the package and `--` in
  the launch intent's `cog.args`, `-test.timeout=10m` first unless they
  give one, as `go test` does, so a test that hangs ends in a panic;
- streams the lines its process logs under `CogLog` from logcat, since the
  launch and for the package's user ID, keeping the first process's alone,
  as Android may start the activity again after its process ends;
- once that process has ended, stops the package and exits 0 when the
  binary printed `PASS`, 1 when it printed `FAIL`, and 2, showing logcat's
  last 60 lines since the launch, when it printed neither, as at a crash or
  a timeout's panic. The test binary ends by `os.Exit`, which may end the
  process before host has sent its last lines to logcat: where neither
  line came, Android's record of the process's exit, `dumpsys activity
  exit-info`, answers for them, its own exit with 0 or 1 being one that
  printed `PASS` or `FAIL`, as `go test`'s binary exits.

The package stays installed for the next run.

## Testing

- **libs/plugin, any other build:** a test plugin in `testdata` with a tree
  in every platform folder and kind. Each call answers the file for the
  machine's system, a path held twice is an error, a missing one names the
  folders looked in, and `Program` answers an executable copy.
- **libs/plugin, built by cogship:** the placement is a function of the
  executable's path, tested on paths, without moving an executable: a folder,
  and an `.app`'s `Contents/MacOS`, for a file and for `ResourceFS`.
- **`ResourceFS`, any other build:** it lists and reads the test plugin's res
  files across its platform folders, a path held twice fails to open naming
  both, and a missing one is `fs.ErrNotExist` naming every folder; a
  `-trimpath` build answers an error saying so.
- **cogship:** builds a test game in `testdata` importing two test plugins
  with trees, for each of windows, linux and darwin, and checks every file's
  place and mode, and an `.app`'s `Info.plist` and icon, by default and
  from every flag; then a collision and a symbolic link, which fail with
  nothing copied. The `.icns` written is read back chunk by chunk, an
  `.icns` given is copied, and a bad one, two, a bad category, minimum or
  `-macos-plist`, and each flag where it does not apply are refused; for
  Linux, the desktop entry and each icon by default and from `-icon`,
  `-version` and `-category`, the entry's escaping and quoting, and a res
  file in the place of either, which fails naming both; on a
  Mac, `plutil -lint` checks the `Info.plist`, and an `.app` built there
  shows its icon, name and version in Finder, by hand. A Windows
  executable, for `386`, `amd64` and `arm64`, holds cog's icon by default,
  and the icon and version its flags give, read back from its `.rsrc`
  section, and the `.syso` is gone after a build and after a failed one; it
  opens no console unless `-windows-show-console` keeps one, read from its
  header's subsystem, and `-H=windowsgui` joins the game's linker flags; a
  `.syso` in its place or holding resources, a version number over 65535,
  `-name` and `-category`, and `-windows-show-console` for another system
  fail with nothing built; the icon's images,
  an `.ico` given, and the version resource's blocks are checked on their
  own; and on Windows, Windows itself loads the icon at each size and reads
  the version. With an Android SDK, which `ANDROID_HOME` names, it ships
  the test game, which carries no dex, into an APK and checks its entries,
  its libraries' and res files' storage and the libraries' alignment, its
  manifest through aapt2, `hasCode="false"`, the framework's activity, and
  the label and category from `-name` and `-category` among it, cog's icon at each size and its signature; the launcher icons'
  choosing and scaling, the manifest's writing, with a dex and without, the
  toolchain's lookup and its errors, the refused flags and levels, and the
  libraries, dex files and res files taken from the trees are tested
  without one, as are `-test`'s arguments, its reading of logcat's lines,
  of the package's user ID and of a process's exit, and its default
  identifier. `-test` itself runs host's tests on the moto g06, by hand.
- **wgpunative and steamworkshop:** their suites pass as now, finding their
  libraries in their own trees.

## Tickets

1. libs/plugin: `Library`, `Resource` and `Program`, for any build and under
   the `cogship` tag, with the rule in the root `AGENT-RULES.md`.
2. wgpunative carries wgpu-native in its `redist` tree.
3. steamworkshop carries Steam's library in its `redist` tree.
4. cogship: the executable and the trees beside it, in a folder.
5. cogship: the `.app`, its `Info.plist` and the trees in its three folders.

## Out of scope

- **Signing and notarizing** an `.app`, and signing a Windows executable.
- **An installer,** a Steam depot, or any store's upload.
- **iOS and the browser,** whose packages are not a folder beside an
  executable. Their plugins' trees wait for those maps.
- **An Android App Bundle** and release signing.
