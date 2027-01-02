// cog:shaders/fog_background: what a camera clears to, in its fog that thins with height, over its viewport, behind
// everything (architecture.md, Scene, Fog). Not a material shader: one triangle covering the viewport, each of whose
// pixels is fogged as what stands there on the far plane.

//#define IS_FOGGED
//#define IS_FOGGED_BY_HEIGHT
#include cog:wgsl/fog

struct Background {
    color: vec4f,            // linear, what it clears to
    view_to_world: mat4x4f,  // the camera's place
}

@group(1) @binding(0) var<uniform> background: Background;

struct Fragment {
    @builtin(position) position: vec4f,
    @location(0) world_position: vec3f,
}

@vertex fn vs_background(@builtin(vertex_index) i: u32) -> Fragment {
    // (-1, -1), (3, -1) and (-1, 3), as cog:shaders/clear's, at the far plane.
    let corner = vec2f(f32((i << 1u) & 2u), f32(i & 2u));
    let at = corner * 2.0 - 1.0;
    // A perspective view widens by as much as it reaches.
    let reach = select(scene.fog_far, 1.0, scene.fog_along > 0.0);
    let aside = at * reach / vec2f(scene.projection[0].x, scene.projection[1].y);
    return Fragment(vec4f(at, 1.0, 1.0), (background.view_to_world * vec4f(aside, -scene.fog_far, 1.0)).xyz);
}

@fragment fn fs_background(in: Fragment) -> @location(0) vec4f {
    return cog_fog(background.color, in.world_position);
}
