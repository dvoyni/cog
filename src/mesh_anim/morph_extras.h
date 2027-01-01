// Morph targets packed for one mesh or for several over one pair of buffers, as what mesh_anim puts on each
// (architecture.md, Morph targets, The form of a target): what the builtin's morph_mesh_create and the code that makes
// levels of detail, in src/gltf/, both call by name. No game needs it, so it is no part of mesh_anim's api. It reaches
// core, gfx and scene by their apis alone, and the builtin, which a program with the loader of models may be without,
// by the hooks that the builtin's register function fills.

#ifndef COG_MESH_ANIM_MORPH_EXTRAS_H
#define COG_MESH_ANIM_MORPH_EXTRAS_H

#include "cog.h"

#include <stdint.h>

constexpr uint32_t mesh_anim_no_block = UINT32_MAX;

// The most vertices of a mesh with targets: a dispatch has at most 65535 groups along them, of 64 each.
constexpr uint32_t mesh_anim_most_morph_vertices = 65535 * 64;

// A morph target of a mesh, as the CPU keeps it: nothing of its vertices.
typedef struct mesh_anim_morph_target {
    const char *name;     // core_api->string_keep's, no other target's of the mesh
    float default_weight; // what it shows where nothing says otherwise
    uint32_t first_block; // its first among the blocks of the packed, or mesh_anim_no_block: it moves no vertex
    // How far it takes any vertex at a weight of 1, in the mesh's space:
    cog_box reach;  // along each direction, min's 0 or below and max's 0 or above
    float distance; // and whichever way
} mesh_anim_morph_target;

typedef struct mesh_anim_named_target {
    const char *name;
    uint32_t target;
} mesh_anim_named_target;

// What the meshes that targets were packed for together share, until the last of them goes. The buffer holds 32-bit
// numbers in three runs, as the dispatch's shader reads them: each vertex, 4 of them, its position in floats and its
// normal packed, the first mesh's own and then those that its levels share; for each target that moves any of the
// first's a block for each 32 of them, 2 numbers, a bit for each vertex it moves and which record is the first of
// theirs, and then the same for the levels'; and the records, 3 numbers each, one for each vertex a target moves.
typedef struct mesh_anim_packed_targets {
    cog_gfx_buffer buffer;
    uint32_t user_count;            // the main thread's, once the meshes are made
    uint32_t vertex_count;          // in the buffer, where the blocks begin after them
    uint32_t first_record;          // where the records begin, in numbers
    float range;                    // what a position's change of 1 in a record stands for
    mesh_anim_named_target names[]; // of each target, by their names
} mesh_anim_packed_targets;

// What mesh_anim puts on a mesh with targets. It never changes.
typedef struct mesh_anim_morph_mesh {
    mesh_anim_packed_targets *packed;
    uint32_t first_vertex, vertex_count; // its own among the packed
    uint32_t target_count;               // at least 1
    const mesh_anim_named_target *names; // packed's
    mesh_anim_morph_target targets[];
} mesh_anim_morph_mesh;

// What mesh_anim's builtin does for the meshes whose targets are packed here.
typedef struct mesh_anim_morph_hooks {
    void (*embed_dispatch)(void);           // the shader that moves them, as some are about to be made, on any thread
    void (*drop_boxes)(const void *morphs); // those made of a mesh_anim_morph_mesh, as it goes, on the main thread
} mesh_anim_morph_hooks;

// The builtin's register function's, before any mesh is made.
void mesh_anim_fill_morph_hooks(mesh_anim_morph_hooks filled);

// Whether cog's own mesh_anim is there to move what is packed here. That COG_MESH_ANIM_API is registered does not tell
// it, since a game may register one of its own alone. Without it nothing is packed.
COG_THREADSAFE bool mesh_anim_is_moving_vertices(void);

// Who makes meshes with extras calls it once they are made, so that the boxes of entities that hold them are looked at
// again. What goes tells it itself.
COG_THREADSAFE void mesh_anim_tell_morph_mesh_changed(void);

// How many times that was told.
COG_THREADSAFE uint32_t mesh_anim_count_morph_mesh_changes(void);

// The vertices that targets are packed for.
typedef struct mesh_anim_morph_vertices {
    const cog_mesh_layout *layout;
    cog_bytes bytes;         // a mesh's own, then copies of some of them, which its levels of detail share
    uint32_t own_count;      // for each of which a target has a cog_vec3
    uint32_t copied_count;   // 0 for a mesh without levels
    const uint32_t *sources; // which of its own each copy is of
} mesh_anim_morph_vertices;

// Makes what each of count meshes has for the targets, in extras, for scene to let go of as any cog_mesh_extra. The
// first is the mesh itself, with all its own vertices, and each other a level of detail of it, with the first
// vertex_counts[i] of the copies. A target that moves none of a level's vertices keeps its name there and takes
// nothing. False, with nothing to let go of, failing call, or silently for NULL, for targets that morph_mesh_create
// refuses, or that take over 128 MiB with the levels'.
COG_THREADSAFE bool mesh_anim_make_morph_extras(const char *call, const mesh_anim_morph_vertices *vertices,
                                                const cog_morph_target *targets, uint32_t target_count,
                                                const uint32_t *vertex_counts, uint32_t count,
                                                cog_mesh_extra *extras);

// What mesh_anim_make_morph_extras made for mesh, valid until the frame ends, or on another thread than the main one
// while the mesh is known to live. NULL, silently, for any other mesh, for one not READY and for 0; for a stale one
// NULL too, setting the last error.
COG_THREADSAFE const mesh_anim_morph_mesh *mesh_anim_read_morph_mesh(cog_mesh mesh);

// ---- the packing by itself, for tests

// The largest of the numbers of changes, a target's positions or normals, whichever its sign: 0 for none, and one that
// is not finite where any is not.
COG_THREADSAFE float mesh_anim_find_largest(cog_bytes changes);

// What it gives of a target's.
typedef struct mesh_anim_largest_change {
    float position, normal;
} mesh_anim_largest_change;

// Packs targets, whose numbers are finite, largest having the largest of each, for count meshes, each with its place
// among vertices and its target_count told. Fills packed but for its buffer, its users and its names, and of each
// mesh's targets what is not their names and weights, and gives the buffer's data, the caller's to free. {0} where they
// would take over 128 MiB.
COG_THREADSAFE cog_bytes mesh_anim_pack_targets(const mesh_anim_morph_vertices *vertices,
                                                const cog_morph_target *targets,
                                                const mesh_anim_largest_change *largest,
                                                mesh_anim_packed_targets *packed, mesh_anim_morph_mesh *const *meshes,
                                                uint32_t count);

// normal, of any length, in 4 bytes, as cog:wgsl/packed_normal's cog_pack_normal packs it, or its cog_no_normal for one
// of no length.
uint32_t mesh_anim_pack_normal(cog_vec3 normal);

#endif // COG_MESH_ANIM_MORPH_EXTRAS_H
