// What the loader of glTF models asks of artist_levels.c: the levels of detail an artist made, told by their objects'
// names (architecture.md, Models, Levels in a file, and those cog makes).

#ifndef COG_GLTF_ARTIST_LEVELS_H
#define COG_GLTF_ARTIST_LEVELS_H

#include "cog.h"
#include "gltf/gltf.h"

// How a level's vertices are moved into its full mesh's space, for it to stand beside that as in the file.
typedef struct gltf_placing {
    cog_mat4 positions, normals; // the latter keep normals' lengths, but for those of a level stretched unevenly
    bool is_mirrored;            // so its triangles are to be turned over
} gltf_placing;

// A simpler level of a mesh of the file's.
typedef struct gltf_artist_level {
    uint32_t mesh;
    uint32_t node, full_node;    // the objects that it and the full mesh are taken from
    const gltf_placing *placing; // NULL for one that stands just where the full mesh does
    // By a primitive of the full mesh, the one of this level's mesh in its place; GLTF_NONE for none.
    uint32_t *parts;
    float pixels; // how large the whole object stands where this level takes over, in pixels
} gltf_artist_level;

typedef struct gltf_artist_levels {
    gltf_run *meshes; // by a mesh, its simpler levels among items, the fuller first; NULL where no mesh has any
    gltf_artist_level *items;
    bool *is_left_out; // by a mesh, whether only objects that are left out have it; NULL as meshes
} gltf_artist_levels;

static inline gltf_run gltf_get_levels(const gltf_artist_levels *levels, uint32_t mesh) {
    return levels->meshes ? levels->meshes[mesh] : (gltf_run){};
}

// A level of a mesh's, from 1.
static inline const gltf_artist_level *gltf_get_level(const gltf_artist_levels *levels, uint32_t mesh, uint32_t level) {
    return &levels->items[levels->meshes[mesh].first + level - 1];
}

// Finds the levels of a file's meshes by its structure alone, in res's memory, and takes their objects, with all that
// is below them, and the clips' channels that move these, out of what the model is made of. Warns of what is not as an
// artist would have it, naming the model id. Where has_motions_alone, no mesh is made, so it only takes them out. What
// a skin bends, or is made of, is no level.
gltf_artist_levels gltf_find_artist_levels(gltf_file *file, cog_resource res, const char *id, bool has_motions_alone);

#endif // COG_GLTF_ARTIST_LEVELS_H
