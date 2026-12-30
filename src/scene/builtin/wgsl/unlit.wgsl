// cog:shaders/unlit: a mesh in its material's colour times its texture, its vertex colour and its entity's cog_tint, in
// the color pass (api.md, scene and Resources; architecture.md, Scene, Materials). It reads the position at location 0,
// and, as scene makes a variant for the attributes a mesh has, the UV at 2 under HAS_UV, the colour at 4 under
// HAS_COLOR, and the joints at 5 and their weights at 6, which bend the mesh by cog:wgsl/skin, under HAS_JOINTS and
// HAS_WEIGHTS. Without colour the mesh draws as if white. It samples the texture only under HAS_BASE_COLOR_TEXTURE, the
// variants for the materials that set it, where HAS_UV is there too. Under HAS_ALPHA_CUTOFF, the variants for the
// materials that have one, it discards what is below the alpha whose bits ALPHA_CUTOFF_BITS holds. Group 1 is declared
// the same in every variant, so they share its layout and a material's bindings.

#include cog:wgsl/scene
#include cog:wgsl/skin

// Read by no entry point, and declared as other scene shaders declare it, so group 0's layout is one that those
// declaring cog:wgsl/skin's binding too share.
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
//#if HAS_UV & HAS_BASE_COLOR_TEXTURE
    @location(2) uv: vec2f,
//#endif
//#if HAS_COLOR
    @location(4) color: vec4f,
//#endif
//#if HAS_JOINTS & HAS_WEIGHTS
    @location(5) joints: vec4u,
    @location(6) weights: vec4f,
//#endif
}

struct Fragment {
    @builtin(position) position: vec4f,
    @location(0) uv: vec2f,
    @location(1) color: vec4f,
}

// The matrix that places in in the world: its entity's world transform, after what its joints do. Each pass's vertex
// entry point places its vertices by it. instance is in.instance, which on D3D12 counts from the draw's first instance
// only where an entry point itself reads it (architecture.md, gfx).
fn make_vertex_world(in: Vertex, instance: u32) -> mat4x4f {
//#if HAS_JOINTS & HAS_WEIGHTS
    return cog_world(instance) * cog_skin(instance, in.joints, in.weights);
//#else
    return cog_world(instance);
//#endif
}

@vertex fn vs_color(in: Vertex) -> Fragment {
    var out: Fragment;
    out.position = scene.projection * scene.view * make_vertex_world(in, in.instance) * vec4f(in.position, 1.0);
    out.uv = vec2f(0.0);
    out.color = vec4f(1.0);
//#if HAS_UV & HAS_BASE_COLOR_TEXTURE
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
//#if HAS_BASE_COLOR_TEXTURE & HAS_UV
    color *= textureSample(base_color_texture, material_sampler, in.uv);
//#endif
//#if HAS_ALPHA_CUTOFF
    if color.a < bitcast<f32>(ALPHA_CUTOFF_BITS) { discard; }
//#endif
    return color;
}
