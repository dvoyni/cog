// What a file says of a material, by the keys of "*.material.json" (architecture.md, Scene, Materials): the reading
// that the loader of those files and what else holds such keys share. It is outside scene's implementation, over the
// apis of core, gfx and ecs and the JSON reader, for a loader to call.
//
// The keys are read in two steps, since what a feature, a texture, a sampler and a var are is the shader's to tell:
// first the file, then, once the shader it names has compiled, the values that wait for that. Images and samplers are
// told by their ids alone, and material_parts.h loads them, or makes them, and lists them in the desc. The material is
// then the desc, or what the desc is laid over.

#ifndef COG_SCENE_MATERIAL_FORM_H
#define COG_SCENE_MATERIAL_FORM_H

#include "cog.h"

// A texture that the file gives, of the shape that the shader declares it by.
typedef struct scene_material_texture {
    const char *name;             // the shader's
    uint32_t line;                // the file's
    cog_wgsl_dimension dimension; // 2D, of one image; 2D_ARRAY, of 1 to 256; or CUBE, of 6
    const char **images;          // their ids
    uint32_t image_count;
    bool is_linear; // for a list, whose images hold data and not colour; one image follows its own traits
} scene_material_texture;

// A sampler that the file gives.
typedef struct scene_material_sampler {
    const char *name;          // the shader's
    uint32_t line;             // the file's
    const char *id;            // NULL for one described in place
    cog_gfx_sampler_desc desc; // that one's
} scene_material_sampler;

// How many keys wait for the shader: "features", "textures", "samplers" and "vars".
#define SCENE_MATERIAL_WAITING_KEY_COUNT 4

// A material being read. Begun with res, file, place, part_prefix and what the material has where a key is left out.
// What it points at is core_api->resource_alloc's, res's.
typedef struct scene_material_form {
    cog_resource res;        // the loader's
    const char *file;        // what a warning names, valid while it is read
    const char *place;       // what a failure of res begins with: "" where the file is res's own
    const char *part_prefix; // of the sub-ids of what is made for it, "gold.material.json#"
    const char *shader;     // an id
    uint32_t shader_line;   // the file's, of that id
    cog_material_desc desc; // its features and vars, and the lists below, once scene_material_form_fit has read them,
                            // its shader, textures and samplers by material_parts.h
    uint32_t stated;        // a bit for each key of the desc's state that the file has
    scene_material_texture *textures;
    uint32_t texture_count;
    scene_material_sampler *samplers;
    uint32_t sampler_count;
    cog_json waiting[SCENE_MATERIAL_WAITING_KEY_COUNT]; // where those keys' values are due in the file, zeroed for none
} scene_material_form;

// Reads the object of keys that is due in in, whose bytes stay valid until scene_material_form_fit. A key it does not
// name leaves form as it was. An unknown one is skipped, logged as a warning with its line; a wrong value is in's
// problem.
void scene_material_form_read(scene_material_form *form, cog_json *in);

// Reads what waited for form's shader, by that shader's reflection. A feature the shader never tests and a texture, a
// sampler or a var it does not have are left out, each logged as a warning with its line. NULL, or the first problem,
// "line 12: ...", valid as long as form.
const char *scene_material_form_fit(scene_material_form *form, const cog_wgsl_reflection *reflection);

// Lays what form's file says over desc, once all of it is in form's: its shader, the state that it names, its features
// and its vars in the place of desc's, and its textures and samplers after desc's, so that one of the same name goes
// over it.
void scene_material_form_lay_over(const scene_material_form *form, cog_material_desc *desc);

#endif // COG_SCENE_MATERIAL_FORM_H
