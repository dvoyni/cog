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
    scene_shared_mesh parts[GLTF_MESH_MAX_LEVELS]; // the mesh itself first; res and extra are the caller's to set
    float pixels[GLTF_MESH_MAX_LEVELS];            // as cog_mesh_lod's: the size under which each is drawn
} gltf_mesh_levels;

// Makes the simpler levels of a mesh, given as scene_api->mesh_create takes it, for gltf_mesh_levels_free to let go of.
// Where has_visible_order, as a blended mesh's, the triangles they keep stay in the mesh's own order, and else they are
// in one that is quicker to draw. False, with nothing to let go of but has_lost_area told, where it gets none, as one
// of under 100 triangles, or is no mesh that mesh_create takes.
bool gltf_mesh_levels_make(cog_mesh_layout layout, cog_bytes vertices, cog_bytes indices, bool has_visible_order,
                           gltf_mesh_levels *levels);

void gltf_mesh_levels_free(gltf_mesh_levels *levels);

#endif // COG_GLTF_MESH_LEVELS_H
