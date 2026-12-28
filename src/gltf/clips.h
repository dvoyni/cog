// What the loader of glTF models asks of clips.c: a motion of each of a file's clips (architecture.md, Models,
// Skeletons, skins and clips).

#ifndef COG_GLTF_CLIPS_H
#define COG_GLTF_CLIPS_H

#include "cog.h"
#include "gltf/gltf.h"

// What a clip becomes.
typedef struct gltf_clip_motion {
    uint32_t skeleton; // GLTF_NONE for a clip that no motion is made of
    cog_motion handle; // that of "hero.glb#motion/Walk"
} gltf_clip_motion;

// A file's clips, and what the loader has found that their motions are made by.
typedef struct gltf_clips {
    cog_resource res;
    const char *id;
    gltf_file *file;
    const gltf_skeletons *skeletons; // with none, no clip is a motion
    const char *const *joint_names;  // by a node, for one that is a joint
    const cog_skeleton *handles;     // the skeletons', each made before any motion
    gltf_clip_motion *motions;       // by a clip
    const uint32_t *character_skeletons; // by a node, the skeleton whose character it is; GLTF_NONE for none
} gltf_clips;

// Logs what of the file's clips cog does not read, over its structure alone.
void gltf_log_unread_clips(const gltf_file *file, const char *id);

// Whether some clip moves what KHR_animation_pointer names, which gltf_log_unread_clips says.
bool gltf_has_pointer_clip(const gltf_file *file);

// Finds which clip becomes a motion, on which skeleton and by which name, into clips->motions, over the file's
// structure alone, notes that their views are used, and logs what is left out.
void gltf_find_motions(gltf_clips *clips);

// Makes the motion of the clip at index, one that becomes one, once the file's data is there. It changes nothing of
// clips, so threads may each make one. False where its data is wrong, which fails the model.
bool gltf_create_motion(const gltf_clips *clips, uint32_t index);

#endif // COG_GLTF_CLIPS_H
