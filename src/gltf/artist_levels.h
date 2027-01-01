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
    const gltf_placing *placing; // the loader's, once it has the skeletons; NULL for a level drawn as it is stored
    const gltf_joined_skin *skin; // that bends it with the full one; NULL for none, and where that is not bent
    // By a primitive of the full mesh, the one of this level's mesh in its place; GLTF_NONE for none.
    uint32_t *parts;
    float pixels; // how large the whole object stands where this level takes over, in pixels
} gltf_artist_level;

typedef struct gltf_artist_levels {
    gltf_run *meshes; // by a mesh, its simpler levels among items, the fuller first; NULL where no mesh has any
    gltf_artist_level *items;
    bool *is_left_out; // by a mesh, whether only objects that are left out have it; NULL as meshes
    const cog_mat4 *matrices; // by a node, where it stands in the file, those left out too; NULL as meshes
} gltf_artist_levels;

static inline gltf_run gltf_get_levels(const gltf_artist_levels *levels, uint32_t mesh) {
    return levels->meshes ? levels->meshes[mesh] : (gltf_run){};
}

// A level of a mesh's, from 1.
static inline const gltf_artist_level *gltf_get_level(const gltf_artist_levels *levels, uint32_t mesh, uint32_t level) {
    return &levels->items[levels->meshes[mesh].first + level - 1];
}

// The way from a level's own space to the one it is drawn in, by where the two stand, in res's memory; NULL where they
// are one, or where one of the two has no size, as what is to grow from nothing.
const gltf_placing *gltf_make_placing(cog_resource res, const cog_mat4 *full, const cog_mat4 *level);

// Finds the levels of a file's meshes into levels, in res's memory, and takes their objects, with all that is below
// them, and the clips' channels that move these, out of what the model is made of. The skins of levels are joined to
// those of their full meshes, and the joints that only the former need go too. Warns of what is not as an artist would
// have it, naming the model id. Where has_motions_alone, no mesh is made, so it only takes them out. It reads the
// matrices of the skins it joins, and else the file's structure alone. False where they are wrong, which fails res.
bool gltf_find_artist_levels(gltf_file *file, cog_resource res, const char *id, bool has_motions_alone,
                             gltf_artist_levels *levels);

#endif // COG_GLTF_ARTIST_LEVELS_H
