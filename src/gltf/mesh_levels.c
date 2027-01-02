// Which simpler levels of a mesh cog makes, by what settings, whose defaults and ranges are here, and the one sorted
// copy of the vertices they use (mesh_levels.h). meshopt.c simplifies and sorts.

#include "gltf/mesh_levels.h"

#include "core/api.h"
#include "gltf/gltf.h"
#include "scene/vertex_format.h"

#include <float.h>
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

enum { MAX_ERRORS = sizeof((cog_mesh_lods_settings){}).errors / sizeof(float) };
static_assert(MAX_ERRORS == GLTF_MESH_MAX_LEVELS - 1);

const cog_mesh_lods_settings gltf_default_mesh_lods_settings = {
    .errors = {0.005f, 0.01f, 0.02f, 0.05f, 0.1f},
    .error_count = 5,
    .least_triangles = 100,
    .most_triangles_kept = 0.6f, // one with more saves too little
    .least_area_kept = 0.8f,     // one with less has lost leaves, hair or ropes
};

// Whether value, a part of a whole, is from 0 to 1: otherwise false, with that in problem.
static bool check_part(const char *name, float value, char *problem) {
    if (value >= 0 && value <= 1) return true;
    snprintf(problem, GLTF_PROBLEM_SIZE, "%s is %g, not from 0 to 1", name, (double)value);
    return false;
}

bool gltf_check_mesh_lods_settings(const cog_mesh_lods_settings *settings, char *problem) {
    if (settings->error_count > MAX_ERRORS) {
        snprintf(problem, GLTF_PROBLEM_SIZE, "error_count is %" PRIu32 ", not from 0 to %d", settings->error_count,
                 MAX_ERRORS);
        return false;
    }
    for (uint32_t i = 0; i < settings->error_count; i++) {
        const float error = settings->errors[i];
        if (!(error >= FLT_MIN && error < 1)) { // 1 over a smaller one is no size
            snprintf(problem, GLTF_PROBLEM_SIZE, "errors[%" PRIu32 "] is %g, not above 0 and below 1", i,
                     (double)error);
            return false;
        }
        if (i && error <= settings->errors[i - 1]) {
            snprintf(problem, GLTF_PROBLEM_SIZE, "errors[%" PRIu32 "] is %g, not above %g, the one before it", i,
                     (double)error, (double)settings->errors[i - 1]);
            return false;
        }
    }
    return check_part("most_triangles_kept", settings->most_triangles_kept, problem) &&
           check_part("least_area_kept", settings->least_area_kept, problem);
}

bool gltf_read_mesh_lods_settings(const char *call, const cog_mesh_lods_settings *given,
                                  cog_mesh_lods_settings *settings) {
    *settings = given ? *given : gltf_default_mesh_lods_settings;
    char problem[GLTF_PROBLEM_SIZE];
    if (gltf_check_mesh_lods_settings(settings, problem)) return true;
    core_api->fail_at_call(call, "settings->%s", problem);
    return false;
}

// Where the attributes that a level is judged by lie.
enum {
    POSITION_LOCATION = 0, NORMAL_LOCATION = 1, UV_LOCATION = 2, COLOR_LOCATION = 4, JOINTS_LOCATION = 5,
    WEIGHTS_LOCATION = 6
};

// The normal's three, the colour's, its joints' middle, then how far its targets take it, in TARGET_SUM_COUNT sums.
enum {
    FIRST_JOINT_ATTRIBUTE = 6, FIRST_TARGET_ATTRIBUTE = 9, TARGET_SUM_COUNT = 2,
    ATTRIBUTE_COUNT = FIRST_TARGET_ATTRIBUTE + 3 * TARGET_SUM_COUNT
};

// A mesh as it is simplified. Its arrays are its own but for vertices and targets.
typedef struct source_mesh {
    const unsigned char *vertices;
    const cog_morph_target *targets;
    uint32_t vertex_count, index_count, target_count;
    scene_vertex_layout laid;
    uint32_t *indices; // one for each vertex where the mesh is not indexed
    cog_vec3 *positions;
    cog_box box; // of them
    float (*attributes)[ATTRIBUTE_COUNT];
    float weights[ATTRIBUTE_COUNT];
    uint8_t *locks;
    bool is_bent; // by joints
} source_mesh;

// Copies the indices of a mesh, or, where it has none, makes those that name its vertices in turn.
static void copy_indices(uint32_t *to, cog_bytes indices, uint32_t index_count) {
    if (indices.size) memcpy(to, indices.ptr, indices.size);
    else
        for (uint32_t i = 0; i < index_count; i++) to[i] = i;
}

// Reads the layout and the indices of a mesh that mesh_create takes, of least_triangles or more: false for any other.
static bool read_indices(source_mesh *mesh, const cog_mesh_layout *layout, cog_bytes vertices, cog_bytes indices,
                         uint32_t least_triangles) {
    mesh->laid = scene_lay_out_vertex(layout);
    if (layout->formats[POSITION_LOCATION] == COG_GFX_VERTEX_NONE || mesh->laid.wrong_location < 16) return false;
    if (!vertices.ptr || vertices.size % mesh->laid.stride || indices.size % 12 || (indices.size && !indices.ptr))
        return false;
    if (vertices.size > GLTF_LARGEST_BUFFER || indices.size > GLTF_LARGEST_BUFFER) return false;
    mesh->vertices = vertices.ptr;
    mesh->vertex_count = (uint32_t)(vertices.size / mesh->laid.stride);
    mesh->index_count = indices.size ? (uint32_t)(indices.size / 4) : mesh->vertex_count / 3 * 3;
    if (!mesh->index_count || mesh->index_count / 3 < least_triangles) return false;

    mesh->indices = core_api->alloc(mesh->index_count * sizeof *mesh->indices);
    copy_indices(mesh->indices, indices, mesh->index_count);
    for (uint32_t i = 0; i < mesh->index_count; i++)
        if (mesh->indices[i] >= mesh->vertex_count) return false;
    return true;
}

static bool has_change_of_each(cog_bytes changes, uint32_t vertex_count) {
    return !changes.size || (changes.ptr && changes.size == vertex_count * sizeof(cog_vec3));
}

static bool are_targets_whole(const source_mesh *mesh) {
    if (mesh->target_count && !mesh->targets) return false;
    for (uint32_t i = 0; i < mesh->target_count; i++)
        if (!has_change_of_each(mesh->targets[i].positions, mesh->vertex_count) ||
            !has_change_of_each(mesh->targets[i].normals, mesh->vertex_count))
            return false;
    return true;
}

static bool is_change_equal(cog_bytes changes, uint32_t a, uint32_t b) {
    const cog_vec3 *all = changes.ptr;
    return !changes.size || memcmp(&all[a], &all[b], sizeof *all) == 0;
}

// Whether every target takes the vertices at a and b as far.
static bool is_taken_alike(const source_mesh *mesh, uint32_t a, uint32_t b) {
    if (a == b) return true;
    for (uint32_t i = 0; i < mesh->target_count; i++)
        if (!is_change_equal(mesh->targets[i].positions, a, b)) return false;
    return true;
}

// The same, and turns their normals as far.
static bool is_moved_alike(const source_mesh *mesh, uint32_t a, uint32_t b) {
    if (a == b) return true;
    for (uint32_t i = 0; i < mesh->target_count; i++)
        if (!is_change_equal(mesh->targets[i].normals, a, b)) return false;
    return is_taken_alike(mesh, a, b);
}

// Reads the positions, and gives the diagonal of their box: INFINITY where one of them is not finite.
static float read_positions(source_mesh *mesh, const cog_mesh_layout *layout) {
    const scene_vertex_format *format = scene_get_vertex_format(layout->formats[POSITION_LOCATION]);
    mesh->positions = core_api->alloc(mesh->vertex_count * sizeof *mesh->positions);
    cog_box box = gltf_make_empty_box();
    for (uint32_t i = 0; i < mesh->vertex_count; i++) {
        const cog_vec3 p = scene_read_vec3(format, mesh->vertices + (size_t)i * mesh->laid.stride);
        mesh->positions[i] = p;
        if (!isfinite(p.x) || !isfinite(p.y) || !isfinite(p.z)) return INFINITY;
        gltf_add_to_box(&box, p);
    }
    mesh->box = box;
    return cog_vec3_length(cog_vec3_sub(box.max, box.min));
}

// The format of the attribute at location, NULL for none that a shader reads as floats.
static const scene_vertex_format *find_format(const cog_mesh_layout *layout, uint32_t location) {
    const scene_vertex_format *format = scene_get_vertex_format(layout->formats[location]);
    return format && scene_is_read_as_floats(format) ? format : nullptr;
}

static float make_finite(float value) {
    return isfinite(value) ? value : 0;
}

// Reads the normals and the colours, which are weighed beside the shape as gltfpack weighs them.
static void read_attributes(source_mesh *mesh, const cog_mesh_layout *layout) {
    constexpr float normal_weight = 0.5f, color_weight = 1;
    mesh->attributes = core_api->alloc_zero(mesh->vertex_count * sizeof *mesh->attributes);
    const scene_vertex_format *normal = find_format(layout, NORMAL_LOCATION);
    const scene_vertex_format *color = find_format(layout, COLOR_LOCATION);
    for (int c = 0; c < 3; c++) {
        mesh->weights[c] = normal ? normal_weight : 0;
        mesh->weights[3 + c] = color ? color_weight : 0;
    }
    for (uint32_t i = 0; i < mesh->vertex_count; i++) {
        const unsigned char *vertex = mesh->vertices + (size_t)i * mesh->laid.stride;
        float *attributes = mesh->attributes[i];
        for (uint32_t c = 0; normal && c < 3; c++)
            attributes[c] =
                make_finite(scene_read_component(normal, vertex + mesh->laid.offsets[NORMAL_LOCATION], c));
        if (!color) continue;
        const unsigned char *p = vertex + mesh->laid.offsets[COLOR_LOCATION];
        // What is seen through counts less.
        const float alpha = color->count == 4 ? scene_read_component(color, p, 3) : 1;
        for (uint32_t c = 0; c < 3; c++) attributes[3 + c] = make_finite(scene_read_component(color, p, c) * alpha);
    }
}

// The joints that a vertex follows, and how much it does each: 0 for none.
typedef struct followed_joints {
    uint32_t indices[4];
    float weights[4];
} followed_joints;

static followed_joints read_followed_joints(const source_mesh *mesh, const cog_mesh_layout *layout, uint32_t vertex) {
    constexpr float joint_limit = 1 << 16; // past any skin's last
    const unsigned char *at = mesh->vertices + (size_t)vertex * mesh->laid.stride;
    const scene_vertex_format *joint = scene_get_vertex_format(layout->formats[JOINTS_LOCATION]);
    const scene_vertex_format *weight = scene_get_vertex_format(layout->formats[WEIGHTS_LOCATION]);
    followed_joints followed = {};
    for (uint32_t i = 0; i < 4; i++) {
        const float index = scene_read_component(joint, at + mesh->laid.offsets[JOINTS_LOCATION], i);
        const float share = make_finite(scene_read_component(weight, at + mesh->laid.offsets[WEIGHTS_LOCATION], i));
        if (!(share > 0) || !(index >= 0 && index < joint_limit)) continue;
        followed.indices[i] = (uint32_t)index;
        followed.weights[i] = share;
    }
    return followed;
}

// What a length is multiplied by to be weighed as the shape is: that is against the largest side of its box.
static float get_attribute_scale(const source_mesh *mesh) {
    const cog_vec3 size = cog_vec3_sub(mesh->box.max, mesh->box.min);
    return 1 / fmaxf(size.x, fmaxf(size.y, size.z));
}

// Reads the middle of each vertex's joints, each by its weight. It is weighed as the shape is, so that an arm straight
// at rest keeps the rings that its elbow bends by. A mesh comes with no skin to say where a joint is, so that is the
// middle of the vertices that follow it, which bends as well.
static void read_joints(source_mesh *mesh, const cog_mesh_layout *layout) {
    const scene_vertex_format *joint = scene_get_vertex_format(layout->formats[JOINTS_LOCATION]);
    if (!joint || scene_is_read_as_floats(joint) || !find_format(layout, WEIGHTS_LOCATION)) return;
    mesh->is_bent = true;
    for (int c = 0; c < 3; c++) mesh->weights[FIRST_JOINT_ATTRIBUTE + c] = 1;

    uint32_t joint_count = 1;
    for (uint32_t i = 0; i < mesh->vertex_count; i++) {
        const followed_joints followed = read_followed_joints(mesh, layout, i);
        for (int k = 0; k < 4; k++)
            if (followed.indices[k] >= joint_count) joint_count = followed.indices[k] + 1;
    }
    // Of each, the sum of its vertices, and of their weights.
    cog_vec4 *joints = core_api->alloc_zero(joint_count * sizeof *joints);
    const cog_vec3 corner = mesh->box.min;
    const float scale = get_attribute_scale(mesh);
    for (uint32_t i = 0; i < mesh->vertex_count; i++) {
        const followed_joints followed = read_followed_joints(mesh, layout, i);
        const cog_vec3 place = cog_vec3_scale(cog_vec3_sub(mesh->positions[i], corner), scale);
        for (int k = 0; k < 4; k++) {
            cog_vec4 *sum = &joints[followed.indices[k]];
            const float weight = followed.weights[k];
            *sum = (cog_vec4){sum->x + weight * place.x, sum->y + weight * place.y, sum->z + weight * place.z,
                              sum->w + weight};
        }
    }
    for (uint32_t i = 0; i < mesh->vertex_count; i++) {
        const followed_joints followed = read_followed_joints(mesh, layout, i);
        cog_vec3 middle = {};
        float total = 0;
        for (int k = 0; k < 4; k++) {
            if (!(followed.weights[k] > 0)) continue;
            const cog_vec4 sum = joints[followed.indices[k]];
            middle = cog_vec3_add(middle, cog_vec3_scale((cog_vec3){sum.x, sum.y, sum.z}, followed.weights[k] / sum.w));
            total += followed.weights[k];
        }
        if (!(total > 0)) continue;
        float *attributes = &mesh->attributes[i][FIRST_JOINT_ATTRIBUTE];
        attributes[0] = make_finite(middle.x / total);
        attributes[1] = make_finite(middle.y / total);
        attributes[2] = make_finite(middle.z / total);
    }
    core_api->free(joints);
}

// Reads how far the targets take each vertex, so that a sheet flat at rest keeps the vertices that its waves need. A
// mesh may have too many targets to weigh each, so they are added up, in turn to one sum or the other: two that undo
// each other, a brow's up and down, mostly stand side by side. Weighed as the shape is, sharp waves were 10 pixels off.
static void read_targets(source_mesh *mesh) {
    constexpr float target_weight = 2;
    const float scale = get_attribute_scale(mesh);
    for (uint32_t i = 0; i < mesh->target_count; i++) {
        const cog_vec3 *changes = mesh->targets[i].positions.ptr;
        if (!mesh->targets[i].positions.size) continue;
        const uint32_t first = FIRST_TARGET_ATTRIBUTE + i % TARGET_SUM_COUNT * 3;
        for (int c = 0; c < 3; c++) mesh->weights[first + c] = target_weight;
        for (uint32_t k = 0; k < mesh->vertex_count; k++) {
            float *sum = &mesh->attributes[k][first];
            sum[0] = make_finite(sum[0] + changes[k].x * scale);
            sum[1] = make_finite(sum[1] + changes[k].y * scale);
            sum[2] = make_finite(sum[2] + changes[k].z * scale);
        }
    }
}

// Locks the seams between UVs, whose sides would take each other's part of the image, and those that targets open, as
// a shut mouth's.
static void lock_seams(source_mesh *mesh, const cog_mesh_layout *layout) {
    mesh->locks = core_api->alloc_zero(mesh->vertex_count * sizeof *mesh->locks);
    const scene_vertex_format *uv = scene_get_vertex_format(layout->formats[UV_LOCATION]);
    if (!uv && !mesh->target_count) return;
    const size_t stride = mesh->laid.stride, size = uv ? (size_t)uv->count * uv->bytes : 0;
    const unsigned char *uvs = mesh->vertices + mesh->laid.offsets[UV_LOCATION];
    uint32_t *firsts = core_api->alloc(mesh->vertex_count * sizeof *firsts);
    gltf_find_first_at_place(firsts, mesh->positions, mesh->vertex_count);
    for (uint32_t i = 0; i < mesh->vertex_count; i++)
        if (memcmp(uvs + i * stride, uvs + firsts[i] * stride, size) != 0 || !is_taken_alike(mesh, i, firsts[i]))
            mesh->locks[i] = GLTF_KEEPS_SEAM;
    core_api->free(firsts);
}

// Has the triangles name one of those vertices that are equal in every byte, but for those that targets move apart.
static void join_equal_vertices(source_mesh *mesh) {
    if (!mesh->target_count) {
        gltf_join_equal_vertices(mesh->indices, mesh->index_count, mesh->vertices, mesh->vertex_count,
                                 mesh->laid.stride);
        return;
    }
    uint32_t *joined = core_api->alloc(mesh->index_count * sizeof *joined);
    memcpy(joined, mesh->indices, mesh->index_count * sizeof *joined);
    gltf_join_equal_vertices(joined, mesh->index_count, mesh->vertices, mesh->vertex_count, mesh->laid.stride);
    for (uint32_t i = 0; i < mesh->index_count; i++)
        if (is_moved_alike(mesh, mesh->indices[i], joined[i])) mesh->indices[i] = joined[i];
    core_api->free(joined);
}

// Twice the area of triangles.
static double sum_area(const cog_vec3 *positions, const uint32_t *indices, size_t index_count) {
    double sum = 0;
    for (size_t i = 0; i < index_count; i += 3) {
        const cog_vec3 a = positions[indices[i]];
        sum += cog_vec3_length(cog_vec3_cross(cog_vec3_sub(positions[indices[i + 1]], a),
                                              cog_vec3_sub(positions[indices[i + 2]], a)));
    }
    return sum;
}

// The indices of the levels kept, which name the mesh's own vertices. They are put in from the array's end, so the
// simplest's come first.
typedef struct kept_indices {
    uint32_t *ptr;
    uint32_t start, end; // where the last level's begin, and the array's end
} kept_indices;

// How many indices the simpler levels of a mesh of index_count have together at most: each level kept has at most
// most_triangles_kept of the one before.
static uint32_t sum_most_indices(const cog_mesh_lods_settings *settings, uint32_t index_count) {
    uint32_t sum = 0, most = index_count;
    for (uint32_t i = 0; i < settings->error_count; i++) {
        most = (uint32_t)((double)settings->most_triangles_kept * most);
        sum += most;
    }
    return sum;
}

// Simplifies mesh step by step and adds the levels worth it to levels, which has the mesh itself, their first_index
// within the array given. It leaves the last step's in mesh's indices.
static kept_indices simplify(const source_mesh *mesh, float diagonal, bool has_visible_order,
                             const cog_mesh_lods_settings *settings, gltf_mesh_levels *levels) {
    kept_indices kept = {.end = sum_most_indices(settings, mesh->index_count)};
    kept.start = kept.end;
    kept.ptr = core_api->alloc(kept.end * sizeof *kept.ptr);
    const double area = sum_area(mesh->positions, mesh->indices, mesh->index_count);
    const gltf_simplified simplified = {.positions = mesh->positions,
                                        .attributes = mesh->attributes[0],
                                        .weights = mesh->weights,
                                        .locks = mesh->locks,
                                        .attribute_count = ATTRIBUTE_COUNT,
                                        .keeps_even = mesh->is_bent,
                                        .vertex_count = mesh->vertex_count};
    uint32_t count = mesh->index_count;
    for (uint32_t i = 0; i < settings->error_count; i++) {
        // From the one before, kept or not. Each is as close as it is asked to be: the errors do not add up.
        count = (uint32_t)gltf_simplify(mesh->indices, count, &simplified, settings->errors[i] * diagonal);
        levels->has_lost_area =
            !count || sum_area(mesh->positions, mesh->indices, count) < (double)settings->least_area_kept * area;
        if (levels->has_lost_area) break;
        if (count > (double)settings->most_triangles_kept * levels->parts[levels->count - 1].index_count) continue;
        kept.start -= count;
        memcpy(kept.ptr + kept.start, mesh->indices, count * sizeof *kept.ptr);
        if (!has_visible_order) gltf_order_triangles(kept.ptr + kept.start, count, mesh->vertex_count);
        levels->parts[levels->count] = (scene_shared_mesh){.first_index = kept.start, .index_count = count};
        levels->pixels[levels->count++] = 1 / settings->errors[i];
    }
    return kept;
}

// Puts the mesh, as it was given, and the levels kept of it into one pair of buffers. False where a buffer cannot hold
// them all, though it holds the mesh.
static bool pack(gltf_mesh_levels *levels, const source_mesh *mesh, cog_bytes full_indices, const kept_indices *kept) {
    const uint32_t vertex_count = mesh->vertex_count, kept_count = kept->end - kept->start;
    const size_t stride = mesh->laid.stride;
    uint32_t *places = core_api->alloc(vertex_count * sizeof *places);
    const size_t copied_count = gltf_order_vertices(places, kept->ptr + kept->start, kept_count, vertex_count);

    const size_t vertices_size = (vertex_count + copied_count) * stride;
    const size_t indices_size = ((size_t)mesh->index_count + kept_count) * sizeof(uint32_t);
    if (vertices_size > GLTF_LARGEST_BUFFER || indices_size > GLTF_LARGEST_BUFFER) {
        core_api->free(places);
        return false;
    }
    unsigned char *vertices = core_api->alloc(vertices_size);
    levels->vertices = (cog_bytes){vertices, vertices_size};
    memcpy(vertices, mesh->vertices, vertex_count * stride);
    levels->sources = core_api->alloc(copied_count * sizeof *levels->sources);
    for (uint32_t i = 0; i < vertex_count; i++) {
        if (places[i] == UINT32_MAX) continue;
        memcpy(vertices + (vertex_count + places[i]) * stride, mesh->vertices + i * stride, stride);
        levels->sources[places[i]] = i;
    }

    uint32_t *indices = core_api->alloc(indices_size);
    levels->indices = (cog_bytes){indices, indices_size};
    copy_indices(indices, full_indices, mesh->index_count);
    for (uint32_t level = 1; level < levels->count; level++) {
        scene_shared_mesh *part = &levels->parts[level];
        const uint32_t *of_mesh = kept->ptr + part->first_index;
        part->first_index += mesh->index_count - kept->start;
        part->first_vertex = vertex_count;
        // What it uses lies at the copy's start, with what the simpler ones do.
        for (uint32_t i = 0; i < part->index_count; i++) {
            const uint32_t place = places[of_mesh[i]];
            indices[part->first_index + i] = vertex_count + place;
            if (place >= part->vertex_count) part->vertex_count = place + 1;
        }
    }
    core_api->free(places);
    return true;
}

bool gltf_mesh_levels_make(cog_mesh_layout layout, cog_bytes vertices, cog_bytes indices,
                           const cog_morph_target *targets, uint32_t target_count, bool has_visible_order,
                           const cog_mesh_lods_settings *settings, gltf_mesh_levels *levels) {
    *levels = (gltf_mesh_levels){};
    if (!settings->error_count) return false;
    source_mesh mesh = {.targets = targets, .target_count = target_count};
    kept_indices kept = {};
    if (read_indices(&mesh, &layout, vertices, indices, settings->least_triangles) && are_targets_whole(&mesh)) {
        const float diagonal = read_positions(&mesh, &layout);
        if (diagonal > 0 && isfinite(diagonal) &&
            gltf_is_quick_to_simplify(mesh.indices, mesh.index_count, mesh.positions, mesh.vertex_count)) {
            read_attributes(&mesh, &layout);
            read_joints(&mesh, &layout);
            read_targets(&mesh);
            lock_seams(&mesh, &layout);
            join_equal_vertices(&mesh);
            levels->parts[0] = (scene_shared_mesh){.vertex_count = mesh.vertex_count, .index_count = mesh.index_count};
            levels->count = 1;
            kept = simplify(&mesh, diagonal, has_visible_order, settings, levels);
        }
    }
    core_api->free(mesh.locks);
    core_api->free(mesh.attributes);
    core_api->free(mesh.positions);
    core_api->free(mesh.indices);
    const bool is_made = levels->count > 1 && pack(levels, &mesh, indices, &kept);
    core_api->free(kept.ptr);
    return is_made;
}

void gltf_mesh_levels_free(gltf_mesh_levels *levels) {
    core_api->free((void *)levels->vertices.ptr);
    core_api->free((void *)levels->indices.ptr);
    core_api->free(levels->sources);
}
