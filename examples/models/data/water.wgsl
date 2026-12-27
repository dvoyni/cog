// The example's own shader, which level.gltf.traits names for the level's material "Water": ripples that run over the
// pond, lit as cog:shaders/lit lights a surface. The loader gives it what the file says of the material under lit's
// names, material and material_sampler here, and waves_texture, a texture of its own, by the traits.

#include cog:wgsl/lighting
#include cog:wgsl/material

@group(1) @binding(0) var<uniform> material: CogLitMaterial;
@group(1) @binding(1) var waves_texture: texture_2d<f32>;
@group(1) @binding(2) var material_sampler: sampler;

struct Fragment {
    @builtin(position) position: vec4f,
    @location(0) world_position: vec3f,
    @location(1) @interpolate(flat) instance: u32,
}

@vertex fn vs_color(@builtin(instance_index) instance: u32, @location(0) position: vec3f) -> Fragment {
    let at = cog_world(instance) * vec4f(position, 1.0);
    return Fragment(scene.projection * scene.view * at, at.xyz, instance);
}

// How high the water stands at a place of its surface: two layers of the waves, each running its own way.
fn get_height(at: vec2f) -> f32 {
    let one = textureSample(waves_texture, material_sampler, at * 0.35 + scene.time * vec2f(0.03, 0.05)).r;
    let other = textureSample(waves_texture, material_sampler, at * 0.6 - scene.time * vec2f(0.06, 0.02)).r;
    return one + other;
}

@fragment fn fs_color(in: Fragment) -> @location(0) vec4f {
    let at = in.world_position.xz;
    let height = get_height(at);
    let slope = vec2f(get_height(at + vec2f(0.05, 0.0)) - height, get_height(at + vec2f(0.0, 0.05)) - height);
    let normal = normalize(vec3f(-slope.x * 4.0, 1.0, -slope.y * 4.0));
    // The entity's own colour, which the level's file gives it as a cog_tint.
    let color = material.base_color * cog_tint_get(in.instance);
    let crest = smoothstep(1.25, 1.5, height) * 0.25;
    let surface = CogSurface(in.world_position, normal, color.rgb + crest, material.metallic, material.roughness, 1.0);
    return vec4f(cog_lighting(surface, cog_layers(in.instance)), color.a);
}
