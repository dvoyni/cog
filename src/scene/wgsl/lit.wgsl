// cog:shaders/lit: a mesh shaded by the metallic-roughness model, matching glTF, in the color pass (api.md, scene and
// Resources; architecture.md, Scene, Materials and Lights), through cog:wgsl/lighting. It reads the position at
// location 0, and, as scene makes a variant for the attributes a mesh has, the normal at 1 under HAS_NORMAL, the UV at
// 2 under HAS_UV, the tangent at 3 under HAS_TANGENT and the colour at 4 under HAS_COLOR. Without normals it shades
// each triangle flat, as glTF has it; without UV it leaves the textures out; without normals, UV or tangents it leaves
// the normal texture out; without colour the mesh draws as if white. A back face, drawn where the material culls none,
// is shaded by its own side. Group 1 is declared the same in every variant, so they share its layout and a material's
// bindings.

#include cog:wgsl/lighting

// Read by no entry point, and declared as every scene shader declares it, so group 0's layout is the one every scene
// pipeline shares.
@group(0) @binding(2) var<storage> instances: array<vec4f>;

struct CogLitMaterial {
    base_color: vec4f,
    emissive: vec3f,
    metallic: f32,
    roughness: f32,
}

@group(1) @binding(0) var<uniform> material: CogLitMaterial;
@group(1) @binding(1) var base_color_texture: texture_2d<f32>;
@group(1) @binding(2) var metallic_roughness_texture: texture_2d<f32>;
@group(1) @binding(3) var normal_texture: texture_2d<f32>;
@group(1) @binding(4) var material_sampler: sampler;

struct Vertex {
    @builtin(instance_index) instance: u32,
    @location(0) position: vec3f,
//#if HAS_NORMAL
    @location(1) normal: vec3f,
//#endif
//#if HAS_UV
    @location(2) uv: vec2f,
//#endif
//#if HAS_TANGENT
    @location(3) tangent: vec4f,
//#endif
//#if HAS_COLOR
    @location(4) color: vec4f,
//#endif
}

struct Fragment {
    @builtin(position) position: vec4f,
    @location(0) world_position: vec3f,
    @location(1) normal: vec3f,
    @location(2) uv: vec2f,
    @location(3) tangent: vec4f,
    @location(4) color: vec4f,
    @location(5) @interpolate(flat) layers: u32,
}

@vertex fn vs_color(in: Vertex) -> Fragment {
    let world = nodes[in.instance].world;
    let position = world * vec4f(in.position, 1.0);
    var out: Fragment;
    out.position = scene.projection * scene.view * position;
    out.world_position = position.xyz;
    out.normal = vec3f(0.0, 0.0, 1.0);
    out.uv = vec2f(0.0);
    out.tangent = vec4f(1.0, 0.0, 0.0, 1.0);
    out.color = vec4f(1.0);
    out.layers = nodes[in.instance].layers;
//#if HAS_NORMAL
    out.normal = cog_normal_to_world(world, in.normal);
//#endif
//#if HAS_UV
    out.uv = in.uv;
//#endif
//#if HAS_TANGENT
    out.tangent = cog_tangent_to_world(world, in.tangent);
//#endif
//#if HAS_COLOR
    out.color = in.color;
//#endif
    return out;
}

@fragment fn fs_color(in: Fragment, @builtin(front_facing) front_facing: bool) -> @location(0) vec4f {
    var base_color = material.base_color * in.color;
    var metallic = material.metallic;
    var roughness = material.roughness;
//#if HAS_UV
    base_color *= textureSample(base_color_texture, material_sampler, in.uv);
    let metallic_roughness = textureSample(metallic_roughness_texture, material_sampler, in.uv);
    roughness *= metallic_roughness.g;
    metallic *= metallic_roughness.b;
//#endif
//#if HAS_NORMAL
    var normal = normalize(in.normal);
//#else
    var normal = cog_flat_normal(in.world_position);
//#endif
//#if HAS_NORMAL & HAS_UV & HAS_TANGENT
    normal = cog_normal_from_map(normal, in.tangent, textureSample(normal_texture, material_sampler, in.uv).rgb);
//#endif
//#if HAS_NORMAL
    if !front_facing { normal = -normal; }
//#endif
    let surface = CogSurface(in.world_position, normal, base_color.rgb, metallic, roughness);
    return vec4f(cog_lighting(surface, in.layers) + material.emissive, base_color.a);
}
