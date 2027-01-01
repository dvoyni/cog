// Which of a file's nodes are joints, of which skeleton, and which node is its character (gltf.h; architecture.md,
// Models, Skeletons, skins and clips), over the file's structure alone: it reads no data and calls no api. Before that,
// the skins of a mesh's levels of detail are joined to the full one's (Levels in a file, and those cog makes), for
// which their matrices are read.
//
// It works on the tree the model is made of, by places in its order: each node after those above it, and all below it
// right after it, so that a stretch of places is all below one of them. Where the loader adds a root, that is place 0.
//
// The skins' skeletons are found first, and then what clips move is joined to them by the same way up the tree, so a
// file whose clips move nothing else has the first alone. A mesh whose morph targets a clip moves, and that is below no
// skeleton, is joined to them as a moved node is, but is no joint, nor is a node that is on the way to it alone.
//
// It walks the tree a set number of times, however the nodes hang and however many skins there are.

#include "gltf/gltf.h"

#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// A place in the tree. The first is its own parent.
typedef struct tree_place {
    uint32_t node; // GLTF_NONE for the root that the loader adds
    uint32_t parent;
    uint32_t end;   // the place after the last one below it
    uint32_t depth;
    uint32_t jump;  // one above it, further up the deeper it is, by which any above is found in few steps
    // The one that this node, or those below it, are joints of, while the groups are found; then the one it is a joint
    // of; GLTF_NONE for none.
    uint32_t group;
    uint32_t found_count; // places of its group's joint_count that are at it or below it, seen on the way up
    bool is_member;    // of its group, whatever stands below it: a skin names it, or a clip moves it or its mesh
    bool is_bone;      // of a skin's skeleton
    bool is_character; // of a skin's skeleton, before what clips move is joined to it
    bool is_moved;     // some clip moves it from its rest
    bool is_shaped;    // some clip moves its mesh's morph targets, and it is below no other skeleton
    bool has_joint;    // it is a bone or moved, or one of its group below it is
} tree_place;

// Skins, and nodes that clips move or whose morph targets they do, that are of one skeleton, by the first of them, the
// skins before the nodes.
typedef struct joint_group {
    uint32_t leader; // one nearer to the group's first, whose own it is itself
    bool is_left_out; // a skin with no joint, or with one outside the tree, so it is in no group
    bool is_apart; // the first of those that clips tie together, as it was before groups met on the way up
    // Of the first alone:
    uint32_t joint_count; // places its top is at or above
    uint32_t joints_top; // the lowest place above its joints
    uint32_t first_place, last_place; // of those that its character is at or above, by its joints and skinned meshes
    uint32_t character; // a place
    uint32_t apart_count; // groups in it that no clip ties together
} joint_group;

typedef struct finding {
    const gltf_file *file;
    tree_place *places;
    uint32_t place_count;
    uint32_t *node_places; // GLTF_NONE for a node outside the tree
    joint_group *groups;   // a skin's, by its number, then those of the nodes that clips move or shape
    uint32_t group_count;
} finding;

static void *allocate_items(const gltf_file *file, size_t count, size_t item_size) {
    void *items = file->memory.alloc(file->memory.payload, count * item_size);
    if (count) memset(items, 0, count * item_size);
    return items;
}

static uint32_t *allocate_indices(const gltf_file *file, size_t count) {
    uint32_t *indices = file->memory.alloc(file->memory.payload, count * sizeof *indices);
    if (count) memset(indices, 0xff, count * sizeof *indices); // GLTF_NONE each
    return indices;
}

static void list_places(finding *with) {
    const gltf_file *file = with->file;
    const uint32_t added = file->top_count != 1;
    with->place_count = file->tree_count + added;
    with->places = allocate_items(file, with->place_count, sizeof *with->places);
    with->node_places = allocate_indices(file, file->node_count);
    if (added) with->places[0] = (tree_place){.node = GLTF_NONE, .group = GLTF_NONE};
    for (uint32_t i = 0; i < file->tree_count; i++) {
        const uint32_t node = file->tree[i], above = file->nodes[node].parent, at = i + added;
        const uint32_t parent = above == GLTF_NONE ? 0 : with->node_places[above];
        const tree_place *parent_place = &with->places[parent], *jump_place = &with->places[parent_place->jump];
        // Two jumps of one length above make one of both, which a number's digits do in the skew binary system.
        const bool is_doubled = parent_place->depth - jump_place->depth ==
                                jump_place->depth - with->places[jump_place->jump].depth;
        with->node_places[node] = at;
        with->places[at] = (tree_place){.node = node,
                                        .parent = parent,
                                        .depth = at ? parent_place->depth + 1 : 0,
                                        .jump = is_doubled ? jump_place->jump : parent,
                                        .group = GLTF_NONE};
    }
    for (uint32_t i = with->place_count; i > 0; i--) {
        tree_place *place = &with->places[i - 1], *parent = &with->places[place->parent];
        if (place->end < i) place->end = i;
        if (parent->end < place->end) parent->end = place->end;
    }
}

// The lowest place that is above both, or is one of them, first standing no later in the tree than last.
static uint32_t find_common_place(const finding *with, uint32_t first, uint32_t last) {
    uint32_t at = first;
    while (with->places[at].end <= last) {
        const uint32_t jump = with->places[at].jump;
        at = with->places[jump].end <= last ? jump : with->places[at].parent;
    }
    return at;
}

// ---- the groups

static uint32_t find_group(finding *with, uint32_t group) {
    joint_group *groups = with->groups;
    while (groups[group].leader != group) group = groups[group].leader = groups[groups[group].leader].leader;
    return group;
}

// Makes one group of two, GLTF_NONE for none, and gives it.
static uint32_t join_groups(finding *with, uint32_t a, uint32_t b) {
    if (a == GLTF_NONE || b == GLTF_NONE) return a == GLTF_NONE ? b : a;
    a = find_group(with, a);
    b = find_group(with, b);
    if (a == b) return a;
    const uint32_t first = a < b ? a : b, other = a < b ? b : a;
    with->groups[other].leader = first;
    with->groups[first].joint_count += with->groups[other].joint_count;
    return first;
}

// Whether a skin has joints, all of them among the nodes the model is made of.
static bool has_all_joints(const finding *with, const gltf_skin *skin) {
    for (uint32_t i = 0; i < skin->joints.count; i++)
        if (with->node_places[with->file->node_indices[skin->joints.first + i]] == GLTF_NONE) return false;
    return skin->joints.count;
}

// Puts the skins that share a joint into one group.
static void group_skins(finding *with) {
    const gltf_file *file = with->file;
    with->group_count = file->skin_count;
    with->groups = allocate_items(file, with->group_count, sizeof *with->groups);
    for (uint32_t skin = 0; skin < file->skin_count; skin++) {
        with->groups[skin].leader = skin;
        const gltf_node_list joints = file->skins[skin].joints;
        with->groups[skin].is_left_out = !has_all_joints(with, &file->skins[skin]);
        if (with->groups[skin].is_left_out) continue;
        for (uint32_t i = 0; i < joints.count; i++) {
            tree_place *place = &with->places[with->node_places[file->node_indices[joints.first + i]]];
            if (place->is_member) {
                join_groups(with, place->group, skin);
                continue;
            }
            place->is_member = true;
            place->group = skin;
            with->groups[find_group(with, skin)].joint_count++;
        }
    }
}

// Finds the lowest place above each group's joints, and gives each node between that and a joint to the group. Groups
// that meet on the way up are one: those whose joints would stand below one entity, and one whose character would be a
// joint of the other's.
static void find_joints(finding *with) {
    for (uint32_t i = with->place_count; i > 0; i--) {
        tree_place *place = &with->places[i - 1];
        if (place->group == GLTF_NONE) continue;
        const uint32_t group = place->group = find_group(with, place->group);
        place->found_count += (uint32_t)place->is_member + (uint32_t)place->is_character;
        const bool is_above_all = place->found_count == with->groups[group].joint_count;
        if (i == 1 || (is_above_all && !place->is_member)) {
            with->groups[group].joints_top = i - 1;
            // The top node itself may be a joint too, and then stands where its character does.
            if (!place->is_member) place->group = GLTF_NONE;
            continue;
        }
        tree_place *parent = &with->places[place->parent];
        parent->group = join_groups(with, parent->group, group);
        parent->found_count += place->found_count;
    }
    for (uint32_t i = 0; i < with->place_count; i++)
        if (with->places[i].group != GLTF_NONE) with->places[i].group = find_group(with, with->places[i].group);
}

// ---- the characters

// The skin that the node at a place has a mesh bent by, GLTF_NONE for none.
static uint32_t find_skin(const finding *with, uint32_t place) {
    const uint32_t index = with->places[place].node;
    if (index == GLTF_NONE) return GLTF_NONE;
    const gltf_node *node = &with->file->nodes[index];
    const uint32_t skin = gltf_get_mesh_skin(with->file, node);
    return skin == GLTF_NONE || with->groups[skin].is_left_out ? GLTF_NONE : skin;
}

// Whether one is the first of a group, which a skeleton is made of.
static bool is_first(const finding *with, uint32_t group) {
    return with->groups[group].leader == group && !with->groups[group].is_left_out;
}

// Finds the character of each group of skins: the lowest place above its joints and the meshes skinned to them, but for
// groups where one's would stand at or above the other's, each of which then has the lowest above its joints alone. The
// nodes from a group's joints up to its character are joints of it too.
static void find_characters(finding *with) {
    const uint32_t count = with->file->skin_count;
    // By a place: how many groups have their joints' top before it, and how many their character at it or above it.
    uint32_t *earlier_tops = allocate_items(with->file, with->place_count + (size_t)1, sizeof *earlier_tops);
    uint32_t *characters_above = allocate_items(with->file, with->place_count, sizeof *characters_above);
    for (uint32_t i = 0; i < count; i++) {
        joint_group *group = &with->groups[i];
        if (!is_first(with, i)) continue;
        group->character = find_common_place(with, group->first_place, group->last_place);
        earlier_tops[group->joints_top + 1]++;
        characters_above[group->character]++;
    }
    for (uint32_t i = 0; i < with->place_count; i++) earlier_tops[i + 1] += earlier_tops[i];
    for (uint32_t i = 1; i < with->place_count; i++) characters_above[i] += characters_above[with->places[i].parent];
    for (uint32_t i = 0; i < count; i++) {
        joint_group *group = &with->groups[i];
        if (!is_first(with, i)) continue;
        const uint32_t tops_below = earlier_tops[with->places[group->character].end] - earlier_tops[group->character];
        if (tops_below > 1 || characters_above[group->joints_top] > 1) group->character = group->joints_top;
        // What is between them moves the joints, an armature's scale among it. No other group has a node there: its top
        // would be below this character, or its character above these joints.
        for (uint32_t j = group->joints_top; j != group->character; j = with->places[j].parent)
            with->places[j].group = i;
    }
}

// Notes the skinned meshes, and which places each group's character is to be above.
static void find_skinned_meshes(finding *with, gltf_skeletons *skeletons) {
    for (uint32_t i = 0; i < with->file->skin_count; i++)
        with->groups[i].first_place = with->groups[i].last_place = with->groups[i].joints_top;
    for (uint32_t i = 0; i < with->place_count; i++) {
        const uint32_t skin = find_skin(with, i);
        if (skin == GLTF_NONE) continue;
        const uint32_t above = with->places[i].parent, number = find_group(with, skin);
        joint_group *group = &with->groups[number];
        if (group->first_place > above) group->first_place = above;
        if (group->last_place < above) group->last_place = above;
        skeletons->mesh_skeletons[with->places[i].node] = number; // the group's, until the skeletons have theirs
    }
}

// ---- what clips move

// Whether some clip moves it, or its mesh's morph targets where those give it a skeleton.
static bool is_moved_by_clip(const tree_place *place) {
    return place->is_moved || place->is_shaped;
}

// Notes the places of the nodes that clips move from their rest, or whose morph targets they do, and gives how many of
// them are no bones. The root is not among those moved, nor a skinned mesh with nothing below it, whose own place
// moves nothing.
static uint32_t find_moved_places(finding *with, const bool *channel_moves) {
    const gltf_file *file = with->file;
    uint32_t count = 0;
    for (uint32_t i = 0; i < file->channel_count; i++) {
        const uint32_t at = channel_moves[i] ? with->node_places[file->channels[i].node] : GLTF_NONE;
        if (at == GLTF_NONE) continue;
        tree_place *place = &with->places[at];
        if (file->channels[i].kind == GLTF_WEIGHTS) {
            count += !place->is_shaped;
            place->is_shaped = true;
            continue;
        }
        if (at == 0) continue;
        if (place->is_moved || (place->end == at + 1 && find_skin(with, at) != GLTF_NONE)) continue;
        place->is_moved = true;
        count += !place->is_bone;
    }
    return count;
}

// Gives each node that a clip moves, or whose morph targets it does, and that is no bone, a group of its own, after the
// skins', and has those count all their bones, and their character, which they are then never below.
static void begin_moved_groups(finding *with, uint32_t moved_count) {
    const uint32_t skin_count = with->file->skin_count;
    joint_group *groups = allocate_items(with->file, skin_count + (size_t)moved_count, sizeof *groups);
    if (skin_count) memcpy(groups, with->groups, skin_count * sizeof *groups);
    with->groups = groups;
    with->group_count = skin_count;
    for (uint32_t i = 0; i < skin_count; i++) {
        groups[i].joint_count = 0;
        if (!is_first(with, i)) continue;
        groups[i].joint_count = 1;
        with->places[groups[i].character].is_character = true;
    }
    for (uint32_t i = 0; i < with->place_count; i++) {
        tree_place *place = &with->places[i];
        place->has_joint = place->is_bone || place->is_moved;
        if (!place->is_bone && is_moved_by_clip(place)) {
            place->group = with->group_count++;
            groups[place->group].leader = place->group;
        }
        place->is_member = place->group != GLTF_NONE;
        place->found_count = 0;
        if (place->is_member) groups[place->group].joint_count++;
    }
}

// Makes one group of moved nodes that stand one below another, but for the bones of two skins.
static void join_nested_nodes(finding *with) {
    uint32_t *nearest = allocate_indices(with->file, with->place_count); // the moved place above each
    for (uint32_t i = 1; i < with->place_count; i++) {
        const tree_place *place = &with->places[i];
        const uint32_t above = with->places[place->parent].is_moved ? place->parent : nearest[place->parent];
        nearest[i] = above;
        if (place->is_moved && above != GLTF_NONE && !(place->is_bone && with->places[above].is_bone))
            join_groups(with, with->places[above].group, place->group);
    }
}

// The group of the node that a channel moves, or whose morph targets; GLTF_NONE where it moves none.
static uint32_t find_moved_group(finding *with, const bool *channel_moves, uint32_t channel) {
    const uint32_t at = with->node_places[with->file->channels[channel].node];
    if (!channel_moves[channel] || at == GLTF_NONE || !is_moved_by_clip(&with->places[at])) return GLTF_NONE;
    return find_group(with, with->places[at].group);
}

// Makes one group of what each clip moves, but for groups of two skins: of those it is the one the clip moves most.
static void join_nodes_of_clips(finding *with, const bool *channel_moves) {
    const gltf_file *file = with->file;
    uint32_t *counts = allocate_items(file, file->skin_count, sizeof *counts);
    for (uint32_t i = 0; i < file->clip_count; i++) {
        const uint32_t first = file->clips[i].first_channel, end = first + file->clips[i].channel_count;
        uint32_t chosen = GLTF_NONE;
        for (uint32_t at = first; at < end; at++) {
            const uint32_t group = find_moved_group(with, channel_moves, at);
            if (group >= file->skin_count) continue; // of no skin, whose groups are named by the lowest
            counts[group]++;
            if (chosen == GLTF_NONE || counts[group] > counts[chosen]) chosen = group;
        }
        for (uint32_t at = first; at < end; at++) {
            const uint32_t group = find_moved_group(with, channel_moves, at);
            if (group < file->skin_count) counts[group] = 0;
            else if (group != GLTF_NONE) chosen = join_groups(with, chosen, group);
        }
    }
}

// Takes out of the groups the nodes with no joint at or below them: the meshes whose morph targets alone are moved, and
// the ways up from them.
static void leave_out_ways_to_meshes(finding *with) {
    for (uint32_t i = with->place_count; i > 1; i--) {
        tree_place *place = &with->places[i - 1], *parent = &with->places[place->parent];
        if (!place->has_joint) place->group = GLTF_NONE;
        else if (place->group != GLTF_NONE && parent->group == place->group) parent->has_joint = true;
    }
    if (!with->places[0].is_bone) with->places[0].group = GLTF_NONE; // where its mesh is one of those
}

// Finds the groups again, of the skins' skeletons and of the nodes that clips move, and their characters: a node on the
// way up from a moved one is a joint, and groups that meet there, or below one entity, are one.
static void join_moved_nodes(finding *with, const bool *channel_moves) {
    const uint32_t moved_count = find_moved_places(with, channel_moves);
    if (!moved_count) return;
    begin_moved_groups(with, moved_count);
    join_nested_nodes(with);
    join_nodes_of_clips(with, channel_moves);
    for (uint32_t i = 0; i < with->place_count; i++)
        if (is_moved_by_clip(&with->places[i]))
            with->groups[find_group(with, with->places[i].group)].is_apart = true;
    find_joints(with);
    leave_out_ways_to_meshes(with);
    for (uint32_t i = 0; i < with->group_count; i++) {
        joint_group *group = &with->groups[i];
        group->character = group->joints_top;
        if (group->is_apart) with->groups[find_group(with, i)].apart_count++;
    }
}

// ---- what is found

gltf_skeletons gltf_find_skeletons(const gltf_file *file, const bool *channel_moves) {
    finding with = {.file = file};
    list_places(&with);
    group_skins(&with);
    find_joints(&with);
    gltf_skeletons skeletons = {
        .joints = allocate_indices(file, file->tree_count),
        .joint_skeletons = allocate_indices(file, file->node_count),
        .mesh_skeletons = allocate_indices(file, file->node_count),
        .skin_skeletons = allocate_indices(file, file->skin_count),
        .has_entity = allocate_items(file, file->node_count, sizeof *skeletons.has_entity),
    };
    find_skinned_meshes(&with, &skeletons);
    find_characters(&with);
    for (uint32_t i = 0; i < with.place_count; i++) with.places[i].is_bone = with.places[i].group != GLTF_NONE;
    join_moved_nodes(&with, channel_moves);

    skeletons.items = allocate_items(file, with.group_count, sizeof *skeletons.items);
    uint32_t *numbers = allocate_indices(file, with.group_count); // of the groups' skeletons
    for (uint32_t i = 0; i < with.group_count; i++) {
        if (!is_first(&with, i)) continue;
        numbers[i] = skeletons.count;
        skeletons.items[skeletons.count++] = (gltf_skeleton){.character = with.places[with.groups[i].character].node,
                                                             .apart_count = with.groups[i].apart_count};
    }
    for (uint32_t i = 0; i < file->skin_count; i++) skeletons.skin_skeletons[i] = numbers[find_group(&with, i)];
    for (uint32_t i = 0; i < with.place_count; i++) {
        const uint32_t node = with.places[i].node;
        if (node == GLTF_NONE) continue;
        if (skeletons.mesh_skeletons[node] != GLTF_NONE)
            skeletons.mesh_skeletons[node] = numbers[find_group(&with, skeletons.mesh_skeletons[node])];
        if (with.places[i].group == GLTF_NONE) continue;
        skeletons.joint_skeletons[node] = numbers[with.places[i].group];
        skeletons.has_entity[node] = !with.places[i].is_bone;
        skeletons.items[numbers[with.places[i].group]].joint_count++;
    }
    for (uint32_t i = 1; i < skeletons.count; i++)
        skeletons.items[i].first_joint = skeletons.items[i - 1].first_joint + skeletons.items[i - 1].joint_count;
    for (uint32_t i = 0; i < skeletons.count; i++) skeletons.items[i].joint_count = 0;
    for (uint32_t i = 0; i < file->tree_count; i++) {
        const uint32_t node = file->tree[i];
        if (skeletons.joint_skeletons[node] == GLTF_NONE) continue;
        gltf_skeleton *skeleton = &skeletons.items[skeletons.joint_skeletons[node]];
        skeletons.joints[skeleton->first_joint + skeleton->joint_count++] = node;
    }
    return skeletons;
}

// ---- skins joined

// A joint of the full skin's.
typedef struct skin_joint {
    uint32_t node;
    uint32_t next; // the number of another of the same node, whose matrix is another; GLTF_NONE for none
    cog_mat4 bind;
} skin_joint;

typedef struct named_joint {
    cog_json_string name;
    uint32_t number;
} named_joint;

// The pairs of one full skin being joined, one after another.
typedef struct skin_joining {
    gltf_file *file;
    const cog_mat4 *matrices;
    uint32_t *first_numbers;  // by a node, the first of the full skin's joints that it is; GLTF_NONE for none
    skin_joint *joints;       // the full skin's, those added last
    uint32_t joint_count, own_count;
    uint32_t joint_capacity;  // of joints, which each full skin has after the other
    named_joint *names;       // of its own, by their names; NULL until they are looked for
    uint32_t index_capacity;  // of the file's node_indices
    uint32_t work_left;       // joints that may still be joined or looked at
} skin_joining;

constexpr uint32_t most_skin_joints = 1u << 16; // that a vertex's 16 bits tell apart
constexpr uint32_t most_joining_work = 1u << 20; // far more than real files', and a fraction of a second's

bool gltf_read_binds(const gltf_file *file, const gltf_skin *skin, cog_mat4 *binds, char *problem) {
    const uint32_t count = skin->joints.count;
    if (skin->binds) {
        memcpy(binds, skin->binds, count * sizeof *binds);
        return true;
    }
    gltf_element_array elements = {};
    if (skin->inverse_binds != GLTF_NONE && !gltf_read_elements(file, skin->inverse_binds, &elements, problem))
        return false;
    for (uint32_t i = 0; i < count; i++) {
        if (elements.at) memcpy(binds[i].m, elements.at + i * elements.stride, sizeof binds[i].m);
        else binds[i] = cog_mat4_identity();
    }
    return true;
}

// The inverse bind matrices of a skin's joints, kept with it; any at all where no data is to be read. NULL where their
// data is wrong.
static const cog_mat4 *read_binds(const skin_joining *with, gltf_skin *skin, char *problem) {
    if (skin->binds) return skin->binds;
    cog_mat4 *binds = allocate_items(with->file, skin->joints.count, sizeof *binds);
    if (with->matrices && skin->inverse_binds != GLTF_NONE &&
        !gltf_unpack_accessor(with->file, skin->inverse_binds, problem))
        return nullptr;
    if (with->matrices && !gltf_read_binds(with->file, skin, binds, problem)) return nullptr;
    return skin->binds = binds;
}

static void add_skin_joint(skin_joining *with, uint32_t node, const cog_mat4 *bind) {
    const uint32_t number = with->joint_count++, first = with->first_numbers[node];
    with->joints[number] = (skin_joint){node, GLTF_NONE, *bind};
    if (first == GLTF_NONE) {
        with->first_numbers[node] = number;
        return;
    }
    with->joints[number].next = with->joints[first].next;
    with->joints[first].next = number;
}

static bool is_same_matrix(const cog_mat4 *a, const cog_mat4 *b) {
    for (uint32_t i = 0; i < 16; i++)
        if (a->m[i] != b->m[i]) return false;
    return true;
}

// The number of the full skin's joint at node with bind, added where there is none yet.
static uint32_t find_skin_joint(skin_joining *with, uint32_t node, const cog_mat4 *bind) {
    for (uint32_t i = with->first_numbers[node]; i != GLTF_NONE; i = with->joints[i].next) {
        if (is_same_matrix(&with->joints[i].bind, bind)) return i;
        if (with->work_left) with->work_left--;
        else break;
    }
    add_skin_joint(with, node, bind);
    return with->joint_count - 1;
}

static int compare_joint_names(const void *a, const void *b) {
    return gltf_compare_strings(((const named_joint *)a)->name, ((const named_joint *)b)->name);
}

// The number of the full skin's own joint with the name of node; GLTF_NONE for none.
static uint32_t find_joint_named_as(skin_joining *with, uint32_t node) {
    const gltf_node *nodes = with->file->nodes;
    if (!with->names) {
        with->names = allocate_items(with->file, with->own_count, sizeof *with->names);
        for (uint32_t i = 0; i < with->own_count; i++)
            with->names[i] = (named_joint){nodes[with->joints[i].node].name, i};
        qsort(with->names, with->own_count, sizeof *with->names, compare_joint_names);
    }
    const named_joint wanted = {.name = nodes[node].name};
    if (!wanted.name.size) return GLTF_NONE;
    const named_joint *found =
        bsearch(&wanted, with->names, with->own_count, sizeof *with->names, compare_joint_names);
    return found ? found->number : GLTF_NONE;
}

// a's inverse times b. False where a has none, as what is shrunk to nothing.
static bool divide_matrices(const cog_mat4 *a, const cog_mat4 *b, cog_mat4 *result) {
    const cog_mat4 inverse = cog_mat4_invert(*a);
    *result = cog_mat4_mul(inverse, *b);
    for (uint32_t i = 0; i < 16; i++)
        if (!isfinite(result->m[i])) return false;
    return inverse.m[15] != 0;
}

// What binds a joint at node as bind does, once it follows the joint at match instead, which may rest elsewhere.
static cog_mat4 move_bind(const skin_joining *with, uint32_t node, uint32_t match, cog_mat4 bind) {
    cog_mat4 between;
    if (!with->matrices || is_same_matrix(&with->matrices[match], &with->matrices[node]) ||
        !divide_matrices(&with->matrices[match], &with->matrices[node], &between))
        return bind;
    return cog_mat4_mul(between, bind);
}

// Joins a pair's skin to the full one, unless they ask for too many joints. False where its data is wrong.
static bool join_skin(skin_joining *with, gltf_joined_skin *pair, char *problem) {
    gltf_skin *skin = &with->file->skins[pair->skin];
    const uint32_t count = skin->joints.count, *nodes = &with->file->node_indices[skin->joints.first];
    if (count > with->work_left || count > most_skin_joints - with->joint_count) return true;
    with->work_left -= count;
    const cog_mat4 *binds = read_binds(with, skin, problem);
    if (!binds) return false;
    bool is_apart = true, has_way = false, is_renumbered = false;
    for (uint32_t i = 0; i < count; i++) is_apart &= with->first_numbers[nodes[i]] >= with->own_count;
    uint32_t *numbers = allocate_items(with->file, count, sizeof *numbers);
    pair->most_number = 0;
    for (uint32_t i = 0; i < count; i++) {
        uint32_t match = with->first_numbers[nodes[i]];
        cog_mat4 bind = binds[i], way;
        if (match == GLTF_NONE && is_apart) {
            match = find_joint_named_as(with, nodes[i]);
            if (match != GLTF_NONE) bind = move_bind(with, nodes[i], with->joints[match].node, bind);
        }
        numbers[i] = find_skin_joint(with, match == GLTF_NONE ? nodes[i] : with->joints[match].node, &bind);
        is_renumbered |= numbers[i] != i;
        if (pair->most_number < numbers[i]) pair->most_number = numbers[i];
        if (has_way || match >= with->own_count) continue;
        has_way = divide_matrices(&with->joints[match].bind, &bind, &way);
        if (has_way) pair->to_full = way;
    }
    if (is_renumbered) pair->numbers = numbers;
    return true;
}

// Gives the full skin the joints that it has now, in a list of its own after the file's others.
static void write_joints(skin_joining *with, gltf_skin *skin) {
    gltf_file *file = with->file;
    const uint32_t count = with->joint_count, needed = file->node_index_count + count;
    if (needed > with->index_capacity) {
        with->index_capacity = 2 * needed;
        uint32_t *larger = allocate_items(file, with->index_capacity, sizeof *larger);
        memcpy(larger, file->node_indices, file->node_index_count * sizeof *larger);
        file->node_indices = larger;
    }
    cog_mat4 *binds = allocate_items(file, count, sizeof *binds);
    for (uint32_t i = 0; i < count; i++) {
        file->node_indices[file->node_index_count + i] = with->joints[i].node;
        binds[i] = with->joints[i].bind;
    }
    skin->joints = (gltf_node_list){file->node_index_count, count};
    skin->binds = binds;
    file->node_index_count = needed;
}

// Joins the skins of count pairs to their one full skin. False where the data of one is wrong.
static bool join_to_full_skin(skin_joining *with, gltf_joined_skin *pairs, uint32_t count, char *problem) {
    gltf_file *file = with->file;
    gltf_skin *full = &file->skins[pairs->full_skin];
    size_t most_joints = full->joints.count;
    with->own_count = full->joints.count;
    with->joint_count = 0;
    with->names = nullptr;
    bool has_others = false;
    for (uint32_t i = 0; i < count; i++) {
        const bool is_own = pairs[i].skin == pairs[i].full_skin;
        pairs[i].joint_count = file->skins[pairs[i].skin].joints.count;
        pairs[i].most_number = is_own ? pairs[i].joint_count - 1 : GLTF_NONE;
        pairs[i].to_full = cog_mat4_identity();
        if (!is_own) most_joints += pairs[i].joint_count;
        has_others |= !is_own;
    }
    if (!has_others || with->own_count > most_skin_joints || with->own_count > with->work_left) return true;
    with->work_left -= with->own_count;
    const cog_mat4 *binds = read_binds(with, full, problem);
    if (!binds) return false;
    if (most_joints > most_skin_joints) most_joints = most_skin_joints;
    if (most_joints > with->joint_capacity) {
        with->joint_capacity = 2 * (uint32_t)most_joints;
        with->joints = allocate_items(file, with->joint_capacity, sizeof *with->joints);
    }
    for (uint32_t i = 0; i < with->own_count; i++)
        add_skin_joint(with, file->node_indices[full->joints.first + i], &binds[i]);
    for (uint32_t i = 0; i < count; i++)
        if (pairs[i].skin != pairs[i].full_skin && !join_skin(with, &pairs[i], problem)) return false;
    for (uint32_t i = 0; i < with->joint_count; i++) with->first_numbers[with->joints[i].node] = GLTF_NONE;
    if (with->joint_count > with->own_count) write_joints(with, full);
    return true;
}

static int compare_pairs(const void *a, const void *b) {
    const gltf_joined_skin *left = a, *right = b;
    const int order = (left->full_skin > right->full_skin) - (left->full_skin < right->full_skin);
    return order ? order : (left->skin > right->skin) - (left->skin < right->skin);
}

bool gltf_join_skins(gltf_file *file, const cog_mat4 *matrices, gltf_joined_skin *pairs, uint32_t *count,
                     char *problem) {
    if (!*count) return true;
    qsort(pairs, *count, sizeof *pairs, compare_pairs);
    uint32_t pair_count = 1;
    for (uint32_t i = 1; i < *count; i++)
        if (compare_pairs(&pairs[pair_count - 1], &pairs[i]) != 0) pairs[pair_count++] = pairs[i];
    *count = pair_count;
    skin_joining with = {.file = file,
                         .matrices = matrices,
                         .first_numbers = allocate_indices(file, file->node_count),
                         .index_capacity = file->node_index_count,
                         .work_left = most_joining_work};
    for (uint32_t first = 0, end; first < pair_count; first = end) {
        end = first + 1;
        while (end < pair_count && pairs[end].full_skin == pairs[first].full_skin) end++;
        if (!join_to_full_skin(&with, &pairs[first], end - first, problem)) return false;
    }
    return true;
}

const gltf_joined_skin *gltf_find_joined_skin(const gltf_joined_skin *pairs, uint32_t count, uint32_t full_skin,
                                              uint32_t skin) {
    const gltf_joined_skin wanted = {.full_skin = full_skin, .skin = skin};
    return count ? bsearch(&wanted, pairs, count, sizeof *pairs, compare_pairs) : nullptr;
}
