// A face of 60 targets as it loads (bench.h): how long the packing of its targets takes, one call that nothing
// interrupts, and the longest frame while a model of that face loads from a file in memory, which the call holds.

#include "bench.h"

#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { TARGET_COUNT = 60, SIDE = 84, VERTEX_COUNT = SIDE * SIDE, INDEX_COUNT = (SIDE - 1) * (SIDE - 1) * 6,
       PACKING_COUNT = 20 };

static const char face_id[] = "face.glb";

// As they lie in the file, one after another.
typedef struct face_data {
    struct {
        cog_vec3 positions[VERTEX_COUNT], normals[VERTEX_COUNT];
    } own, targets[TARGET_COUNT]; // a target's are how far it moves them
    uint32_t indices[INDEX_COUNT];
} face_data;

// A round sheet, each target moving a round part of it, a sixth of the vertices or fewer at its rim.
static void fill_face(face_data *face) {
    for (int i = 0; i < VERTEX_COUNT; i++) {
        const float x = (float)(i % SIDE) / (SIDE - 1) * 2 - 1, y = (float)(i / SIDE) / (SIDE - 1) * 2 - 1;
        face->own.positions[i] = (cog_vec3){x, y, 1 - 0.3f * (x * x + y * y)};
        face->own.normals[i] = cog_vec3_normalize((cog_vec3){0.6f * x, 0.6f * y, 1});
        for (int target = 0; target < TARGET_COUNT; target++) {
            const float across = x - 0.7f * sinf((float)target), up = y - 0.7f * cosf((float)target * 1.7f);
            const float share = fmaxf(0, 1 - (across * across + up * up) / 0.21f);
            face->targets[target].positions[i] = (cog_vec3){0.1f * share, 0.05f * share, 0.1f * share};
            face->targets[target].normals[i] = (cog_vec3){0.2f * share, 0, -0.1f * share};
        }
    }
    uint32_t *next = face->indices;
    for (int row = 0; row < SIDE - 1; row++)
        for (int column = 0; column < SIDE - 1; column++) {
            const uint32_t corner = (uint32_t)(row * SIDE + column);
            const uint32_t corners[] = {corner, corner + 1,        corner + SIDE + 1,
                                        corner, corner + SIDE + 1, corner + SIDE};
            memcpy(next, corners, sizeof corners);
            next += 6;
        }
}

// ---- the call alone

static void time_packing(const face_data *face, double times[PACKING_COUNT]) {
    typedef struct vertex {
        cog_vec3 position, normal;
    } vertex;
    vertex *vertices = malloc(VERTEX_COUNT * sizeof *vertices);
    for (int i = 0; i < VERTEX_COUNT; i++) vertices[i] = (vertex){face->own.positions[i], face->own.normals[i]};
    cog_morph_target targets[TARGET_COUNT];
    for (int i = 0; i < TARGET_COUNT; i++)
        targets[i] = (cog_morph_target){
            .positions = {face->targets[i].positions, sizeof face->targets[i].positions},
            .normals = {face->targets[i].normals, sizeof face->targets[i].normals}};
    for (int i = 0; i < PACKING_COUNT; i++) {
        const double began = core_api->get_time();
        const cog_mesh made = mesh_anim_api->morph_mesh_create(
            core_api->new_resource_id(), (cog_mesh_layout){{COG_GFX_VERTEX_FLOAT32X3, COG_GFX_VERTEX_FLOAT32X3}},
            (cog_bytes){vertices, VERTEX_COUNT * sizeof *vertices}, (cog_bytes){face->indices, sizeof face->indices},
            targets, TARGET_COUNT);
        times[i] = (core_api->get_time() - began) * 1e3;
        scene_api->mesh_destroy(made);
        platform_api->test_step();
    }
    free(vertices);
}

// ---- the file

// An accessor and its view, which have one number, of count elements of 4-byte numbers.
typedef struct file_part {
    size_t offset, size;
    uint32_t component, count; // 5125 for whole numbers, 5126 for floats
    const char *type;
} file_part;

enum { PART_COUNT = 1 + (1 + TARGET_COUNT) * 2 }; // the indices, then positions and normals by turns, the mesh's first

static void write_changed(cog_json_writer *out, const char *name, uint32_t first_part) {
    cog_json_writer_begin_object(out, name);
    cog_json_write_uint64(out, "POSITION", first_part);
    cog_json_write_uint64(out, "NORMAL", first_part + 1);
    cog_json_writer_end_object(out);
}

static void write_mesh(cog_json_writer *out) {
    cog_json_writer_begin_array(out, "meshes");
    cog_json_writer_begin_object(out, NULL);
    cog_json_writer_begin_array(out, "primitives");
    cog_json_writer_begin_object(out, NULL);
    cog_json_write_uint64(out, "indices", 0);
    write_changed(out, "attributes", 1);
    cog_json_writer_begin_array(out, "targets");
    for (uint32_t i = 0; i < TARGET_COUNT; i++) write_changed(out, NULL, 3 + i * 2);
    cog_json_writer_end_array(out);
    cog_json_writer_end_object(out);
    cog_json_writer_end_array(out);
    cog_json_writer_end_object(out);
    cog_json_writer_end_array(out);
}

static void write_parts(cog_json_writer *out, const file_part parts[PART_COUNT]) {
    cog_json_writer_begin_array(out, "bufferViews");
    for (uint32_t i = 0; i < PART_COUNT; i++) {
        cog_json_writer_begin_object(out, NULL);
        cog_json_write_uint64(out, "buffer", 0);
        cog_json_write_uint64(out, "byteOffset", parts[i].offset);
        cog_json_write_uint64(out, "byteLength", parts[i].size);
        cog_json_writer_end_object(out);
    }
    cog_json_writer_end_array(out);
    cog_json_writer_begin_array(out, "accessors");
    for (uint32_t i = 0; i < PART_COUNT; i++) {
        cog_json_writer_begin_object(out, NULL);
        cog_json_write_uint64(out, "bufferView", i);
        cog_json_write_uint64(out, "componentType", parts[i].component);
        cog_json_write_uint64(out, "count", parts[i].count);
        cog_json_write_string(out, "type", parts[i].type);
        cog_json_writer_end_object(out);
    }
    cog_json_writer_end_array(out);
}

// The file's JSON, core's to free.
static cog_bytes write_structure(void) {
    file_part parts[PART_COUNT] = {
        {offsetof(face_data, indices), sizeof((face_data *)NULL)->indices, 5125, INDEX_COUNT, "SCALAR"}};
    const size_t size = VERTEX_COUNT * sizeof(cog_vec3);
    for (uint32_t i = 1; i < PART_COUNT; i++) parts[i] = (file_part){(i - 1) * size, size, 5126, VERTEX_COUNT, "VEC3"};
    static const char version[] = "{\"version\": \"2.0\"}", nodes[] = "[{\"mesh\": 0}]";
    cog_json_writer out = {0};
    cog_json_writer_begin_object(&out, NULL);
    cog_json_write_json(&out, "asset", (cog_bytes){version, sizeof version - 1});
    cog_json_write_json(&out, "nodes", (cog_bytes){nodes, sizeof nodes - 1});
    write_mesh(&out);
    write_parts(&out, parts);
    cog_json_writer_begin_array(&out, "buffers");
    cog_json_writer_begin_object(&out, NULL);
    cog_json_write_uint64(&out, "byteLength", sizeof(face_data));
    cog_json_writer_end_object(&out);
    cog_json_writer_end_array(&out);
    cog_json_writer_end_object(&out);
    return (cog_bytes){out.ptr, out.size};
}

// face as a .glb, the caller's to free.
static cog_bytes make_file(const face_data *face) {
    const cog_bytes json = write_structure();
    const uint32_t json_size = (uint32_t)(json.size + 3) / 4 * 4, size = 28 + json_size + (uint32_t)sizeof *face;
    const uint32_t head[] = {0x46546c67, 2, size, json_size, 0x4e4f534a}, data_head[] = {sizeof *face, 0x004e4942};
    char *file = malloc(size), *next = file;
    memcpy(next, head, sizeof head);
    next += sizeof head;
    memset(next, ' ', json_size); // what its length is made a multiple of 4 with
    memcpy(next, json.ptr, json.size);
    next += json_size;
    memcpy(next, data_head, sizeof data_head);
    memcpy(next + sizeof data_head, face, sizeof *face);
    core_api->free((void *)json.ptr);
    return (cog_bytes){file, size};
}

// ---- the file loaded

static void read_face(void *payload, cog_fs_request request, const char *path) {
    const bool is_face = strcmp(path, face_id) == 0;
    fs_api->complete_read(request, is_face ? COG_FS_OK : COG_FS_NOT_FOUND,
                          is_face ? *(cog_bytes *)payload : (cog_bytes){});
}

static void find_no_entry(void *, cog_fs_request request, const char *) {
    fs_api->complete_stat(request, COG_FS_NOT_FOUND, (cog_fs_entry){});
}

static void list_nothing(void *, cog_fs_request request, const char *) {
    fs_api->complete_list(request, COG_FS_NOT_FOUND, NULL, 0);
}

static bool time_loading(cog_bytes file, double times[PACKING_COUNT]) {
    static const cog_fs_reader reader = {.read = read_face, .stat = find_no_entry, .list = list_nothing};
    static const char *const ids[] = {face_id};
    fs_api->unmount(fs_api->get_default());
    const cog_fs mounted = fs_api->create(&reader, &file);
    fs_api->mount_read_only(mounted, "", 0);
    bool is_loaded = true;
    for (int i = 0; i < PACKING_COUNT && is_loaded; i++) {
        core_api->resources_load(ids, 1);
        times[i] = 0;
        do {
            const double began = core_api->get_time();
            platform_api->test_step();
            times[i] = fmax(times[i], (core_api->get_time() - began) * 1e3);
        } while (core_api->get_resource_state(face_id) == COG_RESOURCE_PENDING);
        is_loaded = core_api->get_resource_state(face_id) == COG_RESOURCE_READY &&
                    scene_api->mesh_get_extra(scene_api->mesh_get("face.glb#mesh/0/0"));
        core_api->resources_unload(ids, 1);
        platform_api->test_step();
    }
    fs_api->unmount(mounted);
    if (!is_loaded) printf("the face did not load, or without its targets\n");
    return is_loaded;
}

bool time_face_packing(void) {
    face_data *face = malloc(sizeof *face);
    fill_face(face);
    double times[PACKING_COUNT];
    time_packing(face, times);
    print_single("a face of 60 targets packed", times, PACKING_COUNT);
    const cog_bytes file = make_file(face);
    const bool is_loaded = time_loading(file, times);
    if (is_loaded) print_single("the longest frame as it loads", times, PACKING_COUNT);
    free((void *)file.ptr);
    free(face);
    return is_loaded;
}
