// The patches of terrains (architecture.md, Terrain, Patches and levels): the least and the greatest height in each,
// kept for every level, and those in a view, their levels chosen for it, given to scene at each COG_SCENE_DRAW_HOOK,
// all of an entity's one draw.

#include "ecs/api.h"
#include "gfx/api.h"
#include "platform/api.h"
#include "scene/api.h"
#include "scene/content_number.h"
#include "scene/nearest_point.h"
#include "terrain/builtin/terrain.h"
#include "cog.h"
#include "core/api.h"

#include <math.h>

// architecture.md, cog's metrics
static cog_kept_metric patches_drawn = {"cog.terrain.patches", COG_METRIC_COUNT, false};
static cog_kept_metric draw_time = {"cog.terrain.draw", COG_METRIC_SECONDS, false};
static cog_kept_metric update_time = {"cog.terrain.update", COG_METRIC_SECONDS, false};

// ---- the least and the greatest heights

// The range of side * side heights from heights on, in rows of row_size, but for those above highest.
static terrain_height_range measure_heights(const uint16_t *heights, uint32_t row_size, uint32_t side,
                                            uint16_t highest) {
    uint16_t least = UINT16_MAX, greatest = 0;
    for (uint32_t z = 0; z < side; z++, heights += row_size) {
        for (uint32_t x = 0; x < side; x++) {
            least = heights[x] < least ? heights[x] : least;
            const uint16_t counted = heights[x] <= highest ? heights[x] : 0;
            greatest = counted > greatest ? counted : greatest;
        }
    }
    return (terrain_height_range){least, greatest};
}

void terrain_measure_patches(terrain_resource *terrain, terrain_patch_area area) {
    const double began = metric_begin_timing(&update_time);
    const uint32_t row_size = terrain->squares + 1, squares = terrain->patch_squares;
    const uint16_t highest = terrain_get_highest_number(terrain);
    for (uint32_t z = area.first_z; z < area.end_z; z++)
        for (uint32_t x = area.first_x; x < area.end_x; x++)
            *terrain_get_patch_range(terrain, 0, x, z) =
                measure_heights(&terrain->heights[(size_t)z * squares * row_size + x * squares], row_size, squares + 1,
                                highest);
    metric_end_timing(&update_time, began);
}

// The patches of the next level that are over area's.
static terrain_patch_area get_coarser_area(terrain_patch_area area) {
    return (terrain_patch_area){area.first_x / 2, area.first_z / 2, (area.end_x + 1) / 2, (area.end_z + 1) / 2};
}

void terrain_measure_coarser_patches(terrain_resource *terrain, terrain_patch_area area) {
    const double began = metric_begin_timing(&update_time);
    for (uint32_t level = 1; terrain_count_patches(terrain, level); level++) {
        area = get_coarser_area(area);
        const uint32_t finer_side = terrain_count_patches(terrain, level - 1);
        for (uint32_t z = area.first_z; z < area.end_z; z++) {
            for (uint32_t x = area.first_x; x < area.end_x; x++) {
                const terrain_height_range *finer = terrain_get_patch_range(terrain, level - 1, x * 2, z * 2);
                *terrain_get_patch_range(terrain, level, x, z) = terrain_join_ranges(
                    terrain_join_ranges(finer[0], finer[1]),
                    terrain_join_ranges(finer[finer_side], finer[finer_side + 1]));
            }
        }
    }
    metric_end_timing(&update_time, began);
}

terrain_patch_area terrain_find_patches(const terrain_resource *terrain, terrain_grid_area area) {
    // A point on the edge of two patches is of both.
    const uint32_t squares = terrain->patch_squares, last = terrain_count_patches(terrain, 0) - 1;
    const uint32_t last_x = (uint32_t)area.last_x / squares, last_z = (uint32_t)area.last_z / squares;
    return (terrain_patch_area){area.first_x ? ((uint32_t)area.first_x - 1) / squares : 0,
                                area.first_z ? ((uint32_t)area.first_z - 1) / squares : 0,
                                (last_x < last ? last_x : last) + 1, (last_z < last ? last_z : last) + 1};
}

void terrain_widen_patches(terrain_resource *terrain, terrain_patch_area area, terrain_height_range range) {
    for (uint32_t level = 0; terrain_count_patches(terrain, level); level++, area = get_coarser_area(area)) {
        for (uint32_t z = area.first_z; z < area.end_z; z++) {
            for (uint32_t x = area.first_x; x < area.end_x; x++) {
                terrain_height_range *patch = terrain_get_patch_range(terrain, level, x, z);
                *patch = terrain_join_ranges(*patch, range);
            }
        }
    }
}

// ---- a view's

// A drawing's number: a patch of level, counted in patches of that level from the terrain's corner.
static uint32_t make_number(uint32_t x, uint32_t z, uint32_t level) {
    return x | z << 12 | level << 24;
}

// The patches of one terrain in one view, as they are chosen. All places are counted from the terrain's corner, and so
// are the offsets of the view's planes.
typedef struct patch_choice {
    const terrain_resource *terrain;
    cog_scene_detail detail; // the view's
    cog_terrain_settings settings; // the frame's
    const cog_vec4 *planes;  // the view's, with offsets in place of their own
    float offsets[16];
    uint32_t plane_count;
    uint32_t *numbers; // where the patches chosen go; NULL = they are only counted
    uint32_t count;
    bool is_sliding; // whether a vertex of one may be on its way to the next level
} patch_choice;

// How far off the shader may draw a vertex, since it puts a terrain at a whole grid step, a hundredth of one off at
// most, and rounds: in grid steps.
static const float place_margin = 0.02f;

// Whether box, with the margin around it, lies wholly past one of the planes whose bits are in *crossed, out of which
// it takes those that all of box is within, and so all that is in box.
static bool is_out_of_view(const patch_choice *choice, cog_box box, uint32_t *crossed) {
    const float margin = place_margin * choice->terrain->grid_step;
    const cog_vec3 middle = cog_vec3_scale(cog_vec3_add(box.min, box.max), 0.5f);
    const cog_vec3 half = cog_vec3_add(cog_vec3_sub(box.max, middle), (cog_vec3){margin, margin, margin});
    for (uint32_t i = 0; i < choice->plane_count; i++) {
        if (!(*crossed & 1u << i)) continue;
        const cog_vec4 normal = choice->planes[i];
        const float distance = normal.x * middle.x + normal.y * middle.y + normal.z * middle.z + choice->offsets[i];
        const float reach = fabsf(normal.x) * half.x + fabsf(normal.y) * half.y + fabsf(normal.z) * half.z;
        if (distance + reach < 0) return true;
        if (distance - reach >= 0) *crossed &= ~(1u << i);
    }
    return false;
}

static float get_square_pixels(const patch_choice *choice, uint32_t level, cog_vec3 place) {
    return choice->terrain->grid_step * (float)(1u << level) * cog_scene_detail_get_pixels(&choice->detail, place);
}

// Whether every vertex of a patch in box has slid off level's grid onto the next one's, so that the patch may be drawn
// by that one's. What is asked is a hundredth more than the vertices need, since the shader rounds a place, and draws a
// terrain a little off a grid step at it.
static bool has_left_level(const patch_choice *choice, cog_box box, uint32_t level) {
    const cog_vec3 nearest = scene_find_nearest_point(box, choice->detail.position);
    return get_square_pixels(choice, level, nearest) <= 0.99f * choice->settings.square_pixels;
}

// Whether no vertex in box has begun to slide off level's grid: whether a square of it, at the box's farthest point, is
// still too large on the screen for that.
static bool is_on_level(const patch_choice *choice, cog_box box, uint32_t level) {
    const cog_vec3 view = choice->detail.position;
    const cog_vec3 farthest = {view.x - box.min.x > box.max.x - view.x ? box.min.x : box.max.x,
                               view.y - box.min.y > box.max.y - view.y ? box.min.y : box.max.y,
                               view.z - box.min.z > box.max.z - view.z ? box.min.z : box.max.z};
    return get_square_pixels(choice, level, farthest) * (1 - choice->settings.slide) * 0.99f >=
           choice->settings.square_pixels;
}

// Whether every vertex of a patch of level stays in its box as it slides. It does until it slides past the level whose
// one square is as large as the patch. It does not in a tiny picture, at a detail far below 1 or with a square_pixels
// far above its default.
static bool is_kept_in_box(const patch_choice *choice, cog_box box, uint32_t level) {
    return is_on_level(choice, box, level + (uint32_t)__builtin_ctz(choice->terrain->patch_squares));
}

// The range that the vertices of the patch at x, z of level stand in. In a terrain with holes one on a hole's mark has
// the height of the nearest land, which may be in a patch beside it, so their ranges count too, but where the patch has
// no land of its own.
static terrain_height_range get_drawn_range(const terrain_resource *terrain, uint32_t level, uint32_t x, uint32_t z) {
    terrain_height_range range = *terrain_get_patch_range(terrain, level, x, z);
    if (!terrain->has_holes || !terrain_has_land(range)) return range;
    const uint32_t side = terrain_count_patches(terrain, level);
    for (uint32_t near_z = z ? z - 1 : z; near_z <= z + 1 && near_z < side; near_z++)
        for (uint32_t near_x = x ? x - 1 : x; near_x <= x + 1 && near_x < side; near_x++)
            range = terrain_join_ranges(range, *terrain_get_patch_range(terrain, level, near_x, near_z));
    return range;
}

// Chooses the patch at x, z, counted in patches of its level, or those of the levels below in its place, down to where
// each is as simple as its nearest point allows, and leaves out those out of view. crossed has the bits of the view's
// planes that the patch above it is not all within.
static void choose_patches(patch_choice *choice, uint32_t x, uint32_t z, uint32_t level, uint32_t crossed) {
    const terrain_resource *terrain = choice->terrain;
    const float side = (float)(terrain->patch_squares << level) * terrain->grid_step;
    const terrain_height_range range = get_drawn_range(terrain, level, x, z);
    if (!terrain_has_land(range)) return;
    const cog_box box = {
        {(float)x * side, terrain_get_metres(terrain, range.least), (float)z * side},
        {(float)(x + 1) * side, terrain_get_metres(terrain, range.greatest), (float)(z + 1) * side}};
    if (crossed && is_out_of_view(choice, box, &crossed) && is_kept_in_box(choice, box, level)) return;
    if (!level || has_left_level(choice, box, level - 1)) {
        if (choice->numbers) {
            choice->numbers[choice->count] = make_number(x, z, level);
            choice->is_sliding = choice->is_sliding || (level + 1 < terrain_count_mips(terrain) &&
                                                        !is_on_level(choice, box, level));
        }
        choice->count++;
        return;
    }
    for (uint32_t i = 0; i < 4; i++) choose_patches(choice, x * 2 + (i & 1), z * 2 + (i >> 1), level - 1, crossed);
}

// Has terrain, which the entity at place among the view's shows with its corner at corner, drawn in that view.
static void draw_terrain(const cog_scene_draw_data *draw, uint32_t place, const terrain_resource *terrain,
                         cog_vec3 corner) {
    // Twice, since scene gives the numbers room once it knows how many there are.
    patch_choice choice = {
        .terrain = terrain, .detail = draw->detail, .settings = terrain_get_drawn_settings(), .planes = draw->planes,
        .plane_count = draw->plane_count};
    choice.detail.position = cog_vec3_sub(choice.detail.position, corner);
    for (uint32_t i = 0; i < draw->plane_count; i++) {
        const cog_vec4 plane = draw->planes[i];
        choice.offsets[i] = plane.x * corner.x + plane.y * corner.y + plane.z * corner.z + plane.w;
    }
    const uint32_t all_planes = (1u << draw->plane_count) - 1;
    const uint32_t largest = terrain_count_levels(terrain) - 1; // where one patch is all of the terrain
    choose_patches(&choice, 0, 0, largest, all_planes);
    uint32_t binding_count;
    const bool has_picture = terrain_get_picture_state(terrain) != COG_RESOURCE_FAILED;
    const cog_gfx_bind *bindings = terrain_get_gpu_bindings(terrain, has_picture, &binding_count);
    const char *flags[3];
    uint32_t flag_count = 0;
    if (terrain->has_holes) flags[flag_count++] = "HAS_HOLES";
    if (terrain->splat_map_count > 1) flags[flag_count++] = "HAS_TWO_SPLAT_MAPS";
    if (has_picture) flags[flag_count++] = "HAS_COLOR_PICTURE";
    choice.numbers = scene_api->drawing_add(
        draw->scene, &(cog_scene_drawing){.entity = place, .mesh = terrain_get_patch_mesh(terrain->patch_squares),
                                          .count = choice.count, .bindings = bindings,
                                          .binding_count = binding_count, .flags = flags,
                                          .flag_count = flag_count});
    if (!choice.numbers) return;
    metric_count(&patches_drawn, choice.count);
    choice.count = 0;
    choose_patches(&choice, 0, 0, largest, all_planes);
    // By how large things stand in the view too, and the settings, where a vertex slides by them.
    uint64_t version = terrain->drawn_change_count;
    if (choice.is_sliding) {
        const float measure[] = {draw->detail.position.x, draw->detail.position.y, draw->detail.position.z,
                                 draw->detail.pixels, choice.settings.square_pixels, choice.settings.slide};
        version = scene_mix_bytes(version, measure, sizeof measure);
    }
    draw->versions[place] = version;
}

// Has the GPU's copies made of what the world shows in chunks, once a frame however many views it is drawn in. Those
// out of view are made too, so that land is there as a camera turns to it.
static void prepare_gpu_copies(cog_world world, const cog_chunk *chunks, uint32_t chunk_count) {
    static cog_world last_world;
    static uint64_t last_frame;
    const uint64_t frame = platform_api->loop_frames();
    if (last_world.id == world.id && last_frame == frame) return;
    last_world = world;
    last_frame = frame;
    for (uint32_t i = 0; i < chunk_count; i++) {
        const cog_terrain *terrains = cog_chunk_column(&chunks[i], TERRAIN_SHOWN);
        for (uint32_t row = 0; row < chunks[i].count; row++) terrain_read_drawn(terrains[row]);
    }
}

void terrain_draw_patches(void *, void *data) {
    static const char call[] = "scene_api->draw";
    const cog_scene_draw_data *draw = data;
    const cog_world world = scene_api->get_world(draw->scene, call);
    uint32_t chunk_count;
    const cog_chunk *chunks = terrain_get_chunks(world, TERRAIN_QUERY_SHOWN, &chunk_count, call);
    if (!chunk_count) return;
    prepare_gpu_copies(world, chunks, chunk_count);
    const double began = metric_begin_timing(&draw_time);
    const cog_world_head *head = ecs_api->world_head(world, call);
    for (uint32_t i = 0; i < draw->entity_count; i++) {
        const cog_record *record = cog_world_record(head, draw->entities[i]);
        const cog_terrain *held = cog_record_value(record, terrain_component());
        terrain_resource *terrain = held ? terrain_read_drawn(*held) : nullptr;
        if (!terrain) continue;
        const cog_material *material = cog_record_value(record, scene_api->material_component());
        if (material) terrain_check_grounds(terrain, *held, *material);
        // Where the shader has it: as the last update left it, wherever the entity has gone since.
        const cog_world_transform *stands = cog_record_value(record, scene_api->world_transform_component());
        draw_terrain(draw, i, terrain, (cog_vec3){stands->matrix.m[12], stands->matrix.m[13], stands->matrix.m[14]});
    }
    metric_end_timing(&draw_time, began);
}
