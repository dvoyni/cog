import bevy_sprite_render::{mesh2d::vertex_output::VertexOutput, mesh2d::functions::get_tag};

@group(constants::MATERIAL_BIND_GROUP) @binding(0) var atlas: texture_2d<f32>;
@group(constants::MATERIAL_BIND_GROUP) @binding(1) var atlas_sampler: sampler;
// Each sprite's tint and, as its alpha, its moment.
@group(constants::MATERIAL_BIND_GROUP) @binding(2) var<storage, read> sprites: array<vec4<f32>>;

fn hash(c: vec2<f32>) -> f32 {
    return fract(52.9829189 * fract(dot(c, vec2(0.06711056, 0.00583715))));
}

fn noise(at: vec2<f32>) -> f32 {
    let p = at * 0.4;
    let c = floor(p);
    let f = (p - c) * (p - c) * (3.0 - 2.0 * (p - c));
    return mix(mix(hash(c), hash(c + vec2(1.0, 0.0)), f.x),
               mix(hash(c + vec2(0.0, 1.0)), hash(c + vec2(1.0, 1.0)), f.x), f.y);
}

@fragment
fn fragment(in: VertexOutput) -> @location(0) vec4<f32> {
    let tag = get_tag(in.instance_index);
    let sprite = sprites[tag];
    // The images stand every 256 pixels of the 1024, four in a row.
    let at = vec2(f32(tag % 4u), f32(tag / 4u % 4u)) / 4.0 + in.uv * 16.0 / 1024.0;
    let color = textureSample(atlas, atlas_sampler, at);
    let n = noise(in.uv * 16.0);
    let edge = 1.0 - smoothstep(sprite.a, sprite.a + 0.15, n);
    // The glow as linear light, which Bevy's shaders work in.
    let glowing = mix(color.rgb, vec3(1.0, 0.319, 0.01), edge);
    return vec4(glowing * sprite.rgb, color.a * step(sprite.a, n));
}
