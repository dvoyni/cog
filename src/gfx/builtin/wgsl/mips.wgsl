// A mip rendered from the one above (src/gfx/builtin/native/mips.c): a triangle over the whole mip, each pixel the
// average of the 2 x 2 texels of the mip above under it, the edge texels repeated where an odd side has no pair.
// Loaded, not sampled, so every float format binds unfilterable; from an sRGB format they load linear.

@group(0) @binding(0) var above: texture_2d<f32>;

@vertex fn vs(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f {
    return vec4f(f32(i & 1u) * 4.0 - 1.0, f32(i >> 1u) * 4.0 - 1.0, 0.0, 1.0);
}

@fragment fn fs(@builtin(position) at: vec4f) -> @location(0) vec4f {
    let last = vec2i(textureDimensions(above)) - 1;
    let texel = vec2i(at.xy) * 2;
    return (textureLoad(above, min(texel, last), 0) +
            textureLoad(above, min(texel + vec2i(1, 0), last), 0) +
            textureLoad(above, min(texel + vec2i(0, 1), last), 0) +
            textureLoad(above, min(texel + vec2i(1, 1), last), 0)) * 0.25;
}
