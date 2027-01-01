// cog/gltf.h: the loader of glTF models. A plain export, no api. Transcribed from docs/api.md, gltf; a change here
// changes api.md in the same commit.

#ifndef COG_PUBLIC_GLTF_H
#define COG_PUBLIC_GLTF_H

#include "core.h"

#ifdef __cplusplus
extern "C" {
#endif

// Registers the loader of glTF 2.0 models with core, for "*.gltf" and "*.glb": each a prefab, had by
// ecs_api->prefab_get, with its meshes, materials and the images inside it under sub-ids, "hero.glb#mesh/3/0",
// "hero.glb#material/2" and "hero.glb#image/3", with its skeletons, its skins and its motions, "hero.glb#skeleton/0",
// "hero.glb#skin/0" and "hero.glb#motion/Walk", with the lists of its levels of detail, the artist's or cog's,
// "hero.glb#mesh_lods/3/0" and "hero.glb#material_lods/3/0", and with its lights, a cog_light each, their intensities
// times the "light_scale" of its traits, 1/683 where they have none. cog_plugin_register_builtins_3d calls it.
// It needs core registered before it, and ecs, scene and gfx by the time a model loads. Without mesh_anim a model's
// bones are plain nodes, and its meshes have no morph targets. Images are read by the decoders the game registers. See
// architecture.md, Models.
COG_API void cog_gltf_loader_register(void);

// Whether models loaded from now on get simpler levels of detail made of their meshes: true by default.
// {"make_mesh_lods": false}, or true, in a model's traits stands in its place for that model. It counts once a model's
// file is read, so one still loading as it is called may go by either; one loaded stays as it is, through a device loss
// too. See architecture.md, Levels in a file, and those cog makes.
COG_API COG_THREADSAFE void cog_gltf_loader_set_make_mesh_lods(bool is_on);

#ifdef __cplusplus
}
#endif

#endif // COG_PUBLIC_GLTF_H
