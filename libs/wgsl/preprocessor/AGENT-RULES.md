# libs/wgsl/preprocessor rules

## Code

- libs/wgsl/preprocessor imports gfx and the standard library alone, never naga or a backend, so a backend or a tool takes it without a shader compiler. (`plugins/wgpunative/docs/design.md`, *Shaders and reflection*)
