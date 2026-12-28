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

// A resource. On an entity it is a component too, a bare handle: cog_skeleton makes the entity a character.
typedef struct cog_skeleton { uint64_t id; } cog_skeleton;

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
    cog_component (*skeleton_component)(void);     // holds a bare cog_skeleton
    cog_component (*joint_bind_component)(void);   // holds a cog_joint_bind

    // Skeletons. A desc with no joint, a joint with no name, two of one name, a parent that is no joint of it or a ring
    // of parents gives 0 and sets the last error, which names them. READY at once.
    COG_THREADSAFE cog_skeleton (*skeleton_create)(cog_resource res, const cog_skeleton_desc *desc);
    COG_THREADSAFE cog_skeleton (*skeleton_get)(const char *id);   // loads on first use; 0 if the id holds another type
    COG_THREADSAFE void (*skeleton_destroy)(cog_skeleton skeleton);

    // The character's joints, by their names.

    // Where a joint is as the scene's clock stands, in view or not, on headless too: in the world by the character's
    // place now, as scene_api->entity_world_transform gives it. As a transform, as an entity there would have; a skewed
    // place, by uneven scales above it, gives the nearest. No two threads ask of one character at once.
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
