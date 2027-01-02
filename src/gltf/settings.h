// How models load (architecture.md, Models, What is the game's): what a model's traits say in the place of the
// cog_gltf_settings that the game set. A model takes the game's by cog_gltf_loader_get_settings as its file is read.

#ifndef COG_GLTF_SETTINGS_H
#define COG_GLTF_SETTINGS_H

#include "cog.h"

// Reads the trait "mesh_lods", the value due, over that field of settings, which are in their range and stay so where
// nothing is wrong. A wrong value is a problem of in's that names its key, "mesh_lods.errors[1] is 0.01, not above 0.02,
// the one before it", and an unknown key a warning, which begins with place: "\"hero.glb.traits\": ".
void gltf_read_mesh_lods_trait(cog_json *in, const char *place, cog_gltf_settings *settings);

#endif // COG_GLTF_SETTINGS_H
