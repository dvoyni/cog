// cog/plugins/skeletal_anim.h: skeletal animation's api: characters that move by the joints of their skeletons.
// Transcribed from docs/api.md, skeletal_anim; a change here changes api.md in the same commit.

#ifndef COG_PUBLIC_SKELETAL_ANIM_H
#define COG_PUBLIC_SKELETAL_ANIM_H

#include "../core.h"
#include "../math.h"
#include "ecs.h"
#include "scene.h"

#ifdef __cplusplus
extern "C" {
#endif

// A resource each. On an entity cog_skeleton is a component too, a bare handle, and makes the entity a character.
typedef struct cog_skeleton { uint64_t id; } cog_skeleton;
typedef struct cog_motion   { uint64_t id; } cog_motion;   // a resource alone, in the CPU's memory

// A skeleton: joints, in any order, each hanging from its parent.
typedef struct cog_joint {
    const char   *name;     // not empty, and no other joint's of the skeleton
    const char   *parent;   // a joint's name; NULL = none, the joint standing in the character's own space
    cog_transform rest;     // where it stands while nothing plays, in its parent's space
} cog_joint;

typedef struct cog_skeleton_desc {
    const cog_joint *joints;        // copied, their names too
    uint32_t         joint_count;   // at least 1
} cog_skeleton_desc;

// A motion: keys for some joints of a skeleton. It runs from the first key of all its tracks to the last, and one whose
// keys are all at one time is a pose, 0 seconds long.
typedef enum cog_motion_track_kind {
    COG_MOTION_TRACK_TURN, COG_MOTION_TRACK_MOVE, COG_MOTION_TRACK_SCALE
} cog_motion_track_kind;

typedef struct cog_motion_track {
    const char           *joint;        // of the skeleton's; one track of each kind for a joint
    cog_motion_track_kind kind;
    bool                  is_stepped;   // each key holds until the next, in place of going over to it
    uint32_t              key_count;    // at least 1
    const float          *times;        // seconds, each later than the one before
    const float          *values;       // for each key x, y, z, w of a rotation for a turn, x, y, z for the others, in the
                                        // place of the joint's own rest values, in its parent's space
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

// One motion a character plays. Its times are seconds since cog_motion_state's spawned.
typedef struct cog_motion_playing {
    cog_motion     motion;        // {0} = a free place
    cog_motion_end end;
    float          speed;
    float          start;         // the time since spawned, times speed, at which its own time was 0
    float          fade_start;    // since when its fade runs, in, or out once it leaves
    float          fade_length;   // 0 = a cut
    float          leaving;       // 0 while it is to stay; else what it weighed as it was told to leave, from which it
                                  // falls to 0, or more where a later fade took it over, so that it goes on from
                                  // what it weighed then
} cog_motion_playing;

// What a character plays, on the entity with its cog_skeleton: written by the calls below, or given in a creation, an
// addition or a prefab, which then plays from when the entity appears. By default each motion has a speed of 1 and zeros
// elsewhere, so a file names a motion, and an end.
typedef struct cog_motion_state {
    cog_motion_playing motions[COG_MOTION_MAX_PLAYING];   // in no particular order
    float              spawned;   // as cog_animation_state's: COG_FIELD_SPAWN_TIME
} cog_motion_state;

// The space a joint's place is given in.
typedef enum cog_joint_space {
    COG_JOINT_SPACE_PARENT,      // of the joint above it, or the character's for one with none
    COG_JOINT_SPACE_CHARACTER,   // the character's entity's own
    COG_JOINT_SPACE_WORLD
} cog_joint_space;

// Has its entity follow a joint: skeletal_anim writes the entity's cog_transform, which it needs, in each
// scene_api->update, so the game does not. The entity is a child of the character, or stands below the entity of a
// joint above its own, by a cog_joint_bind too. What it holds is its child, with a transform of its own. One that names
// no joint of the character's stands at the character's place, with one warning.
typedef struct cog_joint_bind {
    const char *joint;   // its name, as a COG_FIELD_STRING_REF: a literal, or core_api->string_keep's
} cog_joint_bind;

typedef struct cog_skeletal_anim_api {
    // skeletal_anim's components' ids, there from cog_skeletal_anim_builtin_register on, which registers and describes
    // them:
    cog_component (*skeleton_component)(void);       // holds a bare cog_skeleton
    cog_component (*motion_state_component)(void);   // holds a cog_motion_state
    cog_component (*joint_bind_component)(void);     // holds a cog_joint_bind

    // Skeletons. A desc with no joint, a joint with no name, two of one name, a parent that is no joint of it or a ring
    // of parents gives 0 and sets the last error, which names them. READY at once.
    COG_THREADSAFE cog_skeleton (*skeleton_create)(cog_resource res, const cog_skeleton_desc *desc);
    COG_THREADSAFE cog_skeleton (*skeleton_get)(const char *id);   // loads on first use; 0 if the id holds another type
    COG_THREADSAFE void (*skeleton_destroy)(cog_skeleton skeleton);

    // Motions, each PENDING until its skeleton is READY. A joint the skeleton has not fails it, naming the joint; two
    // tracks of one kind for one joint, no key, times that do not rise or a number that is not finite give 0 and set
    // the last error.
    COG_THREADSAFE cog_motion (*motion_create)(cog_resource res, const cog_motion_desc *desc);
    COG_THREADSAFE cog_motion (*motion_get)(const char *id);   // loads on first use; 0 if the id holds another type
    COG_THREADSAFE void (*motion_destroy)(cog_motion motion);

    // What a character plays. Each call takes the character's scene, whose clock it plays by, and writes its
    // cog_motion_state at once, motion_play adding it where the entity has none, which moves the entity's row as a drain
    // does, so a walk's pointers into its chunks are not valid after. body_part is NULL, the whole body: any other gives
    // false and sets the last error. Each gives false, and sets the last error, for an entity with no skeleton, and
    // false alone for scene 0 or an entity not alive in its world. The skeleton may still be loading.

    // Plays motion from its first key, what played leaving meanwhile, both over fade_seconds of the scene's clock: 0 is
    // a cut, and so is the whole body's from nothing. A motion still loading is left out until it is READY, then joins
    // at the time it would have reached. Past COG_MOTION_MAX_PLAYING it takes the place of the oldest on its way out,
    // the one that began to leave first, and never of one that is to stay: with none on its way out it logs a warning
    // that names the character, gives false and sets the last error, nothing changed.
    bool (*motion_play)(cog_scene scene, cog_entity character, const char *body_part, cog_motion motion, cog_motion_end end, float fade_seconds);
    // The speed of what plays now, 1 as it is played, from where it stands: 0 holds it, and below 0 it goes back, one
    // held at its end from there. False, with the last error, where nothing plays.
    bool (*motion_set_speed)(cog_scene scene, cog_entity character, const char *body_part, float speed);
    // What plays leaves over fade_seconds, for the rest pose. True where nothing played.
    bool (*motion_stop)(cog_scene scene, cog_entity character, const char *body_part, float fade_seconds);
    // Seconds into the motion that plays, looped, or held at its ends. 0 where nothing plays, and until the motion is
    // READY.
    float (*motion_get_time)(cog_scene scene, cog_entity character, const char *body_part);

    // The character's joints, by their names.

    // Where a joint is as the scene's clock stands, what plays in it, in view or not, on headless too: in the world by
    // the character's place now, as scene_api->entity_world_transform gives it. As a transform, as an entity there would
    // have; a skewed place, by uneven scales above it, gives the nearest. The first ask works out the character's whole
    // pose, which is kept, and may write it, so no two threads ask of one character at once.
    // False, setting the last error, for an entity with no skeleton and for a joint the skeleton has not, and false
    // alone for scene 0, for an entity not alive in its world and while the skeleton still loads: *transform is then
    // the one that moves nothing.
    bool (*joint_get_transform)(cog_scene scene, cog_entity character, const char *joint, cog_joint_space space, cog_transform *transform);
} cog_skeletal_anim_api;

#define COG_SKELETAL_ANIM_API         "cog.skeletal_anim"
#define COG_SKELETAL_ANIM_API_VERSION COG_VERSION_NUM(1, 0, 0)

static inline const cog_skeletal_anim_api *cog_skeletal_anim_api_get(void);   // the registered skeletal_anim at this header's version, or NULL

// Registers skeletal animation's plugin, which cog_plugin_register_builtins_3d does before the loader of models: cog's,
// under COG_SKELETAL_ANIM_API, in the place of whatever is there. Requires core, platform, ecs and scene. It registers
// its components with ecs, so ecs's plugin comes before it, and a game's own components after: without ecs, or with a
// component of one of their names, it ends the process with a fatal log.
COG_API void cog_skeletal_anim_builtin_register(void);

static inline const cog_skeletal_anim_api *cog_skeletal_anim_api_get(void) {
    return (const cog_skeletal_anim_api *)cog_api_get(COG_SKELETAL_ANIM_API, COG_SKELETAL_ANIM_API_VERSION);
}

#ifdef __cplusplus
}
#endif

#endif // COG_PUBLIC_SKELETAL_ANIM_H
