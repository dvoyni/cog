// Terrains drawn (architecture.md, Terrain, Patches and levels): the patches of each, given to scene at each
// COG_SCENE_DRAW_HOOK, all of an entity's one draw.

#include "ecs/api.h"
#include "gfx/api.h"
#include "scene/api.h"
#include "terrain/builtin/terrain.h"
#include "cog.h"
#include "core/api.h"

// A drawing's number: a patch of level, counted in patches of that level from the terrain's corner.
static uint32_t make_number(uint32_t x, uint32_t z, uint32_t level) {
    return x | z << 12 | level << 24;
}

// Has terrain, which the entity at place among the view's shows, drawn in that view from mesh, the patches' grid.
static void draw_terrain(const cog_scene_draw_data *draw, uint32_t place, const terrain_resource *terrain,
                         cog_mesh mesh) {
    const uint32_t patches = terrain_count_patches(terrain, 0); // a side
    uint32_t binding_count;
    const cog_gfx_bind *bindings = terrain_get_gpu_bindings(terrain, &binding_count);
    uint32_t *numbers = scene_api->drawing_add(
        draw->scene, &(cog_scene_drawing){.entity = place, .mesh = mesh, .count = patches * patches,
                                          .bindings = bindings, .binding_count = binding_count});
    if (!numbers) return;
    for (uint32_t z = 0; z < patches; z++)
        for (uint32_t x = 0; x < patches; x++) *numbers++ = make_number(x, z, 0);
}

void terrain_draw_patches(void *, void *data) {
    static const char call[] = "scene_api->draw";
    const cog_scene_draw_data *draw = data;
    const cog_world world = scene_api->get_world(draw->scene, call);
    uint32_t chunk_count;
    const cog_chunk *chunks = terrain_get_chunks(world, TERRAIN_QUERY_SHOWN, &chunk_count, call);
    if (!chunk_count) return;
    // The GPU's copies are made of those out of view too, so that land is there as a camera turns to it.
    for (uint32_t i = 0; i < chunk_count; i++) {
        const cog_terrain *terrains = cog_chunk_column(&chunks[i], TERRAIN_SHOWN);
        for (uint32_t row = 0; row < chunks[i].count; row++) terrain_read_drawn(terrains[row]);
    }
    const cog_mesh mesh = terrain_get_patch_mesh();
    const cog_world_head *head = ecs_api->world_head(world, call);
    for (uint32_t i = 0; i < draw->entity_count; i++) {
        const cog_terrain *held = cog_record_value(cog_world_record(head, draw->entities[i]), terrain_component());
        const terrain_resource *terrain = held ? terrain_read_drawn(*held) : nullptr;
        if (terrain) draw_terrain(draw, i, terrain, mesh);
    }
}
