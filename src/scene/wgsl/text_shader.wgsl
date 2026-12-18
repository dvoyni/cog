// cog:shaders/text: a text entity's glyph quads, from its font's atlas, in its colour and outline (api.md, scene;
// architecture.md, Scene, Text), as cog:wgsl/text lays them out, clipped by its cog_clip.

#include cog:wgsl/scene
#include cog:wgsl/text

@group(1) @binding(0) var atlas_texture: texture_2d_array<f32>;
@group(1) @binding(1) var atlas_sampler: sampler;

struct Glyph {
    @builtin(position) position: vec4f,
    @location(0) uv: vec2f,
    @location(1) @interpolate(flat) page: u32,
    @location(2) @interpolate(flat) instance: u32,
    @location(3) local: vec2f, // in its entity's own space
}

@vertex fn vs_color(@builtin(instance_index) instance: u32, @location(0) position: vec3f, @location(2) uv: vec2f,
                    @location(7) page: u32) -> Glyph {
    let clip = scene.projection * scene.view * cog_world(instance) * vec4f(position, 1.0);
    return Glyph(clip, uv, page, instance, position.xy);
}

@fragment fn fs_color(glyph: Glyph) -> @location(0) vec4f {
    let sample = textureSample(atlas_texture, atlas_sampler, glyph.uv, glyph.page).r;
    let color = cog_text_color(cog_text(glyph.instance), sample);
    cog_clip(glyph.instance, glyph.local);
    return color;
}
