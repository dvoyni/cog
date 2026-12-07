# libs/wgsl/preprocessor

Read and follow `AGENT-RULES.md`, beside this file: this folder's rules.

A library, not a plugin: the WGSL preprocessor gfx's backends share, v1's ported whole. `Preprocess` reads a shader from an `fs.FS` and handles its `#include`, `#define`, `#const` and `#if` directives, hoisting `enable`, `requires` and `diagnostic`, answering gfx's `ErrShaderSource` for a refusal. The wgpunative plugin answers gfx's `BackendSocket.PreprocessShader` with it, and render's rendertest harness preprocesses with it; a tool with no GPU calls it directly. Its spec is gfx's, `plugins/gfx/docs/design.md` and the shader section of `plugins/gfx/docs/README.md`.
