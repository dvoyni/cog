// cog:shaders/terrain: a terrain's land in the color pass (api.md, Resources; architecture.md, Terrain), placed by
// cog:wgsl/terrain and lit through cog:wgsl/lighting, as cog:shaders/lit is, white and rough. The entity's cog_tint
// multiplies its colour. A pass named depth draws it too, with a fragment stage only where there are holes to cut.

#include cog:wgsl/terrain
#include cog:wgsl/lighting

// Read by no entry point, and declared as other scene shaders declare it, so that they share group 0's layout.
@group(0) @binding(2) var<storage> instances: array<vec4f>;

struct Fragment {
    @builtin(position) position: vec4f,
    @location(0) world_position: vec3f,
    @location(1) color: vec4f,
    @location(2) @interpolate(flat) layers: u32,
    @location(3) @interpolate(flat) instance: u32,
}

@vertex fn vs_color(@builtin(instance_index) instance: u32, @location(0) corner: vec2f) -> Fragment {
    let world_position = cog_terrain_place(instance, corner);
    return Fragment(scene.projection * scene.view * vec4f(world_position, 1.0), world_position,
                    cog_tint_get(instance), cog_layers(instance), instance);
}

@fragment fn fs_color(in: Fragment) -> @location(0) vec4f {
    let normal = cog_terrain_normal(in.instance, in.world_position);
    cog_terrain_cut_holes(in.instance, in.world_position);
    let surface = CogSurface(in.world_position, normal, in.color.rgb, 0.0, 1.0, 1.0);
    return vec4f(cog_lighting(surface, in.layers), in.color.a);
}

struct DepthFragment {
    @builtin(position) position: vec4f,
    @location(0) world_position: vec3f,
    @location(1) @interpolate(flat) instance: u32,
}

@vertex fn vs_depth(@builtin(instance_index) instance: u32, @location(0) corner: vec2f) -> DepthFragment {
    let world_position = cog_terrain_place(instance, corner);
    return DepthFragment(scene.projection * scene.view * vec4f(world_position, 1.0), world_position, instance);
}

//#if HAS_HOLES
@fragment fn fs_depth(in: DepthFragment) {
    cog_terrain_cut_holes(in.instance, in.world_position);
}
//#endif
