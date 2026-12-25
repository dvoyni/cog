import bevy_sprite_render::{mesh2d::vertex_output::VertexOutput, sprite_mesh::functions as sprite_fn};

struct Dissolve {
    moment: f32,
    @if(SIXTEEN_BYTE_ALIGNMENT)
    padding: vec3<f32>,
}

@group(constants::MATERIAL_BIND_GROUP) @binding(20) var<uniform> dissolve: Dissolve;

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
    let color = sprite_fn::sample_sprite_texture(in.uv, in.instance_index);
    let n = noise(in.uv * 16.0);
    let edge = 1.0 - smoothstep(dissolve.moment, dissolve.moment + 0.15, n);
    // The glow as linear light, which Bevy's shaders work in.
    let glowing = mix(color.rgb, vec3(1.0, 0.319, 0.01), edge);
    return sprite_fn::get_final_color(vec4(glowing, color.a * step(dissolve.moment, n)), in.instance_index);
}
