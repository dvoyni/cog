// cog:wgsl/shadows where no shadows are registered, in the place of shadows.wgsl (architecture.md, Scene, Shadows). It
// tests no flag, so a shader that includes it has no variant of its own for shadows.

fn cog_shadow(light: u32, position: vec3f, normal: vec3f) -> f32 { return 1.0; }
