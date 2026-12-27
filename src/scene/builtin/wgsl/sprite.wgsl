// cog:wgsl/sprite: CogSprite, an entity's cog_sprite_data, which scene_api->update derives from its cog_sprite (api.md,
// scene; architecture.md, Scene, Sprites), its binding in group 0, the mirror by slot, and its place, colour, UV,
// 9-slice and wrapping (architecture.md, Graphics (gfx), Atlases), and the batch's atlas in group 3. A custom sprite
// material's shader draws the sprite as the built-in one does, through cog_sprite_position, cog_sprite_sample and
// cog_sprite_color, each finding the draw's instance's sprite by its instance index; its own fields are its material's
// instance component:
//     struct Dissolve { threshold: f32 }
//     @group(0) @binding(2) var<storage> instances: array<Dissolve>;
// read as instances[cog_slot(instance)].
// An entity playing a flipbook (architecture.md, Scene, Flipbooks) shows its current frame: cog_sprite_position and
// cog_sprite_sample take its page, UV, size and pivot through cog_sprite_frame, so a custom shader draws flipbooks
// unchanged.

#include cog:wgsl/scene

struct CogSprite {
    uv: vec4f,         // its place on its page, 0..1: left, top, width and height
    nine_slice: vec4f, // design pixels from its left, top, right and bottom edges that keep their size; all 0 = none
    size: vec2f,       // world units: the 1 by 1 quad scaled to it
    pivot: vec2f,      // from its centre, in sprite sizes, +Y up
    page: u32,         // its page: the layer of its atlas's texture
    flags: u32,        // COG_GFX_SPRITE_*, and COG_SPRITE_DESIGN_SIZE
    color: u32,        // multiplies it: sRGB-encoded R, G, B with linear alpha, one byte each from the lowest, as
                       // unpack4x8unorm reads them
    design_size: u32,  // the size it was designed for, whole pixels: its width in the low 16 bits, its height in the
                       // high, as cog_sprite_design_size gives it
}

// The mirror's sprites, by slot.
@group(0) @binding(7) var<storage> sprites: array<CogSprite>;

// The atlas of the batch's sprites, which scene binds for each batch: its texture, a layer per page, and a sampler with
// its filter, clamping to its edges.
@group(3) @binding(0) var cog_atlas: texture_2d_array<f32>;
@group(3) @binding(1) var cog_atlas_sampler: sampler;

// The sprite of the draw's instance, as its cog_sprite gives it.
fn cog_sprite(instance: u32) -> CogSprite {
    return sprites[cog_slot(instance)];
}

// COG_GFX_SPRITE_WRAP: the sprite repeats to fill its size.
const COG_SPRITE_WRAP = 1u;
// Its size is its sprite's design size, given as {0, 0}: each frame of a flipbook keeps its own.
const COG_SPRITE_DESIGN_SIZE = 0x80000000u;

// A flipbook's data in animation_data: COG_FLIPBOOK, its frame count, then each frame's 9 u32s: the seconds into
// the flipbook at which the frame ends, its page, its place on the page, its pivot and its design size, as
// CogSprite's.
const COG_FLIPBOOK = 0x70696c66u;

// Where frame's u32s start in the flipbook whose data starts at offset in animation_data.
fn cog_flipbook_at(offset: u32, frame: u32) -> u32 {
    return offset + 2u + frame * 9u;
}

// The f32 at index in animation_data.
fn cog_animation_f32(index: u32) -> f32 {
    return bitcast<f32>(animation_data[index]);
}

// The sprite the draw's instance shows: while its entity plays a flipbook, its current frame's page, UV, pivot and
// design size, the last also as its size where the sprite takes its own; the frame is the first whose end lies past the
// time into the flipbook, else the last. Colour, 9-slice and flags stay the sprite's. Any other animation, or none,
// leaves the sprite as it is.
fn cog_sprite_frame(instance: u32) -> CogSprite {
    let sprite = cog_sprite(instance);
    let animation = cog_animations(instance).animation;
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
    shown.pivot = vec2f(cog_animation_f32(at + 6u), cog_animation_f32(at + 7u));
    shown.design_size = animation_data[at + 8u];
    if (sprite.flags & COG_SPRITE_DESIGN_SIZE) != 0u { shown.size = cog_sprite_design_size(shown); }
    return shown;
}

// The point of the draw's instance's mesh at position, in its entity: the 1 by 1 quad scaled to its sprite's size,
// around its pivot, those of its flipbook's current frame while its entity plays one.
fn cog_sprite_position(instance: u32, position: vec3f) -> vec3f {
    let shown = cog_sprite_frame(instance);
    return vec3f((position.xy - shown.pivot) * shown.size, position.z);
}

// Its colour, as linear RGB and alpha.
fn cog_sprite_color(sprite: CogSprite) -> vec4f {
    let c = unpack4x8unorm(sprite.color);
    let linear = select(pow((c.rgb + 0.055) / 1.055, vec3f(2.4)), c.rgb / 12.92, c.rgb <= vec3f(0.04045));
    return vec4f(linear, c.a);
}

// The size the sprite was designed for, in whole pixels, whatever its image's own size on its page: its design pixels.
fn cog_sprite_design_size(sprite: CogSprite) -> vec2f {
    return vec2f(f32(sprite.design_size & 0xffffu), f32(sprite.design_size >> 16u));
}

// The point of the sprite, in its design pixels from its top left, that uv on its quad shows, from (0, 0) at the quad's
// top left to (1, 1) at its bottom right. One world unit of its size is one design pixel.
// A 9-slice sprite keeps its borders at their design size, shrunk alike where its size is less than both borders
// together, and stretches its middle between them, along one axis for its edges and both for its centre. A sprite that
// wraps repeats its middle at its design size instead, the whole sprite when it has no borders. xy is the point, the
// repeats folded back inside the sprite; zw counts them on unbroken, through its far border too, so its derivatives stay
// smooth across seams.
fn cog_sprite_pixel(sprite: CogSprite, uv: vec2f) -> vec4f {
    let pixels = cog_sprite_design_size(sprite);
    let size = abs(sprite.size);
    let near = sprite.nine_slice.xy;
    let far = sprite.nine_slice.zw;
    let shrink = min(vec2f(1.0), size / max(near + far, vec2f(1e-6)));
    let at = uv * size;
    // Where its middle starts and ends on the quad, in world units, and its size in design pixels.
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
// zw. Like cog_sprite_pixel, it reads the sprite as given; a shader calling either itself passes cog_sprite_frame's, so
// flipbooks show their frames.
fn cog_sprite_uv(sprite: CogSprite, uv: vec2f) -> vec4f {
    let design_pixel = sprite.uv.zw / cog_sprite_design_size(sprite);
    return sprite.uv.xyxy + cog_sprite_pixel(sprite, uv) * design_pixel.xyxy;
}

// Whether the sprite is 9-sliced or wraps. The point of any other that uv on its quad shows is uv across its place on its
// page, which costs a fragment much less than cog_sprite_uv.
fn cog_sprite_is_sliced(sprite: CogSprite) -> bool {
    return any(sprite.nine_slice != vec4f()) || (sprite.flags & COG_SPRITE_WRAP) != 0u;
}

// cog_atlas, the atlas of the draw's instance's sprite, at uv on its quad, sliced and wrapped, choosing its mip from
// the unbroken point so seams read the level their neighbours do; the atlas's padding, filled from the opposite edges
// for a sprite that wraps, keeps filtering across them right. Its flipbook's current frame while its entity plays one.
// It discards the fragment where uv's point, placed as cog_sprite_position places the quad, lies outside its entity's
// cog_clip. It takes derivatives, so a fragment stage calls it in uniform control flow, before any discard.
fn cog_sprite_sample(instance: u32, uv: vec2f) -> vec4f {
    let shown = cog_sprite_frame(instance);
    var at = (shown.uv.xy + uv * shown.uv.zw).xyxy;
    if cog_sprite_is_sliced(shown) { at = cog_sprite_uv(shown, uv); }
    let sample = textureSampleGrad(cog_atlas, cog_atlas_sampler, at.xy, shown.page, dpdx(at.zw), dpdy(at.zw));
    // The quad's point at uv, from (0, 0) at its top left: its corners at ±0.5, +Y up.
    cog_clip(instance, (vec2f(uv.x - 0.5, 0.5 - uv.y) - shown.pivot) * shown.size);
    return sample;
}
