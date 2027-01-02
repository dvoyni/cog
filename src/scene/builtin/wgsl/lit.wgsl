// cog:shaders/lit: a mesh shaded by the metallic-roughness model, matching glTF, in the color pass (api.md, scene and
// Resources; architecture.md, Scene, Materials and Lights), through cog:wgsl/lighting. It reads the position at
// location 0, and, as scene makes a variant for the attributes a mesh has, the normal at 1 under HAS_NORMAL, the UV at
// 2 under HAS_UV, the tangent at 3 under HAS_TANGENT where a normal texture takes it, the colour at 4 under HAS_COLOR,
// and the joints at 5 and their weights at 6, which bend the mesh by cog:wgsl/skin, under HAS_JOINTS and HAS_WEIGHTS,
// after cog:wgsl/morph has moved it by its morph targets, under HAS_MORPH_TARGETS. Without normals it shades each
// triangle flat, as glTF has it; without colour the mesh draws as if white. The entity's cog_tint multiplies the base
// colour. It samples a texture only in the variants for the materials that set it, on a mesh with what sampling it
// takes: under HAS_BASE_COLOR_TEXTURE, HAS_METALLIC_ROUGHNESS_TEXTURE, HAS_EMISSIVE_TEXTURE and HAS_OCCLUSION_TEXTURE
// where HAS_UV is there too, and under HAS_NORMAL_TEXTURE where HAS_NORMAL and HAS_TANGENT are. A back face, drawn
// where the material culls none, is shaded by its own side. Under HAS_ALPHA_CUTOFF, the variants for the materials that
// have one, it discards what is below the alpha whose bits ALPHA_CUTOFF_BITS holds. Under FACE_CAMERA, a material's
// feature, a card, a flat mesh with normals, turns to the camera by cog:wgsl/face_camera about the upright axis, and
// under FACE_CAMERA_FULLY, which goes before it, about all axes. Under IS_FADING, the variant for the two levels of
// what fades from one into the other, it drops the other's pixels by cog:wgsl/fade.
// In the depth pass it places its vertices as in the color one, and has a fragment stage only where a cutoff or a fade
// drops something.
// Group 1 is declared the same in every variant, so they share its layout and a material's bindings.

#include cog:wgsl/face_camera
#include cog:wgsl/fade
#include cog:wgsl/lighting
#include cog:wgsl/material
#include cog:wgsl/morph
#include cog:wgsl/skin

// Read by no entry point, and declared as other scene shaders declare it, so group 0's layout is one that those
// declaring cog:wgsl/moved's binding too share.
@group(0) @binding(2) var<storage> instances: array<vec4f>;

@group(1) @binding(0) var<uniform> material: CogLitMaterial;
@group(1) @binding(1) var base_color_texture: texture_2d<f32>;
@group(1) @binding(2) var metallic_roughness_texture: texture_2d<f32>;
@group(1) @binding(3) var normal_texture: texture_2d<f32>;
@group(1) @binding(4) var material_sampler: sampler;
@group(1) @binding(5) var emissive_texture: texture_2d<f32>;
@group(1) @binding(6) var occlusion_texture: texture_2d<f32>;

//#const ALPHA_CUTOFF_BITS=0u

struct Vertex {
    @builtin(instance_index) instance: u32,
    @builtin(vertex_index) vertex: u32,
    @location(0) position: vec3f,
//#if HAS_NORMAL
    @location(1) normal: vec3f,
//#endif
//#if HAS_UV
    @location(2) uv: vec2f,
//#endif
//#if HAS_TANGENT & HAS_NORMAL_TEXTURE
    @location(3) tangent: vec4f,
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
    @location(0) world_position: vec3f,
    @location(1) normal: vec3f,
    @location(2) uv: vec2f,
    @location(3) tangent: vec4f,
    @location(4) color: vec4f,
    @location(5) @interpolate(flat) layers: u32,
//#if IS_FADING
    @location(6) @interpolate(flat) instance: u32,
//#endif
}

// Where in stands: its shape after what its morph targets do, and the matrix that places it in the world, its entity's
// world transform, turned to the camera under FACE_CAMERA or FACE_CAMERA_FULLY, after what its joints do. Each pass's
// vertex entry point places its vertices by it. instance and vertex are in.instance and in.vertex, which on D3D12 count
// from the draw's first instance only where an entry point itself reads them (architecture.md, gfx).
struct PlacedVertex {
    shape: CogShape,
    world: mat4x4f,
    position: vec4f, // in the world
}

fn place_vertex(in: Vertex, instance: u32, vertex: u32) -> PlacedVertex {
    var shape = CogShape(in.position, vec3f(0.0), vec4f(0.0));
//#if HAS_NORMAL
    shape.normal = in.normal;
//#endif
//#if HAS_TANGENT & HAS_NORMAL_TEXTURE
    shape.tangent = in.tangent;
//#endif
    shape = cog_morph(instance, vertex, shape);
    var world = cog_world(instance);
//#if FACE_CAMERA_FULLY & HAS_NORMAL
    world = cog_face_camera_fully(world, in.normal);
//#elif FACE_CAMERA & HAS_NORMAL
    world = cog_face_camera(world, in.normal);
//#endif
//#if HAS_JOINTS & HAS_WEIGHTS
    world *= cog_skin(instance, in.joints, in.weights);
//#endif
    return PlacedVertex(shape, world, world * vec4f(shape.position, 1.0));
}

@vertex fn vs_color(in: Vertex) -> Fragment {
    let placed = place_vertex(in, in.instance, in.vertex);
    var out: Fragment;
    out.position = scene.projection * scene.view * placed.position;
    out.world_position = placed.position.xyz;
    out.normal = vec3f(0.0, 0.0, 1.0);
    out.uv = vec2f(0.0);
    out.tangent = vec4f(1.0, 0.0, 0.0, 1.0);
    out.color = vec4f(1.0);
    out.layers = cog_layers(in.instance);
//#if HAS_NORMAL
    out.normal = cog_normal_to_world(placed.world, placed.shape.normal);
//#endif
//#if HAS_UV
    out.uv = in.uv;
//#endif
//#if HAS_TANGENT & HAS_NORMAL_TEXTURE
    out.tangent = cog_tangent_to_world(placed.world, placed.shape.tangent);
//#endif
//#if HAS_COLOR
    out.color = in.color;
//#endif
    out.color *= cog_tint_get(in.instance);
//#if IS_FADING
    out.instance = in.instance;
//#endif
    return out;
}

// value, or 1 where it is 0: a scale or a strength that whoever filled the material left out.
fn read_0_as_1(value: f32) -> f32 {
    return select(value, 1.0, value == 0.0);
}

// The surface's own colour where its UV and its colour are those. It discards what the material's cutoff leaves out.
fn get_base_color(uv: vec2f, color: vec4f, mask: ptr<function, u32>) -> vec4f {
    var base_color = material.base_color * color;
//#if HAS_BASE_COLOR_TEXTURE & HAS_UV
    base_color *= textureSample(base_color_texture, material_sampler, uv);
//#endif
//#if HAS_ALPHA_CUTOFF
    let cutoff = bitcast<f32>(ALPHA_CUTOFF_BITS);
    let sharp = saturate((base_color.a - cutoff) / max(fwidth(base_color.a), 0.0001) + 0.5);
    if scene.look_cuts == 0u {
        if base_color.a < cutoff { discard; }
    } else {
        if sharp < 0.125 { discard; }
        *mask = (1u << u32(sharp * 4.0 + 0.5)) - 1u;
    }
//#endif
    return base_color;
}

struct LookOutput { @location(0) color: vec4f, @builtin(sample_mask) mask: u32 }

@fragment fn fs_color(in: Fragment, @builtin(front_facing) front_facing: bool) -> LookOutput {
    var mask = 15u;
    let base_color = get_base_color(in.uv, in.color, &mask);
    var metallic = material.metallic;
    var roughness = material.roughness;
    var emissive = material.emissive;
    var occlusion = 1.0;
//#if HAS_METALLIC_ROUGHNESS_TEXTURE & HAS_UV
    let metallic_roughness = textureSample(metallic_roughness_texture, material_sampler, in.uv);
    roughness *= metallic_roughness.g;
    metallic *= metallic_roughness.b;
//#endif
//#if HAS_EMISSIVE_TEXTURE & HAS_UV
    emissive *= textureSample(emissive_texture, material_sampler, in.uv).rgb;
//#endif
//#if HAS_OCCLUSION_TEXTURE & HAS_UV
    occlusion = mix(1.0, textureSample(occlusion_texture, material_sampler, in.uv).r,
                    read_0_as_1(material.occlusion_strength));
//#endif
//#if HAS_NORMAL
    var normal = normalize(in.normal);
//#else
    var normal = cog_flat_normal(in.world_position);
//#endif
//#if HAS_NORMAL_TEXTURE & HAS_NORMAL & HAS_TANGENT & HAS_UV
    normal = cog_normal_from_map(normal, in.tangent, textureSample(normal_texture, material_sampler, in.uv).rg,
                                 read_0_as_1(material.normal_scale));
//#endif
//#if HAS_NORMAL
    if !front_facing { normal = -normal; }
//#endif
//#if IS_FADING
    if scene.look_fades == 0u { cog_fade(in.instance, in.position.xy); } else { mask &= cog_fade_mask(in.instance, in.position.xy); }
//#endif
    let surface = CogSurface(in.world_position, normal, base_color.rgb, metallic, roughness, occlusion);
    return LookOutput(vec4f(cog_lighting(surface, in.layers) + emissive, base_color.a), mask);
}

struct DepthFragment {
    @builtin(position) position: vec4f,
//#if HAS_ALPHA_CUTOFF
    @location(0) uv: vec2f,
    @location(1) color: vec4f,
//#endif
//#if IS_FADING
    @location(2) @interpolate(flat) instance: u32,
//#endif
}

@vertex fn vs_depth(in: Vertex) -> DepthFragment {
    var out: DepthFragment;
    out.position = scene.projection * scene.view * place_vertex(in, in.instance, in.vertex).position;
//#if HAS_ALPHA_CUTOFF
    out.color = cog_tint_get(in.instance);
//#endif
//#if HAS_ALPHA_CUTOFF & HAS_UV
    out.uv = in.uv;
//#endif
//#if HAS_ALPHA_CUTOFF & HAS_COLOR
    out.color *= in.color;
//#endif
//#if IS_FADING
    out.instance = in.instance;
//#endif
    return out;
}

//#if HAS_ALPHA_CUTOFF | IS_FADING
@fragment fn fs_depth(in: DepthFragment) {
//#if HAS_ALPHA_CUTOFF
    var mask = 15u;
    _ = get_base_color(in.uv, in.color, &mask);
//#endif
//#if IS_FADING
    cog_fade(in.instance, in.position.xy);
//#endif
}
//#endif
