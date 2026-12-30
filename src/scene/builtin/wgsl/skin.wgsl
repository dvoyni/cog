// cog:wgsl/skin: cog_skin, the matrix a vertex's joints bend its mesh by, for cog:shaders/unlit, cog:shaders/lit and a
// game's own shader alike (api.md, scene and Resources; architecture.md, Scene, Skinning). A shader multiplies it into
// the instance's world transform, and places its position, its normal and its tangent by the product. It includes
// cog:wgsl/moved, which has the joints' matrices.

#include cog:wgsl/moved

// The joint's cog_joint_matrix, counted from the buffer's start: its rows this one's columns.
fn cog_joint_matrix_get(joint: u32) -> mat3x4f {
    let row = 3u * joint;
    return mat3x4f(bitcast<vec4f>(moved[row]), bitcast<vec4f>(moved[row + 1u]), bitcast<vec4f>(moved[row + 2u]));
}

// Where the vertex's joints have it, by the shares weights gives them, whatever they add up to: from the mesh's space
// to the entity's own. The matrix that moves nothing for an entity with no joints' matrices, and for weights that are
// all 0.
//   let world = cog_world(in.instance) * cog_skin(in.instance, in.joints, in.weights);
fn cog_skin(instance: u32, joints: vec4u, weights: vec4f) -> mat4x4f {
    let total = weights.x + weights.y + weights.z + weights.w;
    var first = 0u;
    if total > 0.0 { first = cog_moved_get_first(instance).x; }
    if first == 0u {
        return mat4x4f(1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0);
    }
    let shares = weights / total;
    let rows = cog_joint_matrix_get(first + joints.x) * shares.x + cog_joint_matrix_get(first + joints.y) * shares.y +
               cog_joint_matrix_get(first + joints.z) * shares.z + cog_joint_matrix_get(first + joints.w) * shares.w;
    return transpose(mat4x4f(rows[0], rows[1], rows[2], vec4f(0.0, 0.0, 0.0, 1.0)));
}
