import bevy_core_pipeline::fullscreen_vertex_shader::FullscreenVertexOutput;

@group(0) @binding(0) var source: texture_2d<f32>;
@group(0) @binding(1) var linear_sampler: sampler;
@group(0) @binding(2) var blurred: texture_2d<f32>;

// Bevy's targets are sRGB, so a shader reads and writes linear light: the threshold is 0.5 as the screen shows it.
@fragment
fn threshold(in: FullscreenVertexOutput) -> @location(0) vec4<f32> {
    return vec4(max(textureSample(source, linear_sampler, in.uv).rgb - 0.214, vec3(0.0)), 1.0);
}

fn blur(uv: vec2<f32>, texel: vec2<f32>) -> vec4<f32> {
    var sum = vec4(0.0);
    for (var i = -8; i <= 8; i++) {
        let color = textureSampleLevel(source, linear_sampler, uv + f32(i) * texel, 0.0).rgb;
        sum += exp(f32(-i * i) / 32.0) * vec4(color, 1.0);
    }
    return vec4(sum.rgb / sum.a, 1.0);
}

@fragment
fn across(in: FullscreenVertexOutput) -> @location(0) vec4<f32> {
    return blur(in.uv, vec2(1.0 / 960.0, 0.0));
}

@fragment
fn down(in: FullscreenVertexOutput) -> @location(0) vec4<f32> {
    return blur(in.uv, vec2(0.0, 1.0 / 540.0));
}

@fragment
fn add(in: FullscreenVertexOutput) -> @location(0) vec4<f32> {
    let glow = textureSample(blurred, linear_sampler, in.uv).rgb;
    return vec4(textureSample(source, linear_sampler, in.uv).rgb + glow, 1.0);
}
