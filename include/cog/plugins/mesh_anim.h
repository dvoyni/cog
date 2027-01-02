// cog/plugins/mesh_anim.h: skeletal animation's api: characters that move by the joints of their skeletons, and meshes
// with morph targets.
// Transcribed from docs/api.md, mesh_anim; a change here changes api.md in the same commit.

#ifndef COG_PUBLIC_MESH_ANIM_H
#define COG_PUBLIC_MESH_ANIM_H

#include "../core.h"
#include "../math.h"
#include "ecs.h"
#include "scene.h"

#ifdef __cplusplus
extern "C" {
#endif

// A resource each. On an entity each is a component too, a bare handle: cog_skeleton makes the entity a character, and
// cog_skin, on a skinned mesh's entity, ties the mesh to the nearest skeleton at or above it in the tree.
typedef struct cog_skeleton { uint64_t id; } cog_skeleton;
typedef struct cog_skin     { uint64_t id; } cog_skin;
typedef struct cog_motion   { uint64_t id; } cog_motion;   // a resource alone, in the CPU's memory

// A skeleton: joints, in any order, each hanging from its parent.
typedef struct cog_joint {
    const char   *name;     // not empty, and no other joint's of the skeleton
    const char   *parent;   // a joint's name; NULL = none, the joint standing in the character's own space
    cog_transform rest;     // where it stands while nothing plays, in its parent's space
} cog_joint;

typedef struct cog_skeleton_desc {
    const cog_joint *joints;        // copied, their names too
    uint32_t         joint_count;   // 0 = none: a character whose motions move morph targets alone
} cog_skeleton_desc;

// A skin: what a mesh's joints, its shader location 5, count into.
typedef struct cog_skin_joint {
    const char *name;           // a joint of the skeleton's
    cog_mat4    inverse_bind;   // from the mesh's space, as its vertices are, to the joint's, as the two were bound
    cog_box     reach;          // the box, in the joint's space, of every vertex that gives it a weight above 0, so
                                // of each vertex under inverse_bind; all zeros = no vertex follows it
} cog_skin_joint;

typedef struct cog_skin_desc {
    cog_skeleton          skeleton;      // the one it was made for
    const cog_skin_joint *joints;        // in the order the mesh's joints count them; copied
    uint32_t              joint_count;   // at least 1
} cog_skin_desc;

// A motion: keys for some joints of a skeleton and for some morph targets. It runs from the first key of all its tracks
// to the last, and one whose keys are all at one time is a pose, 0 seconds long.
typedef enum cog_motion_track_kind {
    COG_MOTION_TRACK_TURN, COG_MOTION_TRACK_MOVE, COG_MOTION_TRACK_SCALE,   // a joint
    COG_MOTION_TRACK_MORPH                                                  // a morph target's weight
} cog_motion_track_kind;

typedef struct cog_motion_track {
    const char           *joint;        // of the skeleton's; one track of each kind for a joint; NULL for a target
    cog_motion_track_kind kind;
    bool                  is_stepped;   // each key holds until the next, in place of going over to it
    uint32_t              key_count;    // at least 1
    const float          *times;        // seconds, each later than the one before
    const float          *values;       // for each key x, y, z, w of a rotation for a turn, x, y, z for a move or a scale, in
                                        // the place of the joint's own rest values, in its parent's space, and for a
                                        // target one number, its weight, kept as given
    const char           *target;       // for COG_MOTION_TRACK_MORPH, the morph target's name, on every mesh of the
                                        // character that has it; one track for a target; else NULL
} cog_motion_track;

typedef struct cog_motion_desc {
    cog_skeleton            skeleton;      // the one it was made for
    const cog_motion_track *tracks;        // copied, their keys too
    uint32_t                track_count;   // 0 = the rest pose, 0 seconds long
} cog_motion_desc;

// What a motion does once it has played to its end.
typedef enum cog_motion_end {
    COG_MOTION_HOLD,        // keeps the last pose: a death, a lid held open
    COG_MOTION_LOOP,        // starts over
    COG_MOTION_GIVE_BACK    // fades out so that it ends with the motion, over the time it faded in, and what plays below
                            // it shows again: a shot, a hit
} cog_motion_end;

#define COG_MOTION_MAX_PLAYING 8   // on one character, those on their way out among them
#define COG_MOTION_MAX_MIXED   4   // in one mix

// Given where a body part's name is: the character's morph targets, over all that plays elsewhere on it. Of a motion
// played here only the targets show, never its joints. No joint is found by this name.
#define COG_BODY_PART_MORPHS "cog:morphs"

// One motion a character plays. Its times are seconds since cog_motion_state's spawned.
typedef struct cog_motion_playing {
    cog_motion     motion;        // {0} = a free place
    const char    *body_part;     // the name of the joint it plays on with all below; NULL = the whole body;
                                  // COG_BODY_PART_MORPHS = its morph targets alone
    cog_motion_end end;
    uint32_t       mix;           // those of one mix have one number, from 1; 0 = it plays alone
    float          weight;        // its share in its mix, beside the others' of that number
    float          speed;         // the same for all of a mix
    float          start;         // the time since spawned, times speed, at which its own time, or its mix's, was 0
    float          fade_start;    // since when its fade runs, in, or out once it leaves
    float          fade_length;   // 0 = a cut
    float          leaving;       // 0 while it is to stay; else what it weighed as it was told to leave, from which it
                                  // falls to 0, or more where a later fade took it over, so that it goes on from
                                  // what it weighed then
} cog_motion_playing;

// What a character plays, on the entity with its cog_skeleton: written by the calls below, or given in a creation, an
// addition or a prefab, which then plays from when the entity appears. By default each motion has a weight and a speed
// of 1 and zeros elsewhere, so a file names a motion, and an end.
typedef struct cog_motion_state {
    cog_motion_playing motions[COG_MOTION_MAX_PLAYING];   // in no particular order, but a mix's in its own
    float              spawned;   // as cog_animation_state's: COG_FIELD_SPAWN_TIME
} cog_motion_state;

// The space a joint's place or a turn is given in.
typedef enum cog_joint_space {
    COG_JOINT_SPACE_PARENT,      // of the joint above it, or the character's for one with none
    COG_JOINT_SPACE_CHARACTER,   // the character's entity's own
    COG_JOINT_SPACE_WORLD
} cog_joint_space;

typedef enum cog_joint_turn_way {
    COG_JOINT_TURN_REPLACE,   // the rotation in place of what plays: a head that looks at someone
    COG_JOINT_TURN_ADD        // the rotation after what plays, about the space's axes: a spine that pitches with the aim
} cog_joint_turn_way;

#define COG_JOINT_MAX_TURNS 8   // on one character

typedef struct cog_joint_turn {
    const char        *joint;      // NULL = a free place
    cog_quat           rotation;
    cog_joint_space    space;
    cog_joint_turn_way way;
    float              weight;     // 0 to 1, how far from what plays to the turned
} cog_joint_turn;

// The joints of a character the game turns, on the entity with its cog_skeleton, written by
// mesh_anim_api->joint_turn.
typedef struct cog_joint_turns {
    cog_joint_turn turns[COG_JOINT_MAX_TURNS];   // in no particular order
} cog_joint_turns;

// Has its entity follow a joint: mesh_anim writes the entity's cog_transform, which it needs, in each
// scene_api->update, so the game does not. The entity is a child of the character, or stands below the entity of a
// joint above its own, by a cog_joint_bind too. What it holds is its child, with a transform of its own. One that names
// no joint of the character's stands at the character's place, with one warning.
typedef struct cog_joint_bind {
    const char *joint;   // its name, as a COG_FIELD_STRING_REF: a literal, or core_api->string_keep's
} cog_joint_bind;

// A morph target of a mesh made by mesh_anim_api->morph_mesh_create: how far it moves each vertex at a weight of 1.
typedef struct cog_morph_target {
    const char *name;        // NULL = it goes by its number among the mesh's, "target/0"
    cog_bytes   positions;   // a cog_vec3 for each vertex, how far it is moved; empty = none is
    cog_bytes   normals;     // the same for its normal, a change and not the moved normal itself; empty = none
    float       weight;      // what it shows where nothing says otherwise
} cog_morph_target;

#define COG_MORPH_MAX_TARGETS 256   // on one mesh
#define COG_MORPH_MAX_WEIGHTS 64    // on one entity

typedef struct cog_morph_weight {
    const char *target;   // its name, as a COG_FIELD_STRING_REF: a literal, or core_api->string_keep's; NULL = a free
                          // place
    float       weight;   // kept as given, below 0 and above 1 too
} cog_morph_weight;

// The weights the game gives morph targets by their names, on a character's entity, on a mesh's or on any between,
// written by mesh_anim_api->morph_set_weight and morph_clear_weight, or by the game itself. For each of its targets a
// mesh takes the first given for that name on its own entity or going up from it, as far as the nearest entity with a
// cog_skeleton, or the top of the tree where there is none.
typedef struct cog_morph_weights {
    cog_morph_weight weights[COG_MORPH_MAX_WEIGHTS];   // in no particular order
} cog_morph_weights;

// How the boxes of characters are made, and which morph targets are too small to show, for the whole game. What a new game
// has is beside each field.
typedef struct cog_mesh_anim_settings {
    float box_margin;       // what a character's box grows by on each side while motions mix, as a part of its height, 0 or
                            // more; 0.15
    float box_poses;        // poses for each second of a motion that its box is made from, above 0 and up to 1000, for boxes
                            // made after it is set, each at a motion's first play with a skin; 15
    float smallest_morph;   // pixels: a mesh none of whose vertices its targets move so far in a view is drawn there in its
                            // own shape, 0 or more; 1
} cog_mesh_anim_settings;

COG_STATIC_ASSERT(sizeof(cog_mesh_anim_settings) == 12, "cog_mesh_anim_settings' layout");

typedef struct cog_mesh_anim_api {
    // mesh_anim's components' ids, there from cog_mesh_anim_builtin_register on, which registers and describes
    // them:
    cog_component (*skeleton_component)(void);       // holds a bare cog_skeleton
    cog_component (*skin_component)(void);           // holds a bare cog_skin
    cog_component (*motion_state_component)(void);   // holds a cog_motion_state
    cog_component (*joint_turns_component)(void);    // holds a cog_joint_turns
    cog_component (*joint_bind_component)(void);     // holds a cog_joint_bind
    cog_component (*morph_weights_component)(void);   // holds a cog_morph_weights

    // Skeletons. One may have no joints. A joint with no name, two of one name, a parent that is no joint of it or a
    // ring of parents gives 0 and sets the last error, which names them. READY at once.
    COG_THREADSAFE cog_skeleton (*skeleton_create)(cog_resource res, const cog_skeleton_desc *desc);
    COG_THREADSAFE cog_skeleton (*skeleton_get)(const char *id);   // "hero.glb#skeleton/0"; loads on first use; 0 if the id holds another type
    COG_THREADSAFE void (*skeleton_destroy)(cog_skeleton skeleton);

    // Skins, each PENDING until its skeleton is READY. A joint the skeleton has not fails it, naming the joint.
    COG_THREADSAFE cog_skin (*skin_create)(cog_resource res, const cog_skin_desc *desc);
    COG_THREADSAFE cog_skin (*skin_get)(const char *id);   // "hero.glb#skin/0"; loads on first use; 0 if the id holds another type
    COG_THREADSAFE void (*skin_destroy)(cog_skin skin);

    // Motions, each PENDING until its skeleton is READY. A joint the skeleton has not fails it, naming the joint; two
    // tracks of one kind for one joint, or for one morph target, no key, times that do not rise or a number that is not
    // finite give 0 and set the last error. A target that no mesh has is no error.
    COG_THREADSAFE cog_motion (*motion_create)(cog_resource res, const cog_motion_desc *desc);
    COG_THREADSAFE cog_motion (*motion_get)(const char *id);   // "hero.glb#motion/Walk"; loads on first use; 0 if the id holds another type
    COG_THREADSAFE void (*motion_destroy)(cog_motion motion);

    // What a character plays. Each call takes the character's scene, whose clock it plays by, and writes its
    // cog_motion_state at once, the two that play adding it where the entity has none, which moves the entity's row as a
    // drain does, so a walk's pointers into its chunks are not valid after. body_part is a joint's name, for it and all
    // below it, NULL for the whole body, or COG_BODY_PART_MORPHS for its morph targets alone; each has motions, fades
    // and a speed of its own, and where two overlap the deeper joint's shows, and over them all what plays on
    // COG_BODY_PART_MORPHS. The name is kept, as by core_api->string_keep. Each gives false, and sets the last error,
    // for an entity with no skeleton and for a joint the skeleton has not, and false alone for scene 0 or an entity not
    // alive in its world. While the skeleton still loads its joints are not known: a call goes by the name as given,
    // and one the skeleton turns out not to have shows nothing.

    // Plays motion from its first key, what played on that body part leaving meanwhile, both over fade_seconds of the
    // scene's clock: 0 is a cut, and so is the whole body's from nothing. A part's comes in over what plays below it. A
    // motion still loading is left out until it is READY, then joins at the time it would have reached. Past
    // COG_MOTION_MAX_PLAYING it takes the place of the oldest on its way out, the one that began to leave first, and
    // never of one that is to stay: with none on its way out it logs a warning that names the character and gives
    // false, nothing changed.
    bool (*motion_play)(cog_scene scene, cog_entity character, const char *body_part, cog_motion motion, cog_motion_end end, float fade_seconds);
    // Plays count motions as one, 1 to COG_MOTION_MAX_MIXED, looping and in step: they go through their cycles
    // together, in a length between theirs by their weights, one of no length counting for nothing in it. weights are
    // shares of their sum, one for each: none below 0, and not all 0. More motions, or such weights, give false and set
    // the last error. Past COG_MOTION_MAX_PLAYING it makes room as motion_play does, for all its motions or for none.
    bool (*motion_play_mix)(cog_scene scene, cog_entity character, const char *body_part, const cog_motion *motions, const float *weights, uint32_t count, float fade_seconds);
    // Gives the mix that plays there other weights, one for each of its count motions, where it is in its cycle, so it
    // may be called at each update. False, with the last error, where no mix of count plays there.
    bool (*motion_set_weights)(cog_scene scene, cog_entity character, const char *body_part, const float *weights, uint32_t count);
    // The speed of what plays there now, 1 as it is played, from where it stands: 0 holds it, and below 0 it goes back,
    // one held at its end from there. False, with the last error, where nothing plays there.
    bool (*motion_set_speed)(cog_scene scene, cog_entity character, const char *body_part, float speed);
    // What plays there leaves over fade_seconds, for what plays below it, or for the whole body its rest pose. True
    // where nothing played.
    bool (*motion_stop)(cog_scene scene, cog_entity character, const char *body_part, float fade_seconds);
    // Seconds into the motion that plays there, looped, or held at its ends, and a mix's first motion's. 0 where
    // nothing plays there, and until the motion is READY.
    float (*motion_get_time)(cog_scene scene, cog_entity character, const char *body_part);

    // The character's joints, by their names. Both give false and set the last error for an entity with no skeleton and
    // for a joint the skeleton has not, and false alone for scene 0, for an entity not alive in its world and while the
    // skeleton still loads.

    // Where a joint is as the scene's clock stands, all that plays and every turn in it, in view or not, on headless
    // too: in the world by the character's place now, as scene_api->entity_world_transform gives it. As a transform, as
    // an entity there would have; a skewed place, by uneven scales above it, gives the nearest. The first ask works out
    // the character's whole pose, which is kept, and may write it, so no two threads ask of one character at once.
    // false leaves *transform the one that moves nothing.
    bool (*joint_get_transform)(cog_scene scene, cog_entity character, const char *joint, cog_joint_space space, cog_transform *transform);
    // Turns a joint after all that plays, from the root down, the joints below following, until it is turned again:
    // another call for that joint takes this one's place. weight is from 0 to 1, clamped, and at 0 the joint is let go,
    // exactly as what plays has it. It writes cog_joint_turns at once, as the calls above their component. A joint past
    // COG_JOINT_MAX_TURNS gives false and sets the last error.
    bool (*joint_turn)(cog_scene scene, cog_entity character, const char *joint, cog_quat rotation, cog_joint_space space, cog_joint_turn_way way, float weight);

    // Morph targets.

    // A mesh with target_count targets, an ordinary cog_mesh, scene's, drawn and destroyed as any other, but that
    // scene_api->mesh_update refuses it. layout, vertices and indices are scene_api->mesh_create's; all that is pointed
    // at is copied. Each target keeps only the vertices it moves, a position's change to 16 bits of the largest in the
    // mesh and a normal's to 8. No target gives a plain mesh. Refused, with 0 and the last error, which names the
    // target: positions or normals that are not one for each vertex, normals for a mesh without, two targets of one
    // name, more than COG_MORPH_MAX_TARGETS, a number that is not finite, more than 4194240 vertices, and targets that
    // take over 128 MiB together.
    COG_THREADSAFE cog_mesh (*morph_mesh_create)(cog_resource res, cog_mesh_layout layout, cog_bytes vertices, cog_bytes indices, const cog_morph_target *targets, uint32_t target_count);

    // Weights. Each gives false alone for scene 0 and for an entity not alive in its world. The first two write
    // cog_morph_weights at once, adding it where the entity has none, as the calls that play motions do their component.

    // Gives target, by its name, weight, on entity and for the meshes below it (cog_morph_weights), over whatever
    // motion moves it, until it is given another or let go. At 0 the target is off. A name no mesh has is kept: once the
    // meshes are ready and drawn, one warning names it and the entity. The name is kept, as by core_api->string_keep.
    // False, with the last error, for a weight that is not finite, for no name, and for one name more than
    // COG_MORPH_MAX_WEIGHTS.
    bool (*morph_set_weight)(cog_scene scene, cog_entity entity, const char *target, float weight);
    // Lets go of what entity itself was given for target, or for all with NULL: a weight above it, a motion, or the mesh's
    // default shows again. True where there was none.
    bool (*morph_clear_weight)(cog_scene scene, cog_entity entity, const char *target);
    // What target shows at entity as the scene's clock stands, whoever set it, in view or not: the game's nearest
    // weight, else what the character's motions give, else the default of the first mesh, in tree order, that takes its
    // weights from entity or through it. False, with 0 in *weight, where none of the three gives it.
    bool (*morph_get_weight)(cog_scene scene, cog_entity entity, const char *target, float *weight);
    // The names of the targets of the meshes that take their weights from entity or through it, each once, in the
    // meshes' tree order and each mesh's own: up to capacity of them into names, valid until the game exits. Gives how
    // many there are, so a capacity of 0, with NULL, asks. A mesh still loading has none. 0 for scene 0 and for an entity
    // not alive in its world.
    uint32_t (*morph_get_targets)(cog_scene scene, cog_entity entity, const char **names, uint32_t capacity);

    // Every field counts from the next frame drawn, but box_poses. Refused whole, with the last error and nothing changed,
    // for a field outside its range, not finite, and for NULL. A struct filled from nothing is not the defaults: begin from
    // get_settings.
    COG_THREADSAFE void (*set_settings)(const cog_mesh_anim_settings *settings);
    COG_THREADSAFE cog_mesh_anim_settings (*get_settings)(void);   // what was last set, or the defaults
} cog_mesh_anim_api;

#define COG_MESH_ANIM_API         "cog.mesh_anim"
#define COG_MESH_ANIM_API_VERSION COG_VERSION_NUM(1, 0, 0)

static inline const cog_mesh_anim_api *cog_mesh_anim_api_get(void);   // the registered mesh_anim at this header's version, or NULL

// Registers skeletal animation's plugin, which cog_plugin_register_builtins_3d does before the loader of models: cog's,
// under COG_MESH_ANIM_API, in the place of whatever is there. Requires core, platform, ecs and scene. It registers
// its components with ecs and subscribes to scene's two hooks, so ecs's plugin comes before it, and a game's own
// components after: without ecs, or with a component of one of their names, it ends the process with a fatal log.
COG_API void cog_mesh_anim_builtin_register(void);

// cog_mesh_lods_make for a mesh with targets: its first level is what mesh_anim_api->morph_mesh_create would make of the
// same arguments, and each simpler one has the same targets, by their names, over its own vertices. Refused as that one
// is, and for settings as cog_mesh_lods_make is. Needs scene, gfx and mesh_anim registered, and with a mesh_anim of the
// game's in the place of cog's gives a list of the mesh alone. A static or web game that does not call it, and registers
// no loader of models, carries nothing of what makes levels.
COG_API COG_THREADSAFE cog_mesh_lods cog_morph_mesh_lods_make(cog_resource res, cog_mesh_layout layout, cog_bytes vertices, cog_bytes indices, const cog_morph_target *targets, uint32_t target_count, const cog_mesh_lods_settings *settings);

static inline const cog_mesh_anim_api *cog_mesh_anim_api_get(void) {
    return (const cog_mesh_anim_api *)cog_api_get(COG_MESH_ANIM_API, COG_MESH_ANIM_API_VERSION);
}

#ifdef __cplusplus
}
#endif

#endif // COG_PUBLIC_MESH_ANIM_H
