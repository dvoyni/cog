// The example's own shader, which places.glb.traits names for the yard's material "Glow": a plate on the ground with a
// pattern that glows where no light reaches it. It asks cog_shadow for each light by itself, beside the lighting of
// cog:shaders/lit, which has the shadows in it already.

#include cog:wgsl/lighting
#include cog:wgsl/material

@group(1) @binding(0) var<uniform> material: CogLitMaterial;

struct Fragment {
    @builtin(position) position: vec4f,
    @location(0) world_position: vec3f,
    @location(1) normal: vec3f,
    @location(2) uv: vec2f,   // -1 to 1, from side to side
    @location(3) @interpolate(flat) instance: u32,
}

@vertex fn vs_color(@builtin(instance_index) instance: u32, @location(0) position: vec3f,
                    @location(1) normal: vec3f, @location(2) uv: vec2f) -> Fragment {
    let world = cog_world(instance);
    let at = world * vec4f(position, 1.0);
    return Fragment(scene.projection * scene.view * at, at.xyz, cog_normal_to_world(world, normal), uv, instance);
}

// How dark position lies, 0 to 1: the share of the light coming its way that something keeps out, and 1 where none comes,
// as with the sun switched off.
fn get_darkness(position: vec3f, normal: vec3f, layers: u32) -> f32 {
    var coming = 0.0;
    var arriving = 0.0;
    for (var i = 0u; i < scene.light_count; i++) {
        if (lights[i].layers & layers) == 0u { continue; }
        let light = cog_light_sample(lights[i], position);
        let strength = length(light.radiance) * max(dot(normal, light.direction), 0.0);
        coming += strength;
        arriving += strength * cog_shadow(i, position, normal);
    }
    return 1.0 - arriving / max(coming, 1e-6);
}

// 1 on a ring and on eight rays, 0 beside them, soft at their edges.
fn get_pattern(uv: vec2f) -> f32 {
    let out = length(uv);
    let ring = 1.0 - smoothstep(0.025, 0.045, abs(out - 0.85));
    let turn = fract(atan2(uv.y, uv.x) * 8.0 / (2.0 * COG_PI)) - 0.5;
    let ray = (1.0 - smoothstep(0.03, 0.05, abs(turn) * out)) * step(0.2, out) * step(out, 0.75);
    return max(ring, ray);
}

@fragment fn fs_color(in: Fragment) -> @location(0) vec4f {
    let normal = normalize(in.normal);
    let layers = cog_layers(in.instance);
    let surface = CogSurface(in.world_position, normal, material.base_color.rgb, 0.0, material.roughness, 1.0);
    let glow = vec3f(0.1, 1.2, 1.0) * get_pattern(in.uv) * get_darkness(in.world_position, normal, layers);
    return vec4f(cog_lighting(surface, layers) + glow, 1.0);
}
