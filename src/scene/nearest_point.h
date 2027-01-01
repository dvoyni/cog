// Where a box is nearest to a place, by which scene, terrain and mesh_anim measure how large a thing stands in a view
// (architecture.md, Scene, Detail). Inline and outside every implementation, so none brings another.

#ifndef COG_SCENE_NEAREST_POINT_H
#define COG_SCENE_NEAREST_POINT_H

#include "cog.h"

// The point of box nearest to place: place itself where it is inside.
static inline cog_vec3 scene_find_nearest_point(cog_box box, cog_vec3 place) {
    return (cog_vec3){cog_clamp(place.x, box.min.x, box.max.x), cog_clamp(place.y, box.min.y, box.max.y),
                      cog_clamp(place.z, box.min.z, box.max.z)};
}

#endif // COG_SCENE_NEAREST_POINT_H
