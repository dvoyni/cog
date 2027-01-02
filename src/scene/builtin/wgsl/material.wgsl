// cog:wgsl/material: the struct of cog:shaders/lit's "material" binding (api.md, Resources; architecture.md, Scene,
// Materials), so a custom shader that takes lit's values does not write it again.

// A surface's values, linear, each multiplied by its texture where the material has one: 48 bytes in a uniform buffer.
struct CogLitMaterial {
    base_color: vec4f,
    emissive: vec3f,
    metallic: f32,
    roughness: f32,
    normal_scale: f32,       // how strongly the normal texture tilts; lit reads 0 as 1
    occlusion_strength: f32, // how much of the occlusion texture's darkening shows; lit reads 0 as 1
    out_of_fog: f32,         // how much of a camera's fog the surface is spared: 0 takes all of it, 1 none
}
