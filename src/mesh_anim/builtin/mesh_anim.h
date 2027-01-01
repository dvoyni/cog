// mesh_anim's private header: what each part of it offers the rest (architecture.md, Skeletal animation).

#ifndef COG_MESH_ANIM_H
#define COG_MESH_ANIM_H

#include "cog.h"

#include <math.h>
#include <stddef.h>
#include <stdint.h>

// mesh_anim's api's functions, which api.c puts in its struct (api.md, mesh_anim), named mesh_anim_<field>.
// Its own files call them directly; every other module reaches them through the registry.
cog_component mesh_anim_skeleton_component(void);
cog_component mesh_anim_skin_component(void);
cog_component mesh_anim_motion_state_component(void);
cog_component mesh_anim_joint_turns_component(void);
cog_component mesh_anim_joint_bind_component(void);
cog_component mesh_anim_morph_weights_component(void);
COG_THREADSAFE cog_skeleton mesh_anim_skeleton_create(cog_resource res, const cog_skeleton_desc *desc);
COG_THREADSAFE cog_skeleton mesh_anim_skeleton_get(const char *id);
COG_THREADSAFE void mesh_anim_skeleton_destroy(cog_skeleton skeleton);
COG_THREADSAFE cog_skin mesh_anim_skin_create(cog_resource res, const cog_skin_desc *desc);
COG_THREADSAFE cog_skin mesh_anim_skin_get(const char *id);
COG_THREADSAFE void mesh_anim_skin_destroy(cog_skin skin);
COG_THREADSAFE cog_motion mesh_anim_motion_create(cog_resource res, const cog_motion_desc *desc);
COG_THREADSAFE cog_motion mesh_anim_motion_get(const char *id);
COG_THREADSAFE void mesh_anim_motion_destroy(cog_motion motion);
bool mesh_anim_motion_play(cog_scene scene, cog_entity character, const char *body_part, cog_motion motion,
                           cog_motion_end end, float fade_seconds);
bool mesh_anim_motion_play_mix(cog_scene scene, cog_entity character, const char *body_part,
                               const cog_motion *motions, const float *weights, uint32_t count,
                               float fade_seconds);
bool mesh_anim_motion_set_weights(cog_scene scene, cog_entity character, const char *body_part,
                                  const float *weights, uint32_t count);
bool mesh_anim_motion_set_speed(cog_scene scene, cog_entity character, const char *body_part, float speed);
bool mesh_anim_motion_stop(cog_scene scene, cog_entity character, const char *body_part, float fade_seconds);
float mesh_anim_motion_get_time(cog_scene scene, cog_entity character, const char *body_part);
bool mesh_anim_joint_get_transform(cog_scene scene, cog_entity character, const char *joint, cog_joint_space space,
                                   cog_transform *transform);
bool mesh_anim_joint_turn(cog_scene scene, cog_entity character, const char *joint, cog_quat rotation,
                          cog_joint_space space, cog_joint_turn_way way, float weight);
COG_THREADSAFE cog_mesh mesh_anim_morph_mesh_create(cog_resource res, cog_mesh_layout layout, cog_bytes vertices,
                                                    cog_bytes indices, const cog_morph_target *targets,
                                                    uint32_t target_count);
bool mesh_anim_morph_set_weight(cog_scene scene, cog_entity entity, const char *target, float weight);
bool mesh_anim_morph_clear_weight(cog_scene scene, cog_entity entity, const char *target);
bool mesh_anim_morph_get_weight(cog_scene scene, cog_entity entity, const char *target, float *weight);
uint32_t mesh_anim_morph_get_targets(cog_scene scene, cog_entity entity, const char **names, uint32_t capacity);

// ---- components (components.c)

// The components' ids, in the order they are registered in.
typedef struct mesh_anim_component_ids {
    cog_component skeleton;
    cog_component skin;
    cog_component motion_state;
    cog_component joint_turns;
    cog_component joint_bind;
    cog_component morph_weights;
    cog_component box_state;     // box.c's own, a mesh_anim_box_state on each mesh whose box it writes
    cog_component checked_names; // morph_weight.c's own, a mesh_anim_checked_names beside each cog_morph_weights
} mesh_anim_component_ids;

extern mesh_anim_component_ids mesh_anim_components;

// Registers the components with ecs, once, and describes them (architecture.md, ECS, Described components), as
// mesh_anim is registered, so after ecs is: the process ends with a fatal log without it, or where a component has
// a name of theirs already.
void mesh_anim_register_components(void);

// ---- poses (pose.c)

// The compiler's vector of 4 floats, which it makes each processor's own.
typedef float mesh_anim_vector __attribute__((vector_size(16)));

// The places of 4 joints one after another, each in its parent's space, a joint a lane, so that one instruction works
// on the 4. A skeleton's joints fill its groups in their order, and the lanes left over in the last stand nowhere
// else than their parent.
typedef struct mesh_anim_places {
    mesh_anim_vector rotation[4]; // x, y, z and w, together 1 long
    mesh_anim_vector position[3];
    mesh_anim_vector scale[3];
} mesh_anim_places;

// A joint's matrix, from its own space to the character's: its 3 rows, the fourth being 0, 0, 0, 1.
typedef struct mesh_anim_matrix {
    mesh_anim_vector rows[3];
} mesh_anim_matrix;

// How a character's joints stand at one moment.
typedef struct mesh_anim_pose {
    const mesh_anim_places *places;   // a group for every 4 joints
    const mesh_anim_matrix *matrices; // one for each joint
} mesh_anim_pose;

constexpr uint32_t mesh_anim_no_joint = UINT32_MAX;

// Works out the matrices of joint_count joints, which stand in places, each below the joint that parents gives it,
// one before it, or mesh_anim_no_joint. It keeps nothing and writes matrices alone, so any number of threads may
// call it, each with matrices of its own.
void mesh_anim_work_out_matrices(const uint32_t *parents, uint32_t joint_count, const mesh_anim_places *places,
                                 mesh_anim_matrix *matrices);

// A matrix of cog's form, by columns, as a joint's.
mesh_anim_matrix mesh_anim_make_matrix(const cog_mat4 *matrix);

// The matrix that does what b does, then what a does.
mesh_anim_matrix mesh_anim_multiply(const mesh_anim_matrix *a, const mesh_anim_matrix *b);

// Works out what each of a mesh's count joints does to the vertices that follow it, by the matrix of the joint of the
// character that joints gives it and by its own inverse bind matrix. It keeps nothing, as the one above.
void mesh_anim_work_out_skin(const mesh_anim_matrix *matrices, const uint32_t *joints,
                             const mesh_anim_matrix *inverse_binds, uint32_t count,
                             cog_joint_matrix *joint_matrices);

// Fills fitted with the matrices of count joints of a skeleton, each hanging from the one before it that parents gives
// it, as another skeleton's stand: joints gives each its joint there, whose matrix it takes, and one that has none,
// mesh_anim_no_joint, stands below its parent as rest has it. It keeps nothing, as mesh_anim_work_out_matrices.
void mesh_anim_fit_matrices(const mesh_anim_matrix *matrices, const uint32_t *joints, const uint32_t *parents,
                            const mesh_anim_places *rest, uint32_t count, mesh_anim_matrix *fitted);

// Where joint stands in its parent's space.
static inline cog_transform mesh_anim_get_place(const mesh_anim_places *places, uint32_t joint) {
    const mesh_anim_places *group = &places[joint / 4];
    const uint32_t lane = joint % 4;
    return (cog_transform){
        .position = {group->position[0][lane], group->position[1][lane], group->position[2][lane]},
        .rotation = {group->rotation[0][lane], group->rotation[1][lane], group->rotation[2][lane],
                     group->rotation[3][lane]},
        .scale = {group->scale[0][lane], group->scale[1][lane], group->scale[2][lane]},
    };
}

// rotation made 1 long, one of zeros turning nothing.
static inline cog_quat mesh_anim_make_unit(cog_quat rotation) {
    const float length = sqrtf(rotation.x * rotation.x + rotation.y * rotation.y + rotation.z * rotation.z +
                               rotation.w * rotation.w);
    if (length == 0) return cog_quat_identity();
    return (cog_quat){rotation.x / length, rotation.y / length, rotation.z / length, rotation.w / length};
}

// ---- poses joined (join.c)

// Fills joined with count poses of joint_count joints, each joint of given[i] by weights[i], in its parent's space. The
// weights are 0 or more and come to 1. What shows through a part of the body is one more pose. It keeps nothing, as
// mesh_anim_work_out_matrices.
void mesh_anim_join_places(const mesh_anim_places *const *given, const float *weights, uint32_t count,
                           uint32_t joint_count, mesh_anim_places *joined);

// ---- skeletons (skeleton.c)

typedef struct mesh_anim_named_joint {
    const char *name;
    uint32_t joint;
} mesh_anim_named_joint;

// A skeleton's joints, each after its parent, which its desc need not have. It never changes, but for its matches.
typedef struct mesh_anim_skeleton {
    uint32_t joint_count;
    const uint32_t *parents;            // mesh_anim_no_joint for none
    const mesh_anim_named_joint *names; // by their names
    mesh_anim_pose rest;                // while nothing plays
    struct mesh_anim_match *matches;    // match.c's: those of other skeletons with this one
} mesh_anim_skeleton;

// The joint of that name, or mesh_anim_no_joint.
uint32_t mesh_anim_find_joint(const mesh_anim_skeleton *skeleton, const char *name);

// skeleton's object while it is READY, valid until the frame ends though it is destroyed meanwhile. NULL otherwise:
// silently while it loads, failing call for one that is gone, has failed or is another type's resource.
COG_THREADSAFE const mesh_anim_skeleton *mesh_anim_read_skeleton(cog_skeleton skeleton, const char *call);

// skeleton's object while it is READY, NULL otherwise, with its state and why it is FAILED, as
// core_api->resource_object_why gives them.
COG_THREADSAFE const mesh_anim_skeleton *mesh_anim_read_skeleton_state(cog_skeleton skeleton, const char *call,
                                                                       cog_resource_state *state,
                                                                       char why[COG_RESOURCE_WHY_SIZE]);

// ---- skeletons matched (match.c)

// How a place or a scale that a motion gives a joint becomes one of the same joint in another skeleton: on two that
// stand alike at rest, it stays the same to the last bit.
typedef struct mesh_anim_proportion {
    float move;      // a place is multiplied by it, and offset added
    cog_vec3 offset; // the joint's own rest place without what move makes of the other's
    cog_vec3 scale;  // a scale is multiplied by it, axis by axis
} mesh_anim_proportion;

// How the joints of a skeleton that motions and skins were made for, source, are those of another.
typedef struct mesh_anim_match {
    cog_skeleton made_for;
    const mesh_anim_skeleton *source;        // made_for's object
    const uint32_t *joints;                  // for each of source's the other's, or mesh_anim_no_joint
    const mesh_anim_proportion *proportions; // for each of source's that the other has
    uint32_t shared_count;                   // how many it has
    // match.c's own:
    const mesh_anim_skeleton *skeleton;        // the other
    struct mesh_anim_match *next, *next_kept;  // of skeleton's, and of all there are
    bool is_told_of_motions, is_told_of_skins; // atomically: whether the log has its line
} mesh_anim_match;

// How a motion made for the skeleton made_for plays on another, skeleton, skeleton_id's object. It is made at the first
// ask and kept while both skeletons are there, valid until the frame ends though one is destroyed meanwhile. NULL where
// made_for is not there, and where no joint of the two has one name, which is an error, logged once for the pair, as is
// how many of skeleton's joints made_for has not.
COG_THREADSAFE const mesh_anim_match *mesh_anim_match_motion(const mesh_anim_skeleton *skeleton,
                                                             cog_skeleton skeleton_id, cog_skeleton made_for);

// The same for a skin, for which the log says how many of made_for's joints skeleton has not.
COG_THREADSAFE const mesh_anim_match *mesh_anim_match_skin(const mesh_anim_skeleton *skeleton,
                                                           cog_skeleton skeleton_id, cog_skeleton made_for);

// Frees the matches of skeleton with any other, before it is freed itself, on the main thread at step 2 of a frame.
void mesh_anim_drop_matches(const mesh_anim_skeleton *skeleton);

// ---- skins (skin.c)

// What a mesh's joints are, in the order its vertices count them. It never changes.
typedef struct mesh_anim_skin {
    cog_skeleton skeleton; // the one it was made for
    uint32_t joint_count;
    const uint32_t *joints;                // that skeleton's
    const mesh_anim_matrix *inverse_binds; // from the mesh's space to the joint's
    const cog_box *reaches;                // of the vertices that follow the joint, in its space
} mesh_anim_skin;

// skin's object while it is READY, valid until the frame ends though it is destroyed meanwhile. NULL otherwise:
// silently while it loads or has failed, failing call for one that is gone or is another type's resource.
COG_THREADSAFE const mesh_anim_skin *mesh_anim_read_skin(cog_skin skin, const char *call);

// ---- motions (motion.c)

// A motion's keys, which never change.
typedef struct mesh_anim_motion mesh_anim_motion;

// motion's object, valid until the frame ends though it is destroyed meanwhile. NULL, silently, while it is not READY.
COG_THREADSAFE const mesh_anim_motion *mesh_anim_read_motion(cog_motion motion);

// Whether motion is there or still loads; false, failing call, for one that is gone, has failed or is another type's
// resource.
COG_THREADSAFE bool mesh_anim_check_motion(cog_motion motion, const char *call);

// Its state, FAILED for one that is gone or is another type's resource: silently.
COG_THREADSAFE cog_resource_state mesh_anim_get_motion_state(cog_motion motion);

// Seconds from its first key to its last.
float mesh_anim_get_motion_length(const mesh_anim_motion *motion);

// The skeleton motion was made for.
cog_skeleton mesh_anim_get_motion_skeleton(const mesh_anim_motion *motion);

// Puts the joints that motion moves where they stand time seconds after its first key, and leaves the others where they
// are in places: those of the skeleton it was made for, match being NULL, or of the one that match is with. It keeps
// nothing, as mesh_anim_work_out_matrices.
void mesh_anim_read_places(const mesh_anim_motion *motion, float time, const mesh_anim_match *match,
                           mesh_anim_places *places);

// Its tracks of morph targets, each of another. One is told by its number among them.
uint32_t mesh_anim_count_morph_tracks(const mesh_anim_motion *motion);
const char *mesh_anim_get_track_target(const mesh_anim_motion *motion, uint32_t track); // its name
float mesh_anim_read_track_weight(const mesh_anim_motion *motion, uint32_t track, float time);

// Calls visit with payload and the weights of count of those tracks, in their order in tracks, at each moment that one
// of them has a key, and just before it too where one of them is stepped: between two of those each goes along a line.
// weights is there until visit returns.
void mesh_anim_visit_morph_keys(const mesh_anim_motion *motion, const uint32_t *tracks, uint32_t count,
                                void (*visit)(void *payload, const float *weights), void *payload);

// Whether motion has no track of a joint, only morph targets' if any, so that it fits any skeleton.
bool mesh_anim_is_morphs_alone(const mesh_anim_motion *motion);

// ---- motions that a file does not have (asked.c)

// A motion made under an id, as its resource holds it.
typedef struct mesh_anim_listed_motion {
    struct mesh_anim_listed_motion *next, **at; // what points to it
    const char *id;                             // NULL for one that is not in the list
} mesh_anim_listed_motion;

// Puts the motion of handle into the list of those that files have, where handle is an id's, and takes it out.
COG_THREADSAFE void mesh_anim_list_motion(mesh_anim_listed_motion *listed, uint64_t handle);
COG_THREADSAFE void mesh_anim_unlist_motion(mesh_anim_listed_motion *listed);

// Has an error logged once motion's file has loaded, where it does not have it.
COG_THREADSAFE void mesh_anim_ask_for_motion(cog_motion motion);

// What to say of a motion that its file, which has loaded, does not have, those it has listed, in the thread's arena.
// NULL for any other.
COG_THREADSAFE const char *mesh_anim_find_missing(cog_motion motion);

// ---- characters (character.c)

// The skeleton of the entity that row is, {0} for none.
cog_skeleton mesh_anim_get_skeleton(const cog_record *row);

// The parent in the tree of the entity that row is, {0} for none.
cog_entity mesh_anim_get_parent(const cog_record *row);

// The nearest entity with a skeleton at entity or above it, and its skeleton, {0} for none.
cog_entity mesh_anim_find_character_above(const cog_world_head *world, cog_entity entity, cog_skeleton *skeleton);

// What a call on a character works with.
typedef struct mesh_anim_character {
    cog_world world;
    cog_entity entity;
    cog_skeleton skeleton_id;
    const mesh_anim_skeleton *skeleton;
    double time; // its scene's clock
} mesh_anim_character;

// scene's world where entity is alive in it. {0}, silently, where it is not and for scene 0.
cog_world mesh_anim_find_world(cog_scene scene, cog_entity entity, const char *call);

// The skeleton that entity holds, there or still loading, and scene's world. {0}, failing call, for one with none, and
// silently for scene 0 and an entity not alive in that world.
cog_skeleton mesh_anim_find_skeleton(cog_scene scene, cog_entity entity, const char *call, cog_world *world);

// Finds the character that entity is in scene's world. False, failing call, for one with no skeleton, and as
// mesh_anim_read_skeleton gives NULL; silently for scene 0 and an entity not alive in that world.
bool mesh_anim_find_character(cog_scene scene, cog_entity entity, const char *call,
                              mesh_anim_character *character);

// The same, and finds the character's joint of that name. False, failing call, for a NULL name and for one that is no
// joint of its skeleton's too.
bool mesh_anim_find_character_joint(cog_scene scene, cog_entity entity, const char *name, const char *call,
                                    mesh_anim_character *character, uint32_t *joint);

// Gives entity, alive in world, component with value, of size bytes, at once, adding it where the entity has none.
void mesh_anim_write_component(cog_world world, cog_entity entity, cog_component component, const void *value,
                               size_t size, const char *call);

// How the character stands as its scene's clock does: its skeleton's rest pose while nothing plays and nothing is
// turned, else a pose worked out at the first ask and kept until the clock moves, what plays or is turned changes or,
// where a joint is turned in the world's space, its place does, so valid until the next ask or until the character is
// gone. Threads may ask of different characters at once.
mesh_anim_pose mesh_anim_get_pose(const mesh_anim_character *character);

// mesh_anim_get_pose in two parts, for many characters at once. The first reads the world and the resources, so one
// thread prepares a whole crowd: it gives the character's kept pose, to be worked out before anything else asks of it,
// or NULL for one in its skeleton's rest pose. The second then works it out where it is not yet, from what it holds
// alone, and takes no lock, so threads work out different ones side by side.
typedef struct mesh_anim_kept_pose mesh_anim_kept_pose;
mesh_anim_kept_pose *mesh_anim_prepare_pose(const mesh_anim_character *character);
void mesh_anim_work_out_pose(mesh_anim_kept_pose *kept);

// ---- what plays (playing.c)

// COG_BODY_PART_MORPHS where a body part is a joint's number: above every joint's, as it plays over them all.
constexpr uint32_t mesh_anim_morphs_part = mesh_anim_no_joint - 1;

extern const cog_motion_state mesh_anim_default_motion_state;

// A motion a character shows, where, and how far into it: what its pose follows from, with its skeleton.
typedef struct mesh_anim_showing {
    uint64_t id; // the motion's, since another may come to stand at its address
    const mesh_anim_motion *motion;
    const mesh_anim_match *match; // NULL where it was made for the character's own skeleton, moves no joint or plays on
                                  // mesh_anim_morphs_part
    float time;
    float weight; // its share of its body part, above 0
    uint32_t body_part; // the joint it plays on with all below, mesh_anim_no_joint for the whole body, or
                        // mesh_anim_morphs_part
} mesh_anim_showing;

// Fills showing with what the character's cog_motion_state comes to at its time, and gives how many: a motion of no
// weight and one on a joint the skeleton has not are left out, and so is one that is not READY or fits the skeleton in
// no joint, whose weight the others of its body part take. They come by their body parts, the whole body first, each
// other after those it lies in, and the character's morph targets last. The weights of each part come to 1 or less,
// what plays below it, the rest pose at last, showing by what is left.
uint32_t mesh_anim_list_showing(const mesh_anim_character *character,
                                mesh_anim_showing showing[COG_MOTION_MAX_PLAYING]);

// The scene's time from which other motions than now may show, or what is below them show or no longer, with nothing
// written: the character's time itself while one fades, and INFINITY for never.
typedef struct mesh_anim_steady_until {
    double on_joints; // by those that play on joints, all but those on mesh_anim_morphs_part
    double on_all;
} mesh_anim_steady_until;

mesh_anim_steady_until mesh_anim_get_steady_until(const mesh_anim_character *character);

// The seconds into what playing, one of state's, goes through, its motion or its mix's cycle, at time on the scene's
// clock: looped or held at its ends, or, where its length is below 0, not known, as it would be with no end.
double mesh_anim_get_time_into(const cog_motion_state *state, const cog_motion_playing *playing, double length,
                               double time);

// ---- mixes (mix.c)

// What the motions of a mix share.
typedef struct mesh_anim_mix {
    uint32_t number; // cog_motion_playing's mix; 0 for one that plays alone
    double weight;   // the sum of theirs
    double length;   // of their common cycle, below 0 while none of them is there with a length
} mesh_anim_mix;

// The mix of that number among state's motions, whether they are to stay or on their way out.
mesh_anim_mix mesh_anim_get_mix(const cog_motion_state *state, uint32_t number);

// The seconds into the motion of playing, one of mix's, which is that far through its own cycle as the mix is.
double mesh_anim_get_time_in_step(const cog_motion_state *state, const cog_motion_playing *playing,
                                  const mesh_anim_mix *mix, const mesh_anim_motion *motion, double time);

// Puts the mix that before was, whose weights or motions have changed since, where it was in its cycle at time.
void mesh_anim_keep_step(cog_motion_state *state, const mesh_anim_mix *before, double time);

// What playing does at its end: a mix always loops.
static inline cog_motion_end mesh_anim_get_end(const cog_motion_playing *playing) {
    return playing->mix ? COG_MOTION_LOOP : playing->end;
}

// ---- parts of the body (body_part.c)

// Whether the two name one body part, NULL being the whole body.
bool mesh_anim_is_same_body_part(const char *a, const char *b);

// Finds the body part of that name, as mesh_anim_showing has it. False for a joint that skeleton has not.
bool mesh_anim_find_body_part(const mesh_anim_skeleton *skeleton, const char *name, uint32_t *body_part);

// Puts showing, in any order, in that of mesh_anim_list_showing, and makes the weights, each above 0, shares of the
// body parts. One whose motion is NULL is left out, the others of its part taking its weight. Gives how many are left.
uint32_t mesh_anim_share_weights(mesh_anim_showing *showing, uint32_t count);

// How many of showing, count in that order, play on the first one's body part.
uint32_t mesh_anim_count_layer(const mesh_anim_showing *showing, uint32_t count);

// How many of showing, count in that order, play on joints: the first of them, all but those on the morph targets.
uint32_t mesh_anim_count_on_joints(const mesh_anim_showing *showing, uint32_t count);

// Puts body_part, a joint, and all below it where they stand in from, and leaves the others where they are in places,
// both of joint_count joints, each below the joint that parents gives it.
void mesh_anim_put_body_part(const uint32_t *parents, uint32_t joint_count, uint32_t body_part,
                             const mesh_anim_places *from, mesh_anim_places *places);

// ---- fades (fade.c)
//
// Of one of state's motions, playing, at time on the scene's clock. motion is its object, NULL while it is not there.

// What it weighs, 0 to 1, as its fade and its end have it, or what its whole mix does.
float mesh_anim_get_weight(const cog_motion_state *state, const cog_motion_playing *playing,
                           const mesh_anim_motion *motion, double time);

// The time on the scene's clock from which its weight may change next: time itself while it does, INFINITY for never.
double mesh_anim_get_next_fade(const cog_motion_state *state, const cog_motion_playing *playing,
                               const mesh_anim_motion *motion, double time);

// Whether it will not show again: it has left, or given the body back.
bool mesh_anim_is_over(const cog_motion_state *state, const cog_motion_playing *playing,
                       const mesh_anim_motion *motion, double time);

// The fade_start of a fade of which seconds are over, at the least.
float mesh_anim_get_fade_start(const cog_motion_state *state, double time, double seconds);

// Sends all that plays on body_part on its way out, each from what it weighs to 0 over fade_seconds, and frees the
// place of what weighs nothing. What was on its way out already does so too where another motion takes its place,
// is_replaced, so that what they all weigh falls as that one rises; else only where it would take longer. False where
// nothing is left there.
bool mesh_anim_leave_motions(cog_motion_state *state, const char *body_part, double time, float fade_seconds,
                             bool is_replaced);

// Finds count places for new motions, 1 or more, in the order of state's, and clears them: free ones and those of what
// is over, and where they are too few those of the oldest on their way out, the first to leave first. False where what
// is to stay leaves too few: state may be changed by then, and is not to be kept.
bool mesh_anim_find_places(cog_motion_state *state, double time, uint32_t count, cog_motion_playing *places[]);

// Has it go on at speed from where it stands, with the weight it has.
void mesh_anim_change_speed(const cog_motion_state *state, cog_motion_playing *playing, double time, float speed);

// ---- joints turned (turn.c)

// A joint a character shows turned.
typedef struct mesh_anim_shown_turn {
    uint32_t joint;
    cog_quat rotation; // 1 long
    cog_joint_space space;
    cog_joint_turn_way way;
    float weight; // above 0, to 1
} mesh_anim_shown_turn;

// All those of a character, and what of its place they follow from.
typedef struct mesh_anim_turn_list {
    uint32_t count;
    mesh_anim_shown_turn turns[COG_JOINT_MAX_TURNS]; // by their joints, so each after those above it
    bool is_in_world;                                // whether one is turned in the world's space
    cog_mat4 character_to_world;                     // set where is_in_world
} mesh_anim_turn_list;

// Whether turns, NULL for none, has a joint turned in the world's space, so that the pose follows the character's
// place.
bool mesh_anim_has_world_turn(const cog_joint_turns *turns);

// Fills list with what the character's cog_joint_turns comes to as it stands now. A joint the skeleton has not is left
// out.
void mesh_anim_list_turns(const mesh_anim_character *character, mesh_anim_turn_list *list);

// Whether the two turn a pose alike.
bool mesh_anim_is_same_turn_list(const mesh_anim_turn_list *a, const mesh_anim_turn_list *b);

// Turns the joints of places as list says, each below the joint that parents gives it.
void mesh_anim_turn_joints(const mesh_anim_turn_list *list, const uint32_t *parents,
                           mesh_anim_places *places);

// ---- poses kept (kept_pose.c)

// A character's pose, and what it is worked out of.
struct mesh_anim_kept_pose {
    const mesh_anim_skeleton *skeleton; // NULL until it is prepared
    cog_skeleton skeleton_id;
    uint32_t showing_count;
    mesh_anim_showing showing[COG_MOTION_MAX_PLAYING];
    mesh_anim_turn_list turns;
    bool is_worked_out;   // whether places and matrices are what the above comes to
    uint32_t joint_count; // it has room for
    mesh_anim_places *places;
    mesh_anim_matrix *matrices;
};

// The pose kept for the living entity of world, with room for joint_count joints: as it was left, or one with no
// skeleton where there is none for it. It stays there until the entity is gone or asked for with another joint_count.
COG_THREADSAFE mesh_anim_kept_pose *mesh_anim_get_kept_pose(cog_world world, cog_entity entity,
                                                            uint32_t joint_count);

// ---- a crowd, and what the profiler is told of it (crowd.c)

// Calls work_out over ranges of count characters, first to end, that cover them all, on several threads where they are
// many, and waits for it: work_out writes only what is its range's own.
void mesh_anim_split_characters(uint32_t count, void (*work_out)(void *payload, uint32_t first, uint32_t end),
                                void *payload);

// Counts a character of joint_count joints as posed in this frame.
COG_THREADSAFE void mesh_anim_count_posed(uint32_t joint_count);

// Counts count entities' meshes, of vertex_count vertices each, as moved by their morph targets in this frame.
void mesh_anim_count_morphed(uint32_t count, uint32_t vertex_count);

// The time that posing takes, from the first call, whose answer the second is given, to the second.
COG_THREADSAFE double mesh_anim_begin_posing(void);
COG_THREADSAFE void mesh_anim_end_posing(double began);

// ---- joints (joint.c)

// Joint's matrix to the character's space, in cog's form, by columns.
cog_mat4 mesh_anim_get_joint_matrix(const mesh_anim_pose *pose, uint32_t joint);

// ---- queries of worlds (world_query.c)

typedef struct mesh_anim_world_query {
    cog_world world;
    cog_query query;       // the world's own, which goes with it
    uint32_t seen_changes; // whoever asks for it keeps here a count last seen in that world: 0 at first
} mesh_anim_world_query;

// One query of each world it was asked for: zeroed, none yet.
typedef struct mesh_anim_world_queries {
    mesh_anim_world_query *items;
    uint32_t count, capacity;
} mesh_anim_world_queries;

// world's query among made, of term_count terms, the same at every call: made at the first ask, in the place of a
// world's that is gone where there is one.
cog_query mesh_anim_get_world_query(mesh_anim_world_queries *made, cog_world world, const cog_term *terms,
                                    uint32_t term_count);

// The same with what is kept beside it, valid until the next is asked for among made.
mesh_anim_world_query *mesh_anim_find_world_query(mesh_anim_world_queries *made, cog_world world,
                                                  const cog_term *terms, uint32_t term_count);

// ---- things hung on joints (bind.c)

// COG_SCENE_UPDATE_HOOK's subscriber: writes the cog_transform of each entity of the scene with a cog_joint_bind whose
// joint's place is not what it holds.
void mesh_anim_place_bound(void *payload, void *data);

// ---- boxes of a skin (skin_box.c)

// A skin as a character of a skeleton wears it.
typedef struct mesh_anim_worn_skin {
    const mesh_anim_skeleton *skeleton; // the character's
    const mesh_anim_skin *skin;
    const mesh_anim_match *match; // NULL where the skin was made for that skeleton
} mesh_anim_worn_skin;

// Where the vertices of a worn skin are, in the character's space.
typedef struct mesh_anim_worn_box {
    cog_box box;   // empty where there is none
    float stretch; // a change of 1 in the mesh's space comes to no more than this
} mesh_anim_worn_box;

// How many times as long matrix makes a vector at the most: exact where the axes stay square to each other, and a
// little more where they do not.
float mesh_anim_measure_stretch(const mesh_anim_matrix *matrix);

// The box of the vertices of worn's skin all through motion, as match has it play there, or in the skeleton's rest pose
// for NULL: made at the first ask and kept. Empty for a skin that no vertex follows.
mesh_anim_worn_box mesh_anim_get_motion_box(const mesh_anim_worn_skin *worn, const mesh_anim_motion *motion,
                                            const mesh_anim_match *match);

// The box of nothing, which joined with another is that one.
static constexpr cog_box mesh_anim_empty_box = {{INFINITY, INFINITY, INFINITY}, {-INFINITY, -INFINITY, -INFINITY}};

bool mesh_anim_is_empty_box(const cog_box *box);
cog_box mesh_anim_join_boxes(const cog_box *a, const cog_box *b);

// The character's height: the longest side of the box of its joints and worn's vertices at rest, so that a hat's is not
// the hat's own.
float mesh_anim_get_height(const mesh_anim_worn_skin *worn);

// How far turn moves the vertices of worn's skin at the most from where what plays has them, by how far at rest they
// reach from the joint.
float mesh_anim_get_swing(const mesh_anim_worn_skin *worn, const mesh_anim_shown_turn *turn);

// ---- boxes of what moves (box.c)

// What the box of a mesh, one with a skin or with morph targets, was worked out at, and until when it stands.
typedef struct mesh_anim_box_state {
    uint64_t version; // the world's
    double time, until; // on the scene's clock
    uint32_t resource_changes, morph_mesh_changes; // how many had been told of
    bool has_targets;        // the mesh
    mesh_anim_worn_box worn; // the skin's before the targets grow it, empty where no character's pose bends the mesh
} mesh_anim_box_state;

// How many times as long a move in the mesh of row's entity is in the entity's own space at the most, by its skin as
// its box was worked out last: 1 where no character's pose bends the mesh.
float mesh_anim_get_worn_stretch(const cog_record *row);

// Tells that a skeleton, a skin or a motion was made ready or destroyed, so that what it takes part in is worked out
// again. After the change.
COG_THREADSAFE void mesh_anim_tell_resource_changed(void);

// The same for a mesh with morph targets made or destroyed.
COG_THREADSAFE void mesh_anim_tell_morph_mesh_changed(void);

// COG_SCENE_UPDATE_HOOK's subscriber: writes the cog_local_bounds of each entity of the scene with a cog_skin, or with
// a mesh that has morph targets, whose box is not what it holds.
void mesh_anim_update_boxes(void *payload, void *data);

// ---- skinned meshes drawn (draw.c)

// COG_SCENE_DRAW_HOOK's subscriber: gives each entity the view shows with a cog_skin that has none yet its joints'
// matrices, by the pose of the character it stands below.
void mesh_anim_give_joints(void *payload, void *data);

// ---- meshes with morph targets (morph_mesh.c)

constexpr uint32_t mesh_anim_no_block = UINT32_MAX;

// A morph target of a mesh, as the CPU keeps it: nothing of its vertices.
typedef struct mesh_anim_morph_target {
    const char *name;     // core_api->string_keep's, no other target's of the mesh
    float default_weight; // what it shows where nothing says otherwise
    uint32_t first_block; // its first among the blocks of its mesh's buffer, or mesh_anim_no_block: it moves no vertex
    // How far it takes any vertex at a weight of 1, in the mesh's space:
    cog_box reach;  // along each direction, min's 0 or below and max's 0 or above
    float distance; // and whichever way
} mesh_anim_morph_target;

typedef struct mesh_anim_named_target {
    const char *name;
    uint32_t target;
} mesh_anim_named_target;

// What mesh_anim puts on a mesh with targets. It never changes. The buffer holds 32-bit numbers in three runs, as the
// dispatch's shader reads them: each vertex of the mesh's own, 4 of them, its position in floats and its normal packed;
// for each target that moves any vertex a block for each 32 vertices, 2 of them, a bit for each vertex it moves and
// which record is the first of theirs; and the records, 3 of them, one for each vertex a target moves.
typedef struct mesh_anim_morph_mesh {
    cog_gfx_buffer buffer;
    uint32_t vertex_count;
    float range;           // what a position's change of 1 in a record stands for
    uint32_t first_record; // where the records begin, in numbers
    uint32_t target_count; // at least 1
    const mesh_anim_named_target *names; // of each target, by their names
    mesh_anim_morph_target targets[];
} mesh_anim_morph_mesh;

// What mesh_anim_api->morph_mesh_create put on mesh, valid until the frame ends, or on another thread than the main one
// while the mesh is known to live. NULL, silently, for any other mesh, for one not READY and for 0; for a stale one
// NULL too, setting the last error.
COG_THREADSAFE const mesh_anim_morph_mesh *mesh_anim_read_morph_mesh(cog_mesh mesh);

constexpr uint32_t mesh_anim_no_target = UINT32_MAX;

// The target of that name, any string equal to it, or mesh_anim_no_target.
uint32_t mesh_anim_find_morph_target(const mesh_anim_morph_mesh *morphs, const char *name);

// ---- weights of morph targets (morph_weight.c)

// Fills weights, one for each of morphs' targets, with what the mesh with them on entity shows: the weight the game
// gives it, or else what its character's motions do, showing being what mesh_anim_list_showing_above gives for entity,
// or else its default. Gives how many are not 0. It needs no pose, and takes no lock, where listing takes one for each
// motion. It writes nothing to the world, whose tree is settled and to which nothing was written since
// ecs_api->world_head gave it, so threads may call it at once, for one entity too.
uint32_t mesh_anim_work_out_morph_weights(const cog_world_head *world, cog_entity entity,
                                          const mesh_anim_morph_mesh *morphs, const mesh_anim_showing *showing,
                                          uint32_t showing_count, float *weights);

// Fills those of weights, one for each of morphs' targets, that the game gives the mesh with them on entity, has
// is_given, all false before, say which, and gives how many there are. Threads may call it as the one above.
uint32_t mesh_anim_read_given_weights(const cog_world_head *world, cog_entity entity,
                                      const mesh_anim_morph_mesh *morphs, bool *is_given, float *weights);

// Which names of the cog_morph_weights beside it were looked for among the meshes, a bit for each of its places: set
// where the name was found or warned of, and where there is none.
typedef struct mesh_anim_checked_names {
    uint64_t places;
} mesh_anim_checked_names;

// COG_SCENE_UPDATE_HOOK's subscriber: gives each cog_morph_weights of the scene that is new its
// mesh_anim_checked_names.
void mesh_anim_watch_morph_names(void *payload, void *data);

// COG_SCENE_DRAW_HOOK's subscriber: warns of each name that the game gives a weight and that no mesh of the entity's
// has, once they are all READY and the view shows one.
void mesh_anim_check_morph_names(void *payload, void *data);

// ---- morph targets that motions move (morph_play.c)

// Fills showing with what the character at or above entity, of world, scene's, shows, as mesh_anim_list_showing does,
// and gives how many, 0 where there is none, or while its skeleton is not there.
uint32_t mesh_anim_list_showing_above(cog_scene scene, const cog_world_head *world, cog_entity entity,
                                      mesh_anim_showing showing[COG_MOTION_MAX_PLAYING]);

// The same for the character that entity is, found already, with its skeleton.
uint32_t mesh_anim_list_showing_on(cog_scene scene, const cog_world_head *world, cog_entity entity,
                                   cog_skeleton skeleton, mesh_anim_showing showing[COG_MOTION_MAX_PLAYING]);

// Has count of showing move weights, one for each of morphs' targets, from the default that each holds, but for those
// that is_given has: those the game gives. False where none of the motions moves any. It needs of morphs its targets'
// names alone, and takes no lock.
bool mesh_anim_play_morphs(const mesh_anim_showing *showing, uint32_t count, const mesh_anim_morph_mesh *morphs,
                           const bool *is_given, float *weights);

// ---- meshes drawn in their moved shape (morph_draw.c)

// The most vertices of a mesh with targets: a dispatch has at most 65535 groups along them, of 64 each.
constexpr uint32_t mesh_anim_most_morph_vertices = 65535 * 64;

// COG_SCENE_DRAW_HOOK's subscriber: gives each row of the view's the vertices moved in an earlier one for its entity
// and mesh, or else asks scene for room for them, where its mesh's targets, by their weights, take a vertex a pixel far
// there or more, or change normals alone.
void mesh_anim_give_moved_vertices(void *payload, void *data);

// COG_SCENE_MOVE_VERTICES_HOOK's subscriber: dispatches what writes them.
void mesh_anim_move_vertices(void *payload, void *data);

// ---- the dispatch's shader (embedded.c)

// Has the dispatch's pipeline compiled in the background, at its first call.
COG_THREADSAFE void mesh_anim_embed_morph_dispatch(void);

// The dispatch's pipeline once it is READY, else {0}, as before the first mesh with targets.
cog_gfx_pipeline mesh_anim_get_morph_pipeline(void);

// Whether the default of the target of that name, core_api->string_keep's, shows, wholly or in part, below count of
// showing, as mesh_anim_list_showing gives them, where the game gives it no weight.
bool mesh_anim_is_default_showing(const mesh_anim_showing *showing, uint32_t count, const char *target);

// ---- boxes grown by morph targets (morph_box.c)

// How far morph targets take the vertices of a mesh, in its space.
typedef struct mesh_anim_morph_growth {
    cog_box sides;  // along each direction, min's 0 or below and max's 0 or above
    float distance; // and whichever way
    bool is_any_on; // whether any weight it was made of is not 0
} mesh_anim_morph_growth;

// The growth of the mesh with morphs on entity while its character shows count of showing, as mesh_anim_list_showing
// gives them: as far as the targets may take it until others show or the game's weights change.
mesh_anim_morph_growth mesh_anim_work_out_morph_growth(const cog_world_head *world, cog_entity entity,
                                                       const mesh_anim_morph_mesh *morphs,
                                                       const mesh_anim_showing *showing, uint32_t count);

// ---- boxes kept (kept_box.c)

constexpr uint32_t mesh_anim_made_of_count = 5;

// A box that is made once of some objects and kept while they are all there.
typedef struct mesh_anim_kept_box {
    const void *made_of[mesh_anim_made_of_count]; // NULL for none, but the first; all of them in a free slot
    union {
        struct { // skin_box.c's, of a skeleton, a skin and a motion
            mesh_anim_worn_box worn;
            float height; // the character's, where there is no motion
        };
        mesh_anim_morph_growth growth; // morph_box.c's, of a mesh_anim_morph_mesh and a motion
    };
} mesh_anim_kept_box;

// The box kept of those objects, valid until the next is asked for. Where there was none, is_new, it is zeros but for
// made_of, for the caller to fill.
mesh_anim_kept_box *mesh_anim_keep_box(const void *const made_of[mesh_anim_made_of_count], bool *is_new);

// Lets go of the boxes made of object before it is freed. Nothing for NULL.
void mesh_anim_drop_boxes(const void *object);

// ---- morph targets packed (morph_pack.c)

// The largest of the numbers of changes, a target's positions or normals, whichever its sign: 0 for none, and one that
// is not finite where any is not.
COG_THREADSAFE float mesh_anim_find_largest(cog_bytes changes);

// What it gives of a target's.
typedef struct mesh_anim_largest_change {
    float position, normal;
} mesh_anim_largest_change;

// Packs targets, morphs' target_count, whose numbers are finite, largest having the largest of each, and one cog_vec3
// for each of morphs' vertex_count vertices, in vertices as layout has them. Fills what morphs says of the packed, all
// but its buffer, its targets' names and their weights, and gives the buffer's data, the caller's to free. {0} where
// they would take over 128 MiB.
COG_THREADSAFE cog_bytes mesh_anim_pack_targets(const cog_mesh_layout *layout, cog_bytes vertices,
                                                const cog_morph_target *targets,
                                                const mesh_anim_largest_change *largest,
                                                mesh_anim_morph_mesh *morphs);

// normal, of any length, in 4 bytes, as cog:wgsl/packed_normal's cog_pack_normal packs it, or its cog_no_normal for one
// of no length.
uint32_t mesh_anim_pack_normal(cog_vec3 normal);

#endif // COG_MESH_ANIM_H
