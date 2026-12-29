// A terrain's normals, worked out from its heights (architecture.md, Terrain, Size and heights): one at a time for who
// asks, and a rectangle of them for the light. And its neighbours, for whose sake alone the normals along its edges are
// kept (Neighbours and the light): each is worked out from the heights of all the terrains that meet at its point, for
// each mip, by the same sum on every side, and stays as it was once a neighbour has gone, whose heights then are too.

#include "terrain/builtin/terrain.h"
#include "cog.h"
#include "core/api.h"

#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

// ---- what is kept along the edges

// The x and z of a normal at an edge. It is read and written whole, since whoever asks for a point, or lays out the
// normals for the GPU, may do so while an update of another world works it out anew.
typedef union edge_normal {
    struct {
        float x, z;
    };
    uint64_t bits;
} edge_normal;

// The terrains that meet around one, and the one itself, are counted by z and then by x: 4 is itself.
constexpr uint32_t around_count = 9, itself = 4;

// A neighbour as the edge was last worked out with it.
typedef struct kept_neighbour {
    uint64_t number; // terrain_get_number's; 0 = none
    float rise;      // its entity's height above this one's
} kept_neighbour;

struct terrain_edges {
    uint64_t number;
    bool is_to_find; // its neighbours, while an update finds them
    kept_neighbour neighbours[around_count];
    bool is_warned_of;
    uint32_t versions[TERRAIN_SIDE_COUNT]; // atomically
    // Atomically; each side's, mip by mip, but that a corner's is kept with the left and the right side alone. NULL
    // while no neighbour has been found.
    edge_normal *normals;
};

terrain_edges *terrain_edges_make(void) {
    static uint64_t last_number;
    terrain_edges *edges = core_api->alloc_zero(sizeof *edges);
    edges->number = __atomic_add_fetch(&last_number, 1, __ATOMIC_RELAXED);
    return edges;
}

void terrain_edges_free(terrain_edges *edges) {
    core_api->free(edges->normals);
    core_api->free(edges);
}

uint64_t terrain_get_number(const terrain_resource *terrain) {
    return terrain->edges->number;
}

uint32_t terrain_get_edge_version(const terrain_resource *terrain, terrain_side side) {
    return __atomic_load_n(&terrain->edges->versions[side], __ATOMIC_ACQUIRE);
}

// How many normals a side has in the mips before mip.
static size_t count_finer_normals(uint32_t squares, uint32_t mip) {
    return 2 * (size_t)(squares - (squares >> mip)) + mip;
}

// Where the normal at point along of a side, counted in mip's grid, is among those a terrain keeps.
static size_t find_edge_place(const terrain_resource *terrain, uint32_t mip, terrain_side side, uint32_t along) {
    return side * count_finer_normals(terrain->squares, terrain_count_mips(terrain)) +
           count_finer_normals(terrain->squares, mip) + along;
}

// ---- one normal, and a rectangle

static inline cog_vec3 make_normal(float slope_x, float slope_z) {
    const float up = 1 / sqrtf(slope_x * slope_x + slope_z * slope_z + 1);
    return (cog_vec3){-slope_x * up, up, -slope_z * up};
}

// What the normals along one row of a level's grid are worked out from.
typedef struct slope_row {
    const uint16_t *heights, *near, *far; // the row's, and those on both sides of it, or at an edge itself for one
    uint32_t squares, level;
    float slope_x, slope_z; // of a difference of 1 over one square along x, and between near and far
    const terrain_resource *terrain;
    const edge_normal *edge_normals; // the terrain's, NULL while it has none
    uint32_t z;
} slope_row;

static slope_row find_slope_row(const terrain_resource *terrain, uint32_t level, uint32_t z) {
    const uint32_t squares = terrain->squares >> level;
    const uint32_t near = z ? z - 1 : z, far = z < squares ? z + 1 : z;
    const size_t row_size = (size_t)(terrain->squares + 1) << level;
    const float slope = (terrain->highest - terrain->lowest) / 65535 / (terrain->grid_step * (float)(1u << level));
    return (slope_row){&terrain->heights[z * row_size], &terrain->heights[near * row_size],
                       &terrain->heights[far * row_size], squares, level, slope, slope / (float)(far - near),
                       terrain, __atomic_load_n(&terrain->edges->normals, __ATOMIC_ACQUIRE), z};
}

// The normal kept at point x of row, which is on an edge.
static cog_vec3 get_edge_normal(const slope_row *row, uint32_t x) {
    const bool is_on_column = x == 0 || x == row->squares;
    const terrain_side side = is_on_column ? (x ? TERRAIN_SIDE_RIGHT : TERRAIN_SIDE_LEFT)
                                           : (row->z ? TERRAIN_SIDE_FAR : TERRAIN_SIDE_NEAR);
    const size_t place = find_edge_place(row->terrain, row->level, side, is_on_column ? row->z : x);
    const edge_normal normal = {.bits = __atomic_load_n(&row->edge_normals[place].bits, __ATOMIC_RELAXED)};
    return (cog_vec3){normal.x, terrain_get_up(normal.x, normal.z), normal.z};
}

// The normal at point x of row, squares at most: across the slope over the heights on both sides of it, along x and
// along z, and at an edge the one kept there, or with none over its own and the one within.
static inline cog_vec3 get_normal(const slope_row *row, uint32_t x) {
    if (row->edge_normals && (x == 0 || x == row->squares || row->z == 0 || row->z == row->squares))
        return get_edge_normal(row, x);
    const uint32_t left = x ? x - 1 : x, right = x < row->squares ? x + 1 : x;
    const int32_t rise_x = row->heights[right << row->level] - row->heights[left << row->level];
    const int32_t rise_z = row->far[x << row->level] - row->near[x << row->level];
    const float slope_x = (float)rise_x * (right - left == 2 ? row->slope_x / 2 : row->slope_x);
    const float slope_z = (float)rise_z * row->slope_z;
    return make_normal(slope_x, slope_z);
}

// ---- beside holes

// The slope at height, one of terrain's, along the axis on which the next height is stride away, over those before and
// after steps to both sides of it. A hole's mark is none, so there it is taken over half as many, and so on down to its
// own height; 0 where that is all there is.
static float find_slope_beside_holes(const terrain_resource *terrain, const uint16_t *height, size_t stride,
                                     uint32_t before, uint32_t after) {
    while (before && terrain_is_hole_mark(terrain, *(height - before * stride))) before /= 2;
    while (after && terrain_is_hole_mark(terrain, height[after * stride])) after /= 2;
    if (!(before + after)) return 0;
    const int32_t rise = height[after * stride] - *(height - before * stride);
    const float range = terrain->highest - terrain->lowest;
    return (float)rise * (range / 65535) / (terrain->grid_step * (float)(before + after));
}

// The normal at grid point x, z, no hole's mark, of a terrain with holes: as get_normal's over the heights span steps
// away on both sides of it. Apart from that one, which has nothing to ask of a height and takes a third of the time.
static cog_vec3 get_normal_beside_holes(const terrain_resource *terrain, uint32_t span, uint32_t x, uint32_t z) {
    const uint32_t squares = terrain->squares, side = squares + 1;
    const uint16_t *height = &terrain->heights[(size_t)z * side + x];
    const uint32_t after_x = squares - x, after_z = squares - z;
    return make_normal(
        find_slope_beside_holes(terrain, height, 1, x < span ? x : span, after_x < span ? after_x : span),
        find_slope_beside_holes(terrain, height, side, z < span ? z : span, after_z < span ? after_z : span));
}

static bool is_on_edge(const terrain_resource *terrain, uint32_t x, uint32_t z) {
    return x == 0 || x == terrain->squares || z == 0 || z == terrain->squares;
}

// Whether a height that the normal at point x of row rests on is a hole's mark, its own among them.
static bool is_beside_mark(const slope_row *row, uint32_t x) {
    const terrain_resource *terrain = row->terrain;
    const uint32_t left = x ? x - 1 : x, right = x < row->squares ? x + 1 : x, level = row->level;
    return terrain_is_hole_mark(terrain, row->heights[x << level]) ||
           terrain_is_hole_mark(terrain, row->heights[left << level]) ||
           terrain_is_hole_mark(terrain, row->heights[right << level]) ||
           terrain_is_hole_mark(terrain, row->near[x << level]) || terrain_is_hole_mark(terrain, row->far[x << level]);
}

// The normal at point x of row, of a terrain with holes: for a mark that of the land that stands in for it, straight up
// where none does. What is kept along the edges counts for a point on one alone, since it alone is written again as a
// neighbour comes.
static cog_vec3 get_land_normal(const slope_row *row, uint32_t x) {
    if (!is_beside_mark(row, x)) return get_normal(row, x);
    const terrain_resource *terrain = row->terrain;
    const uint32_t level = row->level;
    uint32_t land_x = x << level, land_z = row->z << level;
    const bool may_be_kept = is_on_edge(terrain, land_x, land_z);
    if (!terrain_find_land(terrain, level, &land_x, &land_z)) return (cog_vec3){0, 1, 0};
    if (may_be_kept && is_on_edge(terrain, land_x, land_z)) {
        // Land that stands in for a mark may be no point of level's grid.
        const uint32_t mip = (land_x | land_z) & ((1u << level) - 1) ? 0 : level;
        const slope_row land_row = find_slope_row(terrain, mip, land_z >> mip);
        if (land_row.edge_normals) return get_edge_normal(&land_row, land_x >> mip);
    }
    return get_normal_beside_holes(terrain, 1u << level, land_x, land_z);
}

// ---- for who asks, and for the light

cog_vec3 terrain_get_normal(const terrain_resource *terrain, uint32_t x, uint32_t z) {
    const slope_row row = find_slope_row(terrain, 0, z);
    return terrain->has_holes ? get_land_normal(&row, x) : get_normal(&row, x);
}

// -1 to 1 as 1 to 255, so that 0, the normal of flat land, is exact, as cog:wgsl/terrain reads it back.
static uint8_t pack(float value) {
    return (uint8_t)(value * 127 + 128.5f);
}

void terrain_lay_out_normals(const terrain_resource *terrain, const cog_gfx_texture_region *region, uint8_t *texels) {
    const uint32_t level = region->mip, squares = terrain->squares >> level;
    const uint32_t first_x = (uint32_t)region->x, end_x = first_x + (uint32_t)region->size.w;
    const uint32_t first_z = (uint32_t)region->y, end_z = first_z + (uint32_t)region->size.h;
    for (uint32_t row_z = first_z; row_z < end_z; row_z++) {
        const uint32_t z = row_z < squares ? row_z : squares;
        const slope_row row = find_slope_row(terrain, level, z);
        for (uint32_t column = first_x; column < end_x; column++) {
            const uint32_t x = column < squares ? column : squares;
            const cog_vec3 normal = terrain->has_holes ? get_land_normal(&row, x) : get_normal(&row, x);
            *texels++ = pack(normal.x);
            *texels++ = pack(normal.z);
        }
    }
}

// ---- the normals along the edges

// A terrain that meets others, NULL for none, and what its heights stand for above the entity of the one in the middle:
// 0 for lowest, and each more for unit more, both in metres.
typedef struct meeting_terrain {
    const terrain_resource *terrain;
    float rise; // its entity's own height there
    double lowest, unit;
} meeting_terrain;

static meeting_terrain make_meeting(const terrain_resource *terrain, float rise) {
    return (meeting_terrain){terrain, rise, (double)rise + terrain->lowest,
                             ((double)terrain->highest - terrain->lowest) / 65535};
}

// Where the terrain over_x and over_z terrains off, each -1 to 1, is around one.
static uint32_t get_direction(int32_t over_x, int32_t over_z) {
    return (uint32_t)((int32_t)itself + over_z * 3 + over_x);
}

// Heights to take the mean of, and how many grid steps from the point in the middle they are.
typedef struct height_sum {
    double metres, steps;
    uint32_t count;
} height_sum;

// Adds from's height steps away from its point x, z towards side_x, side_z. A hole's mark is none, so where one is
// there it adds the one half as far, and so on, and nothing where all are marks.
static void add_height(height_sum *sum, const meeting_terrain *from, int32_t x, int32_t z, int32_t side_x,
                       int32_t side_z, int32_t steps) {
    const terrain_resource *terrain = from->terrain;
    const int32_t row_size = (int32_t)terrain->squares + 1;
    const uint16_t *height = &terrain->heights[z * row_size + x];
    const int32_t next = side_z * row_size + side_x;
    while (steps && terrain_is_hole_mark(terrain, height[steps * next])) steps /= 2;
    if (!steps) return;
    sum->metres += from->lowest + from->unit * height[steps * next];
    sum->steps += steps;
    sum->count++;
}

// Adds from's height at its point x, z itself, where it is no hole's mark.
static void add_middle_height(height_sum *sum, const meeting_terrain *from, int32_t x, int32_t z) {
    const uint16_t height = from->terrain->heights[(size_t)z * (from->terrain->squares + 1) + (size_t)x];
    if (terrain_is_hole_mark(from->terrain, height)) return;
    sum->metres += from->lowest + from->unit * height;
    sum->count++;
}

// The slope between the heights before a point and after it, or between one of them and the point's own, middle, where
// the other is not there, and 0 where only one of the three is.
static double find_slope(const height_sum *before, const height_sum *after, const height_sum *middle,
                         double grid_step) {
    const height_sum *from = before->count ? before : middle, *to = after->count ? after : middle;
    if (from == to || !from->count || !to->count) return 0;
    const double run = grid_step * (from->steps / from->count + to->steps / to->count);
    return (to->metres / to->count - from->metres / from->count) / run;
}

// The normal at grid point x, z of the terrain in the middle of around, on an edge of it, in the mip whose squares are
// stride of its own. Each of the four squares that meet at the point adds the heights it has, in one order, so every
// terrain there comes to the same normal, though the heights they share should differ.
static edge_normal work_out_normal(const meeting_terrain around[around_count], int32_t stride, int32_t x, int32_t z) {
    const terrain_resource *terrain = around[itself].terrain;
    const int32_t squares = (int32_t)terrain->squares;
    height_sum along_x[2] = {}, along_z[2] = {}, middle = {};
    for (uint32_t i = 0; i < 4; i++) {
        const int32_t step_x = i & 1 ? 1 : -1, step_z = i & 2 ? 1 : -1; // from the point into the square
        const int32_t over_x = x + step_x < 0 ? -1 : x + step_x > squares, // the terrain the square is of
                      over_z = z + step_z < 0 ? -1 : z + step_z > squares;
        const meeting_terrain *from = &around[get_direction(over_x, over_z)];
        if (!from->terrain) continue;
        const int32_t own_x = x - over_x * squares, own_z = z - over_z * squares;
        add_middle_height(&middle, from, own_x, own_z);
        add_height(&along_x[i & 1], from, own_x, own_z, step_x, 0, stride);
        add_height(&along_z[i >> 1], from, own_x, own_z, 0, step_z, stride);
    }
    const double slope_x = find_slope(&along_x[0], &along_x[1], &middle, terrain->grid_step);
    const double slope_z = find_slope(&along_z[0], &along_z[1], &middle, terrain->grid_step);
    const double up = 1 / sqrt(slope_x * slope_x + slope_z * slope_z + 1);
    return (edge_normal){{(float)(-slope_x * up), (float)(-slope_z * up)}};
}

// Works out anew the normals at the points from first to before end of a side of the terrain in the middle of around,
// counted in mip's own squares.
static void work_out_points(const meeting_terrain around[around_count], edge_normal *normals, terrain_side side,
                            uint32_t mip, uint32_t first, uint32_t end) {
    const terrain_resource *terrain = around[itself].terrain;
    const uint32_t across = terrain_is_side_greatest(side) ? terrain->squares : 0;
    for (uint32_t i = first; i < end; i++) {
        const uint32_t x = terrain_is_side_column(side) ? across : i << mip,
                       z = terrain_is_side_column(side) ? i << mip : across;
        const edge_normal normal = work_out_normal(around, 1 << mip, (int32_t)x, (int32_t)z);
        __atomic_store_n(&normals[find_edge_place(terrain, mip, side, i)].bits, normal.bits, __ATOMIC_RELAXED);
    }
}

// Those of every mip that has them, first and end counted in the terrain's own squares, for a neighbour that has come:
// the whole side is written into the GPU's copy again.
static void renew_side(const meeting_terrain around[around_count], edge_normal *normals, terrain_side side,
                       uint32_t first, uint32_t end) {
    const terrain_resource *terrain = around[itself].terrain;
    for (uint32_t mip = 0; mip < terrain_count_mips(terrain); mip++) {
        const uint32_t round_up = (1u << mip) - 1;
        work_out_points(around, normals, side, mip, (first + round_up) >> mip, (end + round_up) >> mip);
    }
    __atomic_add_fetch(&terrain->edges->versions[side], 1, __ATOMIC_RELEASE);
}

// Whether a height in area, counted from terrain's corner, counts in a normal it keeps along its edges, if it keeps
// any.
static bool is_near_edge(const terrain_resource *terrain, terrain_grid_area area) {
    // In the last mip, as far as the next height on both sides of a point.
    const int32_t reach = 1 << (terrain_count_mips(terrain) - 1), squares = (int32_t)terrain->squares;
    if (!terrain->edges->normals || area.first_x > squares + reach || area.last_x < -reach ||
        area.first_z > squares + reach || area.last_z < -reach)
        return false;
    return area.first_x <= reach || area.last_x >= squares - reach || area.first_z <= reach ||
           area.last_z >= squares - reach;
}

// Works out anew the normals along the edges of the terrain in the middle of around that heights in area count in.
static void work_out_edges_near(const meeting_terrain around[around_count], terrain_grid_area area) {
    const terrain_resource *terrain = around[itself].terrain;
    const int32_t squares = (int32_t)terrain->squares;
    for (uint32_t mip = 0; mip < terrain_count_mips(terrain); mip++) {
        const int32_t reach = 1 << mip;
        for (terrain_side side = 0; side < TERRAIN_SIDE_COUNT; side++) {
            const bool is_column = terrain_is_side_column(side);
            const int32_t across = terrain_is_side_greatest(side) ? squares : 0;
            const int32_t from = is_column ? area.first_x : area.first_z, to = is_column ? area.last_x : area.last_z;
            if (from - reach > across || to + reach < across) continue;
            const int32_t begin = is_column ? 0 : reach, last = squares - begin; // the corners are the columns'
            const int32_t first = (is_column ? area.first_z : area.first_x) - reach,
                          end = (is_column ? area.last_z : area.last_x) + reach;
            if (end < begin || first > last) continue;
            work_out_points(around, terrain->edges->normals, side, mip,
                            (uint32_t)((first > begin ? first : begin) + reach - 1) >> mip,
                            ((uint32_t)(end < last ? end : last) >> mip) + 1);
        }
    }
}

// Works out anew the normals along the edges of the terrain in the middle of around at each point where one of those
// that have changed meets it, and at all of them the first time. With holes at all of them every time: a mark beside a
// corner may have the corner's normal, so a side is to be written again though none of its own has changed.
static void work_out_edges(const meeting_terrain around[around_count], const bool has_changed[around_count]) {
    const terrain_resource *terrain = around[itself].terrain;
    const uint32_t squares = terrain->squares;
    edge_normal *normals = terrain->edges->normals;
    const bool is_first = !normals;
    if (is_first) normals = core_api->alloc(find_edge_place(terrain, 0, TERRAIN_SIDE_COUNT, 0) * sizeof *normals);
    const bool is_all = is_first || terrain->has_holes;
    for (int32_t over = -1; over <= 1; over += 2) {
        const terrain_side column = over < 0 ? TERRAIN_SIDE_LEFT : TERRAIN_SIDE_RIGHT,
                           row = over < 0 ? TERRAIN_SIDE_NEAR : TERRAIN_SIDE_FAR;
        if (is_all || has_changed[get_direction(over, 0)]) {
            renew_side(around, normals, column, 0, squares + 1);
        } else {
            if (has_changed[get_direction(0, -1)] || has_changed[get_direction(over, -1)])
                renew_side(around, normals, column, 0, 1);
            if (has_changed[get_direction(0, 1)] || has_changed[get_direction(over, 1)])
                renew_side(around, normals, column, squares, squares + 1);
        }
        // The corners are read from the columns alone.
        if (is_all || has_changed[get_direction(0, over)]) renew_side(around, normals, row, 1, squares);
    }
    __atomic_store_n(&terrain->edges->normals, normals, __ATOMIC_RELEASE);
}

// ---- finding neighbours

// Whether transform moves things and does nothing else, but for rounding.
static bool is_move_alone(const cog_mat4 *transform) {
    const cog_mat4 identity = cog_mat4_identity();
    for (uint32_t i = 0; i < 12; i++)
        if (!(fabsf(transform->m[i] - identity.m[i]) <= 1e-5f)) return false;
    return true;
}

static bool is_of_same_size(const terrain_resource *one, const terrain_resource *other) {
    return one->squares == other->squares && one->grid_step == other->grid_step;
}

// Where other stands around one, by the count of around, itself for no neighbour: beside a side or a corner of it,
// within a hundredth of a grid step.
static uint32_t find_direction(const terrain_standing *one, const terrain_standing *other) {
    const float step = one->terrain->grid_step, side = (float)one->terrain->squares * step;
    const float away_x = other->transform.m[12] - one->transform.m[12],
                away_z = other->transform.m[14] - one->transform.m[14];
    if (fabsf(away_x) > 1.5f * side || fabsf(away_z) > 1.5f * side) return itself; // as most are
    const float over_x = roundf(away_x / side), over_z = roundf(away_z / side);
    if (!(fabsf(away_x - over_x * side) <= 0.01f * step && fabsf(away_z - over_z * side) <= 0.01f * step) ||
        !is_move_alone(&one->transform) || !is_move_alone(&other->transform) ||
        !is_of_same_size(one->terrain, other->terrain))
        return itself;
    return get_direction((int32_t)over_x, (int32_t)over_z);
}

// Finds terrain's neighbours, wherever entities show it: at each side and corner the one it had, if it is still there,
// or else the first.
static void find_around(meeting_terrain around[around_count], const terrain_resource *terrain,
                        const terrain_standing *standing, uint32_t count) {
    const kept_neighbour *kept = terrain->edges->neighbours;
    memset(around, 0, around_count * sizeof *around);
    around[itself] = make_meeting(terrain, 0);
    for (uint32_t i = 0; i < count; i++) {
        if (standing[i].terrain != terrain) continue;
        for (uint32_t at = 0; at < count; at++) {
            const uint32_t direction = find_direction(&standing[i], &standing[at]);
            if (direction == itself) continue;
            const terrain_resource *found = standing[at].terrain;
            if (!around[direction].terrain || found->edges->number == kept[direction].number)
                around[direction] = make_meeting(found, standing[at].transform.m[13] - standing[i].transform.m[13]);
        }
    }
}

// Finds terrain's neighbours, and works out its edges anew where one of them is another.
static void find_neighbours_of_terrain(const terrain_resource *terrain, const terrain_standing *standing,
                                       uint32_t count) {
    kept_neighbour *kept = terrain->edges->neighbours;
    meeting_terrain around[around_count];
    find_around(around, terrain, standing, count);
    bool has_changed[around_count] = {}, has_any_changed = false;
    for (uint32_t i = 0; i < around_count; i++) {
        if (i == itself) continue;
        const kept_neighbour now = {around[i].terrain ? around[i].terrain->edges->number : 0, around[i].rise};
        has_changed[i] = now.number && (now.number != kept[i].number || now.rise != kept[i].rise);
        has_any_changed |= has_changed[i];
        kept[i] = now;
    }
    if (has_any_changed) work_out_edges(around, has_changed);
}

// Warns, once for each terrain, of those that are not of the size and the step most of them have, or are turned or
// scaled.
static void warn_of_unlike(const terrain_standing *standing, uint32_t count) {
    const terrain_resource *usual = nullptr;
    uint32_t most = 0;
    for (uint32_t i = 0; i < count && most <= count / 2; i++) {
        uint32_t alike = 0;
        for (uint32_t at = 0; at < count; at++) alike += is_of_same_size(standing[i].terrain, standing[at].terrain);
        if (alike > most) most = alike, usual = standing[i].terrain;
    }
    for (uint32_t i = 0; i < count; i++) {
        const terrain_resource *terrain = standing[i].terrain;
        const bool is_other_size = !is_of_same_size(terrain, usual), is_turned = !is_move_alone(&standing[i].transform);
        if (terrain->edges->is_warned_of || !(is_other_size || is_turned)) continue;
        terrain->edges->is_warned_of = true;
        char name[256], size[160] = "";
        terrain_write_name(standing[i].handle, name, sizeof name);
        if (is_other_size)
            snprintf(size, sizeof size, " has %" PRIu32 " squares of %g m a side, and the scene's others %" PRIu32
                                        " of %g m", terrain->squares, (double)terrain->grid_step, usual->squares,
                     (double)usual->grid_step);
        core_api->log(COG_LOG_WARN, "%s%s%s%s, so it may not meet the others", name, size,
                      is_other_size && is_turned ? ", and" : "",
                      is_turned ? " is turned or scaled" : "");
    }
}

void terrain_find_neighbours(const terrain_standing *standing, uint32_t count) {
    // architecture.md, cog's metrics
    static cog_kept_metric update_time = {"cog.terrain.update", COG_METRIC_SECONDS, false};
    const double began = metric_begin_timing(&update_time);
    warn_of_unlike(standing, count);
    for (uint32_t i = 0; i < count; i++) {
        if (!standing[i].has_changed) continue;
        standing[i].terrain->edges->is_to_find = true;
        for (uint32_t at = 0; at < count; at++)
            if (find_direction(&standing[i], &standing[at]) != itself) standing[at].terrain->edges->is_to_find = true;
    }
    for (uint32_t i = 0; i < count; i++) {
        if (!standing[i].terrain->edges->is_to_find) continue;
        standing[i].terrain->edges->is_to_find = false;
        find_neighbours_of_terrain(standing[i].terrain, standing, count);
    }
    metric_end_timing(&update_time, began);
}

// ---- after a change of heights

// Notes areas, counted from the corner of the terrain over_x and over_z terrains off, -1 to 1 each, 0 for its own,
// for terrain to follow, but for a neighbour's that count in nothing of it.
static void note_areas(terrain_resource *terrain, const terrain_area_list *areas, int32_t over_x, int32_t over_z) {
    const int32_t squares = (int32_t)terrain->squares, x = over_x * squares, z = over_z * squares;
    for (uint32_t i = 0; i < areas->count; i++) {
        terrain_grid_area area = areas->items[i];
        area = (terrain_grid_area){area.first_x + x, area.first_z + z, area.last_x + x, area.last_z + z};
        if ((!over_x && !over_z) || is_near_edge(terrain, area)) terrain_add_area(&terrain->areas_to_follow, area);
    }
}

void terrain_note_changes(const terrain_standing *changed, const terrain_area_list *areas,
                          const terrain_standing *standing, uint32_t count) {
    note_areas(changed->terrain, areas, 0, 0);
    for (uint32_t i = 0; i < count; i++) {
        if (standing[i].terrain != changed->terrain) continue;
        for (uint32_t at = 0; at < count; at++) {
            const uint32_t direction = find_direction(&standing[i], &standing[at]);
            if (direction == itself) continue;
            // The changed terrain stands on the other side of the one beside it.
            note_areas(standing[at].terrain, areas, 1 - (int32_t)(direction % 3), 1 - (int32_t)(direction / 3));
        }
    }
}

void terrain_follow_on_edges(terrain_resource *terrain, const terrain_standing *standing, uint32_t count) {
    meeting_terrain around[around_count];
    bool is_around_found = false;
    for (uint32_t i = 0; i < terrain->areas_to_follow.count; i++) {
        if (!is_near_edge(terrain, terrain->areas_to_follow.items[i])) continue;
        if (!is_around_found) find_around(around, terrain, standing, count);
        is_around_found = true;
        work_out_edges_near(around, terrain->areas_to_follow.items[i]);
    }
}
