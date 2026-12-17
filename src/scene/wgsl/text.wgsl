// cog:wgsl/text: the text instance data, which cog_legacy_node_set_text writes at offset 0 (api.md, scene; architecture.md,
// Scene, Text), and the colour of a glyph's sample in a font's SDF, bitmap or pixel rendering. A text shader declares
// its instances with it:
//     @group(0) @binding(2) var<storage> instances: array<CogText>;
// and a custom text material's struct starts with it, its own fields from COG_TEXT_INSTANCE_SIZE, 48, on:
//     struct Gradient { text: CogText, bottom: vec4f }
//     @group(0) @binding(2) var<storage> instances: array<Gradient>;
// each read as instances[cog_slot(instance)].
// The glyph mesh holds each corner's position at location 0, its UV on its atlas's page at location 2, and the page,
// a u32, at location 7. Its material binds the font's atlas as atlas_texture, a texture_2d_array<f32> whose red
// channel holds the glyphs, and atlas_sampler.

// A text node's instance data, COG_TEXT_INSTANCE_SIZE bytes.
struct CogText {
    color: vec4f,         // linear RGB and alpha; multiplies the text, white by default
    outline_color: vec4f, // linear RGB and alpha
    outline_width: f32,   // in ems, up to max_outline; 0 = none
    max_outline: f32,     // the widest outline the font's SDF reaches, in ems; 0 for bitmap and pixel fonts
    rendering: u32,       // the font's: 0 SDF, 1 bitmap, 2 pixel
    reserved: u32,
}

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
