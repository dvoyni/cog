// The levels of detail that an artist made (artist_levels.h; architecture.md, Models, Levels in a file, and those cog
// makes): which objects are levels of which, found by their names before anything of the file is made, so that the rest
// of the loader never sees them.
//
// A level's full object is the one of its name with the lowest number, among its neighbours, and where none there has a
// lower one than its own, in the whole file. Objects with a mesh are looked through first, each level among them alone,
// then those with none, which may stand for a whole group. Of several copies a level goes by the one that Blender gave
// the same number, which it stands beside. What is found belongs to the full object's mesh, and so to each of its
// copies.
//
// Where a skin bends both, the level's is joined to the full one's (gltf_join_skins). The level's own armature, where
// it has one, is then of no use, and its joints go with the level, but for those the full mesh's skin took over and
// what an artist hung on them. An empty is no level while what is not below it is bent by joints that are.
//
// Names are compared as the file writes them, and sorted first, so that no number of copies makes it slow.

#include "gltf/artist_levels.h"
#include "core/api.h"
#include "scene/api.h"
#include "scene/level_pixels.h"

#include <inttypes.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

constexpr int most_name_bytes = 64; // of an object's name that a message shows

// A node by what its name says.
typedef struct named_object {
    cog_json_string base; // "Tree" of "Tree_LOD1.001"
    cog_json_string copy; // ".001", which Blender adds; "" for none
    uint32_t rank;        // twice the number, and for a name with none 1, since "Tree" stands for "Tree_LOD0"
    uint32_t place;       // the node's in the tree
    uint32_t parent;      // that it is looked for below; GLTF_NONE for the top, and for the whole file
} named_object;

// An object that is a level of another.
typedef struct found_level {
    uint32_t node, full_node; // the latter GLTF_NONE for an object that is no level
    uint32_t mesh, full_mesh;
    uint32_t skin, full_skin; // those that bend the two; GLTF_NONE for none
    uint32_t rank;
    uint32_t place;     // the node's in the tree
    bool is_other_copy; // of the full object than the one it goes by
} found_level;

// The places in the tree of the first and the last object that need a joint; for none the last is before the first.
typedef struct joint_users {
    uint32_t first, last;
} joint_users;

static const joint_users no_users = {GLTF_NONE, 0};

// What is known of a skin of the file's.
typedef struct skin_use {
    joint_users users; // objects that it bends and that are no levels
    bool is_whole;     // it has joints, all of them in the tree
    bool has_object;   // it bends one, a level or not
} skin_use;

// What is known of a file's nodes, each array by a node but for those that say otherwise.
typedef struct level_search {
    gltf_file *file;
    const char *id;
    bool has_motions_alone;    // so nothing is warned of
    cog_resource res;
    skin_use *skins;           // by a skin
    joint_users *joint_users;  // of the joints that it is or has below it
    gltf_joined_skin *joined;  // the skins of levels and their full meshes'
    uint32_t joined_count;
    found_level *found_levels; // what it is a level of
    uint32_t *tree_places;
    uint32_t *tree_ends;       // by a place in the tree, the first after it that is not below it
    bool *is_left_out;
    named_object *objects;
    uint32_t object_count;
    float triangle_pixels;     // the game's, for a level that says no size
} level_search;

static void *allocate(const level_search *search, size_t count, size_t size) {
    return core_api->resource_alloc(search->res, count * size);
}

static const gltf_node *get_node(const level_search *search, uint32_t index) {
    return &search->file->nodes[index];
}

static int get_shown_size(cog_json_string name) {
    return name.size < (size_t)most_name_bytes ? (int)name.size : most_name_bytes;
}

// Warns of an object by its name, with what is wrong after it.
[[gnu::format(printf, 3, 4)]] static void warn_of_level(const level_search *search, uint32_t node, const char *fmt,
                                                        ...) {
    if (search->has_motions_alone) return;
    char text[256];
    va_list args;
    va_start(args, fmt);
    vsnprintf(text, sizeof text, fmt, args);
    va_end(args);
    const cog_json_string name = get_node(search, node)->name;
    core_api->log(COG_LOG_WARN, "\"%s\": nodes[%" PRIu32 "] \"%.*s\" %s", search->id, node, get_shown_size(name),
                  name.ptr, text);
}

// ---- names

static size_t count_last_digits(cog_json_string name) {
    size_t count = 0;
    while (count < name.size && name.ptr[name.size - 1 - count] >= '0' && name.ptr[name.size - 1 - count] <= '9')
        count++;
    return count;
}

// Takes what Blender adds to a copy's name off its end, and gives it: a dot and three digits or more.
static cog_json_string take_copy_number(cog_json_string *name) {
    const size_t digit_count = count_last_digits(*name);
    if (digit_count < 3 || name->size < digit_count + 2 || name->ptr[name->size - digit_count - 1] != '.')
        return (cog_json_string){"", 0};
    name->size -= digit_count + 1;
    return (cog_json_string){name->ptr + name->size, digit_count + 1};
}

// Takes "_LOD" and a number off a name's end, in any case. False where it has none.
static bool take_level_number(cog_json_string *name, uint32_t *number) {
    static const char mark[] = "_LOD";
    constexpr size_t mark_size = sizeof mark - 1, most_digits = 9;
    const size_t digit_count = count_last_digits(*name);
    if (!digit_count || digit_count > most_digits || name->size <= digit_count + mark_size) return false;
    const char *digits = name->ptr + name->size - digit_count;
    for (size_t i = 0; i < mark_size; i++) {
        const char letter = (digits - mark_size)[i];
        if ((letter >= 'a' && letter <= 'z' ? letter - 'a' + 'A' : letter) != mark[i]) return false;
    }
    *number = 0;
    for (size_t i = 0; i < digit_count; i++) *number = *number * 10 + (uint32_t)(digits[i] - '0');
    name->size -= digit_count + mark_size;
    return true;
}

static int compare_numbers(uint32_t a, uint32_t b) {
    return (a > b) - (a < b);
}

// By what the objects that a level is looked for among have in common: their name, and their parent.
static int compare_groups(const named_object *a, const named_object *b) {
    const int order = gltf_compare_strings(a->base, b->base);
    return order ? order : compare_numbers(a->parent, b->parent);
}

static int compare_objects(const void *a, const void *b) {
    const named_object *left = a, *right = b;
    int order = compare_groups(left, right);
    if (!order) order = compare_numbers(left->rank, right->rank);
    if (!order) order = gltf_compare_strings(left->copy, right->copy);
    return order ? order : compare_numbers(left->place, right->place);
}

static void sort_objects(level_search *search) {
    if (search->object_count) qsort(search->objects, search->object_count, sizeof *search->objects, compare_objects);
}

static void add_object(level_search *search, named_object object) {
    search->objects[search->object_count++] = object;
}

// Whether a joint that something elsewhere is bent by is at a node or below it, so that it has to stay.
static bool has_joints_of_others(const level_search *search, uint32_t index) {
    const joint_users users = search->joint_users[index];
    const uint32_t place = search->tree_places[index];
    return users.first < place || users.last >= search->tree_ends[place];
}

// Lists the nodes that may be levels or have them, with a mesh alone or without one too. "Tree.001" may be a copy of
// "Tree", or have a "Tree.001_LOD1".
static void list_objects(level_search *search, bool has_meshes_alone) {
    search->object_count = 0;
    for (uint32_t place = 0; place < search->file->tree_count; place++) {
        const uint32_t index = search->file->tree[place];
        const gltf_node *node = get_node(search, index);
        const bool has_mesh = node->mesh != GLTF_NONE;
        const bool is_empty = !has_mesh && node->light == GLTF_NONE && node->camera == GLTF_NONE;
        const bool is_listed = has_mesh || (is_empty && !has_meshes_alone && !has_joints_of_others(search, index));
        if (!is_listed || !node->name.size) continue;
        named_object object = {.base = node->name, .place = place, .parent = node->parent};
        object.copy = take_copy_number(&object.base);
        uint32_t number;
        const bool has_number = take_level_number(&object.base, &number);
        object.rank = has_number ? 2 * number : 1;
        add_object(search, object);
        if (has_number || !object.copy.size) continue;
        object.base = node->name;
        object.copy = (cog_json_string){"", 0};
        add_object(search, object);
    }
}

// Whether some object's name has a level's number above 0, without which the file has no levels.
static bool has_numbered_object(const gltf_file *file) {
    for (uint32_t i = 0; i < file->tree_count; i++) {
        cog_json_string name = file->nodes[file->tree[i]].name;
        uint32_t number;
        take_copy_number(&name);
        if (take_level_number(&name, &number) && number) return true;
    }
    return false;
}

// ---- which object is whose level

static bool is_level(const level_search *search, uint32_t index) {
    return search->found_levels[index].full_node != GLTF_NONE;
}

static bool is_below(const level_search *search, uint32_t index, uint32_t above) {
    const uint32_t place = search->tree_places[index], first = search->tree_places[above];
    return place > first && place < search->tree_ends[first];
}

// The one of the full objects, sorted by their copies' numbers, that is of the same copy; else the first.
static const named_object *find_same_copy(const named_object *full, uint32_t count, cog_json_string copy) {
    uint32_t first = 0, end = count;
    while (first < end) {
        const uint32_t middle = first + (end - first) / 2;
        if (gltf_compare_strings(full[middle].copy, copy) < 0) first = middle + 1;
        else end = middle;
    }
    return first < count && gltf_compare_strings(full[first].copy, copy) == 0 ? &full[first] : full;
}

// Notes whose level an object is, unless it is a level already. One with a mesh is none of one without. One without
// stands for what is below it, so it is none of what it is below itself, or has below it.
static void note_level(level_search *search, const named_object *object, const named_object *full) {
    const uint32_t *tree = search->file->tree;
    const uint32_t index = tree[object->place];
    const uint32_t full_node = tree[full->place];
    if (is_level(search, index)) return;
    const uint32_t mesh = get_node(search, index)->mesh;
    if (mesh != GLTF_NONE ? get_node(search, full_node)->mesh == GLTF_NONE
                          : is_below(search, index, full_node) || is_below(search, full_node, index))
        return;
    search->found_levels[index] = (found_level){.node = index,
                                                .full_node = full_node,
                                                .mesh = mesh,
                                                .rank = object->rank,
                                                .place = object->place,
                                                .is_other_copy = gltf_compare_strings(object->copy, full->copy) != 0};
}

// Finds the levels among the objects of one group each, a lowest number's being full ones. "Tree_LOD0" is never a
// level.
static void find_levels_in_groups(level_search *search) {
    sort_objects(search);
    const named_object *objects = search->objects;
    for (uint32_t first = 0, end; first < search->object_count; first = end) {
        uint32_t full_count = 1;
        for (end = first + 1; end < search->object_count && compare_groups(&objects[first], &objects[end]) == 0; end++)
            full_count += objects[end].rank == objects[first].rank;
        for (uint32_t i = first + full_count; i < end; i++)
            if (objects[i].rank > 1)
                note_level(search, &objects[i], find_same_copy(&objects[first], full_count, objects[i].copy));
    }
}

// Finds the levels among the nodes with a mesh, or among all, those with none.
static void find_levels(level_search *search, bool has_meshes_alone) {
    list_objects(search, has_meshes_alone);
    find_levels_in_groups(search);
    for (uint32_t i = 0; i < search->object_count; i++) search->objects[i].parent = GLTF_NONE;
    find_levels_in_groups(search);
    // The full one that a level found among its neighbours may be a level itself, of one elsewhere, which comes before
    // it, since its number is lower.
    for (uint32_t i = 0; i < search->object_count; i++) {
        const uint32_t index = search->file->tree[search->objects[i].place];
        if (!is_level(search, index)) continue;
        uint32_t *full_node = &search->found_levels[index].full_node;
        if (is_level(search, *full_node)) *full_node = search->found_levels[*full_node].full_node;
    }
}

// ---- what the model is made of then

static void measure_tree(level_search *search) {
    const gltf_file *file = search->file;
    for (uint32_t place = 0; place < file->tree_count; place++) {
        search->tree_places[file->tree[place]] = place;
        search->tree_ends[place] = place + 1;
    }
    for (uint32_t place = file->tree_count; place > 0; place--) {
        const uint32_t parent = file->nodes[file->tree[place - 1]].parent;
        if (parent == GLTF_NONE) continue;
        uint32_t *end = &search->tree_ends[search->tree_places[parent]];
        if (*end < search->tree_ends[place - 1]) *end = search->tree_ends[place - 1];
    }
}

// ---- skins

static bool is_in_tree(const level_search *search, uint32_t index) {
    const uint32_t place = search->tree_places[index];
    return place < search->file->tree_count && search->file->tree[place] == index;
}

// The skin that bends the mesh of a node, whose joints are all in the tree; GLTF_NONE for none.
static uint32_t get_bending_skin(const level_search *search, uint32_t index) {
    const uint32_t skin = gltf_get_mesh_skin(search->file, get_node(search, index));
    return skin != GLTF_NONE && search->skins[skin].is_whole ? skin : GLTF_NONE;
}

static void add_users(joint_users *users, joint_users more) {
    if (users->first > more.first) users->first = more.first;
    if (users->last < more.last) users->last = more.last;
}

// Finds which skins are whole, and which objects each bends, once it is known which are levels.
static void find_skin_users(level_search *search) {
    const gltf_file *file = search->file;
    for (uint32_t i = 0; i < file->skin_count; i++) {
        const gltf_node_list joints = file->skins[i].joints;
        bool is_whole = joints.count;
        for (uint32_t at = 0; at < joints.count && is_whole; at++)
            is_whole = is_in_tree(search, file->node_indices[joints.first + at]);
        search->skins[i] = (skin_use){.users = no_users, .is_whole = is_whole};
    }
    for (uint32_t place = 0; place < file->tree_count; place++) {
        const uint32_t index = file->tree[place], skin = get_bending_skin(search, index);
        if (skin == GLTF_NONE) continue;
        search->skins[skin].has_object = true;
        if (!is_level(search, index)) add_users(&search->skins[skin].users, (joint_users){place, place});
    }
}

// Joins the skins of the levels to those of their full meshes. False where the data is wrong, which fails the model.
static bool join_skins(level_search *search, const found_level *found, uint32_t found_count,
                       const cog_mat4 *matrices) {
    search->joined = allocate(search, found_count, sizeof *search->joined);
    for (uint32_t i = 0; i < found_count; i++)
        if (found[i].skin != GLTF_NONE && found[i].full_skin != GLTF_NONE)
            search->joined[search->joined_count++] =
                (gltf_joined_skin){.full_skin = found[i].full_skin, .skin = found[i].skin};
    char problem[GLTF_PROBLEM_SIZE];
    if (gltf_join_skins(search->file, search->has_motions_alone ? nullptr : matrices, search->joined,
                        &search->joined_count, problem))
        return true;
    core_api->resource_fail(search->res, "%s", problem);
    return false;
}

// Finds what needs the joints at each node or below it: whatever their skins bend that is no level, and everything for
// a skin that bends nothing, which a game's own mesh may have.
static void find_joint_users(level_search *search) {
    const gltf_file *file = search->file;
    for (uint32_t i = 0; i < file->node_count; i++) search->joint_users[i] = no_users;
    for (uint32_t i = 0; i < file->skin_count; i++) {
        const gltf_node_list joints = file->skins[i].joints;
        const joint_users users = search->skins[i].has_object ? search->skins[i].users : (joint_users){0, GLTF_NONE};
        for (uint32_t at = 0; at < joints.count; at++)
            add_users(&search->joint_users[file->node_indices[joints.first + at]], users);
    }
    for (uint32_t i = file->tree_count; i > 0; i--) {
        const uint32_t index = file->tree[i - 1], parent = file->nodes[index].parent;
        if (parent != GLTF_NONE) add_users(&search->joint_users[parent], search->joint_users[index]);
    }
}

// Finds the joints that only levels need, and that hold nothing of the artist's: they go with the levels.
static bool *find_idle_joints(const level_search *search) {
    const gltf_file *file = search->file;
    bool *is_idle = allocate(search, file->node_count, sizeof *is_idle);
    bool *holds_content = allocate(search, file->node_count, sizeof *holds_content);
    for (uint32_t i = 0; i < file->skin_count; i++) {
        const gltf_node_list joints = file->skins[i].joints;
        for (uint32_t at = 0; at < joints.count; at++) is_idle[file->node_indices[joints.first + at]] = true;
    }
    for (uint32_t i = file->tree_count; i > 0; i--) {
        const uint32_t index = file->tree[i - 1];
        const gltf_node *node = &file->nodes[index];
        holds_content[index] |= (node->mesh != GLTF_NONE && !is_level(search, index)) || node->light != GLTF_NONE ||
                                node->camera != GLTF_NONE;
        if (node->parent != GLTF_NONE) holds_content[node->parent] |= holds_content[index];
        is_idle[index] &= !holds_content[index] && search->joint_users[index].first > search->joint_users[index].last;
    }
    return is_idle;
}

// Leaves out the skins that bend nothing any more, now that the tree is shorter.
static void leave_out_skins(const level_search *search) {
    gltf_file *file = search->file;
    bool *is_used = allocate(search, file->skin_count, sizeof *is_used);
    for (uint32_t i = 0; i < file->tree_count; i++) {
        const uint32_t skin = get_bending_skin(search, file->tree[i]);
        if (skin != GLTF_NONE) is_used[skin] = true;
    }
    for (uint32_t i = 0; i < file->skin_count; i++) {
        if (!search->skins[i].has_object || is_used[i]) continue;
        file->skins[i].is_left_out = true;
        file->skins[i].joints.count = 0;
    }
}

// What of a level's own is lost with it, by the level that it is below.
typedef struct lost_objects {
    uint32_t count, first;
} lost_objects;

static void warn_of_lost_objects(const level_search *search, const lost_objects *lost) {
    for (uint32_t i = 0; i < search->file->tree_count; i++) {
        const lost_objects *of = &lost[search->file->tree[i]];
        if (!of->count) continue;
        const cog_json_string first = get_node(search, of->first)->name;
        warn_of_level(search, search->file->tree[i], "is a level of detail by its name, so what is below it is left "
                                                     "out, but for levels: nodes[%" PRIu32 "] \"%.*s\", the first of "
                                                     "%" PRIu32,
                      of->first, get_shown_size(first), first.ptr, of->count);
    }
}

static bool has_content(const gltf_node *node) {
    return node->mesh != GLTF_NONE || node->light != GLTF_NONE || node->camera != GLTF_NONE || node->extras.ptr;
}

// Marks the levels, all below them, and the joints that they alone need, as left out. A level that has its own full
// object below it, or joints of others', stays for those to stand on, without its mesh.
static void leave_out_levels(level_search *search) {
    gltf_file *file = search->file;
    const bool *is_idle = find_idle_joints(search);
    lost_objects *lost = allocate(search, file->node_count, sizeof *lost);
    uint32_t *levels_above = allocate(search, file->node_count, sizeof *levels_above); // of those left out below one
    for (uint32_t i = 0; i < file->tree_count; i++) {
        const uint32_t index = file->tree[i], parent = file->nodes[index].parent;
        if (parent != GLTF_NONE && search->is_left_out[parent]) {
            search->is_left_out[index] = true;
            levels_above[index] = is_level(search, parent) ? parent : levels_above[parent];
            if (levels_above[index] == GLTF_NONE) continue; // below such a joint, which holds nothing
            lost_objects *of = &lost[levels_above[index]];
            if (!is_level(search, index) && has_content(&file->nodes[index]) && !of->count++) of->first = index;
        } else if (is_level(search, index)) {
            search->is_left_out[index] = !is_below(search, search->found_levels[index].full_node, index) &&
                                         !has_joints_of_others(search, index);
        } else if (is_idle[index]) {
            search->is_left_out[index] = true;
            levels_above[index] = GLTF_NONE;
        }
    }
    warn_of_lost_objects(search, lost);
}

// Takes what is left out from the file's tree, and the clips' channels that move it.
static void shorten_tree(level_search *search) {
    gltf_file *file = search->file;
    uint32_t count = 0;
    for (uint32_t i = 0; i < file->tree_count; i++) {
        const uint32_t index = file->tree[i];
        if (!search->is_left_out[index]) {
            file->tree[count++] = index;
            if (is_level(search, index)) file->nodes[index].mesh = GLTF_NONE;
        } else if (file->nodes[index].parent == GLTF_NONE) file->top_count--;
    }
    file->tree_count = count;
    uint32_t channel_count = 0;
    for (uint32_t i = 0; i < file->clip_count; i++) {
        gltf_clip *clip = &file->clips[i];
        const uint32_t first = clip->first_channel, end = first + clip->channel_count;
        clip->first_channel = channel_count;
        for (uint32_t at = first; at < end; at++)
            if (!search->is_left_out[file->channels[at].node]) file->channels[channel_count++] = file->channels[at];
        clip->channel_count = channel_count - clip->first_channel;
    }
    file->channel_count = channel_count;
}

// ---- where a level stands

static cog_mat4 *find_matrices(const level_search *search) {
    const gltf_file *file = search->file;
    cog_mat4 *matrices = allocate(search, file->node_count, sizeof *matrices);
    for (uint32_t i = 0; i < file->tree_count; i++) {
        const uint32_t index = file->tree[i];
        const gltf_node *node = &file->nodes[index];
        const cog_mat4 own = cog_mat4_trs(node->position, node->rotation, node->scale);
        matrices[index] = node->parent == GLTF_NONE ? own : cog_mat4_mul(matrices[node->parent], own);
    }
    return matrices;
}

const gltf_placing *gltf_make_placing(cog_resource res, const cog_mat4 *full, const cog_mat4 *level) {
    if (memcmp(full, level, sizeof *full) == 0) return nullptr;
    const cog_mat4 between = cog_mat4_mul(cog_mat4_invert(*full), *level);
    const float determinant = gltf_measure_determinant(&between);
    for (uint32_t i = 0; i < 16; i++)
        if (!isfinite(between.m[i])) return nullptr;
    const cog_mat4 inverse = cog_mat4_invert(between);
    if (!isfinite(determinant) || determinant == 0 || inverse.m[15] == 0) return nullptr;
    gltf_placing *placing = core_api->resource_alloc(res, sizeof *placing);
    *placing = (gltf_placing){.positions = between, .normals = cog_mat4_identity(), .is_mirrored = determinant < 0};
    // The inverse, turned over its diagonal, by which normals stay upright on what is stretched.
    const float length = cbrtf(fabsf(determinant));
    for (uint32_t column = 0; column < 3; column++)
        for (uint32_t row = 0; row < 3; row++)
            placing->normals.m[column * 4 + row] = inverse.m[row * 4 + column] * length;
    return placing;
}

// ---- a mesh's levels

static uint32_t count_mesh_triangles(const gltf_file *file, uint32_t mesh) {
    const gltf_primitive *primitives = &file->primitives[file->meshes[mesh].first_primitive];
    uint64_t count = 0;
    for (uint32_t i = 0; i < file->meshes[mesh].primitive_count; i++) {
        if (!gltf_has_triangles(&primitives[i])) continue;
        const uint32_t corners = primitives[i].indices == GLTF_NONE ? primitives[i].positions : primitives[i].indices;
        count += gltf_count_triangles(&primitives[i], file->accessors[corners].count);
    }
    return count < UINT32_MAX ? (uint32_t)count : UINT32_MAX;
}

// What match_parts works in, for one level after another, since a file may have many.
typedef struct part_matching {
    uint32_t *first_parts; // by a material, last for none, the first part with it; all GLTF_NONE between two levels
    uint32_t *next_parts;  // by a level's part, the next one of the same material
    bool *is_taken;        // by a level's part
} part_matching;

static part_matching make_part_matching(const level_search *search) {
    const gltf_file *file = search->file;
    uint32_t most_parts = 0;
    for (uint32_t i = 0; i < file->mesh_count; i++)
        if (most_parts < file->meshes[i].primitive_count) most_parts = file->meshes[i].primitive_count;
    const part_matching matching = {allocate(search, file->material_count + (size_t)1, sizeof *matching.first_parts),
                                    allocate(search, most_parts, sizeof *matching.next_parts),
                                    allocate(search, most_parts, sizeof *matching.is_taken)};
    for (uint32_t i = 0; i <= file->material_count; i++) matching.first_parts[i] = GLTF_NONE;
    return matching;
}

static uint32_t *get_first_part(const level_search *search, const part_matching *matching, const gltf_primitive *part) {
    return &matching->first_parts[part->material == GLTF_NONE ? search->file->material_count : part->material];
}

// Puts a level's parts that are not taken, whose materials the full mesh lacks, in the places that have none, in their
// order, and warns of those that find none.
static void place_other_parts(const level_search *search, const found_level *level, const bool *is_taken,
                              uint32_t *parts) {
    const gltf_file *file = search->file;
    const gltf_mesh *full = &file->meshes[level->full_mesh];
    const gltf_primitive *full_parts = &file->primitives[full->first_primitive];
    uint32_t place = 0, left_out_count = 0, first_left_out = 0;
    for (uint32_t i = 0; i < file->meshes[level->mesh].primitive_count; i++) {
        if (is_taken[i]) continue;
        while (place < full->primitive_count && (parts[place] != GLTF_NONE || !gltf_has_triangles(&full_parts[place])))
            place++;
        if (place < full->primitive_count) parts[place] = i;
        else if (!left_out_count++) first_left_out = i;
    }
    if (left_out_count)
        warn_of_level(search, level->node, "has more materials than nodes[%" PRIu32 "], whose level of detail it is, "
                                           "has places for, so what has them is left out: meshes[%" PRIu32
                                           "].primitives[%" PRIu32 "], the first of %" PRIu32,
                      level->full_node, level->mesh, first_left_out, left_out_count);
}

// Finds which primitive of a level's mesh is drawn in the place of each of the full mesh's: one of its material, the
// first for the first, and for those that have none the level's others, in their order.
static uint32_t *match_parts(const level_search *search, const found_level *found, const part_matching *matching) {
    const gltf_file *file = search->file;
    const gltf_mesh *full = &file->meshes[found->full_mesh], *level = &file->meshes[found->mesh];
    const gltf_primitive *full_parts = &file->primitives[full->first_primitive];
    const gltf_primitive *level_parts = &file->primitives[level->first_primitive];
    uint32_t *parts = allocate(search, full->primitive_count, sizeof *parts);
    for (uint32_t i = level->primitive_count; i > 0; i--) {
        uint32_t *head = get_first_part(search, matching, &level_parts[i - 1]);
        matching->next_parts[i - 1] = *head;
        matching->is_taken[i - 1] = !gltf_has_triangles(&level_parts[i - 1]);
        if (!matching->is_taken[i - 1]) *head = i - 1;
    }
    for (uint32_t i = 0; i < full->primitive_count; i++) {
        uint32_t *head = get_first_part(search, matching, &full_parts[i]);
        parts[i] = gltf_has_triangles(&full_parts[i]) ? *head : GLTF_NONE;
        if (parts[i] == GLTF_NONE) continue;
        matching->is_taken[parts[i]] = true;
        *head = matching->next_parts[parts[i]];
    }
    place_other_parts(search, found, matching->is_taken, parts);
    for (uint32_t i = 0; i < level->primitive_count; i++)
        *get_first_part(search, matching, &level_parts[i]) = GLTF_NONE;
    return parts;
}

static int compare_found_levels(const void *a, const void *b) {
    const found_level *left = a, *right = b;
    int order = compare_numbers(left->full_mesh, right->full_mesh);
    if (!order) order = compare_numbers(left->rank, right->rank);
    if (!order) order = compare_numbers(left->is_other_copy, right->is_other_copy);
    return order ? order : compare_numbers(left->place, right->place);
}

// Lists the levels with a mesh, by their full meshes and their numbers, before any is left out. Gives how many they
// are.
static uint32_t list_found_levels(const level_search *search, found_level *listed) {
    const gltf_file *file = search->file;
    uint32_t count = 0;
    for (uint32_t i = 0; i < file->tree_count; i++) {
        found_level level = search->found_levels[file->tree[i]];
        if (level.full_node == GLTF_NONE || level.mesh == GLTF_NONE) continue;
        level.full_mesh = file->nodes[level.full_node].mesh;
        level.skin = get_bending_skin(search, level.node);
        level.full_skin = get_bending_skin(search, level.full_node);
        listed[count++] = level;
    }
    if (count) qsort(listed, count, sizeof *listed, compare_found_levels);
    return count;
}

// The size that an artist gives a level by its object's custom property; 0 for none. Warns of one that is no size.
static float read_given_pixels(const level_search *search, uint32_t node) {
    cog_json in = cog_json_open(get_node(search, node)->extras);
    if (!get_node(search, node)->extras.ptr || cog_json_get_type(&in) != COG_JSON_OBJECT) return 0;
    float pixels = 0;
    bool is_wrong = false;
    cog_json_string name;
    cog_json_begin_object(&in);
    while (cog_json_take_field(&in, &name)) {
        if (!cog_json_is_equal(name, "lod_pixels")) {
            cog_json_skip(&in);
            continue;
        }
        const bool is_number = cog_json_get_type(&in) == COG_JSON_NUMBER;
        pixels = is_number ? cog_json_read_float(&in) : 0;
        if (!is_number) cog_json_skip(&in);
        is_wrong = !(pixels > 0) || !isfinite(pixels);
    }
    if (is_wrong) warn_of_level(search, node, "has a lod_pixels that is no number above 0, which is left out");
    return is_wrong ? 0 : pixels;
}

// Finds the skin that a level is bent by, joined to its full mesh's, NULL for none. False where its vertices could not
// be bent by the skin of each object with the full mesh: too many joints, or several skins, which fewest_joints are the
// fewest of, and a joint that one of them has not.
static bool find_level_skin(const level_search *search, const found_level *level, const uint32_t *fewest_joints,
                            const gltf_joined_skin **joined) {
    *joined = nullptr;
    if (level->skin == GLTF_NONE || level->full_skin == GLTF_NONE) return true;
    *joined = gltf_find_joined_skin(search->joined, search->joined_count, level->full_skin, level->skin);
    return *joined && (*joined)->most_number < fewest_joints[level->full_mesh];
}

// Finds how many joints each mesh has that several skins bend, by the skin with the fewest, before they are joined.
// GLTF_NONE for the others.
static uint32_t *count_fewest_joints(const level_search *search) {
    const gltf_file *file = search->file;
    uint32_t *fewest = allocate(search, file->mesh_count, sizeof *fewest);
    uint32_t *first_skins = allocate(search, file->mesh_count, sizeof *first_skins);
    for (uint32_t i = 0; i < file->mesh_count; i++) fewest[i] = first_skins[i] = GLTF_NONE;
    for (uint32_t i = 0; i < file->tree_count; i++) {
        const uint32_t index = file->tree[i], mesh = file->nodes[index].mesh, skin = get_bending_skin(search, index);
        if (skin == GLTF_NONE || is_level(search, index)) continue;
        if (first_skins[mesh] == GLTF_NONE) first_skins[mesh] = skin;
        if (first_skins[mesh] == skin) continue;
        const uint32_t counts[] = {file->skins[first_skins[mesh]].joints.count, file->skins[skin].joints.count};
        for (uint32_t k = 0; k < 2; k++)
            if (fewest[mesh] > counts[k]) fewest[mesh] = counts[k];
    }
    return fewest;
}

// Makes the levels of one mesh, those found of it, count long, one for each number.
static void make_levels(const level_search *search, const found_level *found, uint32_t count,
                        const uint32_t *fewest_joints, const part_matching *matching, gltf_artist_levels *levels,
                        uint32_t *item_count) {
    const gltf_file *file = search->file;
    gltf_run *run = &levels->meshes[found->full_mesh];
    run->first = *item_count;
    float pixels = INFINITY;
    uint32_t triangle_count = count_mesh_triangles(file, found->full_mesh);
    const found_level *last = nullptr; // of a number, its first
    for (const found_level *level = found; level < found + count; level++) {
        if (last && last->rank == level->rank) {
            if (last->mesh != level->mesh)
                warn_of_level(search, level->node, "has the number of nodes[%" PRIu32 "], another level of detail of "
                                                   "nodes[%" PRIu32 "], so it is left out", last->node,
                              level->full_node);
            continue;
        }
        last = level;
        if (run->count == COG_MESH_MAX_LODS - 1) {
            warn_of_level(search, level->node, "is left out: nodes[%" PRIu32 "] has %d levels of detail before it, "
                                               "which is the most", level->full_node, COG_MESH_MAX_LODS);
            continue;
        }
        const gltf_joined_skin *skin;
        if (!find_level_skin(search, level, fewest_joints, &skin)) {
            warn_of_level(search, level->node, "is left out: its skin has joints that those of nodes[%" PRIu32 "] and "
                                               "its copies, whose level of detail it is, cannot take over",
                          level->full_node);
            continue;
        }
        pixels = scene_find_level_pixels(read_given_pixels(search, level->node), pixels, triangle_count,
                                         search->triangle_pixels);
        const uint32_t own_count = count_mesh_triangles(file, level->mesh);
        if (own_count > triangle_count)
            warn_of_level(search, level->node, "has %" PRIu32 " triangles, more than the %" PRIu32 " of the level of "
                                               "detail before it", own_count, triangle_count);
        if (own_count) triangle_count = own_count; // one of points or lines draws nothing
        levels->items[(*item_count)++] = (gltf_artist_level){
            .mesh = level->mesh,
            .node = level->node,
            .full_node = level->full_node,
            .skin = skin,
            .parts = match_parts(search, level, matching),
            .pixels = pixels};
        run->count++;
    }
}

// Notes which meshes the model has no more, now that its tree is shorter.
static void note_left_out_meshes(const level_search *search, const found_level *found, uint32_t found_count,
                                 bool *is_left_out) {
    const gltf_file *file = search->file;
    for (uint32_t i = 0; i < file->node_count; i++)
        if (search->is_left_out[i] && file->nodes[i].mesh != GLTF_NONE) is_left_out[file->nodes[i].mesh] = true;
    for (uint32_t i = 0; i < found_count; i++) is_left_out[found[i].mesh] = true;
    for (uint32_t i = 0; i < file->tree_count; i++)
        if (file->nodes[file->tree[i]].mesh != GLTF_NONE) is_left_out[file->nodes[file->tree[i]].mesh] = false;
}

bool gltf_find_artist_levels(gltf_file *file, cog_resource res, const char *id, bool has_motions_alone,
                             gltf_artist_levels *levels) {
    *levels = (gltf_artist_levels){};
    if (!has_numbered_object(file)) return true;
    level_search search = {.file = file, .id = id, .has_motions_alone = has_motions_alone, .res = res,
                           .triangle_pixels = scene_api->get_detail_settings().triangle_pixels};
    const uint32_t count = file->node_count;
    search.skins = allocate(&search, file->skin_count, sizeof *search.skins);
    search.joint_users = allocate(&search, count, sizeof *search.joint_users);
    search.found_levels = allocate(&search, count, sizeof *search.found_levels);
    search.tree_places = allocate(&search, count, sizeof *search.tree_places);
    search.tree_ends = allocate(&search, file->tree_count, sizeof *search.tree_ends);
    search.is_left_out = allocate(&search, count, sizeof *search.is_left_out);
    search.objects = allocate(&search, 2 * (size_t)file->tree_count, sizeof *search.objects);
    for (uint32_t i = 0; i < count; i++) search.found_levels[i].full_node = GLTF_NONE;
    measure_tree(&search);
    find_levels(&search, true);
    const cog_mat4 *matrices = find_matrices(&search);
    find_skin_users(&search);
    const uint32_t *fewest_joints = count_fewest_joints(&search);
    found_level *found = allocate(&search, file->tree_count, sizeof *found);
    const uint32_t found_count = list_found_levels(&search, found);
    if (!join_skins(&search, found, found_count, matrices)) return false;
    find_joint_users(&search);
    find_levels(&search, false); // further ones are empties alone
    leave_out_levels(&search);
    shorten_tree(&search);
    leave_out_skins(&search);
    if (has_motions_alone) return true;

    levels->meshes = allocate(&search, file->mesh_count, sizeof *levels->meshes);
    levels->is_left_out = allocate(&search, file->mesh_count, sizeof *levels->is_left_out);
    levels->matrices = matrices;
    levels->items = allocate(&search, found_count, sizeof *levels->items);
    note_left_out_meshes(&search, found, found_count, levels->is_left_out);
    const part_matching matching = make_part_matching(&search);
    uint32_t item_count = 0;
    for (uint32_t first = 0, end; first < found_count; first = end) {
        end = first + 1;
        while (end < found_count && found[end].full_mesh == found[first].full_mesh) end++;
        if (!levels->is_left_out[found[first].full_mesh])
            make_levels(&search, &found[first], end - first, fewest_joints, &matching, levels, &item_count);
    }
    return true;
}
