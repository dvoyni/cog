// A query of each world's (architecture.md, Skeletal animation): what a step of the update asks of every world it is
// run on, made at its first and found again by the world.

#include "ecs/api.h"
#include "skeletal_anim/builtin/skeletal_anim.h"
#include "cog.h"
#include "core/api.h"

struct skeletal_anim_world_query {
    cog_world world;
    cog_query query; // the world's own, which goes with it
};

cog_query skeletal_anim_get_world_query(skeletal_anim_world_queries *made, cog_world world, const cog_term *terms,
                                        uint32_t term_count) {
    skeletal_anim_world_query *place = nullptr;
    for (uint32_t i = 0; i < made->count; i++) {
        if (made->items[i].world.id == world.id) return made->items[i].query;
        if (!ecs_api->world_head(made->items[i].world, nullptr)) place = &made->items[i];
    }
    if (!place) {
        if (made->count == made->capacity) {
            made->capacity = made->capacity ? made->capacity * 2 : 4;
            made->items = core_api->realloc(made->items, made->capacity * sizeof *made->items);
        }
        place = &made->items[made->count++];
    }
    *place = (skeletal_anim_world_query){world, ecs_api->query_create(world, terms, term_count)};
    return place->query;
}
