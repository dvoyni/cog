// cog:wgsl/moved: what moves the vertices of the frame's meshes, joints' matrices and moved vertices, in group 0, and
// where an instance's begin (api.md, scene and Resources; architecture.md, Scene, Skinning and Morphing). cog:wgsl/skin
// and cog:wgsl/morph include it, and no shader needs to by itself.

#include cog:wgsl/scene

// In the binding that cog:wgsl/sprite and cog:wgsl/text give theirs: joints' matrices, three of these each, a
// cog_joint_matrix's rows, and moved vertices, one each, a cog_moved_vertex. They are whole numbers since a packed
// normal read as a float may be changed; what is a float is had by bitcast. The first three are nobody's. Where the
// view shows no entity given any there are four, never read.
@group(0) @binding(7) var<storage> moved: array<vec4u>;

// Where what moves the draw's instance begins, 0 for none: x its joints' matrices, counted in matrices, y its moved
// vertices, counted in vertices; and z the first vertex of its mesh in the buffer that it may share with others.
fn cog_moved_get_first(instance: u32) -> vec3u {
    if arrayLength(&moved) <= 4u { return vec3u(0u); }
    // After the indices of the view's instances, in their order, a number each.
    let number = indices[arrayLength(&indices) / 2u + instance];
    if (number & 0x80000000u) == 0u { return vec3u(number, 0u, 0u); }
    return moved[number & 0x7fffffffu].xyz;
}
