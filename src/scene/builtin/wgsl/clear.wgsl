// cog:shaders/clear: a camera's clear over its viewport, where the viewport leaves part of the target out, so a pass's
// load would clear too much (architecture.md, Scene, Cameras). Not a material shader: one triangle covering the
// viewport, at the depth it clears to, in the colour it clears to; drawn without fs_clear, it writes depth only.

struct Clear {
    color: vec4f,
    depth: f32,
}

@group(0) @binding(0) var<uniform> clear: Clear;

@vertex fn vs_clear(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f {
    // (-1, -1), (3, -1) and (-1, 3): the viewport's clip space, and past it.
    let corner = vec2f(f32((i << 1u) & 2u), f32(i & 2u));
    return vec4f(corner * 2.0 - 1.0, clear.depth, 1.0);
}

@fragment fn fs_clear() -> @location(0) vec4f {
    return clear.color;
}
