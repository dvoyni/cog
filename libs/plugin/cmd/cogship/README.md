# cogship

`github.com/dvoyni/cog/libs/plugin/cmd/cogship` builds a game with every
plugin's `redist` tree laid beside its executable, where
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
go tool cogship -o dist ./mygame -- -ldflags=-H=windowsgui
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

## Building a macOS .app

```sh
GOOS=darwin GOARCH=arm64 go tool cogship -o dist -app "My Game" -id com.example.mygame ./mygame
```

`-app NAME` builds the game into `<-o>/<NAME>.app`, for `GOOS` darwin and
`GOARCH` arm64 alone, Apple silicon being the only Mac cog runs on. `-id IDENTIFIER`, which `-app`
requires, is the game's identifier in reverse domain order: two or more words
joined by dots, each an ASCII letter followed by ASCII letters and digits, a
form macOS, iOS and Android each accept. The executable is named `NAME`,
beside a minimal `Info.plist` naming it and giving `IDENTIFIER` as its bundle
identifier, and each tree's kind folders go to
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
      licenses/wgpu-native.txt     wgpunative's res
```

The `Info.plist` holds the executable's and the app's name, the bundle
identifier, the package type `APPL` and high-resolution drawing, and nothing
else: no version or icon. cogship signs nothing, so an `.app` that is to run under the
hardened runtime or be notarized is signed and notarized after it, as
[wgpunative's guide](../../../../plugins/wgpunative/docs/README.md#macos-the-app)
shows. Any other `GOOS` or `GOARCH`, a `NAME` that is no file name, such as one with a
`/`, `-app` without `-id` or `-id` without `-app`, and an identifier of
another form, such as one with a `-` or `_`, are each an error, and then
nothing is built.
