# libs/plugin

Read and follow `AGENT-RULES.md`, beside this file: this folder's rules.

A library, not a plugin: `Library`, `Resource` and `Program` find a file a plugin carries in its `redist` tree, `plugins/<plugin>/redist/{all,<GOOS>,<GOOS>_<GOARCH>}/{lib,res,bin}/`, as the root `AGENT-RULES.md` lays it out. A build tagged `cogship` looks beside the executable, or in a `.app`'s `Contents/Frameworks`, `Contents/Resources` or `Contents/MacOS` by kind, in `shipped.go`; any other build reads the tree in the folder of the plugin's source, found through one of its methods, in `source.go`, and `Program` copies its file once into the user's cache, executable. `cogship_on.go` and `cogship_off.go` say which build it is. `testdata/treeplugin` is the test plugin, carrying a tree with a file in every platform folder and kind. Its spec is [`docs/design.md`](docs/design.md), which also specifies `cmd/cogship`, not built yet.
