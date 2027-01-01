// The files that loader_tests.c, skeleton_tests.c, clip_tests.c, target_tests.c, artist_level_tests.c and
// made_level_tests.c load, for fuzz_tests.c to damage.

#pragma once

#include "cog.h"

// A model that loads: its file, and what is read beside it, ptr NULL for none.
typedef struct good_file {
    cog_bytes bytes; // a .gltf's or a .glb's
    cog_bytes data;  // of "data.bin"
    cog_bytes traits;
} good_file;

// Gives how many files there are, and the first in *files.
uint32_t get_good_files(const good_file **files);

// A character's file, and its "data.bin" (skeleton_tests.c).
const char *get_skinned_text(void);
cog_bytes get_skinned_data(void);

// A character's beside a node, with a clip that moves both, and the same "data.bin" (skeleton_tests.c).
const char *get_moved_text(void);

// A character's beside a mesh whose morph target its clip moves too, and the same "data.bin" (skeleton_tests.c).
const char *get_shaped_text(void);

// A character's with clips, and its "data.bin" (clip_tests.c).
const char *get_clips_text(void);
cog_bytes get_clips_data(void);

// A character's with clips that move its morph targets, and its "data.bin" (clip_tests.c).
const char *get_face_text(void);
cog_bytes get_face_data(void);

// One loaded for its motions alone, by its traits, beside the same "data.bin" (clip_tests.c).
const char *get_library_text(void);
const char *get_library_traits(void);

// One whose mesh has morph targets in every form that accessors come in, one whose meshes' have names and weights that
// do not all fit, and their "data.bin" (target_tests.c).
const char *get_targets_text(void);
const char *get_target_names_text(void);
cog_bytes get_targets_data(void);

// One with an artist's levels of detail, and its "data.bin" (artist_level_tests.c).
const char *get_levels_text(void);
cog_bytes get_levels_data(void);

// Characters' on one armature and on two, with levels of skins of their own, and the same "data.bin"
// (artist_level_tests.c).
const char *get_hero_levels_text(void);
const char *get_twins_text(void);

// One with meshes that cog makes simpler levels of, and its "data.bin" (made_level_tests.c).
const char *get_made_levels_text(void);
cog_bytes get_made_levels_data(void);

// Registers and describes the components of a game's that they name, in cog_test_run's body.
void describe_good_components(void);

// Any other file they name, an image or a shader; ptr NULL for one that is not there.
cog_bytes read_file_beside(const char *path);
