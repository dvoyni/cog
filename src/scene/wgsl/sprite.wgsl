// cog:wgsl/sprite: CogSprite, the instance data a sprite node's material reads at offset 0, which cog_legacy_node_set_sprite
// writes (api.md, scene; architecture.md, Scene, Sprites), and its place, colour, UV, 9-slice and wrapping
// (architecture.md, Graphics (gfx), Atlases). COG_SPRITE_INSTANCE_SIZE, 64, is its size, so a custom sprite material's
// own fields follow it, and its shader draws the sprite as the built-in one does, through cog_sprite_position,
// cog_sprite_sample and cog_sprite_color:
//     struct Dissolve { sprite: CogSprite, threshold: f32 }
//     @group(0) @binding(2) var<storage> instances: array<Dissolve>;
// read as instances[cog_slot(instance)], its material's instance component being COG_SPRITE_INSTANCE_SIZE bytes and
// the Dissolve's own.
// A node playing a flipbook (architecture.md, Scene, Flipbooks) shows its current frame: cog_sprite_position and
// cog_sprite_sample take its page, UV, size and pivot through cog_sprite_frame, so a custom shader draws flipbooks
// unchanged.

#include cog:wgsl/scene

struct CogSprite {
    uv: vec4f,         // its place on its page, 0..1: left, top, width and height
    nine_slice: vec4f, // pixels from its left, top, right and bottom edges that keep their size; all 0 = none
    size: vec2f,       // world units: the 1 by 1 quad scaled to it
    pivot: vec2f,      // from its centre, in sprite sizes, +Y up
    page: u32,         // its page: the layer of its atlas's texture
    flags: u32,        // cog_gfx_sprite_flags, and COG_SPRITE_PIXEL_SIZE
    color: u32,        // multiplies it: sRGB-encoded R, G, B with linear alpha, one byte each from the lowest, as
                       // unpack4x8unorm reads them; white by default
    node: u32,         // its slot in the mirror, which scene writes as it mirrors it
}

// COG_GFX_SPRITE_WRAP: the sprite repeats to fill its size.
const COG_SPRITE_WRAP = 1u;
// Its size is its sprite's pixel size, given as {0, 0}: each frame of a flipbook keeps its own.
const COG_SPRITE_PIXEL_SIZE = 0x80000000u;

// A flipbook's data in animation_data: COG_FLIPBOOK, its frame count, then each frame's 10 u32s: the seconds into
// the flipbook at which the frame ends, its page, its place on the page, its pixel size and its pivot.
const COG_FLIPBOOK = 0x70696c66u;

// Where frame's u32s start in the flipbook whose data starts at offset in animation_data.
fn cog_flipbook_at(offset: u32, frame: u32) -> u32 {
    return offset + 2u + frame * 10u;
}

// The f32 at index in animation_data.
fn cog_animation_f32(index: u32) -> f32 {
    return bitcast<f32>(animation_data[index]);
}

// The sprite its node shows: while the node plays a flipbook, its current frame's page, UV and pivot, and its size
// where the sprite takes its pixel size; the frame is the first whose end lies past the time into the flipbook, else
// the last. Colour, 9-slice and flags stay the sprite's. Any other animation, or none, leaves the sprite as it is.
fn cog_sprite_frame(sprite: CogSprite) -> CogSprite {
    let animation = animations[sprite.node].animation;
    let offset = animation.data_offset;
    if animation.duration <= 0.0 || animation_data[offset] != COG_FLIPBOOK { return sprite; }
    let time = cog_animation_time(animation);
    var low = 0u;
    var high = animation_data[offset + 1u] - 1u;
    while low < high {
        let middle = (low + high) / 2u;
        if cog_animation_f32(cog_flipbook_at(offset, middle)) > time { high = middle; } else { low = middle + 1u; }
    }
    let at = cog_flipbook_at(offset, low);
    var shown = sprite;
    shown.page = animation_data[at + 1u];
    shown.uv = vec4f(cog_animation_f32(at + 2u), cog_animation_f32(at + 3u), cog_animation_f32(at + 4u),
                     cog_animation_f32(at + 5u));
    shown.pivot = vec2f(cog_animation_f32(at + 8u), cog_animation_f32(at + 9u));
    if (sprite.flags & COG_SPRITE_PIXEL_SIZE) != 0u {
        shown.size = vec2f(cog_animation_f32(at + 6u), cog_animation_f32(at + 7u));
    }
    return shown;
}

// The point of the sprite's mesh at position, in its node: the 1 by 1 quad scaled to its size, around its pivot, those
// of its flipbook's current frame while its node plays one.
fn cog_sprite_position(sprite: CogSprite, position: vec3f) -> vec3f {
    let shown = cog_sprite_frame(sprite);
    return vec3f((position.xy - shown.pivot) * shown.size, position.z);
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
// zw: page is the page's size in pixels, the atlas texture's textureDimensions. Like cog_sprite_pixel, it reads the
// sprite as given; a shader calling either itself passes cog_sprite_frame's, so flipbooks show their frames.
fn cog_sprite_uv(sprite: CogSprite, uv: vec2f, page: vec2f) -> vec4f {
    return sprite.uv.xyxy + cog_sprite_pixel(sprite, uv, sprite.uv.zw * page) / page.xyxy;
}

// The sprite's atlas at uv on its quad, sliced and wrapped, choosing its mip from the unbroken point so seams read the
// level their neighbours do; the atlas's padding, filled from the opposite edges for a sprite that wraps, keeps
// filtering across them right. Its flipbook's current frame while its node plays one. It takes derivatives, so a
// fragment stage calls it in uniform control flow, before any discard.
fn cog_sprite_sample(sprite: CogSprite, uv: vec2f, atlas: texture_2d_array<f32>, atlas_sampler: sampler) -> vec4f {
    let shown = cog_sprite_frame(sprite);
    let at = cog_sprite_uv(shown, uv, vec2f(textureDimensions(atlas)));
    return textureSampleGrad(atlas, atlas_sampler, at.xy, shown.page, dpdx(at.zw), dpdy(at.zw));
}
