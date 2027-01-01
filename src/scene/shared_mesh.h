// Several meshes over one pair of buffers, and a list of levels that owns its meshes (architecture.md, Scene, Levels of
// detail): what the code that makes levels of detail, in src/gltf/, calls by name. No game needs them, and they work on
// scene's own meshes, so they are no part of its api. Scene's builtin defines them, in mesh.c and lods.c.

#ifndef COG_SCENE_SHARED_MESH_H
#define COG_SCENE_SHARED_MESH_H

#include "cog.h"

#include <stdint.h>

// One of several meshes over one pair of buffers.
typedef struct scene_shared_mesh {
    cog_resource          res;
    uint32_t              first_vertex, vertex_count;   // those its indices name, for its bounds and what moves them
    uint32_t              first_index, index_count;     // its part of the indices
    const cog_mesh_extra *extra;                        // as scene_api->mesh_create_with_extra's; NULL = none
} scene_shared_mesh;

// Makes count meshes that draw parts of indices over vertices, as scene_api->mesh_create takes them, each index counted
// from the first vertex of all. Each is an ordinary mesh with bounds of its own, but that mesh_update refuses it. The
// buffers go with the last of them, and are lost with the device. False, with the last error and no mesh made, for what
// mesh_create refuses; the extras are then let go of.
COG_THREADSAFE bool scene_mesh_create_shared(cog_mesh_layout layout, cog_bytes vertices, cog_bytes indices,
                                             const scene_shared_mesh *parts, uint32_t count, cog_mesh *meshes);

// scene_api->mesh_lods_create's, but that the list owns its meshes, none of them an id's: they are destroyed with it,
// and it is lost with them. They are its own from the call on, so a list refused destroys them too.
COG_THREADSAFE cog_mesh_lods scene_mesh_lods_create_owning(cog_resource res, const cog_mesh_lod *lods, uint32_t count);

#endif // COG_SCENE_SHARED_MESH_H
