// cog:shaders/sprite: a sprite entity's quad, scaled to its size around its pivot and drawn from its page of its
// atlas, 9-sliced and wrapped as it says, in its colour, in the color pass (api.md, scene; architecture.md, Scene,
// Sprites). Scene's sprite material has no bindings nor instance data of its own: scene binds each batch's atlas in
// group 3.

#include cog:wgsl/scene
#include cog:wgsl/sprite

struct Fragment {
    @builtin(position) position: vec4f,
    @location(0) uv: vec2f, // on its quad
    @location(1) @interpolate(flat) instance: u32,
    @location(2) @interpolate(flat) color: vec4f,
}

@vertex fn vs_color(@builtin(instance_index) instance: u32, @location(0) position: vec3f, @location(2) uv: vec2f)
    -> Fragment {
    var out: Fragment;
    let at = cog_sprite_position(instance, position);
    out.position = scene.projection * scene.view * cog_world(instance) * vec4f(at, 1.0);
    out.uv = uv;
    out.instance = instance;
    out.color = cog_sprite_color(cog_sprite(instance));
    return out;
}

@fragment fn fs_color(in: Fragment) -> @location(0) vec4f {
    return cog_sprite_sample(in.instance, in.uv) * in.color;
}
