// The simpler levels of detail that cog makes of a mesh (architecture.md, Models, Levels in a file, and those cog
// makes): which, and the buffers they share with it. It makes no resource and waits for nothing, so any thread may.

#ifndef COG_GLTF_MESH_LEVELS_H
#define COG_GLTF_MESH_LEVELS_H

#include "scene/shared_mesh.h"
#include "cog.h"

#include <stdint.h>

#define GLTF_MESH_MAX_LEVELS 6 // the mesh itself among them

// A mesh and its simpler levels, for scene_mesh_create_shared and a list. The mesh's own vertices and triangles come
// first in the buffers, as they were given, and then one copy of the vertices that its simpler levels use, the
// simplest's first.
typedef struct gltf_mesh_levels {
    cog_bytes vertices, indices;
    uint32_t count;
    bool has_lost_area; // no more were made, as the next would have lost leaves, hair or ropes
    uint32_t *sources; // which of the mesh's own vertices each of that copy is
    scene_shared_mesh parts[GLTF_MESH_MAX_LEVELS]; // the mesh itself first; res and extra are the caller's to set
    float pixels[GLTF_MESH_MAX_LEVELS];            // as cog_mesh_lod's: the size under which each is drawn
} gltf_mesh_levels;

// Makes the simpler levels of a mesh, given as scene_api->mesh_create takes it, for gltf_mesh_levels_free to let go of.
// Where has_visible_order, as a blended mesh's, the triangles they keep stay in the mesh's own order, and else they are
// in one that is quicker to draw. Vertices that one of its target_count targets moves apart, those of a shut mouth,
// stay apart. False, with nothing to let go of but has_lost_area told, where it gets none, as one of under 100
// triangles, or is no mesh that mesh_create takes, or its targets have not a cog_vec3 for each vertex.
bool gltf_mesh_levels_make(cog_mesh_layout layout, cog_bytes vertices, cog_bytes indices,
                           const cog_morph_target *targets, uint32_t target_count, bool has_visible_order,
                           gltf_mesh_levels *levels);

void gltf_mesh_levels_free(gltf_mesh_levels *levels);

// Makes what each of levels' parts has for the targets that they were made with, in extras, and tells the parts of it,
// for scene_mesh_create_shared, which lets go of them. False, silently, where the mesh is better made by
// mesh_anim_api->morph_mesh_create, without levels: for targets that it refuses, and those that take over 128 MiB with
// the levels'. Needs mesh_anim_is_moving_vertices. In morph_mesh_lods.c.
bool gltf_mesh_levels_add_targets(gltf_mesh_levels *levels, const cog_mesh_layout *layout,
                                  const cog_morph_target *targets, uint32_t target_count,
                                  cog_mesh_extra extras[GLTF_MESH_MAX_LEVELS]);

// Makes the meshes of levels, with what their parts tell of, and res the list that owns them, and lets go of levels.
// Gives {0} where scene refuses them. In mesh_lods.c.
cog_mesh_lods gltf_mesh_levels_create_list(cog_resource res, cog_mesh_layout layout, gltf_mesh_levels *levels);

#endif // COG_GLTF_MESH_LEVELS_H
