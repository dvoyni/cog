// cog:shaders/sprite: a sprite entity's quad, scaled to its size around its pivot and drawn from its page of its
// atlas, 9-sliced and wrapped as it says, in its colour, in the color pass (api.md, scene; architecture.md, Scene,
// Sprites). Scene's sprite material has no bindings nor instance data of its own: scene binds each batch's atlas in
// group 3.
// It draws what cog_sprite_sample does, but finds a sprite's place on its page, its clip and whether it is sliced once
// for each vertex, not for each fragment, of which a large sprite has very many: only a sliced one reads the mirror again.
// Under IS_FOGGED, the variant for a pass whose camera has fog, it finds how much of that there is so too, by
// cog:wgsl/fog.

#include cog:wgsl/fog
#include cog:wgsl/scene
#include cog:wgsl/sprite

struct Fragment {
    @builtin(position) position: vec4f,
    @location(0) at: vec2f,    // on its page, for a sprite not sliced
    @location(1) local: vec2f, // in its entity, as cog_clip takes it
    @location(2) uv: vec2f,    // on its quad
    @location(3) @interpolate(flat) color: vec4f,
    @location(4) @interpolate(flat) clip: vec4f,
    @location(5) @interpolate(flat) page: u32,
    @location(6) @interpolate(flat) is_sliced: u32,
    @location(7) @interpolate(flat) instance: u32,
//#if IS_FOGGED
    @location(8) fog: f32,
//#endif
}

@vertex fn vs_color(@builtin(instance_index) instance: u32, @location(0) position: vec3f, @location(2) uv: vec2f)
    -> Fragment {
    let shown = cog_sprite_frame(instance);
    var out: Fragment;
    let at = vec3f((position.xy - shown.pivot) * shown.size, position.z);
    out.position = scene.projection * scene.view * cog_world(instance) * vec4f(at, 1.0);
    out.at = shown.uv.xy + uv * shown.uv.zw;
    // The quad's point at uv, from (0, 0) at its top left: its corners at ±0.5, +Y up.
    out.local = (vec2f(uv.x - 0.5, 0.5 - uv.y) - shown.pivot) * shown.size;
    out.uv = uv;
    out.color = cog_sprite_color(shown);
    out.clip = entities[cog_slot(instance)].clip;
    out.page = shown.page;
    out.is_sliced = u32(cog_sprite_is_sliced(shown));
    out.instance = instance;
//#if IS_FOGGED
    out.fog = cog_fog_get((cog_world(instance) * vec4f(at, 1.0)).xyz);
//#endif
    return out;
}

@fragment fn fs_color(in: Fragment) -> @location(0) vec4f {
    var at = in.at.xyxy;
    if in.is_sliced != 0u { at = cog_sprite_uv(cog_sprite_frame(in.instance), in.uv); }
    let sample = textureSampleGrad(cog_atlas, cog_atlas_sampler, at.xy, in.page, dpdx(at.zw), dpdy(at.zw));
    if any(in.local < in.clip.xy) || any(in.local > in.clip.zw) { discard; }
//#if IS_FOGGED
    return cog_fog_mix(sample * in.color, in.fog);
//#else
    return sample * in.color;
//#endif
}
