import bevy_sprite_render::{mesh2d::vertex_output::VertexOutput, mesh2d::functions::get_tag};

@group(constants::MATERIAL_BIND_GROUP) @binding(0) var image: texture_2d<f32>;
@group(constants::MATERIAL_BIND_GROUP) @binding(1) var image_sampler: sampler;
@group(constants::MATERIAL_BIND_GROUP) @binding(2) var<storage, read> tints: array<vec4<f32>>;

@fragment
fn fragment(in: VertexOutput) -> @location(0) vec4<f32> {
    return textureSample(image, image_sampler, in.uv) * tints[get_tag(in.instance_index)];
}
