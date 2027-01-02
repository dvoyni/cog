// cog:shaders/text: a text entity's glyph quads, its letters from its font's atlas, in its colour and outline, and its
// icons from theirs, in their own colours (api.md, scene; architecture.md, Scene, Text), as cog:wgsl/text lays them
// out, clipped by its cog_clip. Under IS_FOGGED, the variant for a pass whose camera has fog, both go into that by
// cog:wgsl/fog, by how much there is at their quads' corners. Its material has no bindings of its own: scene binds each
// batch's two atlases in group 3.

#include cog:wgsl/fog
#include cog:wgsl/scene
#include cog:wgsl/text

struct Glyph {
    @builtin(position) position: vec4f,
    @location(0) uv: vec2f,
    @location(1) @interpolate(flat) page: u32,
    @location(2) @interpolate(flat) instance: u32,
    @location(3) local: vec2f, // in its entity's own space
//#if IS_FOGGED
    @location(4) fog: f32,
//#endif
}

@vertex fn vs_color(@builtin(instance_index) instance: u32, @location(0) position: vec3f, @location(2) uv: vec2f,
                    @location(7) page: u32) -> Glyph {
    let clip = scene.projection * scene.view * cog_world(instance) * vec4f(position, 1.0);
//#if IS_FOGGED
    let fog = cog_fog_get((cog_world(instance) * vec4f(position, 1.0)).xyz);
    return Glyph(clip, uv, page, instance, position.xy, fog);
//#else
    return Glyph(clip, uv, page, instance, position.xy);
//#endif
}

@fragment fn fs_color(glyph: Glyph) -> @location(0) vec4f {
    let color = cog_text_sample(cog_text(glyph.instance), glyph.uv, glyph.page);
    cog_clip(glyph.instance, glyph.local);
//#if IS_FOGGED
    return cog_fog_mix(color, glyph.fog);
//#else
    return color;
//#endif
}
