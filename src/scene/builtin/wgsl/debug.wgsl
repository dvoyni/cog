// cog:shaders/debug: the debug shapes, drawn last in a color pass over what it holds (architecture.md, Scene, Debug
// drawing). Not a material shader: it needs nothing from the pipeline, only the view and projection it is given and
// the part of the target the view draws in, with lines of a position and a colour, sRGB-encoded with linear alpha, as
// cog_color is. fs_debug draws them where they are in front, fs_hidden faint where they are hidden.
//
// Its variant made with TEXT draws text: glyph quads from the default font's atlas, each corner placed in target
// pixels from its anchor, +Y down, so text keeps its size near and far. vs_text anchors it at a world position, depth
// tested as lines are, by fs_text and fs_text_hidden; vs_overlay at a target pixel, over everything.

// CogText and cog_text_color alone, without the scene's text binding.
#define COG_TEXT_COLOR_ONLY
#include cog:wgsl/text

struct Debug {
    view_projection: mat4x4f,
    area: vec4f, // the part of the target the view draws in: x, y, width and height in target pixels
}

@group(0) @binding(0) var<uniform> debug: Debug;

struct Out {
    @builtin(position) position: vec4f,
    @location(0) color: vec4f,
}

fn linear(c: vec3f) -> vec3f {
    return select(pow((c + 0.055) / 1.055, vec3f(2.4)), c / 12.92, c <= vec3f(0.04045));
}

@vertex fn vs_debug(@location(0) position: vec3f, @location(1) color: vec4f) -> Out {
    return Out(debug.view_projection * vec4f(position, 1.0), vec4f(linear(color.rgb), color.a));
}

@fragment fn fs_debug(in: Out) -> @location(0) vec4f {
    return in.color;
}

// A hidden part's share of its colour.
const hidden_alpha = 0.3;

@fragment fn fs_hidden(in: Out) -> @location(0) vec4f {
    return vec4f(in.color.rgb, in.color.a * hidden_alpha);
}

//#if TEXT

@group(0) @binding(1) var atlas_texture: texture_2d_array<f32>;
@group(0) @binding(2) var atlas_sampler: sampler;

struct Glyph {
    @builtin(position) position: vec4f,
    @location(0) color: vec4f,
    @location(1) uv: vec2f,
    @location(2) @interpolate(flat) page: u32,
}

// A glyph's corner: its anchor, a world position or a target pixel; its colour; how far it lies from the anchor, in
// target pixels, +Y down; and its UV on its atlas's page.
struct Corner {
    @location(0) anchor: vec3f,
    @location(1) color: vec4f,
    @location(2) offset: vec2f,
    @location(3) uv: vec2f,
    @location(4) page: u32,
}

// Pixels in the view's area as clip space's units, +Y up.
fn clip_units(pixels: vec2f) -> vec2f {
    return pixels * vec2f(2.0, -2.0) / debug.area.zw;
}

// corner's glyph at position.
fn glyph_at(position: vec4f, corner: Corner) -> Glyph {
    return Glyph(position, vec4f(linear(corner.color.rgb), corner.color.a), corner.uv, corner.page);
}

@vertex fn vs_text(corner: Corner) -> Glyph {
    let anchor = debug.view_projection * vec4f(corner.anchor, 1.0);
    // Offset in pixels wherever the anchor lies, so the text keeps its size.
    return glyph_at(vec4f(anchor.xy + clip_units(corner.offset) * anchor.w, anchor.zw), corner);
}

@vertex fn vs_overlay(corner: Corner) -> Glyph {
    let position = clip_units(corner.anchor.xy + corner.offset - debug.area.xy) + vec2f(-1.0, 1.0);
    return glyph_at(vec4f(position, 0.0, 1.0), corner);
}

// The glyph's colour where its sample of cog:fonts/default, an SDF font, reads, with no outline.
fn glyph_color(glyph: Glyph) -> vec4f {
    let sample = textureSample(atlas_texture, atlas_sampler, glyph.uv, glyph.page).r;
    return cog_text_color(CogText(glyph.color, vec4f(0.0), 0.0, 0.0, 0u, array<u32, 5>()), sample);
}

@fragment fn fs_text(glyph: Glyph) -> @location(0) vec4f {
    return glyph_color(glyph);
}

@fragment fn fs_text_hidden(glyph: Glyph) -> @location(0) vec4f {
    let color = glyph_color(glyph);
    return vec4f(color.rgb, color.a * hidden_alpha);
}

//#endif
