// What the GPU has of a terrain (architecture.md, Terrain, Size and heights): its heights, its normals, its holes,
// its splat maps and its uniform.
//
// It is made from the heights the CPU keeps, once a world that is drawn shows the terrain, so a server makes none, and
// again after a device loss. What changes in play is written into it a rectangle at a time. The heights are a texture
// of 48 MB for 4096 squares, and the normals one more: background jobs lay them out and hand them to gfx a band of rows
// at a time, whose uploads take the background budget of as many frames as they need. The uniform is made by the last
// of them, so gfx has it only after all the rows, and once it is READY the copy is whole.

#include "gfx/api.h"
#include "terrain/builtin/terrain.h"
#include "cog.h"
#include "core/api.h"

#include <stddef.h>
#include <string.h>

struct terrain_gpu_copy {
    cog_gfx_texture heights;  // cog:wgsl/terrain's
    cog_gfx_texture normals;  // laid out as the heights are, mip by mip
    cog_gfx_texture holes;    // a mask, a texel for each of the finest squares; 0 for a terrain without holes
    cog_gfx_texture splat_maps; // an array with a layer for each; 0 for a terrain without any
    cog_gfx_texture white;    // cog's own, bound in the place of what a terrain has not
    cog_gfx_buffer uniform;   // its CogTerrain, made last
    cog_gfx_bind bindings[7]; // those and the colour picture, as cog:wgsl/terrain declares group 3
    cog_terrain_settings settings; // that uniform has; zeros, which none are, until it is first drawn with
    uint64_t losses;          // the device losses taken as it was begun
    uint32_t edge_versions[TERRAIN_SIDE_COUNT]; // of the edges whose normals it has, or is given by the bands
    uint32_t unmade_count;    // the bands not yet handed to gfx, and the uniform; atomically
};

// What cog:wgsl/terrain's CogTerrain is.
typedef struct terrain_uniform {
    float lowest, highest;
    float grid_step;
    uint32_t patch_squares;
    uint32_t grounds[TERRAIN_MAX_GROUNDS];
    float splat_step;
    float squares;
    cog_terrain_settings settings; // written as it is drawn with
    float padding[2];
} terrain_uniform;

// The texels a side of the mip of level of a texture over squares a side, the heights', the normals' or the splat
// maps'. One more than its squares are used, and the last repeated past them: a mip has half the texels of the one
// above it, rounded down, so with one more for every 16 squares none is one short.
static uint32_t get_side(uint32_t squares, uint32_t level) {
    constexpr uint32_t least = TERRAIN_DEFAULT_PATCH_SQUARES;
    return squares < least ? squares + 1 : (squares / least >> level) * (least + 1);
}

constexpr uint32_t band_size = 256 * 1024; // what one item lays out at most, unless a row is larger

// The rows of side texels, of texel_size bytes, that are laid out at once.
static uint32_t count_band_rows(uint32_t side, uint32_t texel_size) {
    const uint32_t rows = band_size / (side * texel_size);
    return rows < side ? rows : side;
}

// The band of index in a mip of side, of rows_at_once rows but for the last.
static cog_gfx_texture_region get_band_region(uint32_t level, uint32_t side, uint32_t rows_at_once, uint32_t index) {
    const uint32_t first = index * rows_at_once;
    const uint32_t row_count = side - first < rows_at_once ? side - first : rows_at_once;
    return (cog_gfx_texture_region){
        .mip = level, .y = (int32_t)first, .size = {(int32_t)side, (int32_t)row_count}};
}

static uint32_t count_bands(const terrain_resource *terrain, uint32_t level) {
    const uint32_t side = get_side(terrain->squares, level), rows = count_band_rows(side, 2);
    return (side + rows - 1) / rows;
}

// Lays out region of the heights' texture, each height's high byte first. A hole's mark has the height of the land
// nearest to it, or 0 where there is none.
static void lay_out_heights(const terrain_resource *terrain, const cog_gfx_texture_region *region, uint8_t *texels) {
    const uint32_t level = region->mip, squares = terrain->squares >> level, row_size = terrain->squares + 1;
    const uint32_t first_row = (uint32_t)region->y, first_column = (uint32_t)region->x;
    const uint32_t end_column = first_column + (uint32_t)region->size.w;
    for (uint32_t row = first_row; row < first_row + (uint32_t)region->size.h; row++) {
        const uint32_t z = (row < squares ? row : squares) << level;
        const uint16_t *heights = &terrain->heights[(size_t)z * row_size];
        for (uint32_t column = first_column; column < end_column; column++) {
            uint32_t x = (column < squares ? column : squares) << level, land_z = z;
            uint16_t height = heights[x];
            if (terrain_is_hole_mark(terrain, height))
                height = terrain_find_land(terrain, level, &x, &land_z)
                             ? terrain->heights[(size_t)land_z * row_size + x] : 0;
            *texels++ = (uint8_t)(height >> 8);
            *texels++ = (uint8_t)height;
        }
    }
}

// Has lay_out lay out region of texture, whose texels are texel_size bytes, and gfx write it.
static void write_region(const terrain_resource *terrain, cog_gfx_texture texture, cog_gfx_texture_region region,
                         uint32_t texel_size,
                         void (*lay_out)(const terrain_resource *, const cog_gfx_texture_region *, uint8_t *texels)) {
    const size_t size = (size_t)region.size.w * (size_t)region.size.h * texel_size;
    uint8_t *texels = core_api->alloc(size);
    lay_out(terrain, &region, texels);
    gfx_api->texture_update(texture, &region, (cog_bytes){texels, size});
    core_api->free(texels);
}

// How many bands the holes' mask is made in, whose texels are a byte each.
static uint32_t count_mask_bands(const terrain_resource *terrain) {
    // Both are powers of two.
    return terrain->has_holes ? terrain->squares / count_band_rows(terrain->squares, 1) : 0;
}

static void make_mask_band(const terrain_resource *terrain, uint32_t index) {
    const uint32_t row_count = count_band_rows(terrain->squares, 1);
    const cog_gfx_texture_region region = {
        .y = (int32_t)(index * row_count), .size = {(int32_t)terrain->squares, (int32_t)row_count}};
    write_region(terrain, terrain->gpu_copy->holes, region, 1, terrain_lay_out_holes);
}

constexpr uint32_t splat_band_points = 1 << 20; // what one item averages at most, unless a row takes more

// The rows of a mip of a splat map that are laid out at once, and how many bands that makes. Each is averaged over
// twice as many rows of points as in the mip above it, so fewer are.
static uint32_t count_splat_band_rows(const terrain_resource *terrain, uint32_t level) {
    const uint32_t rows = count_band_rows(get_side(terrain->splat_squares, level), TERRAIN_SPLAT_GROUNDS);
    const uint32_t rows_averaged = splat_band_points / ((2u << level) * (terrain->splat_squares + 1));
    return !rows_averaged ? 1 : rows_averaged < rows ? rows_averaged : rows;
}

static uint32_t count_splat_bands(const terrain_resource *terrain, uint32_t level) {
    const uint32_t rows = count_splat_band_rows(terrain, level);
    return (get_side(terrain->splat_squares, level) + rows - 1) / rows;
}

// The bands of all mips of one splat map, for a terrain that has any.
static uint32_t count_splat_map_bands(const terrain_resource *terrain) {
    uint32_t count = 0;
    for (uint32_t level = 0; level < terrain_count_mips_over(terrain->splat_squares); level++)
        count += count_splat_bands(terrain, level);
    return count;
}

static uint32_t count_all_splat_bands(const terrain_resource *terrain) {
    return terrain->splat_map_count ? terrain->splat_map_count * count_splat_map_bands(terrain) : 0;
}

// Makes a band of the splat maps, counted through one's mips and then the other's.
static void make_splat_band(const terrain_resource *terrain, uint32_t index) {
    const uint32_t map_band_count = count_splat_map_bands(terrain), map = index / map_band_count;
    index %= map_band_count;
    uint32_t level = 0;
    for (uint32_t count; index >= (count = count_splat_bands(terrain, level)); level++) index -= count;
    const uint32_t side = get_side(terrain->splat_squares, level), rows_at_once = count_splat_band_rows(terrain, level);
    cog_gfx_texture_region region = get_band_region(level, side, rows_at_once, index);
    region.layer = map;
    write_region(terrain, terrain->gpu_copy->splat_maps, region, TERRAIN_SPLAT_GROUNDS, terrain_lay_out_splat_maps);
}

// Makes a band, counted through the levels, of the heights and of the normals in turn.
static void make_level_band(const terrain_resource *terrain, uint32_t index) {
    const terrain_gpu_copy *copy = terrain->gpu_copy;
    const bool is_of_normals = index & 1;
    index /= 2;
    uint32_t level = 0;
    for (uint32_t count; index >= (count = count_bands(terrain, level)); level++) index -= count;
    const uint32_t side = get_side(terrain->squares, level), rows_at_once = count_band_rows(side, 2);
    const cog_gfx_texture_region region = get_band_region(level, side, rows_at_once, index);
    if (is_of_normals) write_region(terrain, copy->normals, region, 2, terrain_lay_out_normals);
    else write_region(terrain, copy->heights, region, 2, lay_out_heights);
}

// A job's item: makes a band, the holes' first, then the splat maps'. The last one makes the uniform and lets go of the
// terrain.
static bool make_band(void *payload, uint32_t index) {
    terrain_resource *terrain = payload;
    terrain_gpu_copy *copy = terrain->gpu_copy;
    const uint32_t mask_band_count = count_mask_bands(terrain), splat_band_count = count_all_splat_bands(terrain);
    if (index < mask_band_count) make_mask_band(terrain, index);
    else if ((index -= mask_band_count) < splat_band_count) make_splat_band(terrain, index);
    else make_level_band(terrain, index - splat_band_count);
    if (__atomic_sub_fetch(&copy->unmade_count, 1, __ATOMIC_ACQ_REL) > 1) return true;
    terrain_uniform uniform = {terrain->lowest, terrain->highest, terrain->grid_step, terrain->patch_squares,
                               .squares = (float)terrain->squares};
    memcpy(uniform.grounds, terrain->grounds.numbers, sizeof uniform.grounds);
    if (terrain->splat_map_count) uniform.splat_step = (float)(terrain->squares / terrain->splat_squares);
    gfx_api->buffer_create((cog_resource){copy->uniform.id}, COG_GFX_BUFFER_UNIFORM, COG_BYTES(uniform));
    __atomic_store_n(&copy->unmade_count, 0, __ATOMIC_RELEASE); // from here on copy may be freed
    terrain_resource_release(terrain);
    return true;
}

static cog_gfx_texture create_texture(const terrain_resource *terrain) {
    const int32_t side = (int32_t)get_side(terrain->squares, 0);
    return gfx_api->texture_create(
        core_api->new_resource_id(),
        &(cog_gfx_texture_desc){
            .format = COG_GFX_FORMAT_RG8, .size = {side, side}, .mips = terrain_count_mips(terrain)});
}

static void begin_copy(terrain_resource *terrain) {
    terrain_gpu_copy *copy = terrain->gpu_copy = core_api->alloc_zero(sizeof *copy);
    gfx_api->lost_since(&copy->losses);
    terrain->undrawn_areas.count = terrain->undrawn_paint.count = 0; // the bands are laid out after them
    for (terrain_side side = 0; side < TERRAIN_SIDE_COUNT; side++)
        copy->edge_versions[side] = terrain_get_edge_version(terrain, side);
    copy->heights = create_texture(terrain);
    copy->normals = create_texture(terrain);
    if (terrain->has_holes) {
        const int32_t squares = (int32_t)terrain->squares;
        copy->holes = gfx_api->texture_create(
            core_api->new_resource_id(),
            &(cog_gfx_texture_desc){.format = COG_GFX_FORMAT_R8, .size = {squares, squares}, .mips = 1});
    }
    if (terrain->splat_map_count) {
        const int32_t side = (int32_t)get_side(terrain->splat_squares, 0);
        copy->splat_maps = gfx_api->texture_create(
            core_api->new_resource_id(),
            &(cog_gfx_texture_desc){.type = COG_GFX_TEXTURE_2D_ARRAY, .format = COG_GFX_FORMAT_RGBA8,
                                    .size = {side, side}, .layers = terrain->splat_map_count,
                                    .mips = terrain_count_mips_over(terrain->splat_squares)});
    }
    copy->uniform = (cog_gfx_buffer){core_api->new_resource_id().id};
    copy->white = gfx_api->texture_get("cog:textures/white");
    copy->bindings[0].buffer = copy->uniform;
    copy->bindings[1].texture = copy->heights;
    copy->bindings[2].texture = copy->normals;
    copy->bindings[3].texture = terrain->has_holes ? copy->holes : copy->white;
    copy->bindings[4].texture =
        copy->splat_maps.id ? copy->splat_maps : gfx_api->texture_get("cog:textures/white_array");
    copy->bindings[6].sampler = gfx_api->sampler_get("cog:samplers/linear_clamp");
    uint32_t band_count = count_mask_bands(terrain) + count_all_splat_bands(terrain); // of all textures
    for (uint32_t level = 0; level < terrain_count_mips(terrain); level++)
        band_count += count_bands(terrain, level) * 2;
    copy->unmade_count = band_count + 1;
    terrain_resource_hold(terrain);
    core_api->job_release(core_api->job_run(make_band, terrain, band_count, COG_JOB_BACKGROUND));
}

// Has gfx write the normals along each edge of terrain that changed since its copy was given them.
static void update_edges(const terrain_resource *terrain) {
    terrain_gpu_copy *copy = terrain->gpu_copy;
    for (terrain_side side = 0; side < TERRAIN_SIDE_COUNT; side++) {
        const uint32_t version = terrain_get_edge_version(terrain, side);
        if (copy->edge_versions[side] == version) continue;
        copy->edge_versions[side] = version;
        const bool is_column = terrain_is_side_column(side);
        uint8_t *texels = core_api->alloc((size_t)(terrain->squares + 1) * 2);
        for (uint32_t mip = 0; mip < terrain_count_mips(terrain); mip++) {
            const int32_t squares = (int32_t)(terrain->squares >> mip);
            const int32_t across = terrain_is_side_greatest(side) ? squares : 0;
            const cog_gfx_texture_region region = {
                .mip = mip, .x = is_column ? across : 0, .y = is_column ? 0 : across,
                .size = is_column ? (cog_size){1, squares + 1} : (cog_size){squares + 1, 1}};
            terrain_lay_out_normals(terrain, &region, texels);
            gfx_api->texture_update(copy->normals, &region, (cog_bytes){texels, (size_t)(squares + 1) * 2});
        }
        core_api->free(texels);
    }
}

// What of area lies from 0 to last along both axes: where nothing does, its last are below its first.
static terrain_grid_area cut_area(terrain_grid_area area, int32_t last) {
    return (terrain_grid_area){area.first_x > 0 ? area.first_x : 0, area.first_z > 0 ? area.first_z : 0,
                               area.last_x < last ? area.last_x : last, area.last_z < last ? area.last_z : last};
}

// The texels of level's mip, of a texture over squares a side, that stand on the points of area, reach points further
// to each side: false where there are none. Those past the last, which repeat it, are never seen.
static bool find_region(uint32_t squares, terrain_grid_area area, uint32_t level, uint32_t reach,
                        cog_gfx_texture_region *region) {
    const int32_t by = (int32_t)reach, round_up = (1 << level) - 1;
    area = cut_area((terrain_grid_area){area.first_x - by, area.first_z - by, area.last_x + by, area.last_z + by},
                    (int32_t)squares);
    const int32_t x = (area.first_x + round_up) >> level, z = (area.first_z + round_up) >> level;
    const cog_size size = {(area.last_x >> level) - x + 1, (area.last_z >> level) - z + 1};
    *region = (cog_gfx_texture_region){.mip = level, .x = x, .y = z, .size = size};
    return size.w > 0 && size.h > 0;
}

// Has gfx write the texels of the holes' mask for the squares that touch a point of area.
static void write_mask_change(const terrain_resource *terrain, terrain_grid_area area) {
    area = cut_area((terrain_grid_area){area.first_x - 1, area.first_z - 1, area.last_x, area.last_z},
                    (int32_t)terrain->squares - 1);
    const cog_size size = {area.last_x - area.first_x + 1, area.last_z - area.first_z + 1};
    if (size.w <= 0 || size.h <= 0) return;
    write_region(terrain, terrain->gpu_copy->holes,
                 (cog_gfx_texture_region){.x = area.first_x, .y = area.first_z, .size = size}, 1,
                 terrain_lay_out_holes);
}

// Has gfx write all that a change of the heights in area changes in terrain's copy. A normal rests on the heights one
// square of its mip away, and in a terrain with holes what stands at a mark on any within reach of it.
static void write_change(const terrain_resource *terrain, terrain_grid_area area) {
    const terrain_gpu_copy *copy = terrain->gpu_copy;
    if (terrain->has_holes) write_mask_change(terrain, area);
    for (uint32_t level = 0; level < terrain_count_mips(terrain); level++) {
        const uint32_t reach = terrain->has_holes ? terrain_get_land_reach(level) : 0;
        cog_gfx_texture_region region;
        if (find_region(terrain->squares, area, level, reach, &region))
            write_region(terrain, copy->heights, region, 2, lay_out_heights);
        if (find_region(terrain->squares, area, level, reach + (1u << level), &region))
            write_region(terrain, copy->normals, region, 2, terrain_lay_out_normals);
    }
}

// Has gfx write all that a change of the splat maps in area, of their points, changes in terrain's copy: each texel
// that a point there counts in, up to the next one to each side.
static void write_paint_change(const terrain_resource *terrain, terrain_grid_area area) {
    for (uint32_t level = 0; level < terrain_count_mips_over(terrain->splat_squares); level++) {
        cog_gfx_texture_region region;
        if (!find_region(terrain->splat_squares, area, level, (1u << level) - 1, &region)) continue;
        for (region.layer = 0; region.layer < terrain->splat_map_count; region.layer++)
            write_region(terrain, terrain->gpu_copy->splat_maps, region, TERRAIN_SPLAT_GROUNDS,
                         terrain_lay_out_splat_maps);
    }
}

// Has gfx write what changed since terrain's copy was made or last written, all of which has landed: what is written
// before then would wait behind it.
static void write_changes(terrain_resource *terrain) {
    // architecture.md, cog's metrics
    static cog_kept_metric update_time = {"cog.terrain.update", COG_METRIC_SECONDS, false};
    update_edges(terrain);
    if (!terrain->undrawn_areas.count && !terrain->undrawn_paint.count) return;
    const double began = metric_begin_timing(&update_time);
    terrain->drawn_change_count += terrain->undrawn_areas.count > 0;
    for (uint32_t i = 0; i < terrain->undrawn_areas.count; i++) write_change(terrain, terrain->undrawn_areas.items[i]);
    for (uint32_t i = 0; i < terrain->undrawn_paint.count; i++)
        write_paint_change(terrain, terrain->undrawn_paint.items[i]);
    terrain->undrawn_areas.count = terrain->undrawn_paint.count = 0;
    metric_end_timing(&update_time, began);
}

// Whether all of copy has landed. gfx tells a texture's state alone, so the buffer's is asked of core.
static bool is_whole(const terrain_gpu_copy *copy) {
    cog_resource_state uniform;
    return core_api->resource_object(copy->uniform.id, gfx_resource_type_get(COG_GFX_RESOURCE_BUFFER), nullptr,
                                     &uniform, nullptr) &&
           uniform == COG_RESOURCE_READY && gfx_api->texture_get_state(copy->heights) == COG_RESOURCE_READY &&
           gfx_api->texture_get_state(copy->normals) == COG_RESOURCE_READY &&
           (!copy->holes.id || gfx_api->texture_get_state(copy->holes) == COG_RESOURCE_READY) &&
           (!copy->splat_maps.id || gfx_api->texture_get_state(copy->splat_maps) == COG_RESOURCE_READY);
}

bool terrain_has_gpu_copy(const terrain_resource *terrain) {
    return terrain->gpu_copy && is_whole(terrain->gpu_copy);
}

bool terrain_prepare_gpu_copy(terrain_resource *terrain) {
    terrain_gpu_copy *copy = terrain->gpu_copy;
    // One whose bands are still laid out is theirs until they end.
    if (copy && __atomic_load_n(&copy->unmade_count, __ATOMIC_ACQUIRE)) return false;
    if (!copy || gfx_api->lost_since(&copy->losses)) {
        terrain_free_gpu_copy(copy);
        begin_copy(terrain);
        return false;
    }
    if (!is_whole(copy)) return false;
    write_changes(terrain);
    return true;
}

void terrain_free_gpu_copy(terrain_gpu_copy *copy) {
    if (!copy) return;
    gfx_api->texture_destroy(copy->heights);
    gfx_api->texture_destroy(copy->normals);
    if (copy->holes.id) gfx_api->texture_destroy(copy->holes);
    if (copy->splat_maps.id) gfx_api->texture_destroy(copy->splat_maps);
    gfx_api->buffer_destroy(copy->uniform);
    core_api->free(copy);
}

cog_resource_state terrain_get_picture_state(const terrain_resource *terrain) {
    if (!terrain->color_picture.id) return COG_RESOURCE_FAILED;
    bool has_another_type;
    return gfx_resource_get_state(terrain->color_picture.id, COG_GFX_RESOURCE_TEXTURE, &has_another_type);
}

const cog_gfx_bind *terrain_get_gpu_bindings(const terrain_resource *terrain, bool has_picture, uint32_t *count) {
    terrain_gpu_copy *copy = terrain->gpu_copy;
    const cog_terrain_settings settings = terrain_get_drawn_settings();
    if (memcmp(&copy->settings, &settings, sizeof settings)) {
        copy->settings = settings;
        gfx_api->buffer_update(copy->uniform, offsetof(terrain_uniform, settings), COG_BYTES(settings));
    }
    copy->bindings[5].texture = has_picture ? terrain->color_picture : copy->white;
    *count = sizeof copy->bindings / sizeof *copy->bindings;
    return copy->bindings;
}
