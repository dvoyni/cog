// The dispatch that moves a mesh's vertices by its morph targets, one for each mesh a view adds, whatever the number of
// its entities (architecture.md, Morph targets, How the vertices are moved): for each entity each of the mesh's own
// vertices with every target that is on added up, by its weight. No game includes it.

#include cog:wgsl/packed_normal

struct Mesh {
    first_vertex: u32, // its own first in targets, which a mesh and its levels of detail may share
    vertex_count: u32,
    range: f32,        // what a position's change of 1 stands for
    first_block: u32,  // in targets, where the targets' blocks begin, after all vertices
    first_record: u32, // in targets, where the records begin
    first_entity: u32, // in jobs, the dispatch's first
}

@group(0) @binding(0) var<uniform> mesh: Mesh;
// The mesh's one buffer, in three runs: vertices, a cog_moved_vertex each; for each target that moves any, a block for
// each 32 vertices, counted from the mesh's first, two numbers, a bit for each vertex it moves and which record is the
// first of theirs; and the records, three numbers each. A target that moves none has no block, and is in no list of jobs.
@group(0) @binding(1) var<storage> targets: array<u32>;
// The scene's: four numbers an entity, where its vertices begin in moved, where its weights begin here, how many they
// are and 0; then for each weight that is not 0 two, which block is the target's first, and the weight's bits.
@group(0) @binding(2) var<storage> jobs: array<u32>;
@group(0) @binding(3) var<storage, read_write> moved: array<vec4u>;

// A sum of normals no longer than this has no direction left: a record rounds a normal's change by up to 0.0136.
const no_length = 0.015;

@compute @workgroup_size(64)
fn cs_main(@builtin(global_invocation_id) id: vec3u) { // x the vertex, y the entity
    let vertex = id.x;
    if vertex >= mesh.vertex_count { return; }
    let entity = mesh.first_entity + id.y * 4u;
    let block = mesh.first_block + (vertex / 32u) * 2u;
    let bit = 1u << (vertex % 32u);
    var position = vec3f(0.0);
    var normal = vec3f(0.0);
    let first_weight = jobs[entity + 1u];
    let end = first_weight + jobs[entity + 2u] * 2u;
    for (var at = first_weight; at < end; at += 2u) {
        let target_block = block + jobs[at] * 2u;
        let moves = targets[target_block];
        if (moves & bit) == 0u { continue; }
        let record = mesh.first_record + (targets[target_block + 1u] + countOneBits(moves & (bit - 1u))) * 3u;
        let weight = bitcast<f32>(jobs[at + 1u]);
        let second = targets[record + 1u];
        position += weight * vec3f(unpack2x16snorm(targets[record]), unpack2x16snorm(second).x);
        normal += weight * vec3f(unpack4x8snorm(second).zw, unpack4x8snorm(targets[record + 2u]).x);
    }
    let own = (mesh.first_vertex + vertex) * 4u;
    let own_position = bitcast<vec3f>(vec3u(targets[own], targets[own + 1u], targets[own + 2u]));
    var normal_bits = targets[own + 3u];
    if normal_bits != cog_no_normal {
        let turned = cog_unpack_normal(normal_bits) + normal * 2.0;
        if dot(turned, turned) > no_length * no_length { normal_bits = cog_pack_normal(turned); }
    }
    moved[jobs[entity] + vertex] = vec4u(bitcast<vec3u>(own_position + position * mesh.range), normal_bits);
}
