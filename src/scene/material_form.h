// What a file says of a material, by the keys of "*.material.json" (architecture.md, Scene, Materials): the reading
// that the loader of those files and what else holds such keys share. It is outside scene's implementation, over the
// apis of core, gfx and ecs and the JSON reader, for a loader to call.
//
// The keys are read in two steps, since what a feature and a var are is the shader's to tell: first the file, then,
// once the shader it names has compiled, the values that wait for that.

#ifndef COG_SCENE_MATERIAL_FORM_H
#define COG_SCENE_MATERIAL_FORM_H

#include "cog.h"

// A material being read. Begun with res, file and what the material has where a key is left out. What it points at is
// core_api->resource_alloc's, res's.
typedef struct scene_material_form {
    cog_resource res;       // the loader's
    const char *file;       // what a warning names, valid while it is read
    const char *shader;     // an id
    uint32_t shader_line;   // the file's, of that id
    cog_material_desc desc; // but for its shader; its features and vars once scene_material_form_fit has read them
    cog_json features_place, vars_place; // where their values are due in the file, zeroed for none
} scene_material_form;

// Reads the object of keys that is due in in, whose bytes stay valid until scene_material_form_fit. A key it does not
// name leaves form as it was. An unknown one is skipped, logged as a warning with its line; a wrong value is in's
// problem.
void scene_material_form_read(scene_material_form *form, cog_json *in);

// Reads what waited for form's shader, by that shader's reflection. A feature the shader never tests and a var it does
// not have are left out, each logged as a warning with its line. NULL, or the first problem, "line 12: ...", valid as
// long as form.
const char *scene_material_form_fit(scene_material_form *form, const cog_wgsl_reflection *reflection);

#endif // COG_SCENE_MATERIAL_FORM_H
