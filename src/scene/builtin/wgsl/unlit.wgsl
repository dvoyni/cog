// cog:shaders/unlit: a mesh in its material's colour times its texture, its vertex colour and its entity's cog_tint, in
// the color pass (api.md, scene and Resources; architecture.md, Scene, Materials). It reads the position at location 0,
// and, as scene makes a variant for the attributes a mesh has, the UV at 2 under HAS_UV, the colour at 4 under
// HAS_COLOR, and the joints at 5 and their weights at 6, which bend the mesh by cog:wgsl/skin, under HAS_JOINTS and
// HAS_WEIGHTS, after cog:wgsl/morph has moved it by its morph targets, under HAS_MORPH_TARGETS. Without colour the mesh
// draws as if white. It samples the texture only under HAS_BASE_COLOR_TEXTURE, the variants for the materials that set
// it, where HAS_UV is there too. Under HAS_ALPHA_CUTOFF, the variants for the materials that have one, it discards what
// is below the alpha whose bits ALPHA_CUTOFF_BITS holds. Under FACE_CAMERA, a material's feature, a card, a flat mesh
// with normals, read at 1 under HAS_NORMAL for that alone, turns to the camera by cog:wgsl/face_camera about the
// upright axis, and under FACE_CAMERA_FULLY, which goes before it, about all axes. Under IS_FADING, the variant for
// the two levels of what fades from one into the other, it drops the other's pixels by cog:wgsl/fade. Under IS_FOGGED,
// the variant for a pass whose camera has fog, its colour goes into that by cog:wgsl/fog, less what out_of_fog
// spares it.
// In the depth pass it places its vertices as in the color one, and has a fragment stage only where a cutoff or a fade
// drops something.
// Group 1 is declared the same in every variant, so they share its layout and a material's bindings.

#include cog:wgsl/face_camera
#include cog:wgsl/fade
#include cog:wgsl/fog
#include cog:wgsl/scene
#include cog:wgsl/morph
#include cog:wgsl/skin

// Read by no entry point, and declared as other scene shaders declare it, so group 0's layout is one that those
// declaring cog:wgsl/moved's binding too share.
@group(0) @binding(2) var<storage> instances: array<vec4f>;

struct CogUnlitMaterial {
    base_color: vec4f,
}

@group(1) @binding(0) var<uniform> material: CogUnlitMaterial;
@group(1) @binding(1) var base_color_texture: texture_2d<f32>;
@group(1) @binding(2) var material_sampler: sampler;
// How much of a camera's fog the surface is spared: 0 takes all of it, 1 none. A uniform of its own, since a game may
// bind material to a buffer that ends with the colour, and one shorter than its struct fails the frame.
@group(1) @binding(3) var<uniform> out_of_fog: f32;

//#const ALPHA_CUTOFF_BITS=0u

struct Vertex {
    @builtin(instance_index) instance: u32,
    @builtin(vertex_index) vertex: u32,
    @location(0) position: vec3f,
//#if (FACE_CAMERA | FACE_CAMERA_FULLY) & HAS_NORMAL
    @location(1) normal: vec3f,
//#endif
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
//#if IS_FADING
    @location(2) @interpolate(flat) instance: u32,
//#endif
//#if IS_FOGGED
    @location(3) world_position: vec3f,
//#endif
}

// Where in stands in the world, after what its morph targets do, then its joints and its entity's world transform,
// turned to the camera under FACE_CAMERA or FACE_CAMERA_FULLY. Each pass's vertex entry point places its vertices by
// it. instance and vertex are in.instance and in.vertex, which on D3D12 count from the draw's first instance only where
// an entry point itself reads them (architecture.md, gfx).
fn place_vertex(in: Vertex, instance: u32, vertex: u32) -> vec4f {
    let shape = cog_morph(instance, vertex, CogShape(in.position, vec3f(0.0), vec4f(0.0)));
    var world = cog_world(instance);
//#if FACE_CAMERA_FULLY & HAS_NORMAL
    world = cog_face_camera_fully(world, in.normal);
//#elif FACE_CAMERA & HAS_NORMAL
    world = cog_face_camera(world, in.normal);
//#endif
//#if HAS_JOINTS & HAS_WEIGHTS
    world *= cog_skin(instance, in.joints, in.weights);
//#endif
    return world * vec4f(shape.position, 1.0);
}

// What both passes' vertex entry points give for in, and both's fragment ones make of it: the depth pass takes all that
// the color one does, since what is cut out takes the whole colour. instance and vertex are as place_vertex's.
fn make_fragment(in: Vertex, instance: u32, vertex: u32) -> Fragment {
    var out: Fragment;
//#if IS_FOGGED
    let place = place_vertex(in, instance, vertex);
    out.position = scene.projection * scene.view * place;
    out.world_position = place.xyz;
//#else
    out.position = scene.projection * scene.view * place_vertex(in, instance, vertex);
//#endif
    out.uv = vec2f(0.0);
    out.color = vec4f(1.0);
//#if HAS_UV & HAS_BASE_COLOR_TEXTURE
    out.uv = in.uv;
//#endif
//#if HAS_COLOR
    out.color = in.color;
//#endif
    out.color *= cog_tint_get(instance);
//#if IS_FADING
    out.instance = instance;
//#endif
    return out;
}

fn get_color(in: Fragment) -> vec4f {
    var color = material.base_color * in.color;
//#if HAS_BASE_COLOR_TEXTURE & HAS_UV
    color *= textureSample(base_color_texture, material_sampler, in.uv);
//#endif
//#if HAS_ALPHA_CUTOFF
    if color.a < bitcast<f32>(ALPHA_CUTOFF_BITS) { discard; }
//#endif
//#if IS_FADING
    cog_fade(in.instance, in.position.xy);
//#endif
    return color;
}

@vertex fn vs_color(in: Vertex) -> Fragment {
    return make_fragment(in, in.instance, in.vertex);
}

@fragment fn fs_color(in: Fragment) -> @location(0) vec4f {
//#if IS_FOGGED
    return cog_fog_mix(get_color(in), cog_fog_get(in.world_position) * (1.0 - saturate(out_of_fog)));
//#else
    return get_color(in);
//#endif
}

@vertex fn vs_depth(in: Vertex) -> Fragment {
    return make_fragment(in, in.instance, in.vertex);
}

//#if HAS_ALPHA_CUTOFF | IS_FADING
@fragment fn fs_depth(in: Fragment) {
    _ = get_color(in);
}
//#endif
