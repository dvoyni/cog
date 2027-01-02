// What a model takes longer to load with levels made of it (bench.h), from a .glb in memory, which the call holds.

#include "bench.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { LOADING_ROUND_COUNT = 7, FACE_SIDE = 84, FACE_TARGET_COUNT = 52 };

static const char model_id[] = "model.glb";
static const cog_fs_api *fs_api;

// ---- the file

// Bytes that grow as more are added.
typedef struct growing_bytes {
    unsigned char *ptr;
    size_t size, capacity;
} growing_bytes;

static void add_bytes(growing_bytes *to, const void *added, size_t size) {
    while (to->size + size > to->capacity) {
        to->capacity = to->capacity ? to->capacity * 2 : 1 << 16;
        to->ptr = realloc(to->ptr, to->capacity);
    }
    memcpy(to->ptr + to->size, added, size);
    to->size += size;
}

// A file as it is written: its JSON, in parts, and its data.
typedef struct model_file {
    growing_bytes data;
    cog_json_writer views, accessors, meshes, nodes;
    uint32_t accessor_count, mesh_count;
} model_file;

// Adds an accessor, and a view for it alone, of count elements of 4-byte numbers: 5125 for whole ones, 5126 for floats.
static uint32_t add_accessor(model_file *to, const void *values, size_t size, uint32_t component, uint32_t count,
                             const char *type) {
    cog_json_writer_begin_object(&to->views, NULL);
    cog_json_write_uint64(&to->views, "buffer", 0);
    cog_json_write_uint64(&to->views, "byteOffset", to->data.size);
    cog_json_write_uint64(&to->views, "byteLength", size);
    cog_json_writer_end_object(&to->views);
    cog_json_writer_begin_object(&to->accessors, NULL);
    cog_json_write_uint64(&to->accessors, "bufferView", to->accessor_count);
    cog_json_write_uint64(&to->accessors, "componentType", component);
    cog_json_write_uint64(&to->accessors, "count", count);
    cog_json_write_string(&to->accessors, "type", type);
    cog_json_writer_end_object(&to->accessors);
    add_bytes(&to->data, values, size);
    return to->accessor_count++;
}

static void write_moved(cog_json_writer *out, const char *name, uint32_t positions, uint32_t normals) {
    cog_json_writer_begin_object(out, name);
    cog_json_write_uint64(out, "POSITION", positions);
    cog_json_write_uint64(out, "NORMAL", normals);
    cog_json_writer_end_object(out);
}

// Adds the vertices' places and normals, and gives the first's accessor; the second's is the next.
static uint32_t add_surface(model_file *to, const cog_vec3 *positions, const cog_vec3 *normals, uint32_t count) {
    const uint32_t first = add_accessor(to, positions, count * sizeof *positions, 5126, count, "VEC3");
    add_accessor(to, normals, count * sizeof *normals, 5126, count, "VEC3");
    return first;
}

// A round part of a face for each target, which it moves out.
static void move_face_part(const shape *face, uint32_t target, cog_vec3 *moves, cog_vec3 *turns) {
    const vertex *middle = &face->vertices[(target * 997 + 501) % face->vertex_count];
    for (uint32_t i = 0; i < face->vertex_count; i++) {
        const float away = cog_vec3_length(cog_vec3_sub(face->vertices[i].position, middle->position));
        const float share = fmaxf(0, 1 - away / .8f);
        moves[i] = cog_vec3_scale(middle->normal, .1f * share);
        turns[i] = (cog_vec3){.2f * share, 0, -.1f * share};
    }
}

static void add_mesh(model_file *to, const shape *added, uint32_t target_count) {
    const size_t size = added->vertex_count * sizeof(cog_vec3);
    cog_vec3 *positions = malloc(size), *normals = malloc(size);
    for (uint32_t i = 0; i < added->vertex_count; i++)
        positions[i] = added->vertices[i].position, normals[i] = added->vertices[i].normal;
    const uint32_t indices = add_accessor(to, added->indices, added->index_count * sizeof *added->indices, 5125,
                                          added->index_count, "SCALAR");
    const uint32_t surface = add_surface(to, positions, normals, added->vertex_count);
    cog_json_writer *out = &to->meshes;
    cog_json_writer_begin_object(out, NULL);
    cog_json_writer_begin_array(out, "primitives");
    cog_json_writer_begin_object(out, NULL);
    cog_json_write_uint64(out, "indices", indices);
    write_moved(out, "attributes", surface, surface + 1);
    if (target_count) cog_json_writer_begin_array(out, "targets");
    for (uint32_t i = 0; i < target_count; i++) {
        move_face_part(added, i, positions, normals);
        const uint32_t moved = add_surface(to, positions, normals, added->vertex_count);
        write_moved(out, NULL, moved, moved + 1);
    }
    if (target_count) cog_json_writer_end_array(out);
    cog_json_writer_end_object(out);
    cog_json_writer_end_array(out);
    cog_json_writer_end_object(out);
    cog_json_writer_begin_object(&to->nodes, NULL);
    cog_json_write_uint64(&to->nodes, "mesh", to->mesh_count++);
    cog_json_writer_end_object(&to->nodes);
    free(positions);
    free(normals);
}

static void begin_file(model_file *begun) {
    *begun = (model_file){0};
    cog_json_writer *const lists[] = {&begun->views, &begun->accessors, &begun->meshes, &begun->nodes};
    for (size_t i = 0; i < sizeof lists / sizeof *lists; i++) cog_json_writer_begin_array(lists[i], NULL);
}

static void end_list(cog_json_writer *out, const char *name, cog_json_writer *list) {
    cog_json_writer_end_array(list);
    cog_json_write_json(out, name, (cog_bytes){list->ptr, list->size});
    core_api->free(list->ptr);
}

// The file's bytes, the caller's to free, with what it was written in let go of.
static cog_bytes end_file(model_file *ended) {
    static const char version[] = "{\"version\": \"2.0\"}";
    cog_json_writer out = {0};
    cog_json_writer_begin_object(&out, NULL);
    cog_json_write_json(&out, "asset", (cog_bytes){version, sizeof version - 1});
    end_list(&out, "nodes", &ended->nodes);
    end_list(&out, "meshes", &ended->meshes);
    end_list(&out, "accessors", &ended->accessors);
    end_list(&out, "bufferViews", &ended->views);
    cog_json_writer_begin_array(&out, "buffers");
    cog_json_writer_begin_object(&out, NULL);
    cog_json_write_uint64(&out, "byteLength", ended->data.size);
    cog_json_writer_end_object(&out);
    cog_json_writer_end_array(&out);
    cog_json_writer_end_object(&out);

    const uint32_t json_size = (uint32_t)(out.size + 3) / 4 * 4, data_size = (uint32_t)ended->data.size;
    const uint32_t head[] = {0x46546c67, 2, 28 + json_size + data_size, json_size, 0x4e4f534a},
                   data_head[] = {data_size, 0x004e4942};
    growing_bytes file = {0};
    add_bytes(&file, head, sizeof head);
    add_bytes(&file, out.ptr, out.size);
    add_bytes(&file, "   ", json_size - out.size); // what its length is made a multiple of 4 with
    add_bytes(&file, data_head, sizeof data_head);
    add_bytes(&file, ended->data.ptr, data_size);
    core_api->free(out.ptr);
    free(ended->data.ptr);
    return (cog_bytes){file.ptr, file.size};
}

// ---- the file loaded

static void read_model(void *payload, cog_fs_request request, const char *path) {
    const bool is_model = strcmp(path, model_id) == 0;
    fs_api->complete_read(request, is_model ? COG_FS_OK : COG_FS_NOT_FOUND,
                          is_model ? *(cog_bytes *)payload : (cog_bytes){0});
}

static void find_no_entry(void *, cog_fs_request request, const char *) {
    fs_api->complete_stat(request, COG_FS_NOT_FOUND, (cog_fs_entry){0});
}

static void list_nothing(void *, cog_fs_request request, const char *) {
    fs_api->complete_list(request, COG_FS_NOT_FOUND, NULL, 0);
}

// What one loading took, in milliseconds: until the model was ready, and the longest of its frames.
typedef struct loading {
    double whole, longest_frame;
} loading;

static bool load_model(bool has_levels, loading *took) {
    static const char *const ids[] = {model_id};
    cog_gltf_settings settings = cog_gltf_loader_get_settings();
    settings.make_mesh_lods = has_levels;
    cog_gltf_loader_set_settings(&settings);
    *took = (loading){0};
    const double began = core_api->get_time();
    core_api->resources_load(ids, 1);
    do {
        const double frame_began = core_api->get_time();
        run_frame();
        took->longest_frame = fmax(took->longest_frame, (core_api->get_time() - frame_began) * 1e3);
    } while (core_api->get_resource_state(model_id) == COG_RESOURCE_PENDING);
    took->whole = (core_api->get_time() - began) * 1e3;
    const bool is_loaded = core_api->get_resource_state(model_id) == COG_RESOURCE_READY;
    core_api->resources_unload(ids, 1);
    run_last_frame();
    return is_loaded;
}

// Ends what is written, loads it by turns with levels and without, and prints both. A test's clock stands still, so the
// work is not spread over frames here. In a game on one thread it is, by the background budget of 4 ms in each, so what
// is added there is at most as many frames as it has such pieces.
static bool time_file(const char *name, model_file *written) {
    cog_bytes file = end_file(written);
    static const cog_fs_reader reader = {.read = read_model, .stat = find_no_entry, .list = list_nothing};
    const cog_fs mounted = fs_api->create(&reader, &file);
    fs_api->mount_read_only(mounted, "", 0);
    double wholes[2][LOADING_ROUND_COUNT], frames[2][LOADING_ROUND_COUNT];
    bool is_loaded = true;
    for (int i = 0; i < LOADING_ROUND_COUNT && is_loaded; i++)
        for (int has_levels = 0; has_levels < 2; has_levels++) {
            loading took;
            is_loaded = load_model(has_levels, &took) && is_loaded;
            wholes[has_levels][i] = took.whole, frames[has_levels][i] = took.longest_frame;
        }
    fs_api->unmount(mounted);
    fs_api->destroy(mounted);
    free((void *)file.ptr);
    if (!is_loaded) {
        printf("%s did not load\n", name);
        return false;
    }
    const double without = sort_and_get_median(wholes[0], LOADING_ROUND_COUNT),
                 with = sort_and_get_median(wholes[1], LOADING_ROUND_COUNT);
    printf("%-46s  %8.1f %8.1f %+8.1f  %8.0f  %8.1f %8.1f\n", name, without, with, with - without,
           (with - without) / 4 * 1000 / 60, sort_and_get_median(frames[0], LOADING_ROUND_COUNT),
           sort_and_get_median(frames[1], LOADING_ROUND_COUNT));
    fflush(stdout);
    return true;
}

// mesh_count meshes of triangle_count triangles together.
static bool time_meshes(const char *name, uint32_t triangle_count, uint32_t mesh_count) {
    model_file file;
    begin_file(&file);
    for (uint32_t i = 0; i < mesh_count; i++) {
        shape made = create_dense_shape(triangle_count / mesh_count, i);
        add_mesh(&file, &made, 0);
        free_shape(&made);
    }
    return time_file(name, &file);
}

static bool time_face(void) {
    shape face = create_dense_shape((FACE_SIDE - 1) * (FACE_SIDE - 1) * 2, 1);
    model_file file;
    begin_file(&file);
    add_mesh(&file, &face, FACE_TARGET_COUNT);
    char name[64];
    snprintf(name, sizeof name, "a face of %u vertices and %u targets", face.vertex_count, FACE_TARGET_COUNT);
    free_shape(&face);
    return time_file(name, &file);
}

bool time_loading(void) {
    fs_api = cog_fs_api_get();
    show(NULL, NULL);
    fs_api->unmount(fs_api->get_default());
    printf("\n%-46s  %-26s  %8s  %-17s\n%-46s  %8s %8s %8s  %8s  %8s %8s\n", "a model loaded, median ms",
           "until it is ready", "later in", "the longest frame", "", "without", "levels", "added", "a game", "without",
           "levels");
    return time_meshes("100,000 triangles in one mesh", 100000, 1) &&
           time_meshes("100,000 triangles in 12 meshes", 100000, 12) &&
           time_meshes("100,000 triangles in 100 meshes", 100000, 100) && time_face();
}
