// cog:wgsl/text: CogText, an entity's cog_text_data, which scene_api->update derives from its cog_text (api.md, scene;
// architecture.md, Scene, Text), its binding in group 0, the mirror by slot, shared with cog:wgsl/sprite's sprites,
// read after cog:wgsl/scene, and the colour of a glyph's sample in a font's SDF, bitmap or pixel rendering. A custom text material's shader reads
// the draw's instance's text with cog_text and its glyphs' colour with cog_text_color; its own fields are its instance
// data, from offset 0:
//     struct Gradient { bottom: vec4f }
//     @group(0) @binding(2) var<storage> instances: array<Gradient>;
// each read as instances[cog_slot(instance)].
// The glyph mesh holds each corner's position at location 0, its UV on its atlas's page at location 2, and the page,
// a u32, at location 7; a custom shader passes the position on to its fragment stage and clips with cog:wgsl/scene's
// cog_clip(instance, position.xy) after cog_text_color. It samples the font's atlas through cog_atlas, whose red
// channel holds the glyphs, and cog_atlas_sampler, which scene binds in group 3 for each batch.

// A text's cog_text_data, 64 bytes, a slot of the binding it shares with sprites.
struct CogText {
    color: vec4f,         // linear RGB and alpha; multiplies the text
    outline_color: vec4f, // linear RGB and alpha
    outline_width: f32,   // in ems, up to max_outline; 0 = none
    max_outline: f32,     // the widest outline the font's SDF reaches, in ems; 0 for bitmap and pixel fonts
    rendering: u32,       // the font's: 0 SDF, 1 bitmap, 2 pixel
    reserved: array<u32, 5>,
}

// The mirror's texts, by slot, for a shader including cog:wgsl/scene, and the batch's atlas. cog:shaders/debug, which
// draws glyphs outside the scene shader contract, defines COG_TEXT_COLOR_ONLY to leave them out.
//#if !COG_TEXT_COLOR_ONLY
@group(0) @binding(7) var<storage> texts: array<CogText>;

// The text of the draw's instance, as its cog_text gives it.
fn cog_text(instance: u32) -> CogText {
    return texts[cog_slot(instance)];
}

// The font atlas of the batch's texts, which scene binds for each batch: its texture, a layer per page, the glyphs in
// its red channel, and the sampler its rendering needs, nearest for pixel fonts, clamping to its edges.
@group(3) @binding(0) var cog_atlas: texture_2d_array<f32>;
@group(3) @binding(1) var cog_atlas_sampler: sampler;
//#endif

// An SDF's value on the glyph's edge: above it inside, below it outside, falling to 0 max_outline ems outside it.
const COG_TEXT_SDF_EDGE: f32 = 128.0 / 255.0;

// How much of a pixel lies inside the edge where an SDF reads edge, its value there field: 0 outside to 1 inside,
// over a pixel, width being fwidth(field), the field's screen-space derivatives, so the edge stays sharp when the
// text is drawn large and smooth when it is drawn small.
fn cog_text_sdf_coverage(field: f32, width: f32, edge: f32) -> f32 {
    return clamp((field - edge) / max(width, 1e-6) + 0.5, 0.0, 1.0);
}

// The colour of text where its glyph's sample, the red channel of its atlas, reads sample, to blend over what is
// drawn: for SDF fonts the glyph in text.color over its outline in text.outline_color; for bitmap fonts its coverage
// in text.color; for pixel fonts text.color inside and nothing outside. Called in uniform control flow, as
// derivatives need.
fn cog_text_color(text: CogText, sample: f32) -> vec4f {
    let width = fwidth(sample);
    let fill = cog_text_sdf_coverage(sample, width, COG_TEXT_SDF_EDGE);
    let reach = select(0.0, min(text.outline_width / text.max_outline, 1.0), text.max_outline > 0.0);
    // Half a step above 0, which the field reads everywhere past its reach.
    let outline = cog_text_sdf_coverage(sample, width, max(COG_TEXT_SDF_EDGE * (1.0 - reach), 0.5 / 255.0));
    if text.rendering == 1u {
        return vec4f(text.color.rgb, text.color.a * sample);
    }
    if text.rendering == 2u {
        return vec4f(text.color.rgb, text.color.a * step(0.5, sample));
    }
    if reach <= 0.0 {
        return vec4f(text.color.rgb, text.color.a * fill);
    }
    // The glyph over its outline.
    let inner = text.color.a * fill;
    let outer = text.outline_color.a * outline * (1.0 - inner);
    let alpha = inner + outer;
    let rgb = (text.color.rgb * inner + text.outline_color.rgb * outer) / max(alpha, 1e-6);
    return vec4f(rgb, alpha);
}
