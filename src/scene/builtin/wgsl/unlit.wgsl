// cog:shaders/unlit: a mesh in its material's colour times its texture, its vertex colour and its entity's cog_tint, in
// the color pass (api.md, scene and Resources; architecture.md, Scene, Materials). It reads the position at location
// 0, and, as scene makes a variant for the attributes a mesh has, the UV at 2 under HAS_UV and the colour at 4 under
// HAS_COLOR. Without colour the mesh draws as if white. It samples the texture only under HAS_BASE_COLOR_TEXTURE, the
// variants for the materials that set it, on a mesh with UV. Under HAS_ALPHA_CUTOFF, the variants for the materials
// that have one, it discards what is below the alpha whose bits ALPHA_CUTOFF_BITS holds. Group 1 is declared the same
// in every variant, so they share its layout and a material's bindings.

#include cog:wgsl/scene

// Read by no entry point, and declared as every scene shader declares it, so group 0's layout is the one every scene
// pipeline shares.
@group(0) @binding(2) var<storage> instances: array<vec4f>;

struct CogUnlitMaterial {
    base_color: vec4f,
}

@group(1) @binding(0) var<uniform> material: CogUnlitMaterial;
@group(1) @binding(1) var base_color_texture: texture_2d<f32>;
@group(1) @binding(2) var material_sampler: sampler;

//#const ALPHA_CUTOFF_BITS=0u

struct Vertex {
    @builtin(instance_index) instance: u32,
    @location(0) position: vec3f,
//#if HAS_UV
    @location(2) uv: vec2f,
//#endif
//#if HAS_COLOR
    @location(4) color: vec4f,
//#endif
}

struct Fragment {
    @builtin(position) position: vec4f,
    @location(0) uv: vec2f,
    @location(1) color: vec4f,
}

@vertex fn vs_color(in: Vertex) -> Fragment {
    var out: Fragment;
    out.position = scene.projection * scene.view * cog_world(in.instance) * vec4f(in.position, 1.0);
    out.uv = vec2f(0.0);
    out.color = vec4f(1.0);
//#if HAS_UV
    out.uv = in.uv;
//#endif
//#if HAS_COLOR
    out.color = in.color;
//#endif
    out.color *= cog_tint_get(in.instance);
    return out;
}

@fragment fn fs_color(in: Fragment) -> @location(0) vec4f {
    var color = material.base_color * in.color;
//#if HAS_BASE_COLOR_TEXTURE
    color *= textureSample(base_color_texture, material_sampler, in.uv);
//#endif
//#if HAS_ALPHA_CUTOFF
    if color.a < bitcast<f32>(ALPHA_CUTOFF_BITS) { discard; }
//#endif
    return color;
}
