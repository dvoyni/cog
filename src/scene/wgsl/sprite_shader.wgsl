// cog:shaders/sprite: a sprite node's quad, scaled to its size around its pivot and drawn from its page of its atlas,
// 9-sliced and wrapped as it says, in its colour, in the color pass (api.md, scene; architecture.md, Scene, Sprites).
// Scene's sprite material for each atlas binds the atlas's texture and a sampler with its filter.

#include cog:wgsl/scene
#include cog:wgsl/sprite

@group(0) @binding(2) var<storage> instances: array<CogSprite>;

@group(1) @binding(0) var atlas_texture: texture_2d_array<f32>;
@group(1) @binding(1) var atlas_sampler: sampler;

struct Fragment {
    @builtin(position) position: vec4f,
    @location(0) uv: vec2f, // on its quad
    @location(1) @interpolate(flat) instance: u32,
    @location(2) @interpolate(flat) color: vec4f,
}

@vertex fn vs_color(@builtin(instance_index) instance: u32, @location(0) position: vec3f, @location(2) uv: vec2f)
    -> Fragment {
    let sprite = instances[cog_slot(instance)];
    var out: Fragment;
    let at = cog_sprite_position(sprite, position);
    out.position = scene.projection * scene.view * cog_world(instance) * vec4f(at, 1.0);
    out.uv = uv;
    out.instance = instance;
    out.color = cog_sprite_color(sprite);
    return out;
}

@fragment fn fs_color(in: Fragment) -> @location(0) vec4f {
    return cog_sprite_sample(instances[cog_slot(in.instance)], in.uv, atlas_texture, atlas_sampler) * in.color;
}
