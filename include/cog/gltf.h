// cog/gltf.h: the loader of glTF models. Plain exports, no api. Transcribed from docs/api.md, gltf; a change here
// changes api.md in the same commit.

#ifndef COG_PUBLIC_GLTF_H
#define COG_PUBLIC_GLTF_H

#include "core.h"
#include "plugins/scene.h"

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

// How models load, for the whole game. What a new game has is beside each field. A model's traits have a key for each,
// of the same name and range, which stands in its place for that model, "mesh_lods" an object of its fields, one by one,
// whose "errors" is an array as long as its count: {"mesh_lods": {"errors": [0.01, 0.05], "least_triangles": 500}}.
typedef struct cog_gltf_settings {
    bool                   make_mesh_lods;   // whether simpler levels of detail are made of meshes that have none; true
    cog_mesh_lods_settings mesh_lods;        // how
} cog_gltf_settings;

COG_STATIC_ASSERT(sizeof(cog_gltf_settings) == 48 && offsetof(cog_gltf_settings, mesh_lods) == 4,
                  "cog_gltf_settings' layout");

// For models whose file is read from now on: one still loading as it is called may go by either, and one loaded stays as
// it is, through a device loss too. Refused whole, with the last error and nothing changed, for a field outside its
// range, not finite, and for NULL. A struct filled from nothing is not the defaults: begin from
// cog_gltf_loader_get_settings. Both need core registered, and no loader. See architecture.md, Models.
COG_API COG_THREADSAFE void cog_gltf_loader_set_settings(const cog_gltf_settings *settings);
COG_API COG_THREADSAFE cog_gltf_settings cog_gltf_loader_get_settings(void);   // what was last set, or the defaults

#ifdef __cplusplus
}
#endif

#endif // COG_PUBLIC_GLTF_H
