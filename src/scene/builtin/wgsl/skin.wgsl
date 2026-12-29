// cog:wgsl/skin: cog_skin, the matrix a vertex's joints bend its mesh by, for cog:shaders/unlit, cog:shaders/lit and a
// game's own shader alike (api.md, scene and Resources; architecture.md, Scene, Skinning), and the joints' matrices in
// group 0. A shader multiplies it into the instance's world transform, and places its position, its normal and its
// tangent by the product. It includes cog:wgsl/scene, whose indices tell where an instance's matrices begin.

#include cog:wgsl/scene

// Joints' matrices, those of every entity in the frame, in the binding that cog:wgsl/sprite and cog:wgsl/text give
// theirs: a shader includes one of the three at most. A cog_joint_matrix each, its rows this one's columns. The first
// is no joint's, and there is no other where the view shows no entity given any.
@group(0) @binding(7) var<storage> joint_matrices: array<mat3x4f>;

// Where the vertex's joints have it, by the shares weights gives them, whatever they add up to: from the mesh's space
// to the entity's own. The matrix that moves nothing for an entity with no joints' matrices, and for weights that are
// all 0.
//   let world = cog_world(in.instance) * cog_skin(in.instance, in.joints, in.weights);
fn cog_skin(instance: u32, joints: vec4u, weights: vec4f) -> mat4x4f {
    let total = weights.x + weights.y + weights.z + weights.w;
    var first = 0u;
    if total > 0.0 && arrayLength(&joint_matrices) > 1u {
        // After the indices of the view's instances, in their order, where the matrices of each begin.
        first = indices[arrayLength(&indices) / 2u + instance];
    }
    if first == 0u {
        return mat4x4f(1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0);
    }
    let shares = weights / total;
    let rows = joint_matrices[first + joints.x] * shares.x + joint_matrices[first + joints.y] * shares.y +
               joint_matrices[first + joints.z] * shares.z + joint_matrices[first + joints.w] * shares.w;
    return transpose(mat4x4f(rows[0], rows[1], rows[2], vec4f(0.0, 0.0, 0.0, 1.0)));
}
