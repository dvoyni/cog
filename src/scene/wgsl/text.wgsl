// cog:wgsl/text: the text instance data and the functions turning a glyph's sample into coverage (api.md, scene;
// architecture.md, Scene, Text). A text shader declares its instances with it:
//     @group(0) @binding(2) var<storage> instances: array<CogText>;
// and a custom text material's struct starts with CogText's fields, its own from COG_TEXT_INSTANCE_SIZE on.

// A text node's instance data, COG_TEXT_INSTANCE_SIZE bytes.
struct CogText {
    color: vec4f,         // linear RGB and alpha; multiplies the text
    outline_color: vec4f, // linear RGB and alpha
    outline_width: f32,   // in ems; 0 = none
}

// An SDF's value on the outline's edge: above it inside, below it outside.
const COG_TEXT_SDF_EDGE: f32 = 128.0 / 255.0;

// The coverage of an SDF glyph at field, its atlas's sample: 0 outside to 1 inside, the edge widened by the field's
// screen-space derivatives to about a pixel, so text drawn small stays smooth. Called in uniform control flow, as
// derivatives need.
fn cog_text_sdf_coverage(field: f32) -> f32 {
    let distance = field - COG_TEXT_SDF_EDGE;
    let width = max(fwidth(distance), 1e-6);
    return clamp(distance / width + 0.5, 0.0, 1.0);
}
