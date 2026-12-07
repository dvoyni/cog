# libs/wgsl/reflection rules

## Code

- libs/wgsl/reflection imports gfx, naga and the standard library alone, never a backend, and its API speaks gfx's types, so a backend reaches no naga type through it. (`plugins/wgpunative/docs/design.md`, *Shaders and reflection*)
- Its tests reflect WGSL with no device; whether a GPU takes the layouts it builds is the backends' tests' to check.
