// Picking (api.md, scene; architecture.md, Scene, Picking): a ray tested against the world bounds the last update
// derived, cog_bounds, of the entities it derived shown whose layers share a bit with the caller's, nearest first.
// The picks query hands out only entities with bounds and a mesh, so the rest are never tested.

#include "core/api.h"
#include "scene/builtin/scene.h"
#include "cog.h"

#include <math.h>

// Whether ray enters box, with how far along it in *distance: not for a box behind its origin, nor for one holding its
// origin, which the ray leaves without entering.
static bool enters(cog_ray ray, cog_box box, float *distance) {
    float leave = INFINITY;
    *distance = -INFINITY;
    return scene_cross_box(ray, box, distance, &leave) && *distance >= 0;
}

// The hits of ray in scene's entities sharing a bit with layers, the nearest max of them into hits, nearest first, and
// their count. hits_name names hits in call's messages.
static uint32_t cast(cog_scene scene, cog_ray ray, uint32_t layers, cog_scene_hit *hits, uint32_t max,
                     const char *call, const char *hits_name) {
    cog_query query = scene_get_query(scene, SCENE_QUERY_PICKS, call);
    if (!query.id) return 0;
    if (!hits && max) {
        core_api->fail_at_call(call, "%s is NULL", hits_name);
        return 0;
    }
    if (!layers || !max) return 0;
    uint32_t chunk_count, count = 0;
    const cog_chunk *chunks = ecs_api->query_chunks(query, &chunk_count);
    for (uint32_t i = 0; i < chunk_count; i++) {
        const cog_entity *ids = cog_chunk_ids(&chunks[i]);
        const cog_bounds *bounds = cog_chunk_column(&chunks[i], 0);
        const cog_world_transform *world = cog_chunk_column(&chunks[i], 1);
        const cog_visibility *visibility = cog_chunk_column(&chunks[i], 2);
        for (uint32_t row = 0; row < chunks[i].count; row++) {
            // An entity without cog_visibility is on layer 1.
            uint32_t own = visibility ? visibility[row].layers : 1;
            float distance;
            if (!world[row].shown || !(own & layers) || !enters(ray, bounds[row].box, &distance)) continue;
            // Inserted among the nearest so far, after those as near, so entities as near keep the order the query
            // hands them out in; a hit past max of them is dropped.
            uint32_t at = count;
            for (; at > 0 && hits[at - 1].distance > distance; at--)
                if (at < max) hits[at] = hits[at - 1];
            if (at == max) continue;
            hits[at] = (cog_scene_hit){ids[row], distance,
                                       cog_vec3_add(ray.origin, cog_vec3_scale(ray.direction, distance))};
            if (count < max) count++;
        }
    }
    return count;
}

bool scene_raycast(cog_scene scene, cog_ray ray, uint32_t layers, cog_scene_hit *hit) {
    return cast(scene, ray, layers, hit, 1, "scene_api->raycast", "hit");
}

uint32_t scene_raycast_all(cog_scene scene, cog_ray ray, uint32_t layers, cog_scene_hit *hits, uint32_t max) {
    return cast(scene, ray, layers, hits, max, "scene_api->raycast_all", "hits");
}
