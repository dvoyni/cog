// cog:wgsl/morph: cog_morph, a vertex's shape as its entity's morph targets have it, for cog:shaders/unlit,
// cog:shaders/lit and a game's own shader alike (api.md, scene and Resources; architecture.md, Scene, Morphing). It
// only reads a vertex that a subscriber of COG_SCENE_MOVE_VERTICES_HOOK moved.

#include cog:wgsl/moved
#include cog:wgsl/packed_normal

// A vertex's shape in its mesh's own space, as its attributes give it. A shader that needs less gives zeros for the
// rest.
struct CogShape {
    position: vec3f,
    normal: vec3f,
    tangent: vec4f, // w its sign
}

// The vertex as the instance's morph targets have it, before cog_skin bends it: its position and its normal moved, the
// tangent made square to that normal, its sign kept. shape itself for a mesh with no targets, for an entity whose
// weights are all 0, and for a normal of a mesh that has none. instance and vertex are @builtin(instance_index) and
// @builtin(vertex_index), read by the entry point itself, as D3D12 needs. It tests HAS_MORPH_TARGETS itself.
//   let shape = cog_morph(in.instance, in.vertex, CogShape(in.position, in.normal, in.tangent));
fn cog_morph(instance: u32, vertex: u32, shape: CogShape) -> CogShape {
    var morphed = shape;
//#if HAS_MORPH_TARGETS
    let first = cog_moved_get_first(instance);
    if first.y == 0u { return shape; }
    let bits = moved[first.y + vertex - first.z];
    morphed.position = bitcast<vec3f>(bits.xyz);
    if bits.w == cog_no_normal { return morphed; }
    morphed.normal = cog_unpack_normal(bits.w);
    let square = shape.tangent.xyz - morphed.normal * dot(morphed.normal, shape.tangent.xyz);
    // One along the normal, or of zeros, has no direction left, and stays.
    if dot(square, square) > 1e-12 { morphed.tangent = vec4f(normalize(square), shape.tangent.w); }
//#endif
    return morphed;
}
