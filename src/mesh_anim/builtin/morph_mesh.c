// Meshes with morph targets (architecture.md, Morph targets, A mesh with targets made in code): scene's own, with a
// flag for their shader and mesh_anim's data on them, which scene lets go of with the mesh, a lost device's among the
// ways.
//
// The buffer of the packed targets is made before the mesh is, so it is uploaded before it too, and a mesh that is
// READY has it there.

#include "gfx/api.h"
#include "mesh_anim/builtin/mesh_anim.h"
#include "scene/api.h"
#include "scene/vertex_format.h"
#include "cog.h"
#include "core/api.h"

#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char create_call[] = "mesh_anim_api->morph_mesh_create";

// cog_mesh_extra's release.
static void release_morphs(void *data) {
    mesh_anim_morph_mesh *morphs = data;
    mesh_anim_drop_boxes(morphs);
    gfx_api->buffer_destroy(morphs->buffer);
    core_api->free(morphs);
    mesh_anim_tell_morph_mesh_changed();
}

const mesh_anim_morph_mesh *mesh_anim_read_morph_mesh(cog_mesh mesh) {
    const cog_mesh_extra *extra = scene_api->mesh_get_extra(mesh);
    return extra && extra->release == release_morphs ? extra->data : nullptr;
}

// ---- targets by their names

static int compare_names(const void *a, const void *b) {
    return strcmp(((const mesh_anim_named_target *)a)->name, ((const mesh_anim_named_target *)b)->name);
}

// Fills names, one for each of morphs' targets, which have theirs.
static void sort_names(mesh_anim_morph_mesh *morphs, mesh_anim_named_target *names) {
    for (uint32_t i = 0; i < morphs->target_count; i++)
        names[i] = (mesh_anim_named_target){morphs->targets[i].name, i};
    qsort(names, morphs->target_count, sizeof *names, compare_names);
    morphs->names = names;
}

uint32_t mesh_anim_find_morph_target(const mesh_anim_morph_mesh *morphs, const char *name) {
    uint32_t first = 0, end = morphs->target_count;
    while (first < end) {
        const uint32_t middle = (first + end) / 2;
        const int order = strcmp(name, morphs->names[middle].name);
        if (!order) return morphs->names[middle].target;
        if (order < 0) end = middle;
        else first = middle + 1;
    }
    return mesh_anim_no_target;
}

// ---- what is refused

// Names morphs' targets, as targets or their numbers do, with their weights, failing the call for a weight that is not
// finite and for two targets of one name.
static bool name_targets(const cog_morph_target *targets, mesh_anim_morph_mesh *morphs) {
    for (uint32_t i = 0; i < morphs->target_count; i++) {
        mesh_anim_morph_target *kept = &morphs->targets[i];
        char number[32];
        snprintf(number, sizeof number, "target/%" PRIu32, i);
        // Kept strings are one pointer where they are equal.
        kept->name = core_api->string_keep(targets[i].name ? targets[i].name : number);
        kept->default_weight = targets[i].weight;
        if (!isfinite(kept->default_weight)) {
            core_api->fail_at_call(create_call, "target \"%s\": its weight is not a finite number", kept->name);
            return false;
        }
        for (uint32_t before = 0; before < i; before++) {
            if (morphs->targets[before].name != kept->name) continue;
            core_api->fail_at_call(create_call, "two targets are named \"%s\", targets[%" PRIu32 "] and [%" PRIu32 "]",
                                   kept->name, before, i);
            return false;
        }
    }
    return true;
}

// Whether changes, the target's what, are none or a cog_vec3 of finite numbers for each of vertex_count vertices, with
// their largest in *largest, failing the call if not.
static bool check_changes(cog_bytes changes, const char *target, const char *what, uint32_t vertex_count,
                          float *largest) {
    if (changes.size && !changes.ptr) {
        core_api->fail_at_call(create_call, "target \"%s\": %s.ptr is NULL", target, what);
        return false;
    }
    if (changes.size && changes.size != (uint64_t)vertex_count * sizeof(cog_vec3)) {
        core_api->fail_at_call(create_call,
                               "target \"%s\": %s.size is %zu, not a cog_vec3 for each of the mesh's %" PRIu32
                               " vertices",
                               target, what, changes.size, vertex_count);
        return false;
    }
    *largest = mesh_anim_find_largest(changes);
    if (isfinite(*largest)) return true;
    core_api->fail_at_call(create_call, "target \"%s\": %s has a number that is not finite", target, what);
    return false;
}

// ---- the call

// Fills morphs, whose mesh is of layout and vertices, but for its buffer, whose data it gives, the caller's to free.
// {0}, failing the call, for targets that are refused.
static cog_bytes make_morphs(const cog_mesh_layout *layout, cog_bytes vertices, const cog_morph_target *targets,
                             mesh_anim_morph_mesh *morphs) {
    if (!name_targets(targets, morphs)) return (cog_bytes){};
    const scene_vertex_format *normal = scene_get_vertex_format(layout->formats[1]);
    const bool has_normals = normal && scene_is_read_as_floats(normal);
    mesh_anim_largest_change largest[COG_MORPH_MAX_TARGETS];
    for (uint32_t i = 0; i < morphs->target_count; i++) {
        const char *name = morphs->targets[i].name;
        if (targets[i].normals.size && !has_normals) {
            core_api->fail_at_call(create_call, "target \"%s\" has normals, and the mesh has none", name);
            return (cog_bytes){};
        }
        if (!check_changes(targets[i].positions, name, "positions", morphs->vertex_count, &largest[i].position) ||
            !check_changes(targets[i].normals, name, "normals", morphs->vertex_count, &largest[i].normal))
            return (cog_bytes){};
    }
    const cog_bytes packed = mesh_anim_pack_targets(layout, vertices, targets, largest, morphs);
    if (!packed.size) core_api->fail_at_call(create_call, "the targets take over 128 MiB together");
    return packed;
}

cog_mesh mesh_anim_morph_mesh_create(cog_resource res, cog_mesh_layout layout, cog_bytes vertices, cog_bytes indices,
                                     const cog_morph_target *targets, uint32_t target_count) {
    if (!res.id) return (cog_mesh){};
    // With no target it is a plain mesh, and what makes no mesh is scene's to refuse.
    const scene_vertex_layout laid = scene_lay_out_vertex(&layout);
    const bool is_mesh = layout.formats[0] != COG_GFX_VERTEX_NONE && laid.wrong_location == 16 && vertices.ptr &&
                         vertices.size && vertices.size % laid.stride == 0;
    if (!target_count || !is_mesh) return scene_api->mesh_create(res, layout, vertices, indices);
    if (!targets) {
        core_api->fail_at_call(create_call, "targets is NULL");
        return (cog_mesh){};
    }
    if (target_count > COG_MORPH_MAX_TARGETS) {
        core_api->fail_at_call(create_call, "%" PRIu32 " targets, more than the %d a mesh may have", target_count,
                               COG_MORPH_MAX_TARGETS);
        return (cog_mesh){};
    }
    const size_t vertex_count = vertices.size / laid.stride;
    if (vertex_count > mesh_anim_most_morph_vertices) {
        core_api->fail_at_call(create_call, "%zu vertices, more than the %" PRIu32 " a mesh with targets may have",
                               vertex_count, mesh_anim_most_morph_vertices);
        return (cog_mesh){};
    }
    mesh_anim_morph_mesh *morphs =
        core_api->alloc(sizeof *morphs + target_count * (sizeof *morphs->targets + sizeof *morphs->names));
    morphs->vertex_count = (uint32_t)vertex_count;
    morphs->target_count = target_count;
    const cog_bytes packed = make_morphs(&layout, vertices, targets, morphs);
    if (!packed.size) {
        core_api->free(morphs);
        return (cog_mesh){};
    }
    mesh_anim_embed_morph_dispatch();
    sort_names(morphs, (mesh_anim_named_target *)&morphs->targets[target_count]);
    morphs->buffer = gfx_api->buffer_create_part(core_api->new_resource_id(), COG_GFX_BUFFER_STORAGE, packed);
    core_api->free((void *)packed.ptr);
    const cog_mesh mesh = scene_api->mesh_create_with_extra(
        res, layout, vertices, indices,
        &(cog_mesh_extra){.flag = "HAS_MORPH_TARGETS", .data = morphs, .release = release_morphs});
    mesh_anim_tell_morph_mesh_changed();
    return mesh;
}
