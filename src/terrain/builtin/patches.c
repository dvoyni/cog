// Terrains drawn (architecture.md, Terrain, Patches and levels): the patches of each, their levels chosen for the view,
// given to scene at each COG_SCENE_DRAW_HOOK, all of an entity's one draw.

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

// The patches of one terrain in one view, as they are chosen.
typedef struct patch_choice {
    const terrain_resource *terrain;
    const cog_scene_detail *detail; // the view's
    cog_vec3 corner;                // the terrain's, in the world
    uint32_t *numbers;              // where the patches chosen go; NULL = they are only counted
    uint32_t count;
} patch_choice;

// How many pixels a square covers where it doubles in size. cog:wgsl/terrain has the same.
static const float least_square_pixels = 6;

// Whether every vertex of a patch, from the least corner to the greatest, both in the world, has slid off level's grid
// onto the next one's, so that the patch may be drawn by that one's. What is asked is a hundredth more than the
// vertices need, since the shader rounds a place, and draws a terrain a little off a grid step at it.
static bool has_left_level(const patch_choice *choice, cog_box box, uint32_t level) {
    const cog_vec3 view = choice->detail->position;
    const cog_vec3 nearest = {cog_clamp(view.x, box.min.x, box.max.x), cog_clamp(view.y, box.min.y, box.max.y),
                              cog_clamp(view.z, box.min.z, box.max.z)};
    const float square = choice->terrain->grid_step * (float)(1u << level);
    return square * cog_scene_detail_get_pixels(choice->detail, nearest) <= 0.99f * least_square_pixels;
}

// Chooses the patch at x, z, counted in patches of its level, or those of the levels below in its place, down to where
// each is as simple as its nearest point allows.
static void choose_patches(patch_choice *choice, uint32_t x, uint32_t z, uint32_t level) {
    const terrain_resource *terrain = choice->terrain;
    const float side = (float)(terrain->patch_squares << level) * terrain->grid_step;
    const cog_vec3 least = {(float)x * side, terrain->lowest, (float)z * side};
    const cog_vec3 greatest = {least.x + side, terrain->highest, least.z + side};
    const cog_box box = {cog_vec3_add(choice->corner, least), cog_vec3_add(choice->corner, greatest)};
    if (!level || has_left_level(choice, box, level - 1)) {
        if (choice->numbers) choice->numbers[choice->count] = make_number(x, z, level);
        choice->count++;
        return;
    }
    for (uint32_t i = 0; i < 4; i++) choose_patches(choice, x * 2 + (i & 1), z * 2 + (i >> 1), level - 1);
}

// Has terrain, which the entity at place among the view's shows with its corner at corner, drawn in that view.
static void draw_terrain(const cog_scene_draw_data *draw, uint32_t place, const terrain_resource *terrain,
                         cog_vec3 corner) {
    // Twice, since scene gives the numbers room once it knows how many there are.
    patch_choice choice = {.terrain = terrain, .detail = &draw->detail, .corner = corner};
    const uint32_t largest = terrain_count_levels(terrain) - 1; // where one patch is all of the terrain
    choose_patches(&choice, 0, 0, largest);
    uint32_t binding_count;
    const cog_gfx_bind *bindings = terrain_get_gpu_bindings(terrain, &binding_count);
    static const char *const flags[] = {"HAS_HOLES"};
    choice.numbers = scene_api->drawing_add(
        draw->scene, &(cog_scene_drawing){.entity = place, .mesh = terrain_get_patch_mesh(terrain->patch_squares),
                                          .count = choice.count, .bindings = bindings,
                                          .binding_count = binding_count, .flags = flags,
                                          .flag_count = terrain->has_holes});
    if (!choice.numbers) return;
    choice.count = 0;
    choose_patches(&choice, 0, 0, largest);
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
    const cog_world_head *head = ecs_api->world_head(world, call);
    for (uint32_t i = 0; i < draw->entity_count; i++) {
        const cog_record *record = cog_world_record(head, draw->entities[i]);
        const cog_terrain *held = cog_record_value(record, terrain_component());
        const terrain_resource *terrain = held ? terrain_read_drawn(*held) : nullptr;
        if (!terrain) continue;
        // Where the shader has it: as the last update left it, wherever the entity has gone since.
        const cog_world_transform *stands = cog_record_value(record, scene_api->world_transform_component());
        draw_terrain(draw, i, terrain, (cog_vec3){stands->matrix.m[12], stands->matrix.m[13], stands->matrix.m[14]});
    }
}
