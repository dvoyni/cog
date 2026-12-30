// A file's clips made into motions (clips.h; architecture.md, Models, Skeletons, skins and clips). Which nodes they
// move from their rest is found first, since some of the skeletons are made of those, and then, of the meshes that are
// below none, which have their morph targets moved, since those get one too; then which clip is a motion of which
// skeleton, and by which name, in the file's order; and then each motion is made by itself, on any thread.
//
// A channel of a node that is no joint, or that is the root, is left out. One of weights is a track for each of its
// mesh's morph targets that it takes from its default, whatever its node is.

#include "gltf/clips.h"
#include "core/api.h"
#include "mesh_anim/api.h"

#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

constexpr int most_name_bytes = 64; // of a clip's or a node's name that a message shows

static void *allocate(const gltf_clips *clips, size_t size) {
    return clips->file->memory.alloc(clips->file->memory.payload, size);
}

// How a message names an animation or a node: by its number and, in quotes, its name.
static const char *describe(const char *kind, uint32_t index, cog_json_string name) {
    const size_t size = 128;
    char *text = core_api->arena_alloc(core_api->get_thread_arena(), size, 1);
    const int length = name.size < (size_t)most_name_bytes ? (int)name.size : most_name_bytes;
    if (length) snprintf(text, size, "%s[%" PRIu32 "] \"%.*s\"", kind, index, length, name.ptr);
    else snprintf(text, size, "%s[%" PRIu32 "]", kind, index);
    return text;
}

static const char *describe_clip(const gltf_clips *clips, uint32_t index) {
    return describe("animations", index, clips->file->clips[index].name);
}

static const char *describe_node(const gltf_clips *clips, uint32_t index) {
    return describe("nodes", index, clips->file->nodes[index].name);
}

// ---- what is not read

bool gltf_has_pointer_clip(const gltf_file *file) {
    for (uint32_t i = 0; i < file->clip_count; i++)
        if (file->clips[i].has_pointers) return true;
    return false;
}

void gltf_log_unread_clips(const gltf_file *file, const char *id) {
    if (gltf_has_pointer_clip(file))
        core_api->log(COG_LOG_INFO, "\"%s\": its clips move what KHR_animation_pointer names, which cog does not read, "
                                    "left out", id);
}

// ---- which skeleton a clip is a motion of

static const gltf_channel *get_channel(const gltf_clips *clips, uint32_t clip, uint32_t index) {
    return &clips->file->channels[clips->file->clips[clip].first_channel + index];
}

// The one top node of the model, which is its root; GLTF_NONE where the loader adds that.
static uint32_t get_root(const gltf_file *file) {
    return file->top_count == 1 ? file->tree[0] : GLTF_NONE;
}

// The skeleton that the node at index is a joint of, and not its character; GLTF_NONE for none.
static uint32_t get_moved_skeleton(const gltf_clips *clips, uint32_t index) {
    return clips->character_skeletons[index] == GLTF_NONE ? clips->skeletons->joint_skeletons[index] : GLTF_NONE;
}

static const uint32_t *find_character_skeletons(const gltf_clips *clips) {
    const uint32_t count = clips->file->node_count;
    uint32_t *found = allocate(clips, count * sizeof *found);
    for (uint32_t i = 0; i < count; i++) found[i] = GLTF_NONE;
    for (uint32_t i = 0; i < clips->skeletons->count; i++) {
        const uint32_t character = clips->skeletons->items[i].character;
        if (character != GLTF_NONE) found[character] = i;
    }
    return found;
}

static const uint32_t *find_target_skeletons(const gltf_clips *clips) {
    const gltf_file *file = clips->file;
    const gltf_skeletons *skeletons = clips->skeletons;
    uint32_t added = GLTF_NONE; // that of the root that the loader adds
    for (uint32_t i = 0; i < skeletons->count; i++)
        if (skeletons->items[i].character == GLTF_NONE) added = i;
    uint32_t *found = allocate(clips, file->node_count * sizeof *found);
    for (uint32_t i = 0; i < file->node_count; i++) found[i] = GLTF_NONE;
    for (uint32_t i = 0; i < file->tree_count; i++) {
        const uint32_t node = file->tree[i], parent = file->nodes[node].parent;
        found[node] = clips->character_skeletons[node];
        if (found[node] == GLTF_NONE) found[node] = skeletons->joint_skeletons[node];
        if (found[node] == GLTF_NONE) found[node] = parent == GLTF_NONE ? added : found[parent];
    }
    for (uint32_t i = 0; i < file->node_count; i++)
        if (skeletons->mesh_skeletons[i] != GLTF_NONE) found[i] = skeletons->mesh_skeletons[i];
    return found;
}

static void find_skeletons_of_nodes(gltf_clips *clips) {
    clips->character_skeletons = find_character_skeletons(clips);
    clips->target_skeletons = find_target_skeletons(clips);
}

// Chooses the skeleton that the clip at index moves most of, by its channels, without those that keep a joint at rest
// where skips_rest, or, where it moves no joint, that of the character it moves. counts has a 0 for each skeleton, and
// is left so.
static uint32_t choose_skeleton_by(const gltf_clips *clips, uint32_t index, bool skips_rest, uint32_t *counts) {
    const gltf_clip *clip = &clips->file->clips[index];
    const uint32_t channel_count = clip->channel_count;
    uint32_t chosen = GLTF_NONE, moved = GLTF_NONE, moved_count = 0;
    for (uint32_t i = 0; i < channel_count; i++) {
        if (skips_rest && !clips->channel_moves[clip->first_channel + i]) continue;
        const gltf_channel *channel = get_channel(clips, index, i);
        if (channel->kind == GLTF_WEIGHTS) continue;
        const uint32_t node = channel->node, skeleton = get_moved_skeleton(clips, node);
        if (skeleton == GLTF_NONE) {
            if (moved == GLTF_NONE) moved = clips->character_skeletons[node];
            continue;
        }
        moved_count += !counts[skeleton]++;
        if (chosen == GLTF_NONE || counts[skeleton] > counts[chosen]) chosen = skeleton;
    }
    for (uint32_t i = 0; i < channel_count; i++) {
        const uint32_t skeleton = get_moved_skeleton(clips, get_channel(clips, index, i)->node);
        if (skeleton != GLTF_NONE) counts[skeleton] = 0;
    }
    if (moved_count > 1)
        core_api->log(COG_LOG_WARN, "\"%s\": %s moves joints of %" PRIu32 " skeletons, and is a motion of skeleton %"
                                    PRIu32 " alone, whose it moves most", clips->id, describe_clip(clips, index),
                      moved_count, chosen);
    return chosen == GLTF_NONE ? moved : chosen;
}

// The skeleton of the first mesh whose morph targets the clip at index moves, of those that have one, a mesh known to
// leave their defaults before the others; GLTF_NONE for none.
static uint32_t find_first_target_skeleton(const gltf_clips *clips, uint32_t index) {
    const gltf_clip *clip = &clips->file->clips[index];
    uint32_t first = GLTF_NONE;
    for (uint32_t i = 0; i < clip->channel_count; i++) {
        const gltf_channel *channel = get_channel(clips, index, i);
        if (channel->mesh == GLTF_NONE) continue;
        const uint32_t skeleton = clips->target_skeletons[channel->node];
        if (clips->channel_moves[clip->first_channel + i]) return skeleton;
        if (first == GLTF_NONE) first = skeleton;
    }
    return first;
}

static uint32_t choose_skeleton(const gltf_clips *clips, uint32_t index, uint32_t *counts) {
    uint32_t chosen = choose_skeleton_by(clips, index, true, counts);
    if (chosen == GLTF_NONE) chosen = find_first_target_skeleton(clips, index);
    return chosen == GLTF_NONE ? choose_skeleton_by(clips, index, false, counts) : chosen;
}

// Warns of each clip that moves the root.
static void warn_of_moved_root(const gltf_clips *clips) {
    const uint32_t root = get_root(clips->file);
    for (uint32_t i = 0; i < clips->file->clip_count; i++) {
        const gltf_clip *clip = &clips->file->clips[i];
        for (uint32_t at = clip->first_channel; at < clip->first_channel + clip->channel_count; at++) {
            const gltf_channel *channel = &clips->file->channels[at];
            if (channel->node != root || channel->kind == GLTF_WEIGHTS || !clips->channel_moves[at]) continue;
            core_api->log(COG_LOG_WARN, "\"%s\": %s moves %s, the root, whose place is the game's, so that is left "
                                        "out: what is to move goes below an empty", clips->id, describe_clip(clips, i),
                          describe_node(clips, root));
            break;
        }
    }
}

// ---- names

// A clip or a track, by its number, and the name that it goes by.
typedef struct numbered_name {
    const char *name;
    uint32_t number;
} numbered_name;

static int compare_names(const void *a, const void *b) {
    const char *left = ((const numbered_name *)a)->name, *right = ((const numbered_name *)b)->name;
    return left == right ? 0 : strcmp(left, right); // one, where nodes share a mesh
}

static int compare_numbered_names(const void *a, const void *b) {
    const uint32_t left = ((const numbered_name *)a)->number, right = ((const numbered_name *)b)->number;
    const int by_name = compare_names(a, b);
    return by_name ? by_name : left < right ? -1 : left > right;
}

// Finds the name that each clip's motion is had by, into names: the file's, or, for a clip with none or one that a clip
// before it has, its number. One whose number is another's name is no motion.
static void find_names(const gltf_clips *clips, const char **names) {
    static const char repeated[] = "";
    const uint32_t count = clips->file->clip_count;
    numbered_name *named = allocate(clips, count * sizeof *named);
    uint32_t named_count = 0;
    for (uint32_t i = 0; i < count; i++) {
        names[i] = gltf_copy_text(clips->file, clips->file->clips[i].name);
        if (names[i] && *names[i]) named[named_count++] = (numbered_name){names[i], i};
        else names[i] = nullptr;
    }
    if (named_count) qsort(named, named_count, sizeof *named, compare_numbered_names);
    uint32_t kept_count = 0;
    for (uint32_t i = 0; i < named_count; i++) {
        if (kept_count && compare_names(&named[kept_count - 1], &named[i]) == 0) names[named[i].number] = repeated;
        else named[kept_count++] = named[i];
    }
    for (uint32_t i = 0; i < count; i++) {
        if (clips->motions[i].skeleton == GLTF_NONE || (names[i] && names[i] != repeated)) continue;
        constexpr size_t number_size = sizeof "4294967295";
        char *number = allocate(clips, number_size);
        snprintf(number, number_size, "%" PRIu32, i);
        const bool is_repeated = names[i];
        names[i] = number;
        if (kept_count && bsearch(&(numbered_name){.name = number}, named, kept_count, sizeof *named, compare_names)) {
            core_api->log(COG_LOG_WARN, "\"%s\": %s goes by its number, which is another's name, so it is left out",
                          clips->id, describe_clip(clips, i));
            clips->motions[i].skeleton = GLTF_NONE;
        } else if (is_repeated)
            core_api->log(COG_LOG_WARN, "\"%s\": %s: a clip before it has that name too, so this one is "
                                        "\"%s#motion/%s\"", clips->id, describe_clip(clips, i), clips->id, number);
    }
}

static cog_motion get_motion_id(const gltf_clips *clips, const char *name) {
    const size_t size = strlen(clips->id) + strlen(name) + sizeof "#motion/";
    char *id = core_api->arena_alloc(core_api->get_thread_arena(), size, 1);
    snprintf(id, size, "%s#motion/%s", clips->id, name);
    return (cog_motion){core_api->resource_id(id).id};
}

void gltf_find_motions(gltf_clips *clips) {
    gltf_file *file = clips->file;
    if (!file->clip_count) return;
    clips->motions = allocate(clips, file->clip_count * sizeof *clips->motions);
    for (uint32_t i = 0; i < file->clip_count; i++) clips->motions[i] = (gltf_clip_motion){.skeleton = GLTF_NONE};
    if (clips->skeletons->count) {
        find_skeletons_of_nodes(clips);
        const size_t counts_size = clips->skeletons->count * sizeof(uint32_t);
        uint32_t *counts = memset(allocate(clips, counts_size), 0, counts_size);
        for (uint32_t i = 0; i < file->clip_count; i++)
            clips->motions[i].skeleton = choose_skeleton(clips, i, counts);
    }
    warn_of_moved_root(clips);
    const char **names = allocate(clips, file->clip_count * sizeof *names);
    find_names(clips, names);
    for (uint32_t i = 0; i < file->clip_count; i++) {
        if (clips->motions[i].skeleton == GLTF_NONE) continue;
        clips->motions[i].handle = get_motion_id(clips, names[i]);
        gltf_note_clip_views(file, i);
    }
}

// ---- keys

// Reads the numbers of an accessor's elements: where they lie, where those are floats one after another, and else in
// the thread's arena. False where its data is wrong, which fails the model.
static bool read_numbers(const gltf_clips *clips, uint32_t index, const float **numbers) {
    const gltf_accessor *accessor = &clips->file->accessors[index];
    const uint32_t width = accessor->component_count;
    char problem[GLTF_PROBLEM_SIZE];
    if (accessor->component == GLTF_FLOAT && !accessor->sparse.count) {
        gltf_element_array elements;
        gltf_read_elements(clips->file, index, &elements, problem); // not sparse, so nothing of it is wrong
        if (elements.stride == width * sizeof(float) && (uintptr_t)elements.at % alignof(float) == 0) {
            *numbers = (const float *)elements.at;
            return true;
        }
    }
    float *read = COG_ARENA_ALLOC_ARRAY(core_api->get_thread_arena(), float, (size_t)accessor->count * width);
    if (!gltf_read_floats(clips->file, index, read, problem)) {
        core_api->resource_fail(clips->res, "%s", problem);
        return false;
    }
    *numbers = read;
    return true;
}

// How many steps go from one of a curve's keys to the next, seconds later: 60 a second, which no screen shows the lines
// between, and no more than leave the lines of a slow one about a thousandth of the way from it.
static uint32_t count_curve_steps(float seconds) {
    const float steps = ceilf(seconds * 60);
    return steps < 1 ? 1 : steps < GLTF_MOST_CURVE_STEPS ? (uint32_t)steps : GLTF_MOST_CURVE_STEPS;
}

// Makes a curve's keys into keys that lines join. The file's own, each a tangent, the value and a tangent, stay among
// them.
static void straighten_curve(cog_motion_track *track, uint32_t width) {
    cog_arena *arena = core_api->get_thread_arena();
    size_t most = track->key_count;
    for (uint32_t i = 1; i < track->key_count; i++)
        most += count_curve_steps(track->times[i] - track->times[i - 1]) - 1;
    float *times = COG_ARENA_ALLOC_ARRAY(arena, float, most);
    float *values = COG_ARENA_ALLOC_ARRAY(arena, float, most * width);
    uint32_t count = 0;
    for (uint32_t i = 0; i < track->key_count; i++) {
        const float *key = track->values + (size_t)i * 3 * width, *next = key + (size_t)3 * width;
        const float begin = track->times[i];
        times[count] = begin;
        memcpy(values + (size_t)count++ * width, key + width, width * sizeof *values);
        if (i + 1 == track->key_count) break;
        const float end = track->times[i + 1], seconds = end - begin;
        const uint32_t step_count = count_curve_steps(seconds);
        for (uint32_t step = 1; step < step_count; step++) {
            const float t = (float)step / (float)step_count, time = begin + t * seconds;
            if (time <= times[count - 1] || time >= end) continue; // as floats have it, where keys are that near
            const float square = t * t, cube = square * t;
            for (uint32_t c = 0; c < width; c++)
                values[(size_t)count * width + c] = (2 * cube - 3 * square + 1) * key[width + c] +
                                                    seconds * (cube - 2 * square + t) * key[2 * width + c] +
                                                    (3 * square - 2 * cube) * next[width + c] +
                                                    seconds * (cube - square) * next[c];
            times[count++] = time;
        }
    }
    track->times = times;
    track->values = values;
    track->key_count = count;
}

static const char *find_times_problem(const cog_motion_track *track) {
    if (!track->key_count) return "has no key";
    for (uint32_t i = 0; i < track->key_count; i++) {
        if (!isfinite(track->times[i])) return "has a time that is not a finite number";
        if (i && track->times[i] <= track->times[i - 1]) return "has times that do not rise";
    }
    return nullptr;
}

static const char *find_values_problem(const cog_motion_track *track, uint32_t width) {
    const size_t count = (size_t)track->key_count * width;
    for (size_t i = 0; i < count; i++)
        if (!isfinite(track->values[i])) return "has a value that is not a finite number";
    return nullptr;
}

// Reads a channel's keys into track, which keeps its joint, each key of weights with all of its targets' numbers, with
// why it cannot be used in *problem, NULL where it can. False where its data is wrong, which fails the model.
static bool read_keys(const gltf_clips *clips, const gltf_channel *channel, cog_motion_track *track,
                      const char **problem) {
    static const cog_motion_track_kind kinds[] = {
        [GLTF_TURN] = COG_MOTION_TRACK_TURN,
        [GLTF_MOVE] = COG_MOTION_TRACK_MOVE,
        [GLTF_SCALE] = COG_MOTION_TRACK_SCALE,
        [GLTF_WEIGHTS] = COG_MOTION_TRACK_MORPH,
    };
    const gltf_clip_sampler *sampler = &clips->file->clip_samplers[channel->sampler];
    const uint32_t width = gltf_count_key_numbers(clips->file, channel);
    track->kind = kinds[channel->kind];
    track->is_stepped = sampler->interpolation == GLTF_STEP;
    track->key_count = clips->file->accessors[sampler->times].count;
    if (!read_numbers(clips, sampler->times, &track->times) || !read_numbers(clips, sampler->values, &track->values))
        return false;
    *problem = find_times_problem(track);
    if (*problem) return true;
    if (sampler->interpolation == GLTF_CUBIC) straighten_curve(track, width);
    *problem = find_values_problem(track, width);
    return true;
}

// ---- which nodes the clips move

// Whether a track has its node anywhere but where the file does.
static bool is_moving(const cog_motion_track *track, const gltf_node *node) {
    const bool is_turn = track->kind == COG_MOTION_TRACK_TURN;
    const cog_vec3 *vector = track->kind == COG_MOTION_TRACK_MOVE ? &node->position : &node->scale;
    const float *rest = is_turn ? &node->rotation.x : &vector->x;
    const uint32_t width = is_turn ? 4 : 3;
    for (uint32_t i = 0; i < track->key_count; i++) {
        const float *value = track->values + (size_t)i * width;
        float dot = 0, largest = is_turn, difference = 0;
        for (uint32_t c = 0; c < width; c++) dot += value[c] * rest[c];
        const float sign = is_turn && dot < 0 ? -1 : 1; // q and -q being one rotation
        for (uint32_t c = 0; c < width; c++) {
            largest = fmaxf(largest, fmaxf(fabsf(value[c]), fabsf(rest[c])));
            difference = fmaxf(difference, fabsf(sign * value[c] - rest[c]));
        }
        if (difference > 1e-4f * largest) return true;
    }
    return false;
}

bool gltf_unpack_model_view(cog_resource res, gltf_file *file, uint32_t index) {
    uint8_t *unpacked = file->memory.alloc(file->memory.payload, (size_t)file->views[index].size);
    if (!gltf_unpack_view(file, index, unpacked)) {
        core_api->resource_fail(res, "bufferViews[%" PRIu32 "]: its data packed by meshopt is damaged", index);
        return false;
    }
    file->views[index].unpacked = unpacked;
    return true;
}

// Unpacks the views of an accessor that are packed. False where one's data is damaged, which fails the model.
static bool unpack_accessor(const gltf_clips *clips, uint32_t index) {
    const gltf_accessor *accessor = &clips->file->accessors[index];
    const uint32_t views[] = {accessor->view, accessor->sparse.count ? accessor->sparse.index_view : GLTF_NONE,
                              accessor->sparse.count ? accessor->sparse.value_view : GLTF_NONE};
    for (uint32_t i = 0; i < sizeof views / sizeof *views; i++) {
        if (views[i] == GLTF_NONE) continue;
        const gltf_view *view = &clips->file->views[views[i]];
        if (view->packing != GLTF_NOT_PACKED && !view->unpacked &&
            !gltf_unpack_model_view(clips->res, clips->file, views[i]))
            return false;
    }
    return true;
}

// Whether some key, of width numbers each, takes the target at index from its default.
static bool is_target_moved(const cog_motion_track *keys, uint32_t width, uint32_t index, float weight) {
    constexpr float tolerance = 1e-4f; // which shows on no mesh
    for (uint32_t i = 0; i < keys->key_count; i++)
        if (fabsf(keys->values[(size_t)i * width + index] - weight) > tolerance) return true;
    return false;
}

// Whether the keys of a channel of weights take some target of its mesh from its default.
static bool is_shaping(const gltf_clips *clips, const gltf_channel *channel, const cog_motion_track *keys) {
    const gltf_mesh_targets *targets = &clips->targets[channel->mesh];
    const uint32_t width = gltf_count_key_numbers(clips->file, channel);
    for (uint32_t i = 0; i < targets->count; i++)
        if (is_target_moved(keys, width, i, targets->weights[i])) return true;
    return false;
}

// Reads whether the channel at index moves its node, or, for one of weights, its mesh. One that cannot be played is
// taken to, but for the root's place, so that the clip's motion warns of it. False where its data is wrong, which fails
// the model.
static bool read_move(const gltf_clips *clips, uint32_t index) {
    const gltf_channel *channel = &clips->file->channels[index];
    const gltf_clip_sampler *sampler = &clips->file->clip_samplers[channel->sampler];
    if (!unpack_accessor(clips, sampler->times) || !unpack_accessor(clips, sampler->values)) return false;
    cog_arena *arena = core_api->get_thread_arena();
    const size_t mark = core_api->arena_mark(arena);
    cog_motion_track track = {};
    const char *problem;
    const bool is_right = read_keys(clips, channel, &track, &problem);
    const bool is_weights = channel->kind == GLTF_WEIGHTS;
    bool *moves = &clips->channel_moves[index];
    if (is_right && problem) *moves = is_weights || channel->node != get_root(clips->file);
    else if (is_right && is_weights) *moves = is_shaping(clips, channel, &track);
    else if (is_right) *moves = is_moving(&track, &clips->file->nodes[channel->node]);
    clips->is_unread[index] = false;
    core_api->arena_reset_to(arena, mark);
    return is_right;
}

// Reads the channels of skins' joints that are not read yet, for which joints a clip moves with what else it does.
static bool read_unread_moves(const gltf_clips *clips) {
    for (uint32_t i = 0; i < clips->file->channel_count; i++)
        if (clips->is_unread[i] && !read_move(clips, i)) return false;
    return true;
}

bool gltf_find_moves(gltf_clips *clips) {
    const gltf_file *file = clips->file;
    const uint32_t root = get_root(file);
    bool *is_skin_joint = memset(allocate(clips, file->node_count), 0, file->node_count);
    for (uint32_t i = 0; i < file->skin_count; i++)
        for (uint32_t at = 0; at < file->skins[i].joints.count; at++)
            is_skin_joint[file->node_indices[file->skins[i].joints.first + at]] = true;
    if (root != GLTF_NONE) is_skin_joint[root] = false;
    clips->channel_moves = allocate(clips, file->channel_count * sizeof *clips->channel_moves);
    clips->is_unread = allocate(clips, file->channel_count * sizeof *clips->is_unread);
    bool has_moved_node = false;
    for (uint32_t i = 0; i < file->channel_count; i++) {
        const uint32_t node = file->channels[i].node;
        const bool is_weights = file->channels[i].kind == GLTF_WEIGHTS;
        clips->channel_moves[i] = !is_weights;
        clips->is_unread[i] = !is_weights && is_skin_joint[node];
        if (is_weights || clips->is_unread[i]) continue;
        if (!read_move(clips, i)) return false;
        has_moved_node |= node != root && clips->channel_moves[i];
    }
    return !has_moved_node || read_unread_moves(clips);
}

bool gltf_find_shaped_meshes(gltf_clips *clips, bool *has_any) {
    *has_any = false;
    bool has_weights = false;
    for (uint32_t i = 0; i < clips->file->channel_count; i++) has_weights |= clips->file->channels[i].mesh != GLTF_NONE;
    if (!has_weights) return true;
    find_skeletons_of_nodes(clips);
    for (uint32_t i = 0; i < clips->file->channel_count; i++) {
        const gltf_channel *channel = &clips->file->channels[i];
        if (channel->mesh == GLTF_NONE || clips->target_skeletons[channel->node] != GLTF_NONE) continue;
        if (!read_move(clips, i)) return false;
        *has_any |= clips->channel_moves[i];
    }
    return !*has_any || read_unread_moves(clips);
}

// ---- making a motion

// The channels of a clip read into tracks, and what is wrong with those that are not.
typedef struct clip_reading {
    cog_motion_track *tracks;
    uint32_t *nodes; // whose channel each is of, until drop_repeated_targets
    uint32_t track_count;
    uint32_t left_out_count, first_left_out; // channels, and the number of the first of them
    const char *problem;                     // its
} clip_reading;

// What the channels of a clip read so far move of a node.
typedef struct moved_node {
    uint32_t node;
    uint8_t kinds; // a bit for each
} moved_node;

// Notes what a channel moves, in a table of slot_count places, a power of 2 above how many channels there are. False
// where one before it moves the same.
static bool note_moved(moved_node *slots, size_t slot_count, const gltf_channel *channel) {
    size_t slot = channel->node & (slot_count - 1);
    while (slots[slot].kinds && slots[slot].node != channel->node) slot = (slot + 1) & (slot_count - 1);
    const uint8_t kind = (uint8_t)(1u << channel->kind);
    if (slots[slot].kinds & kind) return false;
    slots[slot] = (moved_node){channel->node, slots[slot].kinds | kind};
    return true;
}

static void add_track(clip_reading *reading, const gltf_channel *channel, cog_motion_track track) {
    reading->nodes[reading->track_count] = channel->node;
    reading->tracks[reading->track_count++] = track;
}

// How many tracks a channel is made into at most.
static uint32_t count_most_tracks(const gltf_clips *clips, const gltf_channel *channel) {
    if (channel->kind != GLTF_WEIGHTS) return 1;
    return channel->mesh == GLTF_NONE ? 0 : clips->targets[channel->mesh].count;
}

// Reads a channel of weights into a track for each target that it takes from its default, for a motion of that
// skeleton. What is wrong with it is in *problem, and false is given, as by read_keys.
static bool read_weights(const gltf_clips *clips, const gltf_channel *channel, uint32_t skeleton,
                         clip_reading *reading, const char **problem) {
    if (channel->mesh == GLTF_NONE) {
        *problem = "moves the morph targets of a node that has none";
        return true;
    }
    cog_motion_track keys = {};
    if (!read_keys(clips, channel, &keys, problem)) return false;
    if (*problem) return true;
    const gltf_mesh_targets *targets = &clips->targets[channel->mesh];
    const uint32_t width = gltf_count_key_numbers(clips->file, channel);
    for (uint32_t i = 0; i < targets->count; i++) {
        if (!is_target_moved(&keys, width, i, targets->weights[i])) continue;
        if (clips->target_skeletons[channel->node] != skeleton) {
            *problem = "moves the morph targets of a mesh that is not the motion's character's";
            return true;
        }
        float *weights = COG_ARENA_ALLOC_ARRAY(core_api->get_thread_arena(), float, keys.key_count);
        for (uint32_t key = 0; key < keys.key_count; key++) weights[key] = keys.values[(size_t)key * width + i];
        cog_motion_track track = keys;
        track.values = weights;
        track.target = targets->names[i];
        add_track(reading, channel, track);
    }
    return true;
}

// Whether two tracks of a target move it alike.
static bool has_same_weights(const cog_motion_track *a, const cog_motion_track *b) {
    const size_t size = a->key_count * sizeof(float);
    return a->is_stepped == b->is_stepped && a->key_count == b->key_count && memcmp(a->times, b->times, size) == 0 &&
           memcmp(a->values, b->values, size) == 0;
}

// Leaves out each track of a target that one before it, another mesh's, is for too, and warns of those that move it in
// another way.
static void drop_repeated_targets(const gltf_clips *clips, uint32_t index, clip_reading *reading) {
    numbered_name *named = COG_ARENA_ALLOC_ARRAY(core_api->get_thread_arena(), numbered_name, reading->track_count);
    uint32_t named_count = 0;
    for (uint32_t i = 0; i < reading->track_count; i++)
        if (reading->tracks[i].target) named[named_count++] = (numbered_name){reading->tracks[i].target, i};
    if (named_count) qsort(named, named_count, sizeof *named, compare_numbered_names);
    uint32_t first = 0, different_count = 0, kept = 0, left_out = 0;
    for (uint32_t i = 1; i < named_count; i++) {
        if (compare_names(&named[first], &named[i]) != 0) {
            first = i;
            continue;
        }
        cog_motion_track *track = &reading->tracks[named[i].number];
        if (!has_same_weights(&reading->tracks[named[first].number], track) && !different_count++) {
            kept = named[first].number;
            left_out = named[i].number;
        }
        track->key_count = 0;
    }
    if (different_count)
        core_api->log(COG_LOG_WARN, "\"%s\": %s moves morph target \"%.*s\" in one way on %s and in another on %s, the "
                                    "first of %" PRIu32 " such, each of which goes the first way on both", clips->id,
                      describe_clip(clips, index), most_name_bytes, reading->tracks[kept].target,
                      describe_node(clips, reading->nodes[kept]), describe_node(clips, reading->nodes[left_out]),
                      different_count);
    uint32_t count = 0;
    for (uint32_t i = 0; i < reading->track_count; i++)
        if (reading->tracks[i].key_count) reading->tracks[count++] = reading->tracks[i];
    reading->track_count = count;
}

static bool read_clip(const gltf_clips *clips, uint32_t index, clip_reading *reading) {
    const uint32_t channel_count = clips->file->clips[index].channel_count, skeleton = clips->motions[index].skeleton;
    size_t slot_count = 1;
    while (slot_count <= channel_count) slot_count *= 2;
    cog_arena *arena = core_api->get_thread_arena();
    moved_node *slots = COG_ARENA_ALLOC_ARRAY(arena, moved_node, slot_count);
    memset(slots, 0, slot_count * sizeof *slots);
    size_t most_tracks = 0;
    for (uint32_t i = 0; i < channel_count; i++) most_tracks += count_most_tracks(clips, get_channel(clips, index, i));
    *reading = (clip_reading){.tracks = COG_ARENA_ALLOC_ARRAY(arena, cog_motion_track, most_tracks),
                              .nodes = COG_ARENA_ALLOC_ARRAY(arena, uint32_t, most_tracks)};
    for (uint32_t i = 0; i < channel_count; i++) {
        const gltf_channel *channel = get_channel(clips, index, i);
        const bool is_weights = channel->kind == GLTF_WEIGHTS;
        if (!is_weights && get_moved_skeleton(clips, channel->node) != skeleton) continue;
        const char *problem = nullptr;
        if (!note_moved(slots, slot_count, channel)) problem = "moves what one before it does";
        else if (is_weights) {
            if (!read_weights(clips, channel, skeleton, reading, &problem)) return false;
        } else {
            cog_motion_track track = {.joint = clips->joint_names[channel->node]};
            if (!read_keys(clips, channel, &track, &problem)) return false;
            if (!problem) add_track(reading, channel, track);
        }
        if (problem && !reading->left_out_count++) {
            reading->first_left_out = channel->number;
            reading->problem = problem;
        }
    }
    drop_repeated_targets(clips, index, reading);
    return true;
}

bool gltf_create_motion(const gltf_clips *clips, uint32_t index) {
    cog_arena *arena = core_api->get_thread_arena();
    const size_t mark = core_api->arena_mark(arena);
    clip_reading reading;
    bool is_right = read_clip(clips, index, &reading);
    if (is_right && reading.left_out_count)
        core_api->log(COG_LOG_WARN, "\"%s\": %s: channels[%" PRIu32 "] %s, the first of %" PRIu32 " left out",
                      clips->id, describe_clip(clips, index), reading.first_left_out, reading.problem,
                      reading.left_out_count);
    if (is_right) {
        const gltf_clip_motion *motion = &clips->motions[index];
        is_right = mesh_anim_api->motion_create((cog_resource){motion->handle.id},
                                                &(cog_motion_desc){clips->handles[motion->skeleton], reading.tracks,
                                                                   reading.track_count}).id;
        if (!is_right)
            core_api->resource_fail(clips->res, "%s: %s", describe_clip(clips, index), core_api->get_last_error());
    }
    core_api->arena_reset_to(arena, mark);
    return is_right;
}
