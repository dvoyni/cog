// The morph targets of a file's meshes (targets.h; architecture.md, Models, Morph targets of a file), as
// mesh_anim_api->morph_mesh_create takes them. What each is named and shows by default is found first, for a whole mesh
// at once; then each primitive's are read by themselves, on any thread.
//
// Floats one right after another, as most files have them, are given where they lie. The others are made into such.

#include "gltf/targets.h"
#include "core/api.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

constexpr int most_name_bytes = 64; // of a target's name that a message shows

static void *allocate(const gltf_targets *targets, size_t size) {
    return targets->file->memory.alloc(targets->file->memory.payload, size);
}

static const gltf_primitive *get_primitive(const gltf_file *file, uint32_t mesh, uint32_t index) {
    return &file->primitives[file->meshes[mesh].first_primitive + index];
}

// ---- names

// Whether the target at index may not go by its own name: one before it does, or it is another's number, "target/3".
static bool is_name_taken(const char *const *names, uint32_t index, uint32_t count) {
    static const char prefix[] = "target/";
    if (strncmp(names[index], prefix, sizeof prefix - 1) == 0) {
        const unsigned long number = strtoul(names[index] + sizeof prefix - 1, nullptr, 10);
        if (number != index && number < count) return true;
    }
    for (uint32_t i = 0; i < index; i++)
        if (strcmp(names[i], names[index]) == 0) return true;
    return false;
}

// The name of a target that goes by none of the file's: "target/3".
static const char *make_number_name(const gltf_targets *targets, uint32_t index) {
    char *name = allocate(targets, sizeof "target/4294967295");
    snprintf(name, sizeof "target/4294967295", "target/%" PRIu32, index);
    return name;
}

// Names a mesh's targets, as the file does wherever it can, else by their numbers.
static void name_targets(const gltf_targets *targets, uint32_t mesh, gltf_mesh_targets *made) {
    const gltf_file *file = targets->file;
    const gltf_run given = file->meshes[mesh].target_names;
    made->names = allocate(targets, made->count * sizeof *made->names);
    uint32_t unnamed_count = 0, first_unnamed = 0;
    for (uint32_t i = 0; i < made->count; i++) {
        const char *name = i < given.count ? gltf_copy_text(file, file->target_names[given.first + i]) : nullptr;
        made->names[i] = name;
        if (!name || !*name) {
            made->names[i] = make_number_name(targets, i);
            if (!unnamed_count++) first_unnamed = i;
        } else if (is_name_taken(made->names, i, made->count)) {
            made->names[i] = make_number_name(targets, i);
            core_api->log(COG_LOG_WARN, "\"%s\": meshes[%" PRIu32 "]: another of its morph targets goes by \"%.*s\", "
                                        "so this one is \"%s\"", targets->id, mesh, most_name_bytes, name,
                          made->names[i]);
        }
    }
    if (given.count && unnamed_count)
        core_api->log(COG_LOG_WARN, "\"%s\": meshes[%" PRIu32 "] names %" PRIu32 " of its %" PRIu32 " morph targets, "
                                    "so the others go by their numbers, from \"%s\" on", targets->id, mesh,
                      made->count - unnamed_count, made->count, made->names[first_unnamed]);
}

// ---- default weights

// The weights that the file gives the targets of the mesh of the node at index.
static gltf_run get_node_weights(const gltf_file *file, uint32_t index) {
    const gltf_node *node = &file->nodes[index];
    return node->weights.count ? node->weights : file->meshes[node->mesh].weights;
}

// The number-th of weights, 0 for one that the file leaves out.
static float get_weight(const gltf_file *file, gltf_run weights, uint32_t number) {
    return number < weights.count ? file->weights[weights.first + number] : 0;
}

static void set_weights(const gltf_file *file, gltf_mesh_targets *made, gltf_run weights) {
    for (uint32_t i = 0; i < made->count; i++) made->weights[i] = get_weight(file, weights, i);
}

static bool has_weights(const gltf_file *file, const gltf_mesh_targets *made, gltf_run weights) {
    for (uint32_t i = 0; i < made->count; i++)
        if (made->weights[i] != get_weight(file, weights, i)) return false;
    return true;
}

// Gives each mesh the weights of the first node with it, and warns of each other node that has others.
static void find_weights(const gltf_targets *targets) {
    const gltf_file *file = targets->file;
    uint32_t *first_nodes = allocate(targets, file->mesh_count * sizeof *first_nodes);
    for (uint32_t i = 0; i < file->mesh_count; i++) {
        first_nodes[i] = GLTF_NONE;
        set_weights(file, &targets->meshes[i], file->meshes[i].weights);
    }
    for (uint32_t i = 0; i < file->tree_count; i++) {
        const uint32_t node = file->tree[i], mesh = file->nodes[node].mesh;
        if (mesh == GLTF_NONE || !targets->meshes[mesh].count) continue;
        const gltf_run weights = get_node_weights(file, node);
        if (first_nodes[mesh] == GLTF_NONE) {
            first_nodes[mesh] = node;
            set_weights(file, &targets->meshes[mesh], weights);
        } else if (!has_weights(file, &targets->meshes[mesh], weights))
            core_api->log(COG_LOG_WARN, "\"%s\": nodes[%" PRIu32 "] gives the morph targets of meshes[%" PRIu32 "] "
                                        "other weights than nodes[%" PRIu32 "], the first with it, whose it gets",
                          targets->id, node, mesh, first_nodes[mesh]);
    }
}

// The most targets that a primitive of the mesh has, of those that a mesh of cog's is made of.
static uint32_t count_most_targets(const gltf_file *file, uint32_t mesh) {
    uint32_t most = 0;
    for (uint32_t i = 0; i < file->meshes[mesh].primitive_count; i++) {
        const gltf_primitive *primitive = get_primitive(file, mesh, i);
        if (gltf_has_triangles(primitive) && primitive->targets.count > most) most = primitive->targets.count;
    }
    return most;
}

void gltf_find_targets(gltf_targets *targets) {
    const gltf_file *file = targets->file;
    targets->meshes = allocate(targets, file->mesh_count * sizeof *targets->meshes);
    for (uint32_t i = 0; i < file->mesh_count; i++) {
        gltf_mesh_targets *made = &targets->meshes[i];
        const uint32_t count = count_most_targets(file, i);
        *made = (gltf_mesh_targets){.count = count < COG_MORPH_MAX_TARGETS ? count : COG_MORPH_MAX_TARGETS};
        if (!count) continue;
        if (count > COG_MORPH_MAX_TARGETS)
            core_api->log(COG_LOG_WARN, "\"%s\": meshes[%" PRIu32 "] has %" PRIu32 " morph targets, and is made with "
                                        "the first %d", targets->id, i, count, COG_MORPH_MAX_TARGETS);
        name_targets(targets, i, made);
        made->weights = allocate(targets, made->count * sizeof *made->weights);
    }
    find_weights(targets);
}

// ---- what is left out

void gltf_note_targets(gltf_targets *targets) {
    gltf_file *file = targets->file;
    for (uint32_t mesh = 0; mesh < file->mesh_count; mesh++) {
        const uint32_t most = count_most_targets(file, mesh);
        bool is_even = true;
        for (uint32_t i = 0; most && i < file->meshes[mesh].primitive_count; i++) {
            const gltf_primitive *primitive = get_primitive(file, mesh, i);
            if (!gltf_has_triangles(primitive)) continue;
            is_even &= primitive->targets.count == most;
            gltf_note_target_views(file, primitive, COG_MORPH_MAX_TARGETS);
        }
        if (!is_even)
            core_api->log(COG_LOG_WARN, "\"%s\": the primitives of meshes[%" PRIu32 "] have different numbers of morph "
                                        "targets, so each is made with its own", targets->id, mesh);
    }
    const cog_json_string unread = file->unread_target_attribute;
    if (unread.ptr)
        core_api->log(COG_LOG_INFO, "\"%s\": its morph targets move more than positions and normals, %.*s among it, "
                                    "which cog does not, left out", targets->id,
                      unread.size < (size_t)most_name_bytes ? (int)unread.size : most_name_bytes, unread.ptr);
}

// ---- how far they move a vertex

// The reading of a primitive's targets.
typedef struct target_reading {
    const gltf_targets *targets;
    bool is_placed; // moved as the vertices are
    gltf_repeats repeats;
    cog_vec3 *next; // room for those that are made, one accessor's after another's
} target_reading;

// Whether the accessor at index, GLTF_NONE for none, may have anything but zeros.
static bool has_changes(const target_reading *with, uint32_t index) {
    if (index == GLTF_NONE) return false;
    const gltf_accessor *accessor = &with->targets->file->accessors[index];
    return accessor->view != GLTF_NONE || accessor->sparse.count;
}

// Whether they are made, and not given where they lie: floats one right after another.
static bool is_made(const target_reading *with, uint32_t index) {
    if (!has_changes(with, index)) return false;
    const gltf_file *file = with->targets->file;
    const gltf_accessor *accessor = &file->accessors[index];
    if (with->is_placed || with->repeats.count || accessor->sparse.count || accessor->component != GLTF_FLOAT)
        return true;
    const uint64_t stride = file->views[accessor->view].stride;
    return stride && stride != sizeof(cog_vec3);
}

// Reads the changes of the accessor at index into changes, none where it has none, moved as directions are by turning,
// NULL for as they are. False where its data is wrong, which fails the model.
static bool read_changes(target_reading *with, uint32_t index, const cog_mat4 *turning, cog_bytes *changes) {
    if (!has_changes(with, index)) return true;
    const gltf_file *file = with->targets->file;
    const size_t own_count = file->accessors[index].count;
    char problem[GLTF_PROBLEM_SIZE];
    if (!is_made(with, index)) {
        gltf_element_array elements;
        gltf_read_elements(file, index, &elements, problem); // not sparse, so nothing of it is wrong
        *changes = (cog_bytes){elements.at, own_count * sizeof(cog_vec3)};
        return true;
    }
    cog_vec3 *made = with->next;
    if (!gltf_read_floats(file, index, &made->x, problem)) {
        core_api->resource_fail(with->targets->res, "%s", problem);
        return false;
    }
    for (size_t i = 0; turning && i < own_count; i++) made[i] = cog_mat4_transform_direction(*turning, made[i]);
    for (size_t i = 0; i < with->repeats.count; i++) made[own_count + i] = made[with->repeats.sources[i]];
    *changes = (cog_bytes){made, (own_count + with->repeats.count) * sizeof *made};
    with->next += own_count + with->repeats.count;
    return true;
}

// Counts the targets of the primitive at place, as floats, before memory is asked for them, since many are read at
// once. False where the model's are then too many, which fails it.
static bool count_bytes(gltf_targets *targets, const char *place, uint64_t size) {
    if (__atomic_add_fetch(&targets->size, size, __ATOMIC_RELAXED) <= GLTF_MOST_DATA) return true;
    core_api->resource_fail(targets->res, "%s: with them, the model's morph targets hold more than %u MB", place,
                            GLTF_MOST_DATA >> 20);
    return false;
}

cog_morph_target *gltf_read_targets(gltf_targets *targets, uint32_t mesh, uint32_t index, const char *place,
                                    bool has_normals, const gltf_placing *placing, gltf_repeats repeats,
                                    uint32_t *count) {
    const gltf_file *file = targets->file;
    const gltf_primitive *primitive = get_primitive(file, mesh, index);
    const gltf_target *from = &file->targets[primitive->targets.first];
    const gltf_mesh_targets *shared = &targets->meshes[mesh];
    *count = primitive->targets.count < shared->count ? primitive->targets.count : shared->count;
    const uint64_t vertex_count = (uint64_t)file->accessors[primitive->positions].count + repeats.count;
    if (!count_bytes(targets, place, *count * vertex_count * 2 * sizeof(cog_vec3))) return nullptr;

    target_reading reading = {targets, placing != nullptr, repeats, nullptr};
    size_t made_count = 0;
    for (uint32_t i = 0; i < *count; i++)
        made_count += (size_t)is_made(&reading, from[i].positions) +
                      (size_t)(has_normals && is_made(&reading, from[i].normals));
    cog_morph_target *read =
        core_api->alloc(*count * sizeof *read + made_count * (size_t)vertex_count * sizeof(cog_vec3));
    reading.next = (cog_vec3 *)(read + *count);
    const cog_mat4 *turning = placing ? &placing->positions : nullptr;
    const cog_mat4 *normal_turning = placing ? &placing->normals : nullptr;
    for (uint32_t i = 0; i < *count; i++) {
        read[i] = (cog_morph_target){.name = shared->names[i], .weight = shared->weights[i]};
        if (read_changes(&reading, from[i].positions, turning, &read[i].positions) &&
            (!has_normals || read_changes(&reading, from[i].normals, normal_turning, &read[i].normals)))
            continue;
        core_api->free(read);
        return nullptr;
    }
    return read;
}
