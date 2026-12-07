# redist

A nested module, `github.com/dvoyni/cog/redist`, not a plugin: the native libraries cog's desktop plugins load, gzipped in plain git, one package per library, and `Library`, the loader that finds a library's file for a plugin to load. `steam` holds Steam's library, SDK 1.65's, which storefrontsteam loads. `wgpunative` holds wgpu-native v29.0.1.1, which wgpunative loads: our fork's release files, from `v29.0.1.1-cog.3`, each system's in a folder named for it since their names are alike on both architectures, the Windows DLLs linked with the static C runtime so they need no Visual C++ runtime, and macOS's one universal file. It is the one exception to the repository's one module, so that only a game using these plugins downloads the libraries; `AGENTS.md`'s Layout at the root says how cog requires it and how it is released. Its design is [`docs/design.md`](docs/design.md).

Read and follow `AGENT-RULES.md`, beside this file: this folder's rules.
