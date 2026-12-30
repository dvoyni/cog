// A terrain's grounds (architecture.md, Terrain, Grounds and splat maps): its splat maps' weights as the CPU keeps
// them, laid out for the GPU, mips and all, asked at a place, and changed at a point; and the warning of a ground that
// its material's set lacks.

#include "gfx/api.h"
#include "scene/api.h"
#include "terrain/builtin/terrain.h"
#include "cog.h"
#include "core/api.h"

#include <inttypes.h>
#include <string.h>

static uint32_t get_lesser(uint32_t one, uint32_t other) {
    return one < other ? one : other;
}

bool terrain_is_splat_size(uint32_t squares, uint32_t points) {
    return points >= 2 && points - 1 <= squares && !((points - 1) & (points - 2));
}

terrain_ground_list terrain_make_grounds(const uint32_t *numbers, uint32_t count) {
    terrain_ground_list grounds = {.count = count};
    for (uint32_t i = 0; i < grounds.count; i++) grounds.numbers[i] = numbers ? numbers[i] : i;
    return grounds;
}

void terrain_take_splat_maps(terrain_resource *terrain, uint8_t *const *splat_maps, uint32_t count, uint32_t points,
                             terrain_ground_list grounds) {
    if (!grounds.count) grounds = terrain_make_grounds(nullptr, count * TERRAIN_SPLAT_GROUNDS);
    memcpy(terrain->splat_maps, splat_maps, count * sizeof *splat_maps);
    terrain->splat_map_count = count;
    terrain->splat_squares = points - 1;
    terrain->grounds = grounds;
    for (uint32_t map = 0; map < count; map++) {
        const uint32_t first = map * TERRAIN_SPLAT_GROUNDS; // of the map's channels
        const uint32_t kept = grounds.count > first ? get_lesser(grounds.count - first, TERRAIN_SPLAT_GROUNDS) : 0;
        if (kept == TERRAIN_SPLAT_GROUNDS) continue;
        for (size_t i = 0; i < (size_t)points * points; i++)
            memset(&splat_maps[map][i * TERRAIN_SPLAT_GROUNDS + kept], 0, TERRAIN_SPLAT_GROUNDS - kept);
    }
}

// ---- for the GPU

// How many points to each side a texel of a mip whose texels stand spacing points apart is averaged over: up to the
// next texel, and for one on the terrain's edge none across it.
static uint32_t get_mean_reach(uint32_t texel, uint32_t last, uint32_t spacing) {
    return texel == 0 || texel == last ? 0 : spacing - 1;
}

// How much the point at distance points from a texel's own counts in it.
static float get_mean_weight(uint32_t distance, uint32_t reach) {
    return reach ? (float)(reach + 1 - distance) : 1;
}

// What those of a texel with reach add up to.
static float get_mean_total(uint32_t reach) {
    return reach ? (float)(reach + 1) * (float)(reach + 1) : 1;
}

void terrain_lay_out_splat_maps(const terrain_resource *terrain, const cog_gfx_texture_region *region,
                                uint8_t *texels) {
    const uint8_t *splat_map = terrain->splat_maps[region->layer];
    const uint32_t spacing = 1u << region->mip, last = terrain->splat_squares >> region->mip;
    const size_t row_size = (size_t)(terrain->splat_squares + 1) * TERRAIN_SPLAT_GROUNDS;
    const uint32_t first_x = get_lesser(last, (uint32_t)region->x);
    const uint32_t last_x = get_lesser(last, (uint32_t)(region->x + region->size.w - 1));
    // The points its texels are averaged over along x.
    const uint32_t begin = first_x * spacing - get_mean_reach(first_x, last, spacing);
    const uint32_t end = last_x * spacing + get_mean_reach(last_x, last, spacing) + 1;
    const size_t sum_count = (size_t)(end - begin) * TERRAIN_SPLAT_GROUNDS;
    float *sums = core_api->alloc(sum_count * sizeof *sums); // of a row's texels, along z
    for (int32_t row = region->y; row < region->y + region->size.h; row++) {
        const uint32_t texel_z = get_lesser(last, (uint32_t)row), z = texel_z * spacing;
        const uint32_t reach_z = get_mean_reach(texel_z, last, spacing);
        memset(sums, 0, sum_count * sizeof *sums);
        for (uint32_t at = z - reach_z; at <= z + reach_z; at++) {
            const uint8_t *weights = &splat_map[at * row_size + (size_t)begin * TERRAIN_SPLAT_GROUNDS];
            const float share = get_mean_weight(at < z ? z - at : at - z, reach_z);
            for (size_t i = 0; i < sum_count; i++) sums[i] += share * weights[i];
        }
        for (int32_t column = region->x; column < region->x + region->size.w; column++) {
            const uint32_t texel_x = get_lesser(last, (uint32_t)column), x = texel_x * spacing;
            const uint32_t reach_x = get_mean_reach(texel_x, last, spacing);
            float mean[TERRAIN_SPLAT_GROUNDS] = {};
            for (uint32_t at = x - reach_x; at <= x + reach_x; at++) {
                const float share = get_mean_weight(at < x ? x - at : at - x, reach_x);
                for (uint32_t i = 0; i < TERRAIN_SPLAT_GROUNDS; i++)
                    mean[i] += share * sums[(size_t)(at - begin) * TERRAIN_SPLAT_GROUNDS + i];
            }
            const float total = get_mean_total(reach_x) * get_mean_total(reach_z);
            for (uint32_t i = 0; i < TERRAIN_SPLAT_GROUNDS; i++) *texels++ = (uint8_t)(mean[i] / total + 0.5f);
        }
    }
    core_api->free(sums);
}

// ---- asked

// The point before steps, counted in splat points, and how far past it steps is, 0 to 1.
static uint32_t find_splat_point(const terrain_resource *terrain, float steps, float *across) {
    const uint32_t point = get_lesser((uint32_t)steps, terrain->splat_squares - 1);
    *across = steps - (float)point;
    return point;
}

uint32_t terrain_get_ground(const terrain_resource *terrain, float x, float z) {
    if (!terrain->splat_map_count) return 0;
    const float points_per_square = (float)terrain->splat_squares / (float)terrain->squares;
    float u, v;
    const size_t side = terrain->splat_squares + 1;
    const uint32_t column = find_splat_point(terrain, x * points_per_square, &u);
    const uint32_t row = find_splat_point(terrain, z * points_per_square, &v);
    uint32_t strongest = 0;
    float most = 0;
    for (uint32_t map = 0; map < terrain->splat_map_count; map++) {
        const uint8_t *near = &terrain->splat_maps[map][(row * side + column) * TERRAIN_SPLAT_GROUNDS];
        const uint8_t *far = near + side * TERRAIN_SPLAT_GROUNDS;
        for (uint32_t i = 0; i < TERRAIN_SPLAT_GROUNDS; i++) {
            const float weight = cog_lerp(cog_lerp(near[i], near[i + TERRAIN_SPLAT_GROUNDS], u),
                                          cog_lerp(far[i], far[i + TERRAIN_SPLAT_GROUNDS], u), v);
            if (weight > most) most = weight, strongest = map * TERRAIN_SPLAT_GROUNDS + i;
        }
    }
    return terrain->grounds.numbers[strongest];
}

// ---- one ground, read and changed

terrain_ground_channels terrain_find_channels(const terrain_resource *terrain, uint32_t ground) {
    terrain_ground_channels channels = {};
    const uint32_t *numbers = terrain->grounds.numbers;
    for (uint32_t i = 0; i < terrain->grounds.count; i++) {
        if (numbers[i] == ground) {
            channels.own[channels.own_count++] = i;
            continue;
        }
        uint32_t place = channels.other_count++;
        for (; place && numbers[channels.others[place - 1]] > numbers[i]; place--)
            channels.others[place] = channels.others[place - 1];
        channels.others[place] = i;
    }
    return channels;
}

// Where the splat maps keep how much of channel there is at point.
static uint8_t *find_weight(const terrain_resource *terrain, size_t point, uint32_t channel) {
    return &terrain->splat_maps[channel / TERRAIN_SPLAT_GROUNDS]
                               [point * TERRAIN_SPLAT_GROUNDS + channel % TERRAIN_SPLAT_GROUNDS];
}

static uint32_t add_weights(const terrain_resource *terrain, size_t point, const uint32_t *channels, uint32_t count) {
    uint32_t sum = 0;
    for (uint32_t i = 0; i < count; i++) sum += *find_weight(terrain, point, channels[i]);
    return sum;
}

// What of 255 own is of own and others together, the nearest whole number. Where there is nothing at all the first
// channel has it, as it is drawn.
static uint8_t get_share(const terrain_ground_channels *channels, uint64_t own, uint64_t others) {
    const uint64_t all = own + others;
    if (!all) return channels->own[0] == 0 ? UINT8_MAX : 0;
    return (uint8_t)((2 * UINT8_MAX * own + all) / (2 * all));
}

uint8_t terrain_get_weight(const terrain_resource *terrain, const terrain_ground_channels *channels, uint32_t x,
                           uint32_t z) {
    const uint32_t spacing = terrain->squares / terrain->splat_squares, side = terrain->splat_squares + 1;
    const uint32_t column = get_lesser(x / spacing, terrain->splat_squares - 1);
    const uint32_t row = get_lesser(z / spacing, terrain->splat_squares - 1);
    const uint32_t across = x - column * spacing, along = z - row * spacing;
    uint64_t own = 0, others = 0; // in whole numbers, so that at a point it is that point's alone
    for (uint32_t i = 0; i < 4; i++) {
        const uint64_t part = (uint64_t)(i & 1 ? across : spacing - across) * (i & 2 ? along : spacing - along);
        if (!part) continue;
        const size_t point = (size_t)(row + (i >> 1)) * side + column + (i & 1);
        own += part * add_weights(terrain, point, channels->own, channels->own_count);
        others += part * add_weights(terrain, point, channels->others, channels->other_count);
    }
    return get_share(channels, own, others);
}

// Whole, since background jobs may be laying out the GPU's first copy, as heights are written.
static void store_weight(const terrain_resource *terrain, size_t point, uint32_t channel, uint32_t weight) {
    __atomic_store_n(find_weight(terrain, point, channel), (uint8_t)weight, __ATOMIC_RELAXED);
}

bool terrain_change_weight(terrain_resource *terrain, const terrain_ground_channels *channels, uint32_t column,
                           uint32_t row, uint8_t weight) {
    const size_t point = (size_t)row * (terrain->splat_squares + 1) + column;
    const uint32_t own = add_weights(terrain, point, channels->own, channels->own_count);
    uint32_t others = add_weights(terrain, point, channels->others, channels->other_count);
    const uint32_t before = get_share(channels, own, others);
    if (weight == before) return false;
    if (!others) {
        if (before) return false; // it is alone, so it has the point whole
        others = UINT8_MAX;       // nothing at all, which is the first channel's
        store_weight(terrain, point, 0, others);
    }
    // They share out what is left as one line cut in their proportion, each cut brought to a whole number, so together
    // they have it all. A cut goes up from another part of a whole each time the ground's weight is another, as spread
    // out as may be: rounded to the nearest, a ground painted a little at a time would each time take from the
    // strongest, until all were alike. Going back it is turned about, so that a step there and back changes nothing.
    const uint32_t left = UINT8_MAX - weight;
    uint32_t round_up = (weight > before ? weight : before) * 159 % 256; // of 256; 159 / 256 is near the golden ratio
    if (weight < before) round_up = UINT8_MAX - round_up;
    uint32_t sum = 0, shared = 0;
    for (uint32_t i = 0; i < channels->other_count; i++) {
        sum += *find_weight(terrain, point, channels->others[i]);
        const uint32_t cut = (sum * left * 256 + round_up * others) / (256 * others);
        store_weight(terrain, point, channels->others[i], cut - shared);
        shared = cut;
    }
    for (uint32_t i = 0; i < channels->own_count; i++) store_weight(terrain, point, channels->own[i], i ? 0 : weight);
    return true;
}

// ---- what the material's set lacks

// Whether there is any of the ground of channel.
static bool is_painted(const terrain_resource *terrain, uint32_t channel) {
    const size_t point_count = (size_t)(terrain->splat_squares + 1) * (terrain->splat_squares + 1);
    for (size_t i = 0; i < point_count; i++)
        if (*find_weight(terrain, i, channel)) return true;
    return false;
}

void terrain_check_grounds(terrain_resource *terrain, cog_terrain handle, cog_material material) {
    if (!terrain->splat_map_count || terrain->is_warned_of_ground || terrain->checked_material.id == material.id) return;
    cog_gfx_bind map;
    if (!scene_api->material_get_binding(material, "base_color_texture", &map)) return;
    const uint32_t set_size = gfx_api->texture_get_layers(map.texture);
    if (!set_size) return; // still loading
    terrain->checked_material = material;
    terrain->checked_set_size = set_size;
    for (uint32_t i = 0; i < terrain->grounds.count; i++) {
        const uint32_t number = terrain->grounds.numbers[i];
        // A channel with nothing in it is most often one the file never had.
        if (number < set_size || !is_painted(terrain, i)) continue;
        terrain->is_warned_of_ground = true;
        char name[256];
        terrain_write_name(handle, name, sizeof name);
        core_api->log(COG_LOG_WARN, "%s is painted with ground %" PRIu32 ", and its material has %" PRIu32
                                    ", counted from 0: the last of them is drawn in its place",
                      name, number, set_size);
        return;
    }
}
