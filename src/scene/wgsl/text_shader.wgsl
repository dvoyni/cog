// cog:shaders/text: a text node's glyph quads, from its font's atlas, in its colour (api.md, scene; architecture.md,
// Scene, Text). The glyph mesh holds each corner's position at location 0, its UV in the atlas's page at location 2,
// and the page, a whole number, at location 7.

#include cog:wgsl/scene
#include cog:wgsl/text

@group(0) @binding(2) var<storage> instances: array<CogText>;
@group(1) @binding(0) var atlas_texture: texture_2d_array<f32>;
@group(1) @binding(1) var atlas_sampler: sampler;

struct Glyph {
    @builtin(position) position: vec4f,
    @location(0) uv: vec2f,
    @location(1) @interpolate(flat) page: u32,
    @location(2) @interpolate(flat) instance: u32,
}

@vertex fn vs_color(@builtin(instance_index) instance: u32, @location(0) position: vec3f, @location(2) uv: vec2f,
                    @location(7) page: f32) -> Glyph {
    let clip = scene.projection * scene.view * nodes[instance].world * vec4f(position, 1.0);
    return Glyph(clip, uv, u32(page + 0.5), instance);
}

@fragment fn fs_color(glyph: Glyph) -> @location(0) vec4f {
    let field = textureSample(atlas_texture, atlas_sampler, glyph.uv, glyph.page).r;
    let coverage = cog_text_sdf_coverage(field);
    let text = instances[glyph.instance];
    return vec4f(text.color.rgb, text.color.a * coverage);
}
