// What the loader of glTF models asks of clips.c: a motion of each of a file's clips (architecture.md, Models,
// Skeletons, skins and clips, and Morph targets of a file).

#ifndef COG_GLTF_CLIPS_H
#define COG_GLTF_CLIPS_H

#include "cog.h"
#include "gltf/gltf.h"
#include "gltf/targets.h"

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
    float curve_rate; // keys a second that a curve is turned into
    // By a channel of the file's, whether it has its node anywhere but at rest (gltf_find_moves), or, for one of
    // weights, its mesh, which is below no other skeleton (gltf_find_shaped_meshes).
    bool *channel_moves;
    // By a channel, whether it is a skin's joint's and taken to have it from rest, its keys not read.
    bool *is_unread;
    const gltf_mesh_targets *targets; // by a mesh; NULL where none has any
    const gltf_skeletons *skeletons; // with none, no clip is a motion
    // Of the skeletons as the two functions that find by them last had them:
    const uint32_t *character_skeletons; // by a node, the skeleton whose character it is; GLTF_NONE for none
    // By a node, the skeleton whose character its mesh is part of: that of the skin that bends it, else the nearest at
    // or above it; GLTF_NONE for none.
    const uint32_t *target_skeletons;
    // What gltf_find_motions and gltf_create_motion alone need:
    const char *const *joint_names;  // by a node, for one that is a joint
    const cog_skeleton *handles;     // the skeletons', each made before any motion
    gltf_clip_motion *motions;       // by a clip
} gltf_clips;

// Logs what of the file's clips cog does not read, whatever the game has, over its structure alone.
void gltf_log_unread_clips(const gltf_file *file, const char *id);

// Whether some clip moves what KHR_animation_pointer names, which gltf_log_unread_clips says.
bool gltf_has_pointer_clip(const gltf_file *file);

// Unpacks the packed view at index, its buffer having its bytes, for whoever reads it next. False where its data is
// damaged, which fails res. Threads may each unpack a view of one file.
bool gltf_unpack_model_view(cog_resource res, gltf_file *file, uint32_t index);

// Finds which channels move their nodes from where the file has them, into clips->channel_moves, which it makes, by
// their keys, since exporters write channels for nodes that stand still too. Those of skins' joints are read only where
// a clip moves another node, and otherwise taken to move them, and those of weights are not read, and taken to move
// nothing. False where the data is wrong, which fails the model.
bool gltf_find_moves(gltf_clips *clips);

// Finds, among clips->skeletons, those found by the channels gltf_find_moves has told of, the meshes that none stands
// at or above and whose morph targets some channel takes from their defaults, tells so of that channel in
// clips->channel_moves, and gives in *has_any whether there is one, for the skeletons to be found again. False where
// the data is wrong, which fails the model.
bool gltf_find_shaped_meshes(gltf_clips *clips, bool *has_any);

// Finds which clip becomes a motion, on which skeleton and by which name, into clips->motions, reading no
// key, notes that their views are used, and logs what is left out. Called while the file still has its meshes and
// skins.
void gltf_find_motions(gltf_clips *clips);

// Makes the motion of the clip at index, one that becomes one, once the file's data is there. It changes nothing of
// clips, so threads may each make one. False where its data is wrong, which fails the model.
bool gltf_create_motion(const gltf_clips *clips, uint32_t index);

#endif // COG_GLTF_CLIPS_H
