// cog:wgsl/sprite: CogSprite, the instance data a sprite node's material reads at offset 0, which cog_node_set_sprite
// writes (api.md, scene; architecture.md, Scene, Sprites), and its UV. COG_SPRITE_INSTANCE_SIZE, 64, is its size, so a
// custom sprite material's own fields follow it:
//     struct Dissolve { sprite: CogSprite, threshold: f32 }
//     @group(0) @binding(2) var<storage> instances: array<Dissolve>;

struct CogSprite {
    uv: vec4f,         // its place on its page, 0..1: left, top, width and height
    nine_slice: vec4f, // pixels from its left, top, right and bottom edges that keep their size; all 0 = none
    size: vec2f,       // world units: the 1 by 1 quad scaled to it
    pivot: vec2f,      // from its centre, in sprite sizes, +Y up
    page: u32,         // its page: the layer of its atlas's texture
    flags: u32,        // cog_gfx_sprite_flags
    color: u32,        // multiplies it: sRGB-encoded R, G, B with linear alpha, one byte each from the lowest, as
                       // unpack4x8unorm reads them; white by default
    reserved: u32,
}

// The point on the sprite's page at uv on its quad, from (0, 0) at its top left to (1, 1) at its bottom right.
fn cog_sprite_uv(sprite: CogSprite, uv: vec2f) -> vec2f {
    return sprite.uv.xy + uv * sprite.uv.zw;
}
