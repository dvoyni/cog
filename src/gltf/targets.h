// What the loader of glTF models asks of targets.c: the morph targets of a file's meshes (architecture.md, Models,
// Morph targets of a file).

#ifndef COG_GLTF_TARGETS_H
#define COG_GLTF_TARGETS_H

#include "cog.h"
#include "gltf/artist_levels.h"
#include "gltf/gltf.h"

// What a mesh's targets are, in all of its primitives alike.
typedef struct gltf_mesh_targets {
    const char **names; // each differently
    float *weights;     // their defaults
    uint32_t count;     // the most that a primitive of triangles has, and COG_MORPH_MAX_TARGETS at most
} gltf_mesh_targets;

typedef struct gltf_targets {
    cog_resource res;
    const char *id;
    gltf_file *file;
    gltf_mesh_targets *meshes; // by a mesh; NULL until gltf_find_targets
    uint64_t size;             // atomically: of those read so far, as gltf_read_targets counts them
} gltf_targets;

// The vertices that a mesh has after its primitive's own, each one of those again.
typedef struct gltf_repeats {
    uint32_t *sources; // which it is
    uint32_t count;
} gltf_repeats;

// Finds the names and the default weights of each mesh's targets, by the file's structure alone, and warns of those
// that are not as the file has them.
void gltf_find_targets(gltf_targets *targets);

// Notes that the views the targets lie in are used, for whoever makes the meshes with them, and logs what of them is
// left out.
void gltf_note_targets(gltf_targets *targets);

// Reads the targets of a mesh's primitive at index, one that has some, once the file's data is there, for its vertices
// and then for repeats, without their normals where the mesh has none, moved as its vertices are by placing, NULL for
// as they are. Gives them, count long, for the caller to free with core_api->free, valid for as long as the file's data
// is. NULL where that is wrong, or the file's targets are too many, which fails the model, naming place. Threads may
// each read a primitive's.
cog_morph_target *gltf_read_targets(gltf_targets *targets, uint32_t mesh, uint32_t index, const char *place,
                                    bool has_normals, const gltf_placing *placing, gltf_repeats repeats,
                                    uint32_t *count);

#endif // COG_GLTF_TARGETS_H
