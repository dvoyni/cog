// Picking (api.md, scene; architecture.md, Scene, Picking): a ray tested against the world bounds of a scene's nodes
// with a ready mesh, its bounds under the node's world transform, for the nodes cog_scene_node_drawn draws for the
// caller's layers, nearest first. The mesh table holds every node with a mesh, so the rest are never tested.

#include "core/core.h"
#include "scene/scene.h"
#include "cog.h"

#include <math.h>

// Whether ray enters box, by the slab method, with how far along it in *distance: not for a box behind its origin,
// nor for one holding its origin, which the ray leaves without entering. A ray in a slab's plane is inside it or not.
static bool enters(cog_ray ray, cog_box box, float *distance) {
    const float origin[3] = {ray.origin.x, ray.origin.y, ray.origin.z};
    const float direction[3] = {ray.direction.x, ray.direction.y, ray.direction.z};
    const float min[3] = {box.min.x, box.min.y, box.min.z}, max[3] = {box.max.x, box.max.y, box.max.z};
    float enter = -INFINITY, leave = INFINITY;
    for (int axis = 0; axis < 3; axis++) {
        if (direction[axis] == 0) {
            if (origin[axis] < min[axis] || origin[axis] > max[axis]) return false;
            continue;
        }
        float to_min = (min[axis] - origin[axis]) / direction[axis];
        float to_max = (max[axis] - origin[axis]) / direction[axis];
        enter = fmaxf(enter, fminf(to_min, to_max));
        leave = fminf(leave, fmaxf(to_min, to_max));
    }
    *distance = enter;
    return enter >= 0 && enter <= leave;
}

// The hits of ray in scene's nodes sharing a bit with layers, the nearest max of them into hits, nearest first, and
// their count. hits_name names hits in call's messages.
static uint32_t cast(cog_scene scene, cog_ray ray, uint32_t layers, cog_scene_hit *hits, uint32_t max,
                     const char *call, const char *hits_name) {
    const cog_scene_table *meshes = cog_scene_get_table(scene, COG_SCENE_MESH, call);
    if (!meshes) return 0;
    if (!hits && max) {
        cog_fail_at_call(call, "%s is NULL", hits_name);
        return 0;
    }
    if (!layers || !max) return 0;
    uint32_t count = 0;
    for (uint32_t i = 0; i < meshes->count; i++) {
        cog_legacy_node node = meshes->nodes[i];
        const cog_mesh *carried = cog_scene_node_read(node, COG_MESH);
        cog_mesh mesh = carried ? *carried : (cog_mesh){};
        // A mesh not ready yet, such as one whose id still loads, has no bounds to enter.
        float distance;
        if (!cog_scene_node_drawn(node, layers) || !cog_scene_mesh_ready(mesh, call) ||
            !enters(ray, cog_scene_box_transform(cog_mesh_get_bounds(mesh), cog_legacy_node_get_world_transform(node)),
                    &distance))
            continue;
        // Inserted among the nearest so far, after those as near, so nodes as near keep the table's order; a hit past
        // max of them is dropped.
        uint32_t at = count;
        for (; at > 0 && hits[at - 1].distance > distance; at--)
            if (at < max) hits[at] = hits[at - 1];
        if (at == max) continue;
        hits[at] = (cog_scene_hit){node, distance, cog_vec3_add(ray.origin, cog_vec3_scale(ray.direction, distance))};
        if (count < max) count++;
    }
    return count;
}

bool cog_scene_raycast(cog_scene scene, cog_ray ray, uint32_t layers, cog_scene_hit *hit) {
    return cast(scene, ray, layers, hit, 1, __func__, "hit");
}

uint32_t cog_scene_raycast_all(cog_scene scene, cog_ray ray, uint32_t layers, cog_scene_hit *hits, uint32_t max) {
    return cast(scene, ray, layers, hits, max, __func__, "hits");
}
