// cog:shaders/unlit: a mesh's positions, at location 0, drawn in white in the color pass (api.md, scene).

#include cog:wgsl/scene

// Read by no entry point yet, and declared as every scene shader declares it, so group 0's layout is the one every
// scene pipeline shares.
@group(0) @binding(2) var<storage> instances: array<vec4f>;

@vertex fn vs_color(@builtin(instance_index) instance: u32, @location(0) position: vec3f) -> @builtin(position) vec4f {
    return scene.projection * scene.view * nodes[instance].world * vec4f(position, 1.0);
}

@fragment fn fs_color() -> @location(0) vec4f {
    return vec4f(1.0);
}
