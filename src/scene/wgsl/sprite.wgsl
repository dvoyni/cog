// cog:wgsl/sprite: CogSprite, the instance data a sprite node's material reads at offset 0, which cog_node_set_sprite
// writes (api.md, scene; architecture.md, Scene, Sprites), and its place, colour, UV, 9-slice and wrapping
// (architecture.md, Graphics (gfx), Atlases). COG_SPRITE_INSTANCE_SIZE, 64, is its size, so a custom sprite material's
// own fields follow it, and its shader draws the sprite as the built-in one does, through cog_sprite_position,
// cog_sprite_sample and cog_sprite_color:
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

// COG_GFX_SPRITE_WRAP: the sprite repeats to fill its size.
const COG_SPRITE_WRAP = 1u;

// The point of the sprite's mesh at position, in its node: the 1 by 1 quad scaled to its size, around its pivot.
fn cog_sprite_position(sprite: CogSprite, position: vec3f) -> vec3f {
    return vec3f((position.xy - sprite.pivot) * sprite.size, position.z);
}

// Its colour, as linear RGB and alpha.
fn cog_sprite_color(sprite: CogSprite) -> vec4f {
    let c = unpack4x8unorm(sprite.color);
    let linear = select(pow((c.rgb + 0.055) / 1.055, vec3f(2.4)), c.rgb / 12.92, c.rgb <= vec3f(0.04045));
    return vec4f(linear, c.a);
}

// The point of the sprite, in its own pixels from its top left, that uv on its quad shows, from (0, 0) at the quad's
// top left to (1, 1) at its bottom right; pixels is the sprite's pixel size. One world unit of its size is one pixel.
// A 9-slice sprite keeps its borders at their pixel size, shrunk alike where its size is less than both borders
// together, and stretches its middle between them, along one axis for its edges and both for its centre. A sprite that
// wraps repeats its middle at its pixel size instead, the whole sprite when it has no borders. xy is the point, the
// repeats folded back inside the sprite; zw counts them on unbroken, through its far border too, so its derivatives stay
// smooth across seams.
fn cog_sprite_pixel(sprite: CogSprite, uv: vec2f, pixels: vec2f) -> vec4f {
    let size = abs(sprite.size);
    let near = sprite.nine_slice.xy;
    let far = sprite.nine_slice.zw;
    let shrink = min(vec2f(1.0), size / max(near + far, vec2f(1e-6)));
    let at = uv * size;
    // Where its middle starts and ends on the quad, in world units, and its size in pixels.
    let start = near * shrink;
    let end = size - far * shrink;
    let middle = max(pixels - near - far, vec2f(0.0));
    let repeats = (sprite.flags & COG_SPRITE_WRAP) != 0u;
    let counted = at - start;
    let stretched = near + counted * middle / max(end - start, vec2f(1e-6));
    let folded = select(stretched, near + fract(counted / max(middle, vec2f(1e-6))) * middle, repeats);
    let unbroken = select(stretched, near + counted, repeats);
    let far_border = pixels - (size - at) / shrink;
    let unbroken_far = select(far_border, near + (end - start) + (at - end) / shrink, repeats);
    let leading = at / shrink;
    return vec4f(select(select(folded, far_border, at > end), leading, at < start),
                 select(select(unbroken, unbroken_far, at > end), leading, at < start));
}

// The point on the sprite's page that uv on its quad shows, as cog_sprite_pixel finds it, folded in xy and unbroken in
// zw: page is the page's size in pixels, the atlas texture's textureDimensions.
fn cog_sprite_uv(sprite: CogSprite, uv: vec2f, page: vec2f) -> vec4f {
    return sprite.uv.xyxy + cog_sprite_pixel(sprite, uv, sprite.uv.zw * page) / page.xyxy;
}

// The sprite's atlas at uv on its quad, sliced and wrapped, choosing its mip from the unbroken point so seams read the
// level their neighbours do; the atlas's padding, filled from the opposite edges for a sprite that wraps, keeps
// filtering across them right. It takes derivatives, so a fragment stage calls it in uniform control flow, before any
// discard.
fn cog_sprite_sample(sprite: CogSprite, uv: vec2f, atlas: texture_2d_array<f32>, atlas_sampler: sampler) -> vec4f {
    let at = cog_sprite_uv(sprite, uv, vec2f(textureDimensions(atlas)));
    return textureSampleGrad(atlas, atlas_sampler, at.xy, sprite.page, dpdx(at.zw), dpdy(at.zw));
}
