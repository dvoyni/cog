# redist

A nested module, `github.com/dvoyni/cog/redist`, not a plugin: `Library`, the loader that found a library's file for a plugin to load, once beside the native libraries cog's desktop plugins loaded, gzipped in plain git, one package per library. It holds no library now: wgpu-native and Steam's library moved into wgpunative's and steamworkshop's own `redist` trees, and the module goes next, as [libs/plugin's design](../libs/plugin/docs/design.md#taking-redist-apart) gives. It is the one exception to the repository's one module; `AGENTS.md`'s Layout at the root says how cog requires it. Its design is [`docs/design.md`](docs/design.md).

Read and follow `AGENT-RULES.md`, beside this file: this folder's rules.
