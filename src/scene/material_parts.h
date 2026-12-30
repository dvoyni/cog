// What a material's keys name (material_form.h), waited for, loaded and made: its shader, its images and its samplers.
// What the loader of materials' files and that of models share, over the apis of core, fs and gfx, for a loader, its
// callbacks and its pieces to call.
//
// A list of images' texture and a sampler described in place are made into sub-ids of the loader's id, so that they go
// with it, and are made again with it after a lost device; one image is a resource of its own.

#ifndef COG_SCENE_MATERIAL_PARTS_H
#define COG_SCENE_MATERIAL_PARTS_H

#include "scene/material_form.h"

// Reads what waited for form's shader once that has compiled, and puts the shader into form's desc: READY then, and
// not to be called again. PENDING until it has: a shader is made before it has compiled, so its id is waited for again.
// FAILED where it failed or a value is wrong, which has failed form's res.
cog_resource_state scene_material_form_take_shader(scene_material_form *form);

// Lists form's textures and samplers in its desc, by the handles that hold them or will, makes the samplers described
// in place, and begins to read the lists of images and to load what has an id of its own. What fails later fails form's
// res, but for one image by itself, which is warned of. After scene_material_form_take_shader.
void scene_material_form_load_parts(scene_material_form *form);

#endif // COG_SCENE_MATERIAL_PARTS_H
