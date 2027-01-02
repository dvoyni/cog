// The simpler levels that cog makes of a mesh (gltf/mesh_levels.h; architecture.md, Models, Levels in a file, and those
// cog makes): which a round, textured mesh gets, how far off they are, its buffers and their order; its seams, a shut
// mouth's among them; what gets none, and quickly; what each setting changes, and which are refused; what is weighed
// beside the shape; a straight arm's, bent by its joints, and a flat sheet's, waved by its targets. Then, in a child on
// headless, the list that cog_mesh_lods_make gives of them, by what a view draws at each size, one of the mesh alone,
// one refused, and its meshes gone with it.

#include "gltf/mesh_levels.h"
#include "cog.h"
#include "cog/test.h"
#include "run.h"
#include "scene/entities.h"
#include "test.h"

#include <math.h>
#include <string.h>

typedef struct vertex {
    cog_vec3 position, normal;
    float uv[2];
    uint8_t color[4];
} vertex;

static const cog_mesh_layout full_layout = {{
    COG_GFX_VERTEX_FLOAT32X3, COG_GFX_VERTEX_FLOAT32X3, COG_GFX_VERTEX_FLOAT32X2, COG_GFX_VERTEX_NONE,
    COG_GFX_VERTEX_UNORM8X4,
}};

// The mesh that each test makes anew.
static vertex vertices[1024];
static uint32_t indices[50400];
static uint32_t vertex_count, index_count;

// A grid of columns by rows squares, two triangles each, of (columns + 1) * (rows + 1) vertices at 1 from each other in
// z 0, its normals towards +Z and its colours black.
static void make_grid(uint32_t columns, uint32_t rows) {
    vertex_count = index_count = 0;
    for (uint32_t row = 0; row <= rows; row++)
        for (uint32_t column = 0; column <= columns; column++)
            vertices[vertex_count++] = (vertex){.position = {(float)column, (float)row, 0},
                                                .normal = {0, 0, 1},
                                                .uv = {(float)column / (float)columns, (float)row / (float)rows},
                                                .color = {0, 0, 0, 255}};
    for (uint32_t row = 0; row < rows; row++)
        for (uint32_t column = 0; column < columns; column++) {
            const uint32_t a = row * (columns + 1) + column, b = a + columns + 1;
            const uint32_t square[6] = {a, a + 1, b + 1, a, b + 1, b};
            memcpy(indices + index_count, square, sizeof square);
            index_count += 6;
        }
}

enum { SEGMENTS = 32, RINGS = 24 };
constexpr float pi = 3.14159265f;

// A ball of radius 1, whose image goes around it once: its first and last column of vertices stand at one place.
static void make_ball(void) {
    make_grid(SEGMENTS, RINGS);
    for (uint32_t i = 0; i < vertex_count; i++) {
        vertex *v = &vertices[i];
        const float turn = (float)(i % (SEGMENTS + 1) % SEGMENTS) * (2 * pi / SEGMENTS);
        const float down = (float)(i / (SEGMENTS + 1)) * (pi / RINGS);
        v->position = v->normal = (cog_vec3){sinf(down) * cosf(turn), cosf(down), sinf(down) * sinf(turn)};
    }
}

static bool make_levels_by(const cog_mesh_lods_settings *settings, gltf_mesh_levels *levels) {
    return gltf_mesh_levels_make(full_layout, (cog_bytes){vertices, vertex_count * sizeof *vertices},
                                 (cog_bytes){indices, index_count * sizeof *indices}, nullptr, 0, false, settings,
                                 levels);
}

static bool make_levels(gltf_mesh_levels *levels) {
    return make_levels_by(&gltf_default_mesh_lods_settings, levels);
}

// How many triangles each level has, the mesh's own first, 0 past the last.
typedef struct triangle_counts {
    uint32_t of[GLTF_MESH_MAX_LEVELS];
} triangle_counts;

static triangle_counts count_triangles_by(const cog_mesh_lods_settings *settings) {
    gltf_mesh_levels levels;
    triangle_counts counts = {{index_count / 3}};
    if (!make_levels_by(settings, &levels)) return counts;
    for (uint32_t i = 0; i < levels.count; i++) counts.of[i] = levels.parts[i].index_count / 3;
    gltf_mesh_levels_free(&levels);
    return counts;
}

static triangle_counts count_triangles(void) {
    return count_triangles_by(&gltf_default_mesh_lods_settings);
}

// How many vertices a GPU that keeps the last 16 works out for a triangle of a part.
static float count_vertex_runs(const uint32_t *part, uint32_t count) {
    uint32_t kept[16], run_count = 0;
    memset(kept, 0xff, sizeof kept);
    for (uint32_t i = 0; i < count; i++) {
        bool is_kept = false;
        for (int k = 0; k < 16; k++) is_kept = is_kept || kept[k] == part[i];
        if (!is_kept) kept[run_count++ % 16] = part[i];
    }
    return (float)run_count / ((float)count / 3);
}

// Whether v is one of the mesh's own, in every byte.
static bool is_of_mesh(const vertex *v) {
    for (uint32_t i = 0; i < vertex_count; i++)
        if (memcmp(v, &vertices[i], sizeof *v) == 0) return true;
    return false;
}

TEST(a_ball_gets_simpler_levels_as_far_off_as_their_sizes_say_over_one_copy_of_its_vertices) {
    make_ball();
    gltf_mesh_levels levels;
    CHECK(make_levels(&levels));
    CHECK(levels.count >= 4);
    const vertex *shared = levels.vertices.ptr;
    const uint32_t *shared_indices = levels.indices.ptr;

    // The mesh itself is as it was given.
    CHECK_EQ_UINT(0, levels.parts[0].first_vertex);
    CHECK_EQ_UINT(vertex_count, levels.parts[0].vertex_count);
    CHECK_EQ_UINT(0, levels.parts[0].first_index);
    CHECK_EQ_UINT(index_count, levels.parts[0].index_count);
    CHECK(memcmp(shared, vertices, vertex_count * sizeof *vertices) == 0);
    CHECK(memcmp(shared_indices, indices, index_count * sizeof *indices) == 0);
    // Then the copy, of no more than the fullest of the others uses, none of it moved.
    CHECK_EQ_UINT((vertex_count + levels.parts[1].vertex_count) * sizeof *vertices, levels.vertices.size);
    for (uint32_t i = 0; i < levels.parts[1].vertex_count; i++) CHECK(is_of_mesh(&shared[vertex_count + i]));

    const float diagonal = sqrtf(12);
    static const float sizes[] = {200, 100, 50, 20, 10};
    uint32_t size = 0;
    for (uint32_t level = 1; level < levels.count; level++) {
        const scene_shared_mesh *part = &levels.parts[level], *before = &levels.parts[level - 1];
        while (size < 5 && fabsf(sizes[size] - levels.pixels[level]) > 0.01f) size++;
        CHECK(size < 5);
        CHECK(part->index_count <= 0.6f * (float)before->index_count);
        CHECK_EQ_UINT(vertex_count, part->first_vertex);
        if (level > 1) CHECK(part->vertex_count < before->vertex_count); // the simplest's come first
        const uint32_t *triangles = shared_indices + part->first_index;
        CHECK(count_vertex_runs(triangles, part->index_count) < 0.9f);
        for (uint32_t i = 0; i < part->index_count; i += 3) {
            const vertex *a = &shared[triangles[i]], *b = &shared[triangles[i + 1]], *c = &shared[triangles[i + 2]];
            CHECK(triangles[i] - vertex_count < part->vertex_count);
            const cog_vec3 sum = cog_vec3_add(cog_vec3_add(a->position, b->position), c->position);
            CHECK((1 - cog_vec3_length(sum) / 3) * levels.pixels[level] / diagonal < 2); // pixels, at its size
        }
    }
    gltf_mesh_levels_free(&levels);
}

TEST(no_triangle_crosses_a_seam_between_uvs_where_several_meet) {
    // A flat mesh of four quarters, each with a piece of the image of its own, 2 from the others'. Where the quarters
    // touch, each has vertices of its own.
    enum { SIDE = 12, HALF = SIDE / 2 };
    make_grid(SIDE - 1, SIDE - 1);
    for (uint32_t i = 0; i < vertex_count; i++) {
        const uint32_t column = i % SIDE, row = i / SIDE, right = column / HALF, upper = row / HALF;
        vertices[i].position = (cog_vec3){(float)(column - right), (float)(row - upper), 0};
        vertices[i].uv[0] = (float)(right + 2 * upper) * 2 + (float)(column % HALF) / HALF;
        vertices[i].uv[1] = (float)(row % HALF) / HALF;
    }
    uint32_t kept_count = 0; // without the squares between the quarters, which have no area
    for (uint32_t i = 0; i < index_count; i += 6) {
        if (indices[i] % SIDE == HALF - 1 || indices[i] / SIDE == HALF - 1) continue;
        memmove(indices + kept_count, indices + i, 6 * sizeof *indices);
        kept_count += 6;
    }
    index_count = kept_count;

    gltf_mesh_levels levels;
    CHECK(make_levels(&levels));
    const vertex *shared = levels.vertices.ptr;
    const uint32_t *level = (const uint32_t *)levels.indices.ptr + levels.parts[1].first_index;
    CHECK_EQ_UINT(8 * 3, levels.parts[1].index_count); // two a quarter
    for (uint32_t i = 0; i < levels.parts[1].index_count; i += 3) {
        const float a = shared[level[i]].uv[0], b = shared[level[i + 1]].uv[0], c = shared[level[i + 2]].uv[0];
        CHECK(fmaxf(a, fmaxf(b, c)) - fminf(a, fminf(b, c)) < 1);
    }
    gltf_mesh_levels_free(&levels);
}

TEST(a_shut_mouth_that_a_target_opens_has_no_triangle_across_it_at_any_level) {
    // A flat mesh of two halves that meet in the middle row, where each has vertices of its own, the same in every byte
    // as the other's. A target opens the middle of it.
    enum { SIDE = 12, HALF = SIDE / 2 };
    make_grid(SIDE - 1, SIDE - 1);
    static cog_vec3 moved[SIDE * SIDE];
    memset(moved, 0, sizeof moved);
    for (uint32_t i = 0; i < vertex_count; i++) {
        const uint32_t column = i % SIDE, row = i / SIDE;
        vertices[i].position.y = (float)(row - row / HALF);
        vertices[i].uv[0] = vertices[i].uv[1] = 0;
        if (row == HALF && column > 2 && column < SIDE - 3) moved[i].y = 1;
    }
    uint32_t kept_count = 0; // without the squares between the halves
    for (uint32_t i = 0; i < index_count; i += 6) {
        if (indices[i] / SIDE == HALF - 1) continue;
        memmove(indices + kept_count, indices + i, 6 * sizeof *indices);
        kept_count += 6;
    }
    index_count = kept_count;

    const cog_morph_target opened = {.positions = COG_BYTES(moved)};
    gltf_mesh_levels levels;
    CHECK(gltf_mesh_levels_make(full_layout, (cog_bytes){vertices, vertex_count * sizeof *vertices},
                                (cog_bytes){indices, index_count * sizeof *indices}, &opened, 1, false,
                                &gltf_default_mesh_lods_settings, &levels));
    for (uint32_t level = 1; level < levels.count; level++) {
        const scene_shared_mesh *part = &levels.parts[level];
        const uint32_t *triangles = (const uint32_t *)levels.indices.ptr + part->first_index;
        uint32_t lip_count = 0;
        for (uint32_t i = 0; i < part->index_count; i += 3) {
            bool is_upper = false, is_lower = false;
            for (uint32_t c = 0; c < 3; c++) {
                const uint32_t source = levels.sources[triangles[i + c] - vertex_count];
                lip_count += moved[source].y > 0;
                // Beside the mouth one vertex may be both halves'.
                const uint32_t row = source / SIDE;
                if ((row == HALF || row == HALF - 1) && moved[HALF * SIDE + source % SIDE].y == 0) continue;
                is_upper |= row >= HALF;
                is_lower |= row < HALF;
            }
            CHECK(!is_upper || !is_lower);
        }
        CHECK(level > 1 || lip_count > 0);
    }
    gltf_mesh_levels_free(&levels);
}

TEST(from_100_triangles_a_flat_mesh_gets_one_level_and_no_second_that_saves_nothing) {
    make_grid(10, 5);
    triangle_counts counts = count_triangles();
    CHECK_EQ_UINT(100, counts.of[0]);
    CHECK_EQ_UINT(2, counts.of[1]);
    CHECK_EQ_UINT(0, counts.of[2]);
    index_count -= 3;
    counts = count_triangles();
    CHECK_EQ_UINT(99, counts.of[0]);
    CHECK_EQ_UINT(0, counts.of[1]);
}

TEST(a_mesh_has_as_many_levels_as_errors_at_most_each_from_1_over_its_own) {
    make_ball();
    cog_mesh_lods_settings settings = gltf_default_mesh_lods_settings;
    settings.error_count = 2;
    settings.errors[0] = 0.004f;
    settings.errors[1] = 0.04f;
    gltf_mesh_levels levels;
    CHECK(make_levels_by(&settings, &levels));
    CHECK_EQ_UINT(3, levels.count);
    CHECK_EQ_FLOAT(250, levels.pixels[1], 0.01f);
    CHECK_EQ_FLOAT(25, levels.pixels[2], 0.01f);
    gltf_mesh_levels_free(&levels);

    // None is skipped, so together they take far more than the mesh does.
    settings = (cog_mesh_lods_settings){.errors = {0.0001f, 0.0002f, 0.0003f, 0.0004f, 0.0005f, 0.01f, 0.05f},
                                        .error_count = 7, .most_triangles_kept = 1};
    CHECK(make_levels_by(&settings, &levels));
    CHECK_EQ_UINT(8, levels.count);
    CHECK(levels.indices.size > 4 * index_count * sizeof *indices);
    CHECK_EQ_FLOAT(20, levels.pixels[7], 0.01f);
    gltf_mesh_levels_free(&levels);
}

TEST(a_mesh_gets_levels_from_the_fewest_triangles_set) {
    make_grid(10, 5);
    cog_mesh_lods_settings settings = gltf_default_mesh_lods_settings;
    settings.least_triangles = 101;
    CHECK_EQ_UINT(0, count_triangles_by(&settings).of[1]);
    make_grid(2, 1);
    settings.least_triangles = 4;
    CHECK_EQ_UINT(2, count_triangles_by(&settings).of[1]);
}

TEST(a_level_is_skipped_by_the_part_of_the_last_ones_triangles_set) {
    make_ball();
    const triangle_counts usual = count_triangles();
    cog_mesh_lods_settings settings = gltf_default_mesh_lods_settings;
    settings.most_triangles_kept = 0.2f;
    const triangle_counts fewer = count_triangles_by(&settings);
    CHECK(usual.of[1] > usual.of[0] / 5);
    CHECK(fewer.of[1] > 0);
    for (uint32_t i = 1; i < GLTF_MESH_MAX_LEVELS && fewer.of[i]; i++) CHECK(fewer.of[i] <= fewer.of[i - 1] / 5);
}

// A trunk, which alone would be simpler, and leaves, together two fifths of its area, each too thin for a level.
static void make_tree(void) {
    make_grid(5, 5);
    for (uint32_t i = 0; i < 240; i++) {
        const float x = 6 + (float)(i % 20) * 0.7f, y = (float)(i / 20) * 1.6f;
        const cog_vec3 corners[3] = {{x, y, 0}, {x + 0.1f, y, 0}, {x, y + 1.5f, 0}};
        for (uint32_t c = 0; c < 3; c++) {
            vertices[vertex_count] = (vertex){.position = corners[c], .normal = {0, 0, 1}};
            indices[index_count++] = vertex_count++;
        }
    }
}

TEST(a_tree_that_would_go_bald_keeps_its_full_mesh_unless_so_little_area_may_be_kept) {
    make_tree();
    gltf_mesh_levels levels;
    CHECK(!make_levels(&levels));
    CHECK(levels.has_lost_area);
    cog_mesh_lods_settings settings = gltf_default_mesh_lods_settings;
    settings.least_area_kept = 0.5f;
    CHECK(make_levels_by(&settings, &levels));
    CHECK(!levels.has_lost_area);
    gltf_mesh_levels_free(&levels);
}

TEST(thousands_of_triangles_at_one_place_get_no_levels_which_would_take_too_long) {
    // Pages around a spine that they share: 16 800 triangles, and then half of them.
    enum { PAGES = 840, TURNS = 20 };
    vertex_count = index_count = 0;
    vertices[vertex_count++] = (vertex){.normal = {0, 0, 1}};
    for (uint32_t i = 0; i < PAGES; i++) {
        const float turn = (float)i * (2 * pi / PAGES);
        vertices[vertex_count++] = (vertex){.position = {cosf(turn), sinf(turn), 0}, .normal = {0, 0, 1}};
    }
    for (uint32_t i = 0; i < PAGES * TURNS; i++) {
        const uint32_t triangle[3] = {0, 1 + i % PAGES, 1 + (i + 1) % PAGES};
        memcpy(indices + index_count, triangle, sizeof triangle);
        index_count += 3;
    }
    gltf_mesh_levels levels;
    CHECK(!make_levels(&levels));
    index_count /= 2;
    CHECK(make_levels(&levels));
    gltf_mesh_levels_free(&levels);
}

TEST(normals_and_colours_keep_triangles_that_the_shape_alone_would_lose) {
    // A flat mesh whose middle column differs in its normals, or its colours, seen or seen through.
    enum { NORMALS, COLORS, CLEAR_COLORS, CASE_COUNT };
    uint32_t counts[CASE_COUNT];
    for (int i = 0; i < CASE_COUNT; i++) {
        make_grid(10, 10);
        for (uint32_t v = 5; v < vertex_count; v += 11) {
            if (i == NORMALS) vertices[v].normal = (cog_vec3){0.8f, 0, 0.6f};
            else memcpy(vertices[v].color, (const uint8_t[4]){255, 255, 255, i == COLORS ? 255 : 0}, 4);
        }
        counts[i] = count_triangles().of[1];
    }
    CHECK(counts[NORMALS] > 2);
    CHECK(counts[COLORS] > 2);
    CHECK_EQ_UINT(2, counts[CLEAR_COLORS]);
}

TEST(a_mesh_with_no_indices_is_joined_first_and_one_with_a_position_that_is_no_number_gets_no_levels) {
    make_grid(10, 10);
    static vertex corners[600];
    for (uint32_t i = 0; i < index_count; i++) corners[i] = vertices[indices[i]];
    gltf_mesh_levels levels;
    CHECK(gltf_mesh_levels_make(full_layout, COG_BYTES(corners), (cog_bytes){}, nullptr, 0, false,
                                &gltf_default_mesh_lods_settings, &levels));
    CHECK_EQ_UINT(600, levels.parts[0].index_count);
    const uint32_t *all = levels.indices.ptr;
    for (uint32_t i = 0; i < 600; i++) CHECK_EQ_UINT(i, all[i]);
    CHECK(levels.parts[1].index_count < 60);
    const vertex *copy = (const vertex *)levels.vertices.ptr + 600;
    for (uint32_t i = 0; i < levels.parts[1].vertex_count; i++)
        for (uint32_t k = 0; k < i; k++) CHECK(memcmp(&copy[i], &copy[k], sizeof *copy) != 0);
    gltf_mesh_levels_free(&levels);

    corners[7].normal.x = NAN; // as an exporter writes for a triangle of no area
    CHECK(gltf_mesh_levels_make(full_layout, COG_BYTES(corners), (cog_bytes){}, nullptr, 0, false,
                                &gltf_default_mesh_lods_settings, &levels));
    gltf_mesh_levels_free(&levels);
    corners[7].position.x = NAN;
    CHECK(!gltf_mesh_levels_make(full_layout, COG_BYTES(corners), (cog_bytes){}, nullptr, 0, false,
                                &gltf_default_mesh_lods_settings, &levels));
}

// ---- what joints bend

typedef struct arm_vertex {
    cog_vec3 position;
    uint8_t joints[4], weights[4];
} arm_vertex;

static const cog_mesh_layout arm_layout = {{COG_GFX_VERTEX_FLOAT32X3, COG_GFX_VERTEX_NONE, COG_GFX_VERTEX_NONE,
                                            COG_GFX_VERTEX_NONE, COG_GFX_VERTEX_NONE, COG_GFX_VERTEX_UINT8X4,
                                            COG_GFX_VERTEX_UNORM8X4}};

// Where a vertex stands once the arm's joint 3, at the origin, is turned.
static cog_vec3 bend(const arm_vertex *v, cog_quat turn) {
    cog_vec3 bent = {};
    for (int i = 0; i < 4; i++) {
        const cog_vec3 place = v->joints[i] == 3 ? cog_quat_rotate(turn, v->position) : v->position;
        bent = cog_vec3_add(bent, cog_vec3_scale(place, (float)v->weights[i] / 255));
    }
    return bent;
}

static float measure_to_segment(cog_vec3 p, cog_vec3 a, cog_vec3 b) {
    const cog_vec3 along = cog_vec3_sub(b, a), from = cog_vec3_sub(p, a);
    const float length = cog_vec3_dot(along, along);
    const float at = length > 0 ? cog_clamp(cog_vec3_dot(from, along) / length, 0, 1) : 0;
    return cog_vec3_length(cog_vec3_sub(from, cog_vec3_scale(along, at)));
}

static float measure_to_triangle(cog_vec3 p, const cog_vec3 corners[3]) {
    const cog_vec3 normal = cog_vec3_cross(cog_vec3_sub(corners[1], corners[0]), cog_vec3_sub(corners[2], corners[0]));
    const float area = cog_vec3_length(normal);
    float nearest = INFINITY;
    bool is_over = area > 0;
    for (int i = 0; i < 3; i++) {
        const cog_vec3 a = corners[i], b = corners[(i + 1) % 3];
        nearest = fminf(nearest, measure_to_segment(p, a, b));
        is_over = is_over && cog_vec3_dot(cog_vec3_cross(cog_vec3_sub(b, a), cog_vec3_sub(p, a)), normal) >= 0;
    }
    return is_over ? fabsf(cog_vec3_dot(cog_vec3_sub(p, corners[0]), normal)) / area : nearest;
}

// How far the farthest of the mesh's own vertices is from a level's triangles, in pixels at the level's size. places
// has the mesh's own, then those that its levels share.
static float measure_farthest(const gltf_mesh_levels *levels, uint32_t level, const cog_vec3 *places, float diagonal) {
    const uint32_t *triangles = (const uint32_t *)levels->indices.ptr + levels->parts[level].first_index;
    float farthest = 0;
    for (uint32_t i = 0; i < vertex_count; i++) {
        float nearest = INFINITY;
        for (uint32_t k = 0; k < levels->parts[level].index_count; k += 3) {
            const cog_vec3 corners[3] = {places[triangles[k]], places[triangles[k + 1]], places[triangles[k + 2]]};
            nearest = fminf(nearest, measure_to_triangle(places[i], corners));
        }
        farthest = fmaxf(farthest, nearest);
    }
    return farthest * levels->pixels[level] / diagonal;
}

TEST(a_straight_arms_levels_bend_at_its_elbow_as_far_off_as_their_sizes_say) {
    // A tube along x from -6 to 6, its rings needless while it is straight. It follows joint 1 on the left, 3 on the
    // right and both around the middle.
    enum { AROUND = 16, ALONG = 48 };
    make_grid(AROUND, ALONG);
    static arm_vertex arm[(AROUND + 1) * (ALONG + 1)];
    for (uint32_t i = 0; i < vertex_count; i++) {
        const float turn = (float)(i % (AROUND + 1) % AROUND) * (2 * pi / AROUND);
        const float x = (float)(i / (AROUND + 1)) / ALONG * 12 - 6;
        const float over = cog_clamp(x / 4 + 0.5f, 0, 1);
        const uint8_t right = (uint8_t)(255 * over * over * (3 - 2 * over));
        arm[i] = (arm_vertex){{x, cosf(turn), sinf(turn)}, {1, 3}, {(uint8_t)(255 - right), right}};
    }
    gltf_mesh_levels levels;
    CHECK(gltf_mesh_levels_make(arm_layout, (cog_bytes){arm, sizeof arm},
                                (cog_bytes){indices, index_count * sizeof *indices}, nullptr, 0, false,
                                &gltf_default_mesh_lods_settings, &levels));
    CHECK(levels.count >= 3);
    const cog_quat bent = cog_quat_from_axis_angle((cog_vec3){0, 0, 1}, 0.5f); // radians
    static cog_vec3 shared[2 * sizeof arm / sizeof *arm]; // the full mesh's vertices, then its levels', bent
    const uint32_t shared_count = (uint32_t)(levels.vertices.size / sizeof *arm);
    CHECK(shared_count <= sizeof shared / sizeof *shared);
    for (uint32_t i = 0; i < shared_count; i++) shared[i] = bend(&((const arm_vertex *)levels.vertices.ptr)[i], bent);
    const float diagonal = sqrtf(12 * 12 + 2 * 2 + 2 * 2);
    for (uint32_t level = 1; level < levels.count; level++)
        CHECK(measure_farthest(&levels, level, shared, diagonal) < 2); // pixels
    gltf_mesh_levels_free(&levels);
}

TEST(a_flat_sheets_levels_keep_the_waves_of_its_targets_even_of_two_that_undo_each_other) {
    enum { SIDE = 24 };
    make_grid(SIDE, SIDE);
    static cog_vec3 raised[(SIDE + 1) * (SIDE + 1)], lowered[(SIDE + 1) * (SIDE + 1)];
    for (uint32_t i = 0; i < vertex_count; i++) {
        raised[i] = (cog_vec3){0, 0, 2 * sinf(vertices[i].position.x * (4 * pi / SIDE))};
        lowered[i] = cog_vec3_scale(raised[i], -1);
    }
    const cog_morph_target targets[] = {{.positions = COG_BYTES(raised)}, {.positions = COG_BYTES(lowered)}};
    gltf_mesh_levels levels;
    CHECK(gltf_mesh_levels_make(full_layout, (cog_bytes){vertices, vertex_count * sizeof *vertices},
                                (cog_bytes){indices, index_count * sizeof *indices}, targets, 2, false,
                                &gltf_default_mesh_lods_settings, &levels));
    static cog_vec3 waved[2 * sizeof raised / sizeof *raised]; // the sheet's vertices, then its levels', raised
    const uint32_t shared_count = (uint32_t)(levels.vertices.size / sizeof *vertices);
    CHECK(shared_count <= sizeof waved / sizeof *waved);
    for (uint32_t i = 0; i < shared_count; i++) {
        const uint32_t source = i < vertex_count ? i : levels.sources[i - vertex_count];
        waved[i] = cog_vec3_add(vertices[source].position, raised[source]);
    }
    for (uint32_t level = 1; level < levels.count; level++)
        CHECK(measure_farthest(&levels, level, waved, SIDE * sqrtf(2)) < 2); // pixels
    gltf_mesh_levels_free(&levels);
}

// ---- the list, through scene's api

static cog_mesh_lods make_lods_by(const cog_mesh_lods_settings *settings) {
    return cog_mesh_lods_make(core_api->new_resource_id(), full_layout,
                              (cog_bytes){vertices, vertex_count * sizeof *vertices},
                              (cog_bytes){indices, index_count * sizeof *indices}, settings);
}

static cog_mesh_lods make_lods(void) {
    return make_lods_by(nullptr);
}

TEST(a_mesh_that_gets_no_levels_is_a_list_of_one_and_what_is_no_mesh_is_refused) {
    make_grid(2, 2);
    const cog_mesh_lods one = make_lods();
    CHECK_EQ_UINT(1, scene_api->mesh_lods_get_count(one));
    scene_api->mesh_lods_destroy(one);

    make_grid(10, 10);
    indices[9] = vertex_count;
    EXPECT_ERROR("scene_api->mesh_create: indices[9] is 121, past the 121 vertices");
    CHECK_EQ_UINT(0, make_lods().id);
}

TEST(no_errors_make_a_list_of_the_mesh_alone) {
    make_grid(10, 10);
    cog_mesh_lods_settings settings = gltf_default_mesh_lods_settings;
    settings.error_count = 0;
    const cog_mesh_lods alone = make_lods_by(&settings);
    CHECK_EQ_UINT(1, scene_api->mesh_lods_get_count(alone));
    scene_api->mesh_lods_destroy(alone);
}

static void check_refused(cog_mesh_lods_settings settings, const char *error) {
    EXPECT_ERROR(error);
    CHECK_EQ_UINT(0, make_lods_by(&settings).id);
    CHECK_EQ_STR(error, core_api->get_last_error());
}

TEST(settings_out_of_their_range_are_refused_but_not_the_errors_past_their_count) {
    make_grid(10, 10);
    check_refused((cog_mesh_lods_settings){.error_count = 8},
                  "cog_mesh_lods_make: settings->error_count is 8, not from 0 to 7");
    check_refused((cog_mesh_lods_settings){.error_count = 1},
                  "cog_mesh_lods_make: settings->errors[0] is 0, not above 0 and below 1");
    check_refused((cog_mesh_lods_settings){.errors = {0.5f, 1}, .error_count = 2},
                  "cog_mesh_lods_make: settings->errors[1] is 1, not above 0 and below 1");
    check_refused((cog_mesh_lods_settings){.errors = {0.01f, 0.02f, 0.02f}, .error_count = 3},
                  "cog_mesh_lods_make: settings->errors[2] is 0.02, not above 0.02, the one before it");
    check_refused((cog_mesh_lods_settings){.most_triangles_kept = 1.5f},
                  "cog_mesh_lods_make: settings->most_triangles_kept is 1.5, not from 0 to 1");
    check_refused((cog_mesh_lods_settings){.least_area_kept = -1},
                  "cog_mesh_lods_make: settings->least_area_kept is -1, not from 0 to 1");
    cog_mesh_lods_settings unread = {.errors = {0.01f, NAN}, .error_count = 2, .most_triangles_kept = 1};
    EXPECT_ERROR("cog_mesh_lods_make: settings->errors[1] is ");
    CHECK_EQ_UINT(0, make_lods_by(&unread).id);
    unread.error_count = 1;
    const cog_mesh_lods lods = make_lods_by(&unread);
    CHECK_EQ_UINT(2, scene_api->mesh_lods_get_count(lods));
    scene_api->mesh_lods_destroy(lods);
}

static cog_mesh drawn; // by the last view: 0 = nothing

static void keep_drawn(void *, void *data) {
    const cog_scene_draw_data *draw = data;
    drawn = draw->entity_count ? draw->meshes[0] : (cog_mesh){};
}

static cog_scene scene;

static void draw_scene(void *, cog_gfx_texture target) {
    scene_api->update(scene);
    scene_api->render_forward(scene, target);
}

static void draw_ball(void) {
    make_ball();
    gltf_mesh_levels levels;
    const cog_mesh_lods lods = make_lods();
    CHECK(make_levels(&levels));
    const uint32_t level_count = levels.count;
    float sizes[GLTF_MESH_MAX_LEVELS];
    memcpy(sizes, levels.pixels, sizeof sizes);
    gltf_mesh_levels_free(&levels);
    CHECK_EQ_UINT(level_count, scene_api->mesh_lods_get_count(lods));

    const cog_world world = ecs_api->world_create();
    scene = scene_api->create(world);
    cog_transform transform = {.rotation = cog_quat_identity(), .scale = {1, 1, 1}};
    entity_in(world, (const cog_component[]){scene_api->transform_component(), scene_api->camera_component()},
              (const void *const[]){&transform, &(cog_camera){.projection = COG_CAMERA_ORTHOGRAPHIC}}, 2);
    const cog_entity ball =
        entity_in(world, (const cog_component[]){scene_api->transform_component(), scene_api->mesh_lods_component()},
                  (const void *const[]){&transform, &lods}, 2);
    platform_api->on_render(draw_scene, nullptr);
    CHECK(platform_api->test_step()); // the meshes are ready

    // A metre is a pixel: just above each level's size, then well below it.
    cog_mesh before = {};
    for (uint32_t level = 1; level < level_count; level++) {
        cog_mesh seen[2];
        for (int i = 0; i < 2; i++) {
            const float scale = sizes[level] * (i ? 0.7f : 1.01f) / sqrtf(12);
            transform_of(world, ball)->scale = (cog_vec3){scale, scale, scale};
            CHECK(platform_api->test_step());
            seen[i] = drawn;
        }
        CHECK(seen[0].id && seen[1].id && seen[0].id != seen[1].id);
        if (level > 1) CHECK_EQ_UINT(before.id, seen[0].id);
        before = seen[1];
    }

    destroy_entity(world, ball);
    scene_api->mesh_lods_destroy(lods);
    CHECK(platform_api->test_step() && platform_api->test_step());
    scene_api->mesh_get_bounds(before); // logs: the mesh went with the list
}

static int run_drawing(void *) {
    draw_ball();
    return 0;
}

TEST_CHILD(draws_a_ball) {
    test_register_headless();
    cog_hook_subscribe(COG_SCENE_DRAW_HOOK, keep_drawn, nullptr);
    test_get_apis();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .size = {640, 200}}, run_drawing, nullptr));
}

TEST(each_level_made_is_drawn_from_its_size_down_and_goes_with_its_list) {
    struct test_child child;
    SPAWN(draws_a_ball, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK(strstr(child.output, "ERROR: scene_api->mesh_get_bounds: resource 0x"));
}
