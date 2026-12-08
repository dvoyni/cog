# libs/wgsl/reflection

Read and follow `AGENT-RULES.md`, beside this file: this folder's rules.

A library, not a plugin: the reflection of a WGSL module gfx's backends share, over our naga fork. `Reflect` parses and validates a module and answers its entry points, the bindings each uses as WebGPU's "auto" layout holds them, a vertex entry point's inputs, and every binding the module declares, by name, with its buffer's type described; `GroupLayouts` builds the "auto" layouts of a pipeline's entry points. The wgpunative plugin reflects each module once, at `CreateShaderModule`, and answers gfx's `Reflect…` calls from it; gfx's recording adapter, `plugins/gfx/recording`, reflects each module as wgpunative does and answers its vertex inputs, bindings and entry points from it. What it answers is specified in `plugins/wgpunative/docs/design.md`, *Shaders and reflection*: *Reflected layouts*, *Reflected vertex inputs* and *Named reflection*.
