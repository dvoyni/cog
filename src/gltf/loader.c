// The loader of glTF models, "*.gltf" and "*.glb" (architecture.md, Models), in an object file of its own, which
// cog_gltf_loader_register alone brings in. It keeps the core registered as it registers itself, and gets ecs, scene
// and gfx once a model loads, and mesh_anim, without which it leaves out a file's skeletons, skins, clips and morph
// targets.
//
// A file's structure is read and checked first (gltf.h), then its buffers are found and what meshopt packed in them is
// unpacked, and then each thing in it is made into its sub-id's handle: its meshes with their morph targets
// (targets.h), its materials and the images inside it, its skeletons, its skins and its motions (clips.h), and into the
// file's own the prefab that names them, with its lights and what the artist wrote on its nodes. The shaders of the
// materials that its traits name, and the materials' files they name, are waited for before the unpacking, since what a
// shader declares says which textures are drawn, and so where a mesh's UVs lie, and the images beside it before the
// materials, to be made and not decoded, but where a shader of the game's own draws them.
//
// Each packed view, each mesh, each image inside the file, the reading of each skin and each motion is a piece of the
// work by itself, run in any order and at once. The skeletons are made before them, since the motions are on them, and
// before those, the keys of clips that may move plain nodes, or the morph targets of meshes that no skeleton stands
// above, are read, unpacked at once where they are packed. The last view unpacked begins the others, and the last of
// those, or of the images beside the model, makes the rest. What the file's structure alone tells is warned of before
// the pieces, so that the log keeps the file's order.
//
// The levels of detail that an artist made (artist_levels.h) are taken out of the file's tree before all of that. Each
// is a mesh made in the full one's space, or bent by the full one's skin, which holds the joints of all its levels, and
// the lists of them are made with the prefab. Those that cog makes of a mesh with none (mesh_levels.h) are made in the
// mesh's own piece of the work, and their list with the prefab too, since a skin that draws its mesh larger than it is
// stored changes their sizes.
//
// A file loaded for its motions alone goes the same way, with the rest of it left out of the structure once its
// skeletons and its motions are found (leave_out_body).

#include "core/api.h"
#include "core/matrix_split.h"
#include "core/traits.h"
#include "ecs/api.h"
#include "gfx/api.h"
#include "gltf/artist_levels.h"
#include "gltf/clips.h"
#include "gltf/gltf.h"
#include "gltf/mesh_levels.h"
#include "gltf/settings.h"
#include "gltf/targets.h"
#include "mesh_anim/api.h"
#include "mesh_anim/morph_extras.h"
#include "platform/api.h"
#include "scene/api.h"
#include "scene/material_names.h"
#include "scene/material_parts.h"
#include "scene/shared_mesh.h"
#include "scene/vertex_format.h"
#include "cog/gltf.h"

#include <float.h>
#include <inttypes.h>
#include <math.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

// An image that a material uses, as a texture.
typedef struct model_image {
    cog_gfx_texture texture; // 0 for a missing one, and one that no material uses
    const char *path;        // its id, for one beside the model; NULL for one inside it
    bool is_own;             // a shader of the game's own draws it
} model_image;

typedef struct trait_material trait_material;

// What the traits say of the materials of one name.
typedef struct material_trait {
    struct material_trait *next;
    const char *name;         // "*" for all that no other names
    const char *file;         // a material's file, in the place of the model's; NULL for keys laid over the model's own
    uint32_t file_line;       // the traits', of that
    scene_material_form form; // the keys; its shader NULL for the model's own, lit or unlit
    trait_material *made[2];  // of the model's materials with it: of all, or where the shader is the model's own, of
                              // those on lit and of the unlit ones; NULL for none
} material_trait;

// What a trait makes of the model's materials that are on one shader, or its file.
struct trait_material {
    trait_material *next;
    const material_trait *trait;
    cog_material file_handle; // once it is ready
    // For keys alone, all but the form once it has been taken:
    scene_material_form form; // the trait's, on that shader
    uint32_t slots;           // a bit, 1 << gltf_slot, for each texture of lit's names that the trait's shader declares
    uint32_t default_slots;   // those of them that need lit's default where there is none
    bool has_values;          // the shader declares "material"
    bool has_sampler;         // it declares "material_sampler", and the traits give none
    bool has_normal_map;      // the traits give one
};

typedef enum model_part_kind { PRIMITIVE_PART, LEVEL_PART, IMAGE_PART, SKIN_PART, CLIP_PART } model_part_kind;

// A primitive, a level's in its place, an image inside the file, a skin or a clip, which a piece of the work makes or
// reads.
typedef struct model_part {
    model_part_kind kind;
    uint32_t index; // among the file's images, skins or clips, or the mesh's primitives
    uint32_t mesh;  // the primitive's, and for a level the full one
    uint32_t level; // from 1
    cog_box box;    // of the vertices made, for a primitive of a mesh with levels and for a level's
} model_part;

// What is read of a skin of the file's, by a piece of the work, but for the two first and the two last.
typedef struct model_skin {
    uint32_t first_mesh, mesh_count; // among the model's skinned_meshes, those that it bends
    cog_mat4 *inverse_binds;         // of each of its joints
    cog_box *reaches;                // how far the vertices that follow each joint are from it, in its space
    uint64_t hash;                   // of its joints and those matrices
    cog_skin handle;                 // of the first that is alike
    cog_mat4 from_character;         // the way to the space its meshes are stored in, by a joint that they follow
} model_skin;

// What became of a primitive whose levels cog makes, by the piece of the work that makes its mesh.
typedef struct made_levels {
    uint32_t count;     // with its full mesh: it has a list in place of that. 0 for none made
    float pixels[GLTF_MESH_MAX_LEVELS]; // each one's size, without what its skin makes of it
    bool has_lost_area; // a large one of which no simpler could be made without it losing much of itself
} made_levels;

// Memory that a thread interleaves vertices in, one primitive's after another's.
typedef struct vertex_memory {
    uint8_t *bytes;
    size_t size;
} vertex_memory;

// A model being loaded. It and all of its file's structure are core_api->resource_alloc's, so they last as long as its
// loading does.
typedef struct model {
    cog_resource res;
    const char *id;
    const char *traits_path, *traits_place; // "hero.glb.traits", and what a failure in it begins with
    cog_gltf_settings settings; // the game's as its file was read, and over them its traits'; once its device was lost,
                                // those that it was first loaded by
    bool has_motions_alone; // by its traits: beside its skeletons, nothing else of the file is made
    gltf_file file;
    gltf_artist_levels levels;
    cog_local_bounds *full_boxes; // by a mesh with levels, that of all its parts; NULL where no mesh has any
    bool is_reloaded; // its device was lost, so it is to be made again just as it was
    made_levels *made_levels; // by a primitive
    uint32_t found_buffer_count; // the first of the file's buffers, whose bytes are found
    const char *path;            // of the one after them, while it is read from a file beside the model
    cog_entity *entities;        // each node's, by its index in the file; {0} for one that has none
    gltf_skeletons skeletons;    // none without mesh_anim
    const char **joint_names;    // by a node, for one that is a joint
    cog_mat4 *joint_matrices;    // by a node, for one that is a joint: from it to its character, at rest
    uint32_t *hidden_counts;     // by a node: how many are hidden of it and those above it
    bool *has_place;             // by a node: whether an entity stands where the file has it
    cog_entity *places;          // that entity, below which are those of the node's children
    cog_skeleton *skeleton_handles; // by a skeleton
    gltf_clips clips;            // their motions NULL without mesh_anim
    gltf_targets targets;        // their meshes NULL where the file has none, and without mesh_anim
    model_skin *skins;           // the file's, in its order
    uint32_t *skinned_meshes;
    float *skin_scales;          // by a mesh, how much larger its skin draws it at rest; 0 for one that none bends
    model_image *images;         // the file's, in its order
    material_trait *traits;      // the one written last first
    trait_material *trait_materials, *waited; // those that a material has, and the first not taken yet
    trait_material **given;      // each material's of them, then the default material's; NULL for the model's own alone
    uint32_t settled_image_count; // the first of the images, which no shader of the game's own waits for
    uint32_t *packed_views;       // those to unpack
    model_part *parts;
    uint32_t part_count;
    uint32_t open_view_count; // atomically: the packed views not yet unpacked
    uint32_t open_part_count; // atomically: the parts not yet made, and one more until the images beside it are
    vertex_memory *vertex_memories; // each thread's, by core_api->job_get_thread_index
    uint32_t trait_count;
    uint64_t mesh_size;           // atomically: bytes of the meshes begun so far
    uint64_t tangent_pair_count;  // atomically: of the tangents begun so far (gltf_count_tangent_pairs)
} model;

static void *allocate(void *payload, size_t size) {
    return core_api->resource_alloc(((const model *)payload)->res, size);
}

static const cog_transform unmoved = {.rotation = {0, 0, 0, 1}, .scale = {1, 1, 1}};

constexpr int most_name_bytes = 64; // of a name that a message shows

// How many of a name's bytes a message shows.
static int get_shown_size(cog_json_string name) {
    return name.size < (size_t)most_name_bytes ? (int)name.size : most_name_bytes;
}

// ---- traits

static void read_light_scale(cog_json *in, void *payload) {
    gltf_read_number_trait(in, "light_scale", &((model *)payload)->settings);
}

static void read_light_range_end(cog_json *in, void *payload) {
    gltf_read_number_trait(in, "light_range_end", &((model *)payload)->settings);
}

static void read_least_glass_cover(cog_json *in, void *payload) {
    gltf_read_number_trait(in, "least_glass_cover", &((model *)payload)->settings);
}

static void read_curve_rate(cog_json *in, void *payload) {
    gltf_read_number_trait(in, "curve_rate", &((model *)payload)->settings);
}

static void read_motions_only(cog_json *in, void *payload) {
    ((model *)payload)->has_motions_alone = cog_json_read_bool(in);
}

static void read_make_mesh_lods(cog_json *in, void *payload) {
    ((model *)payload)->settings.make_mesh_lods = cog_json_read_bool(in);
}

static void read_mesh_lods(cog_json *in, void *payload) {
    model *model = payload;
    gltf_read_mesh_lods_trait(in, model->traits_place, &model->settings);
}

// Text written in the model's memory.
[[gnu::format(printf, 2, 3)]] static const char *write_text(model *model, const char *fmt, ...) {
    va_list args, again;
    va_start(args, fmt);
    va_copy(again, args);
    const size_t size = (size_t)vsnprintf(nullptr, 0, fmt, args) + 1;
    char *text = allocate(model, size);
    vsnprintf(text, size, fmt, again);
    va_end(again);
    va_end(args);
    return text;
}

// A copy of a string of the traits' in the model's memory, its escapes read.
static const char *copy_text(cog_json *in, model *model, cog_json_string string) {
    char *text = allocate(model, string.size + 1);
    cog_json_copy_string(in, string, text, string.size + 1);
    return text;
}

static void read_material_traits(cog_json *in, void *payload) {
    constexpr uint32_t most_traits = 1024; // each is looked for among the file's materials, so many would take long
    model *model = payload;
    cog_json_string name;
    cog_json_begin_object(in);
    while (cog_json_take_field(in, &name)) {
        if (++model->trait_count > most_traits) cog_json_fail(in, "more than %" PRIu32 " materials", most_traits);
        material_trait *trait = allocate(model, sizeof *trait);
        *trait = (material_trait){.next = model->traits, .name = copy_text(in, model, name)};
        model->traits = trait;
        if (cog_json_get_type(in) == COG_JSON_STRING) {
            trait->file = copy_text(in, model, cog_json_read_string(in));
            trait->file_line = cog_json_get_line(in);
        } else {
            trait->form = (scene_material_form){
                .res = model->res, .file = model->traits_path, .place = model->traits_place};
            scene_material_form_read(&trait->form, in);
        }
    }
}

// Reads the traits beside the model, the defaults where there are none. False where they are wrong, which fails the
// model.
static bool read_traits(model *model, cog_bytes traits) {
    static const cog_trait known[] = {{"light_scale", read_light_scale},
                                      {"light_range_end", read_light_range_end},
                                      {"least_glass_cover", read_least_glass_cover},
                                      {"curve_rate", read_curve_rate},
                                      {"make_mesh_lods", read_make_mesh_lods},
                                      {"mesh_lods", read_mesh_lods},
                                      {"materials", read_material_traits},
                                      {"motions_only", read_motions_only}};
    model->traits_path = write_text(model, "%s.traits", model->id);
    model->traits_place = write_text(model, "\"%s\": ", model->traits_path);
    return cog_traits_read("cog_gltf_loader_register", model->res, model->id, traits, known,
                           sizeof known / sizeof *known, model);
}

// The handle of the numbered part of the model of that kind, "hero.glb#image/3".
static cog_resource get_part_id(const model *model, const char *kind, uint32_t index) {
    const size_t size = strlen(model->id) + strlen(kind) + sizeof "#/4294967295";
    char *id = core_api->arena_alloc(core_api->get_thread_arena(), size, 1);
    snprintf(id, size, "%s#%s/%" PRIu32, model->id, kind, index);
    return core_api->resource_id(id);
}

// ---- boxes

static bool has_points(const cog_box *box) {
    return box->min.x <= box->max.x && box->min.y <= box->max.y && box->min.z <= box->max.z;
}

static void add_box_to_box(cog_box *box, cog_box other) {
    gltf_add_to_box(box, other.min);
    gltf_add_to_box(box, other.max);
}

// A box's diagonal.
static float measure_box(cog_box box) {
    return cog_vec3_length(cog_vec3_sub(box.max, box.min));
}

// ---- meshes

// The skeleton that bends the mesh of the node at index; GLTF_NONE for none.
static uint32_t get_mesh_skeleton(const model *model, uint32_t index) {
    return model->skeletons.count ? model->skeletons.mesh_skeletons[index] : GLTF_NONE;
}

static const gltf_primitive *get_primitive(const gltf_file *file, uint32_t mesh, uint32_t index) {
    return &file->primitives[file->meshes[mesh].first_primitive + index];
}

// The handle of what the model has of that kind for a mesh's primitive, "hero.glb#mesh/3/0".
static cog_resource get_part_of_mesh_id(const model *model, const char *kind, uint32_t mesh, uint32_t primitive) {
    const size_t size = strlen(kind) + sizeof "/4294967295";
    char *of_mesh = core_api->arena_alloc(core_api->get_thread_arena(), size, 1);
    snprintf(of_mesh, size, "%s/%" PRIu32, kind, mesh);
    return get_part_id(model, of_mesh, primitive);
}

// The handle of a primitive's mesh, "hero.glb#mesh/3/0".
static cog_mesh get_primitive_mesh(const model *model, uint32_t mesh, uint32_t primitive) {
    return (cog_mesh){get_part_of_mesh_id(model, "mesh", mesh, primitive).id};
}

// The handle of a primitive's list of levels, "hero.glb#mesh_lods/3/0".
static cog_mesh_lods get_primitive_lods(const model *model, uint32_t mesh, uint32_t primitive) {
    return (cog_mesh_lods){get_part_of_mesh_id(model, "mesh_lods", mesh, primitive).id};
}

// The handle of the list of those levels' materials, "hero.glb#material_lods/3/0".
static cog_material_lods get_primitive_material_lods(const model *model, uint32_t mesh, uint32_t primitive) {
    return (cog_material_lods){get_part_of_mesh_id(model, "material_lods", mesh, primitive).id};
}

// The handle of the mesh of one of those levels, from 1, "hero.glb#mesh_lods/3/0/1".
static cog_mesh get_level_mesh(const model *model, uint32_t mesh, uint32_t primitive, uint32_t level) {
    const size_t size = strlen(model->id) + sizeof "#mesh_lods/4294967295/4294967295/4294967295";
    char *id = core_api->arena_alloc(core_api->get_thread_arena(), size, 1);
    snprintf(id, size, "%s#mesh_lods/%" PRIu32 "/%" PRIu32 "/%" PRIu32, model->id, mesh, primitive, level);
    return (cog_mesh){core_api->resource_id(id).id};
}

// Reads an accessor's elements. False where its data is wrong, which fails the model.
static bool read_elements(model *model, uint32_t accessor, gltf_element_array *elements) {
    char problem[GLTF_PROBLEM_SIZE];
    if (gltf_read_elements(&model->file, accessor, elements, problem)) return true;
    core_api->resource_fail(model->res, "%s", problem);
    return false;
}

// Counts bytes of a mesh before memory is asked for them, since many meshes are made at once. False where the model's
// meshes are then too large, which fails it.
static bool count_mesh_bytes(model *model, const char *place, size_t size) {
    if (__atomic_add_fetch(&model->mesh_size, size, __ATOMIC_RELAXED) <= GLTF_MOST_DATA) return true;
    core_api->resource_fail(model->res, "%s: with it, the model's meshes hold more than %u MB", place,
                            GLTF_MOST_DATA >> 20);
    return false;
}

constexpr uint32_t location_count = sizeof((cog_mesh_layout){}.formats);
constexpr uint32_t first_own_location = 13; // of the artist's own, to the last

// The locations of what tangents are made from, the only UVs that lit reads among them, and theirs, then of what bends.
enum { POSITION, NORMAL, UV, TANGENT, JOINTS = 5, WEIGHTS };

// What a primitive's vertices have at one location: the file's elements, and what they are stored as. its format
// NONE for nothing.
typedef struct vertex_attribute {
    gltf_element_array elements;
    gltf_component component;
    uint32_t component_count;
    bool is_normalized;
    bool is_made_float;     // plain whole numbers stored as floats of the same value
    uint8_t format;         // a cog_gfx_vertex_format
    uint32_t format_count;  // its components: more than the element's where WebGPU has no format of as few
    size_t offset;          // in an interleaved vertex
} vertex_attribute;

typedef struct vertex_attributes {
    vertex_attribute at[location_count];
    uint32_t vertex_count;
    size_t stride; // of the vertices once interleaved
} vertex_attributes;

// Sets what an attribute of the accessor's is stored as: the file's own format, or the nearest that WebGPU has.
static void set_format(vertex_attribute *attribute, const gltf_accessor *accessor, bool is_float_needed) {
    static const uint8_t float_formats[] = {COG_GFX_VERTEX_FLOAT32, COG_GFX_VERTEX_FLOAT32X2, COG_GFX_VERTEX_FLOAT32X3,
                                            COG_GFX_VERTEX_FLOAT32X4};
    static const uint8_t integer_formats[] = {COG_GFX_VERTEX_UINT32, COG_GFX_VERTEX_UINT32X2, COG_GFX_VERTEX_UINT32X3,
                                              COG_GFX_VERTEX_UINT32X4};
    // Of 2 and of 4 components, plain and then normalized.
    static const uint8_t narrow_formats[][2][2] = {
        [GLTF_INT8 - GLTF_INT8] = {{COG_GFX_VERTEX_SINT8X2, COG_GFX_VERTEX_SINT8X4},
                                   {COG_GFX_VERTEX_SNORM8X2, COG_GFX_VERTEX_SNORM8X4}},
        [GLTF_UINT8 - GLTF_INT8] = {{COG_GFX_VERTEX_UINT8X2, COG_GFX_VERTEX_UINT8X4},
                                    {COG_GFX_VERTEX_UNORM8X2, COG_GFX_VERTEX_UNORM8X4}},
        [GLTF_INT16 - GLTF_INT8] = {{COG_GFX_VERTEX_SINT16X2, COG_GFX_VERTEX_SINT16X4},
                                    {COG_GFX_VERTEX_SNORM16X2, COG_GFX_VERTEX_SNORM16X4}},
        [GLTF_UINT16 - GLTF_INT8] = {{COG_GFX_VERTEX_UINT16X2, COG_GFX_VERTEX_UINT16X4},
                                     {COG_GFX_VERTEX_UNORM16X2, COG_GFX_VERTEX_UNORM16X4}},
    };
    const uint32_t count = accessor->component_count;
    const bool is_wide = accessor->component == GLTF_UINT32;
    *attribute = (vertex_attribute){.component = accessor->component, .component_count = count, .format_count = count};
    attribute->is_normalized = accessor->is_normalized && accessor->component != GLTF_FLOAT && !is_wide;
    attribute->is_made_float = is_float_needed && accessor->component != GLTF_FLOAT && !attribute->is_normalized;
    if (attribute->is_made_float || accessor->component == GLTF_FLOAT) {
        attribute->format = float_formats[count - 1];
    } else if (is_wide) {
        attribute->format = integer_formats[count - 1];
    } else {
        attribute->format_count = count > 2 ? 4 : 2;
        attribute->format = narrow_formats[accessor->component - GLTF_INT8][attribute->is_normalized][count > 2];
    }
}

// The attributes of a primitive by their locations, NULL for none.
typedef struct attribute_locations {
    const gltf_attribute *at[location_count];
    char left_out[192]; // the names of those with no location, as many as fit
} attribute_locations;

static void leave_out(attribute_locations *locations, const gltf_attribute *attribute) {
    const size_t used = strlen(locations->left_out);
    snprintf(locations->left_out + used, sizeof locations->left_out - used, "%s%s", used ? ", " : "", attribute->name);
}

// Puts one of the artist's own among those there, in the order of their names, the last left out where it was full.
static void insert_own_attribute(attribute_locations *locations, const gltf_attribute *attribute) {
    for (uint32_t i = first_own_location; i < location_count && attribute; i++) {
        const gltf_attribute *there = locations->at[i];
        if (there && strcmp(there->name, attribute->name) <= 0) continue;
        locations->at[i] = attribute;
        attribute = there;
    }
    if (attribute) leave_out(locations, attribute);
}

// The location of an attribute of glTF's own, or location_count.
static uint32_t get_named_location(const char *name) {
    static const char *const names[first_own_location] = {
        "POSITION",   "NORMAL",     "TEXCOORD_0", "TANGENT", "COLOR_0",  "JOINTS_0", "WEIGHTS_0",
        "TEXCOORD_1", "TEXCOORD_2", "TEXCOORD_3", "COLOR_1", "JOINTS_1", "WEIGHTS_1"};
    for (uint32_t i = 0; i < first_own_location; i++)
        if (strcmp(name, names[i]) == 0) return i;
    return location_count;
}

// Finds the location of each attribute, the UVs of uv_set at UV, and TEXCOORD_0 at theirs.
static void find_locations(const model *model, const gltf_primitive *primitive, uint32_t uv_set,
                           attribute_locations *locations) {
    char uv_name[sizeof "TEXCOORD_4294967295"];
    snprintf(uv_name, sizeof uv_name, "TEXCOORD_%" PRIu32, uv_set);
    *locations = (attribute_locations){};
    for (uint32_t i = 0; i < primitive->attribute_count; i++) {
        const gltf_attribute *attribute = &model->file.attributes[primitive->first_attribute + i];
        uint32_t location = get_named_location(attribute->name);
        if (strcmp(attribute->name, uv_name) == 0) location = UV;
        else if (location == UV) location = get_named_location(uv_name);
        if (model->file.accessors[attribute->accessor].is_matrix) leave_out(locations, attribute); // of several
        else if (location < location_count) locations->at[location] = attribute;
        else if (attribute->name[0] == '_') insert_own_attribute(locations, attribute);
        else leave_out(locations, attribute);
    }
}

// lit reads floats at these, whole numbers never.
static bool is_position_or_uv(uint32_t location) {
    return location == 0 || location == UV || (location >= 7 && location <= 9);
}

static bool is_moved(const gltf_coordinates *coordinates) {
    return coordinates->offset[0] != 0 || coordinates->offset[1] != 0 || coordinates->rotation != 0 ||
           coordinates->scale[0] != 1 || coordinates->scale[1] != 1;
}

// Room in the model's memory for an attribute's elements made into width floats each, which it then has; NULL where
// they are too many, which fails the model.
static float *make_float_room(model *model, const char *place, vertex_attribute *attribute, uint32_t width) {
    const uint32_t count = attribute->elements.count;
    const size_t stride = width * sizeof(float);
    if (count > GLTF_LARGEST_BUFFER / stride) {
        core_api->resource_fail(model->res, "%s: its vertices are more than a buffer holds", place);
        return nullptr;
    }
    float *made = allocate(model, count * stride);
    *attribute = (vertex_attribute){.elements = {(const uint8_t *)made, stride, count},
                                    .component = GLTF_FLOAT,
                                    .component_count = width,
                                    .format = width == 2   ? COG_GFX_VERTEX_FLOAT32X2
                                              : width == 3 ? COG_GFX_VERTEX_FLOAT32X3
                                                           : COG_GFX_VERTEX_FLOAT32X4,
                                    .format_count = width};
    return made;
}

// Reads the first count components of an attribute at at, as a shader reads them, 0 for those it lacks.
static void read_floats_at(const uint8_t *at, const vertex_attribute *attribute, gltf_component component,
                           float *values, uint32_t count) {
    const size_t size = gltf_get_component_size(component);
    for (uint32_t i = 0; i < count; i++)
        values[i] = i < attribute->component_count
                        ? gltf_read_component(at + i * size, component, attribute->is_normalized)
                        : 0;
}

// The same of the element at index as the file has it.
static void read_element(const vertex_attribute *attribute, size_t index, float *values, uint32_t count) {
    read_floats_at(attribute->elements.at + index * attribute->elements.stride, attribute, attribute->component, values,
                   count);
}

// Moves UVs as KHR_texture_transform says, into floats of their own, since those of whole numbers may not hold what
// comes out. False where they are too many, which fails the model.
static bool move_uvs(model *model, const char *place, const gltf_coordinates *coordinates, vertex_attribute *uvs) {
    const vertex_attribute from = *uvs;
    float *moved = make_float_room(model, place, uvs, 2);
    if (!moved) return false;
    // Scaled, then turned counter-clockwise on the image, whose v points down, then offset. The extension's GLSL turns
    // the other way, against its own words and example, and against Blender and Khronos' renderer.
    const float cosine = cosf(coordinates->rotation), sine = sinf(coordinates->rotation);
    for (size_t i = 0; i < from.elements.count; i++, moved += 2) {
        float scaled[2];
        read_element(&from, i, scaled, 2);
        for (uint32_t c = 0; c < 2; c++) scaled[c] *= coordinates->scale[c];
        moved[0] = cosine * scaled[0] + sine * scaled[1] + coordinates->offset[0];
        moved[1] = cosine * scaled[1] - sine * scaled[0] + coordinates->offset[1];
    }
    return true;
}

// Moves a level's vertices to where they stand in its full mesh's space, into floats of their own. False where they are
// too many, which fails the model.
static bool place_vertices(model *model, const char *place, const gltf_placing *placing, vertex_attributes *vertices) {
    static const uint32_t moved_locations[] = {POSITION, NORMAL, TANGENT};
    for (uint32_t i = 0; i < sizeof moved_locations / sizeof *moved_locations; i++) {
        const uint32_t location = moved_locations[i], width = location == TANGENT ? 4 : 3;
        vertex_attribute *attribute = &vertices->at[location];
        if (!attribute->format) continue;
        const vertex_attribute from = *attribute;
        float *moved = make_float_room(model, place, attribute, width);
        if (!moved) return false;
        for (size_t at = 0; at < from.elements.count; at++, moved += width) {
            float values[4];
            read_element(&from, at, values, width);
            cog_vec3 vector = {values[0], values[1], values[2]};
            if (location == POSITION) vector = cog_mat4_transform_point(placing->positions, vector);
            else
                vector = cog_vec3_normalize(cog_mat4_transform_direction(
                    location == NORMAL ? placing->normals : placing->positions, vector));
            memcpy(moved, &vector, sizeof vector);
            if (width == 4) moved[3] = placing->is_mirrored ? -values[3] : values[3]; // which side the bitangent is on
        }
    }
    return true;
}

// Has a level's vertices, at place in messages, follow the joints that the skin of the full mesh counts, or none where
// no skin bends the level, which then stands as it is. False where one follows a joint past its own skin's last, which
// fails the model.
static bool number_joints(model *model, const char *place, const gltf_joined_skin *skin, vertex_attributes *vertices) {
    vertex_attribute *joints = &vertices->at[JOINTS], *weights = &vertices->at[WEIGHTS];
    if (!skin) joints->format = weights->format = COG_GFX_VERTEX_NONE;
    if (!joints->format || !weights->format) return true;
    const vertex_attribute from = *joints;
    const size_t size = gltf_get_component_size(from.component);
    uint16_t *numbered = skin->numbers ? allocate(model, from.elements.count * sizeof(uint16_t[4])) : nullptr;
    for (size_t i = 0; i < from.elements.count; i++) {
        float shares[4];
        read_element(weights, i, shares, 4);
        for (uint32_t c = 0; c < 4; c++) {
            if (!(shares[c] > 0)) continue;
            const uint32_t joint =
                gltf_read_index(from.elements.at + i * from.elements.stride + c * size, from.component);
            if (joint >= skin->joint_count) {
                core_api->resource_fail(model->res, "%s: vertex %zu follows joint %" PRIu32 ", past the %" PRIu32
                                                    " of skins[%" PRIu32 "]", place, i, joint, skin->joint_count,
                                        skin->skin);
                return false;
            }
            if (numbered) numbered[i * 4 + c] = (uint16_t)skin->numbers[joint];
        }
    }
    if (!numbered) return true;
    *joints = (vertex_attribute){
        .elements = {(const uint8_t *)numbered, sizeof(uint16_t[4]), from.elements.count},
        .component = GLTF_UINT16,
        .component_count = 4,
        .format = COG_GFX_VERTEX_UINT16X4,
        .format_count = 4};
    return true;
}

static gltf_coordinates get_coordinates(const model *model, const gltf_primitive *primitive) {
    return primitive->material == GLTF_NONE ? gltf_make_default_material().coordinates
                                            : model->file.materials[primitive->material].coordinates;
}

// Warns of what a primitive has and its mesh does not, or of one that no mesh is made of.
static void warn_of_primitive(const model *model, const gltf_primitive *primitive, const char *place) {
    if (!gltf_has_triangles(primitive)) {
        core_api->log(COG_LOG_WARN, "\"%s\": %s is of points or lines, which a mesh does not draw, left out", model->id,
                      place);
        return;
    }
    const uint32_t uv_set = get_coordinates(model, primitive).uv_set;
    attribute_locations locations;
    find_locations(model, primitive, uv_set, &locations);
    if (locations.left_out[0])
        core_api->log(COG_LOG_WARN, "\"%s\": %s: a mesh has no location for its %s, left out", model->id, place,
                      locations.left_out);
    if (uv_set && !locations.at[UV])
        core_api->log(COG_LOG_WARN, "\"%s\": %s has no TEXCOORD_%" PRIu32 ", which its material's textures need, so it "
                                    "is drawn without them", model->id, place, uv_set);
}

// Gathers what a primitive's vertices have at each location, before they are interleaved: the one place that says what
// a mesh is made of. False where its data is wrong, which fails the model.
static bool gather_attributes(model *model, const gltf_primitive *primitive, const char *place,
                              vertex_attributes *vertices) {
    const gltf_coordinates coordinates = get_coordinates(model, primitive);
    attribute_locations locations;
    find_locations(model, primitive, coordinates.uv_set, &locations);
    *vertices = (vertex_attributes){.vertex_count = model->file.accessors[primitive->positions].count};
    for (uint32_t i = 0; i < location_count; i++) {
        if (!locations.at[i]) continue;
        const uint32_t accessor = locations.at[i]->accessor;
        set_format(&vertices->at[i], &model->file.accessors[accessor], is_position_or_uv(i));
        if (!read_elements(model, accessor, &vertices->at[i].elements)) return false;
    }
    vertex_attribute *uvs = &vertices->at[UV];
    return !uvs->format || !is_moved(&coordinates) || move_uvs(model, place, &coordinates, uvs);
}

static inline void copy_elements(uint8_t *to, size_t stride, gltf_element_array from, size_t size) {
    for (size_t i = 0; i < from.count; i++) memcpy(to + i * stride, from.at + i * from.stride, size);
}

// Writes an attribute of each vertex, the first's at to and the others' stride apart.
static void write_attribute(uint8_t *to, size_t stride, const vertex_attribute *attribute) {
    const gltf_element_array from = attribute->elements;
    const size_t component_size = gltf_get_component_size(attribute->component);
    if (attribute->is_made_float) {
        for (size_t i = 0; i < from.count; i++)
            for (uint32_t c = 0; c < attribute->component_count; c++) {
                const float value =
                    gltf_read_integer_as_float(from.at + i * from.stride + c * component_size, attribute->component);
                memcpy(to + i * stride + c * sizeof value, &value, sizeof value);
            }
        return;
    }
    // By sizes the compiler knows, those most files have, each copied in a few instructions.
    const size_t size = attribute->component_count * component_size;
    switch (size) {
    case 4: copy_elements(to, stride, from, 4); break;
    case 8: copy_elements(to, stride, from, 8); break;
    case 12: copy_elements(to, stride, from, 12); break;
    case 16: copy_elements(to, stride, from, 16); break;
    default: copy_elements(to, stride, from, size);
    }
    if (attribute->component_count != 3 || attribute->format_count != 4) return;
    // The fourth, which the file has not: 1, as a shader reads what a format lacks.
    const uint32_t one = attribute->is_normalized ? gltf_get_normalized_one(attribute->component) : 1;
    const uint8_t bytes[] = {(uint8_t)one, (uint8_t)(one >> 8)};
    for (size_t i = 0; i < from.count; i++) memcpy(to + i * stride + size, bytes, component_size);
}

// This thread's memory for interleaved vertices, of size bytes or more, up to a buffer's most, with the first kept_size
// of them as they are. It is the model's, so nobody frees it: memory in use already is far quicker to fill than new,
// above all WebAssembly's.
static uint8_t *reserve_vertex_memory(model *model, size_t size, size_t kept_size) {
    vertex_memory *memory = &model->vertex_memories[core_api->job_get_thread_index()];
    if (memory->size < size) {
        // At least twice as much each time, so that what is outgrown stays little.
        const size_t doubled = memory->size < GLTF_LARGEST_BUFFER / 2 ? memory->size * 2 : GLTF_LARGEST_BUFFER;
        const size_t larger = doubled > size ? doubled : size;
        uint8_t *bytes = allocate(model, larger);
        if (kept_size) memcpy(bytes, memory->bytes, kept_size);
        *memory = (vertex_memory){bytes, larger};
    }
    return memory->bytes;
}

// Interleaves vertices as scene lays a mesh of layout out, in this thread's memory for them. False where they are too
// many, which fails the model.
static bool interleave_vertices(model *model, const char *place, vertex_attributes *vertices,
                                cog_mesh_layout *layout, cog_bytes *made) {
    size_t end = 0;
    for (uint32_t i = 0; i < location_count; i++) {
        vertex_attribute *attribute = &vertices->at[i];
        layout->formats[i] = attribute->format;
        if (!attribute->format) continue;
        const size_t component_size =
            attribute->is_made_float ? sizeof(float) : gltf_get_component_size(attribute->component);
        const size_t size = attribute->format_count * component_size, alignment = size < 4 ? size : 4;
        attribute->offset = (end + alignment - 1) / alignment * alignment;
        end = attribute->offset + size;
    }
    const size_t stride = vertices->stride = (end + 3) / 4 * 4;
    if (vertices->vertex_count > GLTF_LARGEST_BUFFER / stride) {
        core_api->resource_fail(model->res, "%s: its vertices are more than a buffer holds", place);
        return false;
    }
    const size_t size = vertices->vertex_count * stride;
    if (!count_mesh_bytes(model, place, size)) return false;
    uint8_t *bytes = reserve_vertex_memory(model, size, 0);
    memset(bytes, 0, size); // what no attribute fills is 0, and not what the last primitive left there
    for (uint32_t i = 0; i < location_count; i++)
        if (vertices->at[i].format) write_attribute(bytes + vertices->at[i].offset, stride, &vertices->at[i]);
    *made = (cog_bytes){bytes, size};
    return true;
}

// The place among a primitive's indices of the corner-th of its triangles' corners, by glTF's own order.
static uint32_t get_corner_place(gltf_mode mode, uint32_t corner) {
    const uint32_t triangle = corner / 3, of_triangle = corner % 3;
    switch (mode) {
    case GLTF_TRIANGLE_STRIP: // every other one turned, so that all face the same way
        return of_triangle == 0   ? triangle
               : of_triangle == 1 ? triangle + 1 + triangle % 2
                                  : triangle + 2 - triangle % 2;
    case GLTF_TRIANGLE_FAN: return of_triangle == 2 ? 0 : triangle + 1 + of_triangle;
    default: return corner;
    }
}

// The indices of a primitive's whole triangles, as a list, each turned over where is_mirrored, into indices, for the
// caller to free, ptr NULL for none. False where one is past the vertices, no triangle is whole, or they are too many,
// which fails the model.
static bool make_indices(model *model, const gltf_primitive *primitive, const char *place, bool is_mirrored,
                         cog_bytes *indices) {
    const bool is_indexed = primitive->indices != GLTF_NONE, is_list = primitive->mode == GLTF_TRIANGLES;
    if (!is_indexed && is_list && !is_mirrored) return true;
    const uint32_t vertex_count = model->file.accessors[primitive->positions].count;
    gltf_component component = GLTF_UINT32;
    gltf_element_array elements = {.count = vertex_count};
    if (is_indexed) {
        component = model->file.accessors[primitive->indices].component;
        if (!read_elements(model, primitive->indices, &elements)) return false;
    }
    const uint32_t triangle_count = gltf_count_triangles(primitive, elements.count);
    if (!triangle_count || triangle_count > GLTF_LARGEST_BUFFER / (3 * sizeof(uint32_t))) {
        core_api->resource_fail(model->res, "%s: its %s", place,
                                triangle_count ? "triangles are more than a buffer holds"
                                : is_indexed   ? "indices make no triangle"
                                               : "vertices make no triangle");
        return false;
    }
    const uint32_t count = triangle_count * 3;
    if (!count_mesh_bytes(model, place, count * sizeof(uint32_t))) return false;
    uint32_t *made = core_api->alloc(count * sizeof *made);
    *indices = (cog_bytes){made, count * sizeof *made};
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t corner = is_mirrored ? i / 3 * 3 + 2 - i % 3 : i;
        const uint32_t at = get_corner_place(primitive->mode, corner);
        made[i] = is_indexed ? gltf_read_index(elements.at + at * elements.stride, component) : at;
        if (made[i] < vertex_count) continue;
        core_api->resource_fail(model->res, "%s: index %" PRIu32 " is %" PRIu32 ", past its %" PRIu32 " vertices",
                                place, at, made[i], vertex_count);
        return false;
    }
    return true;
}

// What the traits make of the material at index, or for GLTF_NONE of the default one; NULL for nothing.
static trait_material *get_given(const model *model, uint32_t index) {
    return model->given[index == GLTF_NONE ? model->file.material_count : index];
}

// Whether a material is on a shader that the traits name, which is told by what it declares.
static bool has_trait_shader(const trait_material *given) {
    return given && given->trait->form.shader;
}

// Whether the material at index, or for GLTF_NONE the default one, has a normal map, the file's or its traits'.
static bool has_normal_map(const model *model, uint32_t index) {
    const trait_material *given = get_given(model, index);
    return (given && given->has_normal_map) ||
           (index != GLTF_NONE && model->file.materials[index].textures[GLTF_NORMAL] != GLTF_NONE);
}

// Leaves room at location 3 for tangents where the primitive needs them: its material has a normal map, and the file
// gives none. Without normals or UVs none can be made, and lit leaves the normal map out.
static bool reserve_tangents(const model *model, const gltf_primitive *primitive, vertex_attributes *vertices) {
    if (!has_normal_map(model, primitive->material)) return false;
    if (!vertices->at[NORMAL].format || !vertices->at[UV].format || vertices->at[TANGENT].format) return false;
    vertices->at[TANGENT] = (vertex_attribute){
        .component = GLTF_FLOAT, .component_count = 4, .format = COG_GFX_VERTEX_FLOAT32X4, .format_count = 4};
    return true;
}

// The same of an interleaved vertex.
static void read_floats(const uint8_t *vertex, const vertex_attribute *attribute, float *values, uint32_t count) {
    read_floats_at(vertex + attribute->offset, attribute, attribute->is_made_float ? GLTF_FLOAT : attribute->component,
                   values, count);
}

// What a vertex, the file's or one added, has a tangent from.
typedef struct tangent_use {
    uint32_t corner; // the first of the triangles' corners with it; GLTF_NONE for none
    uint32_t source; // the file's vertex that this one is
    uint32_t repeat; // the next vertex that is the same one with another tangent; GLTF_NONE for none
} tangent_use;

// Whether two tangents differ by no more than rounding, as those of triangles that meet at a vertex and share no edge
// may.
static bool is_same_tangent(cog_vec4 a, cog_vec4 b) {
    constexpr float rounding = 1e-4f;
    return fabsf(a.x - b.x) < rounding && fabsf(a.y - b.y) < rounding && fabsf(a.z - b.z) < rounding && a.w == b.w;
}

// Gives each corner a vertex with its tangent, the file's own one for the first, and further ones at the end for those
// that need another, into indices, NULL where each corner has a vertex of its own. Gives how many vertices there are.
static uint32_t share_out_tangents(const cog_vec4 *tangents, uint32_t *indices, uint32_t corner_count,
                                   uint32_t vertex_count, tangent_use *uses) {
    for (uint32_t i = 0; i < vertex_count; i++) uses[i] = (tangent_use){GLTF_NONE, i, GLTF_NONE};
    for (uint32_t corner = 0; corner < corner_count; corner++) {
        const uint32_t source = indices ? indices[corner] : corner;
        uint32_t vertex = source;
        while (uses[vertex].corner != GLTF_NONE &&
               !is_same_tangent(tangents[uses[vertex].corner], tangents[corner])) {
            if (uses[vertex].repeat == GLTF_NONE) {
                uses[vertex].repeat = vertex_count;
                uses[vertex_count++] = (tangent_use){GLTF_NONE, source, GLTF_NONE};
            }
            vertex = uses[vertex].repeat;
        }
        if (uses[vertex].corner == GLTF_NONE) uses[vertex].corner = corner;
        if (indices) indices[corner] = vertex;
    }
    return vertex_count;
}

// Makes the tangents of interleaved vertices with room for them, from the values the vertices have there. A vertex that
// needs several is repeated at the end, and indices changed to match; repeats' sources are the caller's to free. False
// where they are then too many, or would take too long, which fails the model.
static bool add_tangents(model *model, const char *place, const vertex_attributes *vertices, cog_bytes *made,
                         cog_bytes indices, gltf_repeats *repeats) {
    const uint32_t count = vertices->vertex_count;
    const uint32_t corner_count = indices.ptr ? (uint32_t)(indices.size / sizeof(uint32_t)) : count / 3 * 3;
    if (!corner_count) return true;
    uint8_t *bytes = (uint8_t *)made->ptr;
    gltf_surface_point *points = core_api->alloc_zero(count * sizeof *points);
    for (uint32_t i = 0; i < count; i++) {
        const uint8_t *vertex = bytes + i * vertices->stride;
        read_floats(vertex, &vertices->at[POSITION], points[i].position, 3);
        read_floats(vertex, &vertices->at[NORMAL], points[i].normal, 3);
        read_floats(vertex, &vertices->at[UV], points[i].uv, 2);
    }
    constexpr uint64_t most_pairs = 1u << 30; // a second's, or 32 768 triangles around one vertex
    const uint32_t point_count = indices.ptr ? count : corner_count;
    const uint64_t pair_count = gltf_count_tangent_pairs(indices.ptr, corner_count, points, point_count);
    if (__atomic_add_fetch(&model->tangent_pair_count, pair_count, __ATOMIC_RELAXED) > most_pairs) {
        core_api->free(points);
        core_api->resource_fail(model->res, "%s: too many of its triangles meet at one vertex to make tangents for its "
                                            "normal map: export it with tangents", place);
        return false;
    }
    cog_vec4 *tangents = core_api->alloc(corner_count * sizeof *tangents);
    gltf_make_tangents(tangents, indices.ptr, corner_count, points, point_count);
    core_api->free(points);

    tangent_use *uses = core_api->alloc(((size_t)count + corner_count) * sizeof *uses);
    const uint32_t made_count = share_out_tangents(tangents, (uint32_t *)indices.ptr, corner_count, count, uses);
    bool is_right = made_count <= GLTF_LARGEST_BUFFER / vertices->stride;
    if (!is_right)
        core_api->resource_fail(model->res, "%s: its vertices, with those repeated for their tangents, are more than a "
                                            "buffer holds", place);
    else is_right = count_mesh_bytes(model, place, (made_count - count) * vertices->stride);
    if (is_right) {
        bytes = reserve_vertex_memory(model, made_count * vertices->stride, made->size);
        *made = (cog_bytes){bytes, made_count * vertices->stride};
        if (made_count > count)
            *repeats = (gltf_repeats){core_api->alloc((made_count - count) * sizeof(uint32_t)), made_count - count};
        for (uint32_t i = 0; i < made_count; i++) {
            uint8_t *vertex = bytes + i * vertices->stride;
            if (i >= count) {
                memcpy(vertex, bytes + uses[i].source * vertices->stride, vertices->stride);
                repeats->sources[i - count] = uses[i].source;
            }
            if (uses[i].corner != GLTF_NONE)
                memcpy(vertex + vertices->at[TANGENT].offset, &tangents[uses[i].corner], sizeof *tangents);
        }
    }
    core_api->free(uses);
    core_api->free(tangents);
    return is_right;
}

static cog_box measure_vertices(const vertex_attributes *vertices, cog_bytes made) {
    cog_box box = gltf_make_empty_box();
    const uint8_t *bytes = made.ptr;
    for (size_t at = 0; at < made.size; at += vertices->stride) {
        float position[3];
        read_floats(bytes + at, &vertices->at[POSITION], position, 3);
        gltf_add_to_box(&box, (cog_vec3){position[0], position[1], position[2]});
    }
    return box;
}

static void write_place(char *place, size_t size, uint32_t mesh, uint32_t index) {
    snprintf(place, size, "meshes[%" PRIu32 "].primitives[%" PRIu32 "]", mesh, index);
}

// How much of a material covers what is behind it, 1 for all. Glass, which lets light through by its transmission, is
// drawn by plain blending, and the clearest covers as little as the settings say, its highlights no more than that.
static float get_cover(const model *model, const gltf_material *material) {
    // A texture keeps the glass to a part of the surface, and the number alone would make glass of a lamp's stand too.
    if (material->is_unlit || material->is_scattering || material->has_transmission_texture) return 1;
    // A metal lets nothing through. Where a texture says what is metal, the glass is what is not.
    const float metallic = material->all_textures[GLTF_METALLIC_ROUGHNESS] == GLTF_NONE ? material->metallic : 0;
    // Light takes the glass's colour on its way, so dark glass lets little through.
    const float *color = material->base_color;
    const float passed = material->transmission * (1 - metallic) * fmaxf(color[0], fmaxf(color[1], color[2]));
    return 1 - fminf(fmaxf(passed, 0), 1) * (1 - model->settings.least_glass_cover);
}

static bool is_blended(const model *model, const gltf_material *material) {
    return material->alpha_mode == GLTF_BLEND || get_cover(model, material) < 1;
}

// Whether the order of the triangles on the material at index, or for GLTF_NONE on the default one, shows: where it is
// blended. What a material's file says is not looked into, so that it may be.
static bool has_visible_order(const model *model, uint32_t index) {
    const trait_material *given = get_given(model, index);
    return (given && (given->trait->file || given->form.desc.blend != COG_GFX_BLEND_NONE)) ||
           (index != GLTF_NONE && is_blended(model, &model->file.materials[index]));
}

static bool has_targets(const model *model, const gltf_primitive *primitive) {
    return model->targets.meshes && primitive->targets.count;
}

// Whether cog makes levels of the mesh of a primitive that has none of the artist's. What has targets gets none where
// cog's own mesh_anim is not there to move them.
static bool has_levels_to_make(const model *model, uint32_t mesh, uint32_t index) {
    const gltf_primitive *primitive = get_primitive(&model->file, mesh, index);
    if (has_targets(model, primitive) && !mesh_anim_is_moving_vertices()) return false;
    // Its entities hold what was made then, so one that got none, whatever the settings, is not tried again.
    if (model->is_reloaded) return scene_api->mesh_lods_get_count(get_primitive_lods(model, mesh, index)) > 0;
    return model->settings.make_mesh_lods;
}

// Makes the mesh of a primitive, with target_count targets, into handle, with its simpler levels. False where it gets
// none, and is not made.
static bool create_mesh_with_levels(model *model, cog_mesh handle, uint32_t mesh, uint32_t index,
                                    cog_mesh_layout layout, cog_bytes vertices, cog_bytes indices,
                                    const cog_morph_target *targets, uint32_t target_count) {
    constexpr uint32_t least_large = 1000; // triangles, from which one drawn in full far away is worth a word
    const gltf_primitive *primitive = get_primitive(&model->file, mesh, index);
    made_levels *made = &model->made_levels[primitive - model->file.primitives];
    gltf_mesh_levels levels;
    const bool has_levels = gltf_mesh_levels_make(layout, vertices, indices, targets, target_count,
                                                  has_visible_order(model, primitive->material),
                                                  &model->settings.mesh_lods, &levels);
    made->has_lost_area = levels.has_lost_area && levels.parts[levels.count - 1].index_count / 3 >= least_large;
    if (!has_levels) return false;
    cog_mesh_extra extras[GLTF_MESH_MAX_LEVELS];
    if (target_count && !gltf_mesh_levels_add_targets(&levels, &layout, targets, target_count, extras)) {
        gltf_mesh_levels_free(&levels);
        return false;
    }
    levels.parts[0].res.id = handle.id;
    for (uint32_t i = 1; i < levels.count; i++) levels.parts[i].res.id = get_level_mesh(model, mesh, index, i).id;
    cog_mesh meshes[GLTF_MESH_MAX_LEVELS];
    const bool is_made =
        scene_mesh_create_shared(layout, levels.vertices, levels.indices, levels.parts, levels.count, meshes);
    gltf_mesh_levels_free(&levels);
    if (target_count) mesh_anim_tell_morph_mesh_changed();
    if (!is_made) return true; // with them or without, its handle takes no mesh
    made->count = levels.count;
    memcpy(made->pixels, levels.pixels, sizeof made->pixels);
    return true;
}

// Makes the mesh of a primitive with morph targets into handle, with the simpler levels that cog makes of it where
// with_levels. False where these are wrong, which fails the model.
static bool create_morph_mesh(model *model, cog_mesh handle, uint32_t mesh, uint32_t index, const char *place,
                              const gltf_placing *placing, gltf_repeats repeats, cog_mesh_layout layout,
                              cog_bytes vertices, cog_bytes indices, bool with_levels) {
    const scene_vertex_format *normal = scene_get_vertex_format(layout.formats[NORMAL]);
    const bool has_normals = normal && scene_is_read_as_floats(normal);
    uint32_t count;
    cog_morph_target *targets =
        gltf_read_targets(&model->targets, mesh, index, place, has_normals, placing, repeats, &count);
    if (!targets) return false;
    const bool is_made =
        (with_levels &&
         create_mesh_with_levels(model, handle, mesh, index, layout, vertices, indices, targets, count)) ||
        mesh_anim_api->morph_mesh_create((cog_resource){handle.id}, layout, vertices, indices, targets, count).id;
    core_api->free(targets);
    if (is_made) return true;
    core_api->resource_fail(model->res, "%s: %s", place, core_api->get_last_error());
    return false;
}

// Makes the mesh of one primitive of triangles into handle, for level to be drawn in its full mesh's place, NULL for
// none of an artist's, and measures it into box, NULL for none; with the simpler levels that cog makes of it where
// with_levels. False where its data is wrong, which fails the model.
static bool create_mesh(model *model, cog_mesh handle, uint32_t mesh, uint32_t index, const gltf_artist_level *level,
                        bool with_levels, cog_box *box) {
    const gltf_placing *placing = level ? level->placing : nullptr;
    const bool is_below_skin = level && get_mesh_skeleton(model, level->full_node) != GLTF_NONE;
    const gltf_primitive *primitive = get_primitive(&model->file, mesh, index);
    char place[64];
    write_place(place, sizeof place, mesh, index);
    vertex_attributes attributes;
    cog_mesh_layout layout;
    cog_bytes vertices = {}, indices = {};
    gltf_repeats repeats = {};
    bool is_right = make_indices(model, primitive, place, placing && placing->is_mirrored, &indices) &&
                    gather_attributes(model, primitive, place, &attributes) &&
                    (!placing || place_vertices(model, place, placing, &attributes)) &&
                    (!is_below_skin ||
                     number_joints(model, place, primitive->joints == GLTF_NONE ? nullptr : level->skin, &attributes));
    if (is_right) {
        const bool has_tangents_to_make = reserve_tangents(model, primitive, &attributes);
        is_right = interleave_vertices(model, place, &attributes, &layout, &vertices) &&
                   (!has_tangents_to_make || add_tangents(model, place, &attributes, &vertices, indices, &repeats));
    }
    if (is_right && box) *box = measure_vertices(&attributes, vertices);
    if (is_right && has_targets(model, primitive))
        is_right = create_morph_mesh(model, handle, mesh, index, place, placing, repeats, layout, vertices, indices,
                                     with_levels);
    else if (is_right && (!with_levels || !create_mesh_with_levels(model, handle, mesh, index, layout, vertices,
                                                                   indices, nullptr, 0)))
        scene_api->mesh_create((cog_resource){handle.id}, layout, vertices, indices);
    core_api->free(repeats.sources);
    core_api->free((void *)indices.ptr);
    return is_right;
}

static bool create_primitive_mesh(model *model, model_part *part) {
    const bool has_levels = gltf_get_levels(&model->levels, part->mesh).count;
    return create_mesh(model, get_primitive_mesh(model, part->mesh, part->index), part->mesh, part->index, nullptr,
                       !has_levels && has_levels_to_make(model, part->mesh, part->index),
                       has_levels ? &part->box : nullptr);
}

// Makes the mesh that a level has in the place of the full mesh's primitive.
static bool create_level_mesh(model *model, model_part *part) {
    const gltf_artist_level *level = gltf_get_level(&model->levels, part->mesh, part->level);
    return create_mesh(model, get_level_mesh(model, part->mesh, part->index, part->level), level->mesh,
                       level->parts[part->index], level, false, &part->box);
}

static void warn_of_primitives(const model *model) {
    for (uint32_t mesh = 0; mesh < model->file.mesh_count; mesh++) {
        for (uint32_t i = 0; i < model->file.meshes[mesh].primitive_count; i++) {
            char place[64];
            write_place(place, sizeof place, mesh, i);
            warn_of_primitive(model, get_primitive(&model->file, mesh, i), place);
        }
    }
}

// Finds what the file's morph targets are, where there are any.
static void find_targets(model *model) {
    if (!model->file.target_count) return;
    if (!cog_mesh_anim_api_get()) {
        core_api->log(COG_LOG_INFO, "\"%s\": " COG_MESH_ANIM_API " is not registered, so its meshes are made without "
                                    "their morph targets", model->id);
        return;
    }
    model->targets = (gltf_targets){.res = model->res, .id = model->id, .file = &model->file};
    gltf_find_targets(&model->targets);
    if (!model->has_motions_alone) gltf_note_targets(&model->targets);
}

// ---- skeletons and skins

// The skeleton that the node at index is a joint of; GLTF_NONE for none.
static uint32_t get_joint_skeleton(const model *model, uint32_t index) {
    return model->skeletons.count ? model->skeletons.joint_skeletons[index] : GLTF_NONE;
}

// A node that a name, a node's or a joint's, is looked for by.
typedef struct named_node {
    const char *name;
    uint32_t node;
} named_node;

// Sorts nodes by name, those of one name staying in their order, by merging, which no file's names make slow. Gives
// where they are then, nodes or spare.
static named_node *sort_named_nodes(named_node *nodes, named_node *spare, uint32_t count) {
    for (uint32_t run = 1; run < count; run *= 2) {
        for (uint32_t first = 0; first < count; first += 2 * run) {
            const uint32_t middle = first + run < count ? first + run : count;
            const uint32_t end = first + 2 * run < count ? first + 2 * run : count;
            for (uint32_t i = first, left = first, right = middle; i < end; i++) {
                const bool is_left_next =
                    left < middle && (right == end || strcmp(nodes[left].name, nodes[right].name) <= 0);
                spare[i] = nodes[is_left_next ? left++ : right++];
            }
        }
        named_node *sorted = spare;
        spare = nodes;
        nodes = sorted;
    }
    return nodes;
}

// The name of a joint that the file gives none, or one that a joint before it has: "node/12", by its node.
static const char *make_joint_name(model *model, uint32_t node) {
    char *name = allocate(model, sizeof "node/4294967295");
    snprintf(name, sizeof "node/4294967295", "node/%" PRIu32, node);
    return name;
}

// Names a skeleton's joints, each differently, as the file does wherever it can.
static void name_joints(model *model, const gltf_skeleton *skeleton) {
    const uint32_t count = skeleton->joint_count;
    named_node *named = allocate(model, count * sizeof *named), *spare = allocate(model, count * sizeof *spare);
    uint32_t named_count = 0;
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t node = model->skeletons.joints[skeleton->first_joint + i];
        const char *name = gltf_copy_text(&model->file, model->file.nodes[node].name);
        if (name && *name) named[named_count++] = (named_node){name, node};
        else model->joint_names[node] = make_joint_name(model, node);
    }
    named = sort_named_nodes(named, spare, named_count);
    for (uint32_t i = 0; i < named_count; i++) {
        const uint32_t node = named[i].node;
        model->joint_names[node] = named[i].name;
        if (!i || strcmp(named[i - 1].name, named[i].name) != 0) continue;
        model->joint_names[node] = make_joint_name(model, node);
        core_api->log(COG_LOG_WARN, "\"%s\": nodes[%" PRIu32 "]: a joint before it is named \"%.*s\" too, so this one "
                                    "is \"%s\"", model->id, node, most_name_bytes, named[i].name,
                      model->joint_names[node]);
    }
}

// Where a joint stands at rest, in the space of the one it hangs from. One that is the character itself is where that
// is: the entity has the node's transform.
static cog_transform get_joint_rest(const model *model, const gltf_skeleton *skeleton, uint32_t index) {
    const gltf_node *node = &model->file.nodes[index];
    return index == skeleton->character ? unmoved : (cog_transform){node->position, node->rotation, node->scale};
}

// The joint that one hangs from; GLTF_NONE for the character.
static uint32_t get_parent_joint(const model *model, uint32_t index) {
    const uint32_t parent = model->file.nodes[index].parent;
    const bool is_joint = parent != GLTF_NONE && get_joint_skeleton(model, parent) == get_joint_skeleton(model, index);
    return is_joint ? parent : GLTF_NONE;
}

static void place_joints(model *model, const gltf_skeleton *skeleton) {
    for (uint32_t i = 0; i < skeleton->joint_count; i++) {
        const uint32_t joint = model->skeletons.joints[skeleton->first_joint + i];
        const uint32_t parent = get_parent_joint(model, joint);
        const cog_transform rest = get_joint_rest(model, skeleton, joint);
        const cog_mat4 matrix = cog_mat4_trs(rest.position, rest.rotation, rest.scale);
        model->joint_matrices[joint] =
            parent == GLTF_NONE ? matrix : cog_mat4_mul(model->joint_matrices[parent], matrix);
    }
}

// Warns of the skins that no skeleton is made of, and of the meshes that theirs do not bend.
static void warn_of_skins(const model *model) {
    const gltf_file *file = &model->file;
    for (uint32_t i = 0; i < file->skin_count; i++)
        if (model->skeletons.skin_skeletons[i] == GLTF_NONE && !file->skins[i].is_left_out)
            core_api->log(COG_LOG_WARN, "\"%s\": skins[%" PRIu32 "] %s, so it is left out", model->id, i,
                          file->skins[i].joints.count ? "has a joint that the model's scene has not" : "has no joint");
    if (model->has_motions_alone) return; // no mesh is drawn
    for (uint32_t i = 0; i < file->tree_count; i++) {
        const gltf_node *node = &file->nodes[file->tree[i]];
        if (node->skin != GLTF_NONE && node->mesh != GLTF_NONE && !file->meshes[node->mesh].has_joints)
            core_api->log(COG_LOG_WARN, "\"%s\": nodes[%" PRIu32 "] has a skin, and meshes[%" PRIu32 "] no JOINTS_0 "
                                        "and WEIGHTS_0 that cog reads, so it is drawn with none", model->id,
                          file->tree[i], node->mesh);
    }
}

// Lists the meshes that each skin bends, each once, however many nodes have both. False where the skins are to read
// more vertices than any real file's, which fails the model.
static bool list_skinned_meshes(model *model) {
    constexpr uint64_t most_vertices = 1u << 27; // about a second's
    const gltf_file *file = &model->file;
    model->skins = allocate(model, file->skin_count * sizeof *model->skins);
    model->skinned_meshes = allocate(model, file->tree_count * sizeof *model->skinned_meshes);
    uint32_t *last_skins = allocate(model, file->mesh_count * sizeof *last_skins); // by a mesh, a skin with it, from 1
    for (uint32_t i = 0; i < file->tree_count; i++)
        if (get_mesh_skeleton(model, file->tree[i]) != GLTF_NONE)
            model->skins[file->nodes[file->tree[i]].skin].mesh_count++;
    for (uint32_t i = 0, first = 0; i < file->skin_count; i++) {
        model->skins[i].first_mesh = first;
        first += model->skins[i].mesh_count;
        model->skins[i].mesh_count = 0;
    }
    for (uint32_t i = 0; i < file->tree_count; i++) {
        if (get_mesh_skeleton(model, file->tree[i]) == GLTF_NONE) continue;
        const gltf_node *node = &file->nodes[file->tree[i]];
        model_skin *skin = &model->skins[node->skin];
        model->skinned_meshes[skin->first_mesh + skin->mesh_count++] = node->mesh;
    }
    uint64_t vertex_count = 0;
    for (uint32_t i = 0; i < file->skin_count; i++) {
        model_skin *skin = &model->skins[i];
        uint32_t *meshes = &model->skinned_meshes[skin->first_mesh];
        uint32_t count = 0;
        for (uint32_t at = 0; at < skin->mesh_count; at++) {
            const uint32_t mesh = meshes[at];
            if (last_skins[mesh] == i + 1) continue;
            last_skins[mesh] = i + 1;
            meshes[count++] = mesh;
            for (uint32_t j = 0; j < file->meshes[mesh].primitive_count; j++)
                vertex_count += file->accessors[get_primitive(file, mesh, j)->positions].count;
        }
        skin->mesh_count = count;
        if (vertex_count <= most_vertices) continue;
        core_api->resource_fail(model->res, "skins[%" PRIu32 "]: the meshes of the skins up to it have more than %"
                                            PRIu64 " vertices", i, most_vertices);
        return false;
    }
    return true;
}

// Warns of the characters with more parts that move apart than play at once.
static void warn_of_apart_groups(const model *model) {
    for (uint32_t i = 0; i < model->skeletons.count; i++) {
        const gltf_skeleton *skeleton = &model->skeletons.items[i];
        if (skeleton->apart_count <= COG_MOTION_MAX_PLAYING) continue;
        char place[sizeof "nodes[4294967295]"] = "its root";
        if (skeleton->character != GLTF_NONE) snprintf(place, sizeof place, "nodes[%" PRIu32 "]", skeleton->character);
        core_api->log(COG_LOG_WARN, "\"%s\": %" PRIu32 " groups of nodes that no clip ties together move below %s, "
                                    "which plays %d motions at once: one below an empty of its own is played by itself",
                      model->id, skeleton->apart_count, place, COG_MOTION_MAX_PLAYING);
    }
}

// Finds the file's skeletons, and how their joints are named and stand. False where its skins ask for too much, or what
// its clips are read for is wrong, which fails the model.
static bool find_skeletons(model *model) {
    gltf_file *file = &model->file;
    if (!file->skin_count && !file->clip_count) return true;
    if (!cog_mesh_anim_api_get()) {
        if (file->skin_count)
            core_api->log(COG_LOG_INFO, "\"%s\": " COG_MESH_ANIM_API " is not registered, so its bones are plain "
                                        "nodes and its skinned meshes stand as they were bound", model->id);
        return true;
    }
    model->clips = (gltf_clips){.res = model->res,
                                .id = model->id,
                                .file = file,
                                .curve_rate = model->settings.curve_rate,
                                .targets = model->targets.meshes,
                                .skeletons = &model->skeletons};
    if (!gltf_find_moves(&model->clips)) return false;
    model->skeletons = gltf_find_skeletons(file, model->clips.channel_moves);
    bool has_shaped_meshes;
    if (!gltf_find_shaped_meshes(&model->clips, &has_shaped_meshes)) return false;
    if (has_shaped_meshes) model->skeletons = gltf_find_skeletons(file, model->clips.channel_moves);
    warn_of_skins(model);
    warn_of_apart_groups(model);
    model->joint_names = allocate(model, file->node_count * sizeof *model->joint_names);
    model->joint_matrices = allocate(model, file->node_count * sizeof *model->joint_matrices);
    for (uint32_t i = 0; i < model->skeletons.count; i++) {
        name_joints(model, &model->skeletons.items[i]);
        place_joints(model, &model->skeletons.items[i]);
    }
    return list_skinned_meshes(model);
}

// Reads the skin's inverse bind matrices, those that move nothing where the file has none. False where their data is
// wrong, which fails the model.
static bool read_inverse_binds(model *model, const gltf_skin *skin, cog_mat4 *matrices) {
    char problem[GLTF_PROBLEM_SIZE];
    if (gltf_read_binds(&model->file, skin, matrices, problem)) return true;
    core_api->resource_fail(model->res, "%s", problem);
    return false;
}

// Adds a primitive's vertices to the boxes of the joints that they follow. False where its data is wrong, or one
// follows a joint past the skin's last, which fails the model.
static bool measure_primitive(model *model, uint32_t skin_index, uint32_t mesh, uint32_t index) {
    const gltf_file *file = &model->file;
    const gltf_primitive *primitive = get_primitive(file, mesh, index);
    const model_skin *skin = &model->skins[skin_index];
    const uint32_t joint_count = file->skins[skin_index].joints.count;
    if (primitive->joints == GLTF_NONE) return true;
    gltf_element_array positions, joints, weights;
    if (!read_elements(model, primitive->positions, &positions) || !read_elements(model, primitive->joints, &joints) ||
        !read_elements(model, primitive->weights, &weights))
        return false;
    const gltf_accessor *position_kind = &file->accessors[primitive->positions];
    const gltf_accessor *weight_kind = &file->accessors[primitive->weights];
    const gltf_component joint_component = file->accessors[primitive->joints].component;
    const size_t position_size = gltf_get_component_size(position_kind->component);
    const size_t joint_size = gltf_get_component_size(joint_component);
    const size_t weight_size = gltf_get_component_size(weight_kind->component);
    for (size_t i = 0; i < positions.count; i++) {
        float position[3];
        for (uint32_t c = 0; c < 3; c++)
            position[c] = gltf_read_component(positions.at + i * positions.stride + c * position_size,
                                              position_kind->component, position_kind->is_normalized);
        for (uint32_t c = 0; c < 4; c++) {
            const float weight = gltf_read_component(weights.at + i * weights.stride + c * weight_size,
                                                     weight_kind->component, weight_kind->is_normalized);
            if (!(weight > 0)) continue;
            const uint32_t joint = gltf_read_index(joints.at + i * joints.stride + c * joint_size, joint_component);
            if (joint < joint_count) {
                gltf_add_to_box(&skin->reaches[joint],
                                cog_mat4_transform_point(skin->inverse_binds[joint],
                                                         (cog_vec3){position[0], position[1], position[2]}));
                continue;
            }
            core_api->resource_fail(model->res, "meshes[%" PRIu32 "].primitives[%" PRIu32 "]: vertex %zu follows joint "
                                                "%" PRIu32 ", past the %" PRIu32 " of skins[%" PRIu32 "]", mesh, index,
                                    i, joint, joint_count, skin_index);
            return false;
        }
    }
    return true;
}

// Whether two skins have the same joints and the same matrices.
static bool is_same_skin(const model *model, uint32_t a, uint32_t b) {
    const gltf_node_list joints = model->file.skins[a].joints, others = model->file.skins[b].joints;
    const uint32_t *nodes = model->file.node_indices;
    return model->skins[a].hash == model->skins[b].hash && joints.count == others.count &&
           memcmp(&nodes[joints.first], &nodes[others.first], joints.count * sizeof *nodes) == 0 &&
           memcmp(model->skins[a].inverse_binds, model->skins[b].inverse_binds, joints.count * sizeof(cog_mat4)) == 0;
}

// Goes on with a hash over size bytes, a multiple of 4: FNV-1a's, by words.
static uint64_t hash_words(uint64_t hash, const void *bytes, size_t size) {
    for (size_t at = 0; at < size; at += sizeof(uint32_t)) {
        uint32_t word;
        memcpy(&word, (const uint8_t *)bytes + at, sizeof word);
        hash = (hash ^ word) * 0x100000001b3;
    }
    return hash;
}

// The piece of the work of a skin: its matrices, and how far its meshes' vertices are from each joint. False where its
// data is wrong, which fails the model.
static bool read_skin(model *model, uint32_t index) {
    const gltf_node_list joints = model->file.skins[index].joints;
    model_skin *skin = &model->skins[index];
    skin->inverse_binds = allocate(model, joints.count * sizeof *skin->inverse_binds);
    skin->reaches = allocate(model, joints.count * sizeof *skin->reaches);
    if (!read_inverse_binds(model, &model->file.skins[index], skin->inverse_binds)) return false;
    const uint32_t *nodes = &model->file.node_indices[joints.first];
    skin->hash = hash_words(0xcbf29ce484222325, nodes, joints.count * sizeof *nodes);
    skin->hash = hash_words(skin->hash, skin->inverse_binds, joints.count * sizeof *skin->inverse_binds);
    for (uint32_t i = 0; i < joints.count; i++) skin->reaches[i] = gltf_make_empty_box();
    for (uint32_t i = 0; i < skin->mesh_count; i++) {
        const uint32_t mesh = model->skinned_meshes[skin->first_mesh + i];
        for (uint32_t j = 0; j < model->file.meshes[mesh].primitive_count; j++)
            if (!measure_primitive(model, index, mesh, j)) return false;
    }
    return true;
}

// Makes the skeleton at index, "hero.glb#skeleton/0", and gives it. 0 where it is refused, which fails the model.
static cog_skeleton create_skeleton(model *model, uint32_t index) {
    const gltf_skeleton *skeleton = &model->skeletons.items[index];
    cog_joint *joints = allocate(model, skeleton->joint_count * sizeof *joints);
    for (uint32_t i = 0; i < skeleton->joint_count; i++) {
        const uint32_t node = model->skeletons.joints[skeleton->first_joint + i];
        const uint32_t parent = get_parent_joint(model, node);
        joints[i] = (cog_joint){model->joint_names[node], parent == GLTF_NONE ? nullptr : model->joint_names[parent],
                                get_joint_rest(model, skeleton, node)};
    }
    const cog_skeleton made = mesh_anim_api->skeleton_create(get_part_id(model, "skeleton", index),
                                                             &(cog_skeleton_desc){joints, skeleton->joint_count});
    if (!made.id)
        core_api->resource_fail(model->res, "its skeleton %" PRIu32 ": %s", index, core_api->get_last_error());
    return made;
}

// Makes the skin at index, "hero.glb#skin/0", of what was read of it.
static cog_skin create_skin(model *model, uint32_t index, cog_skeleton skeleton) {
    const gltf_node_list nodes = model->file.skins[index].joints;
    const model_skin *skin = &model->skins[index];
    cog_skin_joint *joints = allocate(model, nodes.count * sizeof *joints);
    for (uint32_t i = 0; i < nodes.count; i++) {
        joints[i] = (cog_skin_joint){model->joint_names[model->file.node_indices[nodes.first + i]],
                                     skin->inverse_binds[i],
                                     has_points(&skin->reaches[i]) ? skin->reaches[i] : (cog_box){}};
    }
    return mesh_anim_api->skin_create(get_part_id(model, "skin", index),
                                      &(cog_skin_desc){skeleton, joints, nodes.count});
}

// Finds, for each skin, the first that is the same, into firsts, and adds how far its vertices are to that one's.
static void find_same_skins(model *model, uint32_t *firsts) {
    const uint32_t count = model->file.skin_count;
    uint32_t slot_count = 1;
    while (slot_count < 2 * (uint64_t)count) slot_count *= 2;
    uint32_t *slots = allocate(model, slot_count * sizeof *slots); // the firsts, from 1, by their hashes
    for (uint32_t i = 0; i < count; i++) {
        if (model->skeletons.skin_skeletons[i] == GLTF_NONE) continue;
        uint32_t slot = (uint32_t)(model->skins[i].hash >> 32) & (slot_count - 1);
        while (slots[slot] && !is_same_skin(model, slots[slot] - 1, i)) slot = (slot + 1) & (slot_count - 1);
        if (!slots[slot]) slots[slot] = i + 1;
        const uint32_t first = firsts[i] = slots[slot] - 1;
        for (uint32_t j = 0; first != i && j < model->file.skins[i].joints.count; j++) {
            const cog_box *reach = &model->skins[i].reaches[j];
            if (!has_points(reach)) continue;
            add_box_to_box(&model->skins[first].reaches[j], *reach);
        }
    }
}

// Makes the skeletons. False where one is refused, which fails the model.
static bool create_skeletons(model *model) {
    model->skeleton_handles = allocate(model, model->skeletons.count * sizeof *model->skeleton_handles);
    for (uint32_t i = 0; i < model->skeletons.count; i++)
        if (!(model->skeleton_handles[i] = create_skeleton(model, i)).id) return false;
    return true;
}

// Makes the skins, two that are the same being one.
static void create_skins(model *model) {
    if (!model->skeletons.count) return;
    uint32_t *firsts = allocate(model, model->file.skin_count * sizeof *firsts);
    find_same_skins(model, firsts);
    for (uint32_t i = 0; i < model->file.skin_count; i++) {
        const uint32_t skeleton = model->skeletons.skin_skeletons[i];
        if (skeleton == GLTF_NONE) continue;
        model->skins[i].handle =
            firsts[i] == i ? create_skin(model, i, model->skeleton_handles[skeleton]) : model->skins[firsts[i]].handle;
    }
}

// How much larger a skin draws its meshes at rest than they are stored, by the joints that they follow. 0 where that is
// nothing. Notes the way back by the first of those.
static float measure_skin_scale(model *model, uint32_t index) {
    const gltf_node_list nodes = model->file.skins[index].joints;
    model_skin *skin = &model->skins[index];
    skin->from_character = cog_mat4_identity();
    float sum = 0;
    uint32_t count = 0;
    for (uint32_t i = 0; i < nodes.count; i++) {
        if (!has_points(&skin->reaches[i])) continue;
        const uint32_t node = model->file.node_indices[nodes.first + i];
        const cog_mat4 drawn = cog_mat4_mul(model->joint_matrices[node], skin->inverse_binds[i]);
        const float scale = cbrtf(fabsf(gltf_measure_determinant(&drawn)));
        if (!(scale > 0) || !isfinite(scale)) continue; // what it hides at rest
        if (!count) skin->from_character = cog_mat4_invert(drawn);
        sum += scale;
        count++;
    }
    return count ? sum / (float)count : 0;
}

// Finds how much larger each mesh is drawn by its skin, by the largest where several bend it.
static void find_skin_scales(model *model) {
    model->skin_scales = allocate(model, model->file.mesh_count * sizeof *model->skin_scales);
    if (!model->skeletons.count) return;
    for (uint32_t i = 0; i < model->file.skin_count; i++) {
        if (model->skeletons.skin_skeletons[i] == GLTF_NONE) continue;
        const float scale = measure_skin_scale(model, i);
        for (uint32_t k = 0; k < model->skins[i].mesh_count; k++) {
            float *largest = &model->skin_scales[model->skinned_meshes[model->skins[i].first_mesh + k]];
            *largest = fmaxf(*largest, scale);
        }
    }
}

// The size under which a level of a primitive is drawn, by the one that fits the primitive as it is drawn: scene
// measures it as it is stored.
static float correct_size(const model *model, uint32_t mesh, uint32_t index, float pixels) {
    const bool is_bent = get_primitive(&model->file, mesh, index)->joints != GLTF_NONE;
    const float scale = is_bent ? model->skin_scales[mesh] : 0;
    return scale > 0 ? fminf(pixels / scale, FLT_MAX) : pixels;
}

// Finds which of the file's clips become motions, on skeletons that are made.
static void find_motions(model *model) {
    if (!model->clips.file) return;
    model->clips.joint_names = model->joint_names;
    model->clips.handles = model->skeleton_handles;
    gltf_find_motions(&model->clips);
}

// ---- levels

// Names in the log, in one line, the objects with large meshes that cog could make no simpler, as many as fit.
static void log_lost_area(const model *model) {
    char names[512] = "";
    for (uint32_t i = 0, used = 0; i < model->file.tree_count && used < sizeof names; i++) {
        const uint32_t index = model->file.tree[i], mesh = model->file.nodes[index].mesh;
        if (mesh == GLTF_NONE) continue;
        bool has_lost_area = false;
        for (uint32_t k = 0; k < model->file.meshes[mesh].primitive_count; k++) {
            made_levels *made = &model->made_levels[model->file.meshes[mesh].first_primitive + k];
            has_lost_area |= made->has_lost_area;
            made->has_lost_area = false; // told of by the first object with it
        }
        if (!has_lost_area) continue;
        const cog_json_string name = model->file.nodes[index].name;
        used += (uint32_t)snprintf(names + used, sizeof names - used, "%snodes[%" PRIu32 "] \"%.*s\"", used ? ", " : "",
                                   index, get_shown_size(name), name.ptr ? name.ptr : "");
    }
    if (names[0])
        core_api->log(COG_LOG_INFO, "\"%s\": simpler levels of detail would lose too much of these "
                                    "objects' surfaces, so far away they still have many triangles, unless an artist "
                                    "makes levels of them: %s", model->id, names);
}

// Has each level stand as in the file beside what its full mesh is drawn from: that mesh's object, or the character
// where a skin bends that. One that the skin bends too is placed by its joints alone.
static void place_levels(model *model) {
    if (!model->levels.meshes) return;
    const cog_mat4 *matrices = model->levels.matrices, unmoved_matrix = cog_mat4_identity();
    for (uint32_t mesh = 0; mesh < model->file.mesh_count; mesh++) {
        const gltf_run run = gltf_get_levels(&model->levels, mesh);
        for (uint32_t i = run.first; i < run.first + run.count; i++) {
            gltf_artist_level *level = &model->levels.items[i];
            const uint32_t skeleton = get_mesh_skeleton(model, level->full_node);
            if (skeleton != GLTF_NONE && level->skin) continue;
            const uint32_t full =
                skeleton == GLTF_NONE ? level->full_node : model->skeletons.items[skeleton].character;
            level->placing = gltf_make_placing(model->res, full == GLTF_NONE ? &unmoved_matrix : &matrices[full],
                                               &matrices[level->node]);
        }
    }
}

// Whether two boxes touch, or are apart by no more than rounding.
static bool is_touching(const cog_box *full, const cog_box *box) {
    const float margin = 1e-3f * measure_box(*full);
    return box->min.x <= full->max.x + margin && box->max.x >= full->min.x - margin &&
           box->min.y <= full->max.y + margin && box->max.y >= full->min.y - margin &&
           box->min.z <= full->max.z + margin && box->max.z >= full->min.z - margin;
}

static cog_box move_box(cog_box box, const cog_mat4 *matrix) {
    cog_box moved = gltf_make_empty_box();
    for (uint32_t i = 0; i < 8 && has_points(&box); i++)
        gltf_add_to_box(&moved, cog_mat4_transform_point(*matrix, (cog_vec3){i & 1 ? box.max.x : box.min.x,
                                                                             i & 2 ? box.max.y : box.min.y,
                                                                             i & 4 ? box.max.z : box.min.z}));
    return moved;
}

// The way from the space that a level's vertices are in to that which its full mesh is stored in, for their boxes to be
// compared: one that no skin bends, below a character, is in the character's, to which a joint of the mesh's takes it.
static cog_mat4 get_way_to_full(const model *model, const gltf_artist_level *level) {
    if (get_mesh_skeleton(model, level->full_node) == GLTF_NONE) return cog_mat4_identity();
    return level->skin ? level->skin->to_full : model->skins[model->file.nodes[level->full_node].skin].from_character;
}

// Warns of each of a mesh's levels that stands beside it, by the boxes of all their parts, the full one's first.
static void warn_of_levels_beside(const model *model, uint32_t mesh, const cog_box *boxes) {
    for (uint32_t i = 1; i <= gltf_get_levels(&model->levels, mesh).count; i++) {
        const gltf_artist_level *level = gltf_get_level(&model->levels, mesh, i);
        const cog_mat4 way = get_way_to_full(model, level);
        const cog_box box = move_box(boxes[i], &way);
        if (!has_points(&boxes[0]) || !has_points(&box) || is_touching(&boxes[0], &box)) continue;
        const cog_json_string name = model->file.nodes[level->node].name;
        core_api->log(COG_LOG_WARN, "\"%s\": nodes[%" PRIu32 "] \"%.*s\" stands beside nodes[%" PRIu32 "], whose level "
                                    "of detail it is, and is drawn there: lay it over that", model->id, level->node,
                      get_shown_size(name), name.ptr, level->full_node);
    }
}

// Makes the list of levels of the primitive that part made, of an object whose box full is. A level's size is the whole
// object's, and scene measures a part by its own box, so each gets that share of it. It measures at the nearest point
// of the entity's box, which is the whole object's for each of several parts (get_shown), so that all change together.
static void create_primitive_lods(const model *model, const model_part *part, cog_box full) {
    const uint32_t mesh = part->mesh, index = part->index;
    const uint32_t count = gltf_get_levels(&model->levels, mesh).count + 1;
    const float share = measure_box(part->box) / measure_box(full);
    cog_mesh_lod lods[COG_MESH_MAX_LODS] = {{.mesh = get_primitive_mesh(model, mesh, index)}};
    for (uint32_t i = 1; i < count; i++) {
        const gltf_artist_level *level = gltf_get_level(&model->levels, mesh, i);
        // The share is no number where the object has no size.
        const float pixels = share > 0 ? level->pixels * share : level->pixels;
        lods[i].pixels = correct_size(model, mesh, index, pixels);
        if (level->parts[index] != GLTF_NONE) lods[i].mesh = get_level_mesh(model, mesh, index, i);
    }
    scene_api->mesh_lods_create((cog_resource){get_primitive_lods(model, mesh, index).id}, lods, count);
}

// Makes the lists of the levels that cog made.
static void create_made_lods(const model *model) {
    for (uint32_t i = 0; i < model->part_count; i++) {
        const uint32_t mesh = model->parts[i].mesh, index = model->parts[i].index;
        if (model->parts[i].kind != PRIMITIVE_PART) continue;
        made_levels *made = &model->made_levels[model->file.meshes[mesh].first_primitive + index];
        if (!made->count) continue;
        cog_mesh_lod lods[GLTF_MESH_MAX_LEVELS] = {{.mesh = get_primitive_mesh(model, mesh, index)}};
        for (uint32_t level = 1; level < made->count; level++)
            lods[level] = (cog_mesh_lod){get_level_mesh(model, mesh, index, level),
                                         correct_size(model, mesh, index, made->pixels[level])};
        const cog_resource list = {get_primitive_lods(model, mesh, index).id};
        if (!scene_api->mesh_lods_create(list, lods, made->count).id) made->count = 0;
    }
}

// Makes the lists of an artist's levels, once their meshes are, and keeps the box of each full mesh's parts together.
// The parts of a mesh and of its levels stand one after another.
static void create_mesh_lods(model *model) {
    if (!model->levels.meshes) return;
    model->full_boxes = allocate(model, model->file.mesh_count * sizeof *model->full_boxes);
    for (uint32_t first = 0, end; first < model->part_count; first = end) {
        const uint32_t mesh = model->parts[first].mesh;
        end = first + 1;
        if (model->parts[first].kind != PRIMITIVE_PART || !gltf_get_levels(&model->levels, mesh).count) continue;
        cog_box boxes[COG_MESH_MAX_LODS];
        for (uint32_t i = 0; i < COG_MESH_MAX_LODS; i++) boxes[i] = gltf_make_empty_box();
        for (end = first; end < model->part_count; end++) {
            const model_part *part = &model->parts[end];
            if ((part->kind != PRIMITIVE_PART && part->kind != LEVEL_PART) || part->mesh != mesh) break;
            add_box_to_box(&boxes[part->level], part->box);
        }
        for (uint32_t i = first; i < end; i++)
            if (model->parts[i].kind == PRIMITIVE_PART) create_primitive_lods(model, &model->parts[i], boxes[0]);
        model->full_boxes[mesh].box = boxes[0];
        warn_of_levels_beside(model, mesh, boxes);
    }
}

// ---- images

// The bytes of an image inside the file: ptr NULL for data not in base64.
static cog_bytes get_image_bytes(const gltf_file *file, const gltf_image *image) {
    return image->view == GLTF_NONE ? gltf_decode_data_uri(file, image->uri) : gltf_get_view_bytes(file, image->view);
}

// Makes the texture of the image at index, one inside the file, "hero.glb#image/3". False where it has no data, which
// fails the model, as an image that does not decode does later.
static bool create_image(model *model, uint32_t index) {
    const gltf_image *image = &model->file.images[index];
    const cog_bytes bytes = get_image_bytes(&model->file, image);
    if (!bytes.ptr || !bytes.size) {
        core_api->resource_fail(model->res, "images[%" PRIu32 "]: %s", index,
                                bytes.ptr ? "it is empty" : "its data is not in base64");
        return false;
    }
    const bool is_data = !(image->slots & ~GLTF_DATA_SLOTS); // one used both ways is colour, where a fault shows most
    model->images[index].texture = gfx_api->texture_create_image(get_part_id(model, "image", index), bytes,
                                                                 &(cog_gfx_image_desc){.linear = is_data});
    return true;
}

static void warn_of_mixed_use(const model *model, uint32_t index) {
    const uint32_t slots = model->file.images[index].slots;
    if (slots & GLTF_DATA_SLOTS && slots & ~GLTF_DATA_SLOTS)
        core_api->log(COG_LOG_WARN, "\"%s\": images[%" PRIu32 "] is used as colour and as data, so it is made as "
                                    "colour", model->id, index);
}

// Names the file of the image at index, one beside the model. One that names none is missing.
static void find_image_file(model *model, uint32_t index) {
    const gltf_image *image = &model->file.images[index];
    const char *problem = "is left out";
    const char *path = image->uri.ptr ? gltf_make_path(&model->file, model->id, image->uri, &problem) : nullptr;
    model->images[index].path = path;
    if (path)
        model->images[index].texture = (cog_gfx_texture){core_api->resource_id(path).id};
    else
        core_api->log(COG_LOG_WARN, "\"%s\": images[%" PRIu32 "]: its uri %s, so it counts as missing", model->id,
                      index, problem);
}

static bool is_srgb(cog_gfx_format format) {
    switch (format) {
    case COG_GFX_FORMAT_RGBA8_SRGB:
    case COG_GFX_FORMAT_BGRA8_SRGB:
    case COG_GFX_FORMAT_BC1_SRGB:
    case COG_GFX_FORMAT_BC7_SRGB:
    case COG_GFX_FORMAT_ASTC_4X4_SRGB:
    case COG_GFX_FORMAT_ASTC_6X6_SRGB:
    case COG_GFX_FORMAT_ASTC_8X8_SRGB: return true;
    default: return false;
    }
}

// Looks at an image beside the model, made or failed. One that failed keeps its handle, drawn as its slot's default.
static void check_image_file(model *model, uint32_t index) {
    model_image *image = &model->images[index];
    bool has_another_type;
    gfx_resource_get_state(image->texture.id, COG_GFX_RESOURCE_TEXTURE, &has_another_type);
    if (has_another_type) {
        core_api->log(COG_LOG_WARN, "\"%s\": images[%" PRIu32 "]: its file \"%s\" is not loaded as a texture, so it "
                                    "counts as missing", model->id, index, image->path);
        image->texture = (cog_gfx_texture){};
        return;
    }
    const uint32_t data_slots = model->file.images[index].slots & GLTF_DATA_SLOTS;
    if (!data_slots || !is_srgb(gfx_api->texture_get_format(image->texture))) return;
    core_api->log(COG_LOG_WARN, "%s is %s in %s: add {\"linear\": true} to %s.traits", image->path,
                  data_slots & 1u << GLTF_NORMAL               ? "a normal map"
                  : data_slots & 1u << GLTF_METALLIC_ROUGHNESS ? "a metallic-roughness map"
                                                               : "an occlusion map",
                  model->id, image->path);
}

// The path of the first image beside the model that a shader of the game's own draws and that still decodes; NULL for
// none. scene draws lit's failed images as their slots' defaults, but not such a shader's, so the loader has to see how
// they end.
static const char *find_decoding_image(model *model) {
    for (; model->settled_image_count < model->file.image_count; model->settled_image_count++) {
        const model_image *image = &model->images[model->settled_image_count];
        bool has_another_type;
        if (image->is_own && image->path &&
            gfx_resource_get_state(image->texture.id, COG_GFX_RESOURCE_TEXTURE, &has_another_type) ==
                COG_RESOURCE_PENDING)
            return image->path;
    }
    return nullptr;
}

// ---- materials

static const char *const texture_names[GLTF_SLOT_COUNT] = {
    "base_color_texture", "metallic_roughness_texture", "normal_texture", "emissive_texture", "occlusion_texture"};

// The uniform data of cog:shaders/lit's "material" binding, as WGSL lays out its CogLitMaterial.
typedef struct lit_values {
    float base_color[4];
    float emissive[3], metallic;
    float roughness, normal_scale, occlusion_strength, out_of_fog;
} lit_values;

static_assert(sizeof(lit_values) == 48);

// The handle of the file's material at index, "hero.glb#material/2", or for GLTF_NONE that of the primitives which name
// none, "hero.glb#material/default". scene gives it, and not core, so that scene has its shaders under their ids by
// the time one is asked for.
static cog_material get_material(const model *model, uint32_t index) {
    const size_t size = strlen(model->id) + sizeof "#material/4294967295";
    char *id = core_api->arena_alloc(core_api->get_thread_arena(), size, 1);
    if (index == GLTF_NONE) snprintf(id, size, "%s#material/default", model->id);
    else snprintf(id, size, "%s#material/%" PRIu32, model->id, index);
    return scene_api->material_get(id);
}

// The material that the primitives of the file's at index are drawn with: its own, or the file's in its place.
static cog_material get_drawn_material(const model *model, uint32_t index) {
    const trait_material *given = get_given(model, index);
    return given && given->trait->file ? given->file_handle : get_material(model, index);
}

// Lists what each level of the primitive at index of the mesh is drawn with, the full one's first. At a level where it
// has no part that is what the level's first primitive is drawn with, a card's most often, so that scene keeps the
// part until what takes its place can be drawn. False where that is one material.
static bool find_level_materials(const model *model, uint32_t mesh, uint32_t index, cog_material *materials) {
    bool has_others = false;
    materials[0] = get_drawn_material(model, get_primitive(&model->file, mesh, index)->material);
    for (uint32_t i = 1; i <= gltf_get_levels(&model->levels, mesh).count; i++) {
        const gltf_artist_level *level = gltf_get_level(&model->levels, mesh, i);
        const uint32_t part = level->parts[index];
        const gltf_primitive *drawn = get_primitive(&model->file, level->mesh, part == GLTF_NONE ? 0 : part);
        materials[i] = get_drawn_material(model, drawn->material);
        has_others |= materials[i].id != materials[0].id;
    }
    return has_others;
}

// Makes the lists of materials of the primitives that have a level with another than their own.
static void create_material_lods(const model *model) {
    for (uint32_t i = 0; i < model->part_count; i++) {
        const model_part *part = &model->parts[i];
        cog_material materials[COG_MESH_MAX_LODS];
        if (part->kind != PRIMITIVE_PART || !find_level_materials(model, part->mesh, part->index, materials)) continue;
        scene_api->material_lods_create(
            (cog_resource){get_primitive_material_lods(model, part->mesh, part->index).id}, materials,
            gltf_get_levels(&model->levels, part->mesh).count + 1);
    }
}

// The one of cog's samplers that is the file's at index, or for GLTF_NONE the specification's default. One whose two
// directions wrap differently wraps both as the one that is not clamp does, or as the first where neither is.
static const char *get_sampler_id(const gltf_file *file, uint32_t index) {
    if (index == GLTF_NONE) return "cog:samplers/linear_repeat";
    const gltf_sampler *sampler = &file->samplers[index];
    switch (sampler->wrap_u == GLTF_CLAMP ? sampler->wrap_v : sampler->wrap_u) {
    case GLTF_CLAMP: return sampler->is_nearest ? "cog:samplers/nearest_clamp" : "cog:samplers/linear_clamp";
    case GLTF_MIRROR: return sampler->is_nearest ? "cog:samplers/nearest_mirror" : "cog:samplers/linear_mirror";
    default: return sampler->is_nearest ? "cog:samplers/nearest_repeat" : "cog:samplers/linear_repeat";
    }
}

// Lists the textures of the material at index, one for each slot at most, in desc, and the one sampler of them all: the
// base colour's, else its first's. A shader of the game's own gets lit's defaults for what it declares, whose flag it
// does not test, and the file has not, or whose image failed.
static void list_textures(const model *model, uint32_t index, const gltf_material *material,
                          const trait_material *given, cog_material_desc *desc, cog_material_texture *textures,
                          cog_material_sampler *sampler) {
    const bool has_sampler = !given || given->has_sampler;
    const char *sampler_id = nullptr;
    for (uint32_t slot = 0; slot < GLTF_SLOT_COUNT; slot++) {
        if (material->misplaced_slots & 1u << slot)
            core_api->log(COG_LOG_WARN, "\"%s\": materials[%" PRIu32 "]: its %s needs other UVs than its %s, left out",
                          model->id, index, texture_names[slot],
                          material->textures[GLTF_BASE_COLOR] == GLTF_NONE ? "first texture"
                                                                           : texture_names[GLTF_BASE_COLOR]);
        if (material->textures[slot] != GLTF_NONE) {
            const char *asked = get_sampler_id(&model->file, model->file.textures[material->textures[slot]].sampler);
            if (!sampler_id) sampler_id = asked;
            else if (has_sampler && strcmp(sampler_id, asked) != 0)
                core_api->log(COG_LOG_WARN, "\"%s\": materials[%" PRIu32 "]: its %s asks for %s, and is drawn with %s, "
                                            "as the material's first", model->id, index, texture_names[slot], asked,
                              sampler_id);
        }
        const uint32_t used = gltf_get_slot_image(&model->file, material, slot);
        cog_gfx_texture image = used == GLTF_NONE ? (cog_gfx_texture){} : model->images[used].texture;
        if (has_trait_shader(given) && image.id && gfx_api->texture_get_state(image) == COG_RESOURCE_FAILED)
            image = (cog_gfx_texture){};
        if (!image.id && given && given->default_slots & 1u << slot)
            image = gfx_api->texture_get(slot == GLTF_NORMAL ? "cog:textures/normal" : "cog:textures/white");
        if (image.id) textures[desc->texture_count++] = (cog_material_texture){texture_names[slot], image};
    }
    desc->textures = textures;
    if (!sampler_id || !has_sampler) return;
    *sampler = (cog_material_sampler){"material_sampler", gfx_api->sampler_get(sampler_id)};
    desc->samplers = sampler;
    desc->sampler_count = 1;
}

// The material's value of what the texture in slot keeps to a part of the surface: none where that texture is left out
// for its UVs, since the whole surface would have it.
static float get_masked_value(const gltf_material *material, gltf_slot slot, float value) {
    return material->misplaced_slots & 1u << slot ? 0 : value;
}

// Sets a material's numbers, all of them at once, and over them the vars of the traits that lie among them, and no
// others: once the device was lost the model is loaded again, and what the game has set of those stays.
static void set_values(cog_material handle, const gltf_material *material, float cover,
                       const trait_material *given) {
    lit_values values = {
        .metallic = get_masked_value(material, GLTF_METALLIC_ROUGHNESS, material->metallic),
        .roughness = material->roughness,
        .normal_scale = material->normal_scale,
        .occlusion_strength = material->occlusion_strength,
    };
    memcpy(values.base_color, material->base_color, sizeof values.base_color);
    values.base_color[3] *= cover;
    for (uint32_t i = 0; i < 3; i++)
        values.emissive[i] = get_masked_value(material, GLTF_EMISSIVE, material->emissive[i]);
    // unlit's struct is the colour that lit's begins with.
    const size_t size = material->is_unlit && !has_trait_shader(given) ? sizeof values.base_color : sizeof values;
    scene_api->material_set_binding(handle, "material", (cog_gfx_bind){.data = {&values, size}});
    if (!given) return;
    const cog_material_desc *desc = &given->form.desc;
    const cog_wgsl_reflection *reflection = gfx_api->shader_reflection(desc->shader);
    const cog_wgsl_binding *declared = gfx_api->wgsl_find_binding(reflection, "material");
    for (uint32_t i = 0; i < desc->var_count; i++) {
        const cog_material_var *var = &desc->vars[i];
        bool is_repeated;
        if (scene_find_var(reflection, var->name, &is_repeated)->binding == declared->binding)
            scene_api->material_set_var(handle, var->name, var->values, var->count);
    }
}

static bool has_primitive_without_material(const gltf_file *file) {
    for (uint32_t i = 0; i < file->primitive_count; i++)
        if (file->primitives[i].material == GLTF_NONE) return true;
    return false;
}

// Makes the file's material at index, or for GLTF_NONE the default one, with all it is bound and what the traits say of
// it laid over that. None where they put a material's file in its place.
static void make_material(const model *model, uint32_t index, const gltf_material *material) {
    const trait_material *given = get_given(model, index);
    if (given && given->trait->file) return;
    // A cutoff of 0, as one below it, hides nothing, and is none to scene.
    const bool has_cutoff = material->alpha_mode == GLTF_MASK && material->alpha_cutoff > 0;
    const float cover = get_cover(model, material);
    const bool blends = is_blended(model, material);
    const cog_material handle = get_material(model, index);
    cog_material_desc desc = {
        .shader = gfx_api->shader_get(material->is_unlit ? "cog:shaders/unlit" : "cog:shaders/lit"),
        .blend = blends ? COG_GFX_BLEND_ALPHA : COG_GFX_BLEND_NONE,
        .alpha_cutoff = has_cutoff ? material->alpha_cutoff * cover : 0,
        .cull = material->is_double_sided ? COG_GFX_CULL_NONE : COG_GFX_CULL_BACK,
        .no_depth_write = blends,
    };
    cog_material_texture textures[GLTF_SLOT_COUNT];
    cog_material_sampler sampler;
    list_textures(model, index, material, given, &desc, textures, &sampler);
    if (given) scene_material_form_lay_over(&given->form, &desc);
    scene_api->material_create((cog_resource){handle.id}, &desc);
    if (!given || given->has_values) set_values(handle, material, cover, given);
}

static void create_materials(const model *model) {
    const uint32_t count = model->file.material_count;
    for (uint32_t i = 0; i < count; i++) make_material(model, i, &model->file.materials[i]);
    if (!has_primitive_without_material(&model->file)) return;
    const gltf_material material = gltf_make_default_material();
    make_material(model, GLTF_NONE, &material);
}

// ---- what the traits make of the materials

// What the traits say of the material at index, or for GLTF_NONE of the default one; NULL for nothing.
static material_trait *find_trait(const model *model, uint32_t index) {
    material_trait *of_others = nullptr;
    for (material_trait *trait = model->traits; trait; trait = trait->next) {
        const cog_json_string name = index == GLTF_NONE ? (cog_json_string){} : model->file.materials[index].name;
        if (name.ptr && cog_json_is_equal(name, trait->name)) return trait;
        if (!of_others && strcmp(trait->name, "*") == 0) of_others = trait;
    }
    return of_others;
}

// What trait makes of the material at index, or for GLTF_NONE of the default one, made as the first of the model's
// materials needs it, by whose place what it makes of its own is named.
static trait_material *get_trait_material(model *model, material_trait *trait, uint32_t index) {
    const bool is_unlit = !trait->file && !trait->form.shader && index != GLTF_NONE &&
                          model->file.materials[index].is_unlit;
    trait_material **made = &trait->made[is_unlit];
    if (*made) return *made;
    *made = allocate(model, sizeof **made);
    **made = (trait_material){.next = model->trait_materials, .trait = trait, .form = trait->form};
    scene_material_form *form = &(*made)->form;
    if (!form->shader) form->shader = is_unlit ? "cog:shaders/unlit" : "cog:shaders/lit";
    form->part_prefix = write_text(model, "%s/", core_api->resource_id_of(get_material(model, index).id));
    return model->trait_materials = *made;
}

// Finds what the traits make of each material, and warns of the names that no material has.
static void choose_trait_materials(model *model) {
    const uint32_t count = model->file.material_count;
    model->given = allocate(model, (count + (size_t)1) * sizeof *model->given);
    const uint32_t named_count = count + has_primitive_without_material(&model->file);
    for (uint32_t i = 0; i < named_count; i++) {
        const uint32_t index = i < count ? i : GLTF_NONE;
        material_trait *trait = find_trait(model, index);
        if (trait) model->given[i] = get_trait_material(model, trait, index);
    }
    for (const material_trait *trait = model->traits; trait; trait = trait->next)
        if (!trait->made[0] && !trait->made[1] && strcmp(trait->name, "*") != 0)
            core_api->log(COG_LOG_WARN, "\"%s\": its traits name a material \"%s\", which it does not have", model->id,
                          trait->name);
}

// Whether the shader reflected declares a name among its material's bindings.
static bool is_declared(const cog_wgsl_reflection *reflection, const char *name) {
    const cog_wgsl_binding *binding = gfx_api->wgsl_find_binding(reflection, name);
    return binding && binding->group == 1;
}

// Notes what of a material's on the shader of given, which is ready, the model gives and what the traits do.
static void note_given(trait_material *given) {
    const scene_material_form *form = &given->form;
    const cog_wgsl_reflection *reflection = gfx_api->shader_reflection(form->desc.shader);
    given->has_values = is_declared(reflection, "material");
    given->has_sampler = is_declared(reflection, "material_sampler");
    for (uint32_t i = 0; i < form->sampler_count; i++)
        if (strcmp(form->samplers[i].name, "material_sampler") == 0) given->has_sampler = false;
    for (uint32_t i = 0; i < form->texture_count; i++)
        if (strcmp(form->textures[i].name, texture_names[GLTF_NORMAL]) == 0) given->has_normal_map = true;
    for (uint32_t slot = 0; has_trait_shader(given) && slot < GLTF_SLOT_COUNT; slot++) {
        if (!is_declared(reflection, texture_names[slot])) continue;
        given->slots |= 1u << slot;
        if (!scene_shader_tests(reflection, texture_names[slot])) given->default_slots |= 1u << slot;
    }
}

// The state of the material's file that given names, whose handle it takes once it is ready. One that failed, or that
// is no material, fails the model.
static cog_resource_state take_material_file(const model *model, trait_material *given) {
    const material_trait *trait = given->trait;
    const cog_resource_state state = core_api->get_resource_state(trait->file);
    if (state == COG_RESOURCE_PENDING) return state;
    if (state == COG_RESOURCE_READY) given->file_handle = scene_api->material_get(trait->file);
    if (given->file_handle.id) return state;
    core_api->resource_fail(model->res, "%sline %" PRIu32 ": the material \"%s\" %s", model->traits_place,
                            trait->file_line, trait->file,
                            state == COG_RESOURCE_FAILED ? "failed" : "is not loaded as a material");
    return COG_RESOURCE_FAILED;
}

// Chooses the textures of the materials on shaders of the game's own, whose names those declare, and none for those
// that a material's file is in the place of. An image that no material then draws is not made.
static void choose_declared_textures(model *model) {
    for (uint32_t i = 0; i < model->file.material_count; i++) {
        const trait_material *given = model->given[i];
        if (given && (given->trait->file || has_trait_shader(given)))
            gltf_choose_textures(&model->file.materials[i], given->slots);
    }
    gltf_note_slots(&model->file);
}

static bool is_extension_required(const gltf_file *file, cog_json_string name) {
    for (uint32_t i = 0; i < file->required_extension_count; i++) {
        const cog_json_string required = file->required_extensions[i];
        if (required.size == name.size && memcmp(required.ptr, name.ptr, name.size) == 0) return true;
    }
    return false;
}

// Says which of the file's extensions cog does not read: a warning for each material's that it requires, whose effect
// is missing, and for copies that are, and one line for all that it only uses, as many as fit.
static void log_unread_extensions(const model *model) {
    const gltf_file *file = &model->file;
    for (uint32_t i = 0; i < file->required_extension_count; i++) {
        const cog_json_string name = file->required_extensions[i];
        if (gltf_get_extension_support(name) == GLTF_EFFECT)
            core_api->log(COG_LOG_WARN, "\"%s\": it requires %.*s, which cog does not read, so it is loaded without "
                                        "its effect", model->id, get_shown_size(name), name.ptr);
    }
    char names[512] = "";
    for (uint32_t i = 0, used = 0; i < file->used_extension_count; i++) {
        const cog_json_string name = file->used_extensions[i];
        if (gltf_get_extension_support(name) == GLTF_READ || is_extension_required(file, name)) continue;
        if (cog_json_is_equal(name, "KHR_animation_pointer") && gltf_has_pointer_clip(file)) continue; // told of apart
        if (cog_json_is_equal(name, "EXT_mesh_gpu_instancing"))
            core_api->log(COG_LOG_WARN, "\"%s\": it uses EXT_mesh_gpu_instancing, which cog does not read, so the "
                                        "copies it makes of its meshes are missing", model->id);
        else if (used < sizeof names)
            used += (uint32_t)snprintf(names + used, sizeof names - used, "%s%.*s", used ? ", " : "",
                                       get_shown_size(name), name.ptr);
    }
    if (names[0])
        core_api->log(COG_LOG_INFO, "\"%s\": it uses extensions that cog does not read: %s", model->id, names);
}

// Warns of what in the file's textures cog draws otherwise than the file says, whichever materials use them.
static void warn_of_textures(const model *model) {
    for (uint32_t i = 0; i < model->file.texture_count; i++)
        if (model->file.textures[i].image == GLTF_NONE)
            core_api->log(COG_LOG_WARN, "\"%s\": textures[%" PRIu32 "] has no image that cog reads, so it counts as "
                                        "missing", model->id, i);
    for (uint32_t i = 0; i < model->file.sampler_count; i++)
        if (model->file.samplers[i].wrap_u != model->file.samplers[i].wrap_v)
            core_api->log(COG_LOG_WARN,
                          "\"%s\": samplers[%" PRIu32 "] wraps its two directions differently, so %s is used for it",
                          model->id, i, get_sampler_id(&model->file, i));
}

// ---- the tree

// What an entity shows of a mesh: one primitive. No mesh for one of points or lines, and no skin for one not bent.
typedef struct shown_primitive {
    cog_mesh mesh;
    cog_mesh_lods lods; // for one with levels, which then has no mesh
    cog_material material;
    cog_material_lods material_lods; // where a level has a material of its own, which then has no material
    cog_skin skin;
    const cog_local_bounds *bounds; // of all parts of a mesh with levels, for one of several; NULL for its own
} shown_primitive;

static bool is_shown(const shown_primitive *shown) {
    return shown->mesh.id || shown->lods.id;
}

// What is shown of the mesh of the node at node_index by its primitive at index.
static shown_primitive get_shown(const model *model, uint32_t node_index, uint32_t index) {
    const gltf_node *node = &model->file.nodes[node_index];
    const gltf_primitive *primitive = get_primitive(&model->file, node->mesh, index);
    if (!gltf_has_triangles(primitive)) return (shown_primitive){};
    const bool is_bent = get_mesh_skeleton(model, node_index) != GLTF_NONE && primitive->joints != GLTF_NONE;
    const bool has_artist_levels = gltf_get_levels(&model->levels, node->mesh).count;
    const bool has_levels = has_artist_levels || model->made_levels[primitive - model->file.primitives].count;
    cog_material materials[COG_MESH_MAX_LODS];
    const bool has_level_materials = find_level_materials(model, node->mesh, index, materials);
    return (shown_primitive){.mesh = has_levels ? (cog_mesh){} : get_primitive_mesh(model, node->mesh, index),
                             .lods = has_levels ? get_primitive_lods(model, node->mesh, index) : (cog_mesh_lods){},
                             .material = has_level_materials ? (cog_material){} : materials[0],
                             .material_lods = has_level_materials
                                                  ? get_primitive_material_lods(model, node->mesh, index)
                                                  : (cog_material_lods){},
                             .bounds = has_artist_levels && model->file.meshes[node->mesh].primitive_count > 1
                                           ? &model->full_boxes[node->mesh]
                                           : nullptr,
                             .skin = is_bent ? model->skins[node->skin].handle : (cog_skin){}};
}

// What the loader gives one entity: its components and, by the same index, where their values are, among those below.
typedef struct loaded_components {
    cog_component components[10];
    const void *values[10];
    uint32_t count;
    cog_node node;
    cog_transform transform;
    shown_primitive shown;
    cog_visibility visibility;
    cog_joint_bind bind;
    cog_light light;
    cog_camera camera;
} loaded_components;

static void add_loaded(loaded_components *loaded, cog_component component, const void *value) {
    loaded->components[loaded->count] = component;
    loaded->values[loaded->count++] = value;
}

// Fills loaded for an entity below parent, {0} for the root, with the mesh and material of shown where it has them.
static void begin_loaded(loaded_components *loaded, cog_entity parent, cog_transform transform, shown_primitive shown) {
    *loaded = (loaded_components){.node = {.parent = parent}, .transform = transform, .shown = shown};
    add_loaded(loaded, scene_api->node_component(), &loaded->node);
    add_loaded(loaded, scene_api->transform_component(), &loaded->transform);
    if (!is_shown(&shown)) return;
    if (shown.lods.id) add_loaded(loaded, scene_api->mesh_lods_component(), &loaded->shown.lods);
    else add_loaded(loaded, scene_api->mesh_component(), &loaded->shown.mesh);
    if (shown.material_lods.id)
        add_loaded(loaded, scene_api->material_lods_component(), &loaded->shown.material_lods);
    else add_loaded(loaded, scene_api->material_component(), &loaded->shown.material);
    if (shown.bounds) add_loaded(loaded, scene_api->local_bounds_component(), shown.bounds);
    if (shown.skin.id) add_loaded(loaded, mesh_anim_api->skin_component(), &loaded->shown.skin);
}

static void hide_loaded(loaded_components *loaded) {
    loaded->visibility = (cog_visibility){.visible = false, .layers = 1};
    add_loaded(loaded, scene_api->visibility_component(), &loaded->visibility);
}

// ---- where a node's entities stand
//
// As the file has them, but for two kinds. A bone, a joint of a skin's skeleton that is not its character itself, has
// an entity only where something hangs on it (What hangs on joints, below), right below the character. A skinned mesh
// stands right below its character too, and moves nothing; where its node holds others, or is a character, another
// entity, with no name, has the node's place. Any other joint, a node that a clip moves or one on the way to it, is
// where the file has it, and follows its joint there.

// Whether the node is a joint and keeps its entity.
static bool is_joint_with_entity(const model *model, uint32_t index) {
    return model->skeletons.count && model->skeletons.has_entity[index];
}

static bool is_bone(const model *model, uint32_t index) {
    const uint32_t skeleton = get_joint_skeleton(model, index);
    return skeleton != GLTF_NONE && model->skeletons.items[skeleton].character != index &&
           !is_joint_with_entity(model, index);
}

// Whether the node's mesh stands apart from its place, below a character that it is not itself.
static bool is_mesh_apart(const model *model, uint32_t index) {
    const uint32_t skeleton = get_mesh_skeleton(model, index);
    return skeleton != GLTF_NONE && model->skeletons.items[skeleton].character != index;
}

// ---- what hangs on joints
//
// All that the artist put on a bone, a mesh, a light, a camera or a component of its own, or below it, hangs on its
// joint by one entity, named after that, which mesh_anim keeps where the joint is.

static bool has_component_property(const model *model, uint32_t index);

// Whether a bone has something of its own to hang on its joint, whatever stands below it.
static bool has_hung_content(const model *model, uint32_t index) {
    const gltf_node *node = &model->file.nodes[index];
    return node->mesh != GLTF_NONE || node->light != GLTF_NONE || node->camera != GLTF_NONE ||
           has_component_property(model, index);
}

// Has the entity that loaded is for follow the joint that the node at index is.
static void hang_on_joint(const model *model, uint32_t index, loaded_components *loaded) {
    loaded->bind = (cog_joint_bind){core_api->string_keep(model->joint_names[index])};
    add_loaded(loaded, mesh_anim_api->joint_bind_component(), &loaded->bind);
}

// The name of the node's entity: a bone's is its joint's, but for a skinned mesh's own. NULL for none.
static const char *get_entity_name(const model *model, uint32_t index) {
    if (is_bone(model, index) && !is_mesh_apart(model, index)) return model->joint_names[index];
    return gltf_copy_text(&model->file, model->file.nodes[index].name);
}

// ---- where a node's entities stand, found and recorded

// Whether something of a node's own is where it is, whatever it holds.
static bool has_own_content(const model *model, uint32_t index) {
    return !model->has_motions_alone && !is_mesh_apart(model, index) &&
           (!is_bone(model, index) || has_hung_content(model, index));
}

// Finds which nodes have an entity at their place, and how many are hidden above each.
static void find_places(model *model) {
    const gltf_file *file = &model->file;
    model->has_place = allocate(model, file->node_count * sizeof *model->has_place);
    model->hidden_counts = allocate(model, file->node_count * sizeof *model->hidden_counts);
    for (uint32_t i = 0; i < model->skeletons.count; i++) {
        const uint32_t character = model->skeletons.items[i].character;
        if (character != GLTF_NONE) model->has_place[character] = true;
    }
    if (file->top_count == 1) model->has_place[file->tree[0]] = true; // the root, whatever it has
    for (uint32_t i = file->tree_count; i > 0; i--) {
        const uint32_t index = file->tree[i - 1], parent = file->nodes[index].parent;
        if (has_own_content(model, index)) model->has_place[index] = true;
        if (model->has_place[index] && !is_bone(model, index) && parent != GLTF_NONE) model->has_place[parent] = true;
    }
    for (uint32_t i = 0; i < file->tree_count; i++) {
        const uint32_t index = file->tree[i], parent = file->nodes[index].parent;
        model->hidden_counts[index] =
            file->nodes[index].is_hidden + (parent == GLTF_NONE ? 0 : model->hidden_counts[parent]);
    }
}

// Whether a node is hidden, or one between it and the character, where its entity is right below that.
static bool is_hidden_below(const model *model, uint32_t skeleton, uint32_t index) {
    const uint32_t character = model->skeletons.items[skeleton].character;
    return model->hidden_counts[index] > (character == GLTF_NONE ? 0 : model->hidden_counts[character]);
}

// Fills loaded for the entity at the node's place, showing shown there.
static void begin_place(const model *model, cog_entity parent, uint32_t index, shown_primitive shown,
                        loaded_components *loaded) {
    const gltf_node *node = &model->file.nodes[index];
    if (is_bone(model, index)) {
        const cog_matrix_parts rest = cog_matrix_split(model->joint_matrices[index].m);
        begin_loaded(loaded, parent, (cog_transform){rest.position, rest.rotation, rest.scale}, shown);
        hang_on_joint(model, index, loaded);
        if (is_hidden_below(model, get_joint_skeleton(model, index), index)) hide_loaded(loaded);
        return;
    }
    begin_loaded(loaded, parent, (cog_transform){node->position, node->rotation, node->scale}, shown);
    if (is_joint_with_entity(model, index)) hang_on_joint(model, index, loaded);
    if (node->is_hidden) hide_loaded(loaded);
}

// value, or for 0, which cog reads as a default of its own, the smallest above it.
static float avoid_zero(float value) {
    return value ? value : FLT_MIN;
}

// Makes a node's light into light, as bright as in Blender. False for one left out: of no brightness, or of a kind that
// is none of the extension's.
static bool make_light(const model *model, const gltf_light *from, cog_light *light) {
    static const cog_light_type types[] = {
        [GLTF_DIRECTIONAL] = COG_LIGHT_DIRECTIONAL, [GLTF_POINT] = COG_LIGHT_POINT, [GLTF_SPOT] = COG_LIGHT_SPOT};
    constexpr float pi = 3.14159265358979323846f;
    const float intensity = from->intensity * model->settings.light_scale;
    const float brightest = fmaxf(from->color[0], fmaxf(from->color[1], from->color[2]));
    if (from->type == GLTF_NO_LIGHT || !(intensity > 0) || !(brightest > 0)) return false;
    *light = (cog_light){
        .type = types[from->type],
        .color = {from->color[0], from->color[1], from->color[2]},
        .intensity = intensity,
    };
    if (from->type == GLTF_DIRECTIONAL) return true;
    // A white surface that faces the light has light_range_end of full white at the end of a range made here.
    light->range = from->range > 0 ? from->range
                                   : sqrtf(intensity * brightest / (pi * model->settings.light_range_end));
    if (from->type == GLTF_POINT) return true;
    light->inner_angle = avoid_zero(from->inner_angle);
    light->outer_angle = avoid_zero(from->outer_angle);
    return true;
}

static cog_camera make_camera(const gltf_camera *from) {
    if (!from->is_orthographic)
        return (cog_camera){.fov_y = from->fov_y, .near_plane = from->near_plane, .far_plane = from->far_plane};
    return (cog_camera){
        .projection = COG_CAMERA_ORTHOGRAPHIC,
        .height = 2 * from->half_height,
        .near_plane = avoid_zero(from->near_plane),
        .far_plane = from->far_plane,
    };
}

// Fills loaded for the entity that is the node at index: the one place that says what of it the loader sets, the file's
// camera only where the artist's property marks it.
static void gather_node_components(const model *model, cog_entity parent, uint32_t index, bool is_camera_marked,
                                   loaded_components *loaded) {
    const gltf_node *node = &model->file.nodes[index];
    shown_primitive shown = {};
    if (node->mesh != GLTF_NONE && model->file.meshes[node->mesh].primitive_count == 1)
        shown = get_shown(model, index, 0);
    if (is_mesh_apart(model, index)) {
        begin_loaded(loaded, parent, unmoved, shown);
        if (is_hidden_below(model, get_mesh_skeleton(model, index), index)) hide_loaded(loaded);
    } else begin_place(model, parent, index, shown, loaded);
    if (node->light != GLTF_NONE && make_light(model, &model->file.lights[node->light], &loaded->light))
        add_loaded(loaded, scene_api->light_component(), &loaded->light);
    if (node->camera != GLTF_NONE && is_camera_marked) {
        loaded->camera = make_camera(&model->file.cameras[node->camera]);
        add_loaded(loaded, scene_api->camera_component(), &loaded->camera);
    }
}

static cog_entity record_entity(cog_command_buffer buffer, const loaded_components *loaded, const char *name) {
    cog_entity entity;
    ecs_api->command_buffer_create_entities(buffer, 1, loaded->components, loaded->values, loaded->count, &entity);
    if (name) ecs_api->command_buffer_set_entity_name(buffer, entity, name);
    return entity;
}

// Records the entity of the node at index, with all it has but the children made for its mesh's primitives and what
// the artist wrote on it.
static cog_entity record_node(const model *model, cog_command_buffer buffer, cog_entity parent, uint32_t index) {
    loaded_components loaded;
    gather_node_components(model, parent, index, false, &loaded);
    return record_entity(buffer, &loaded, get_entity_name(model, index));
}

static void warn_of_skewed_nodes(const model *model) {
    for (uint32_t i = 0; i < model->file.tree_count; i++) {
        const gltf_node *node = &model->file.nodes[model->file.tree[i]];
        if (!node->is_skewed) continue;
        const char *name = gltf_copy_text(&model->file, node->name);
        core_api->log(COG_LOG_WARN, "\"%s\": nodes[%" PRIu32 "] \"%s\": its matrix is skewed, so it gets the nearest "
                                    "position, rotation and scale", model->id, model->file.tree[i], name ? name : "");
    }
}

// Records a child of the node at index, named after its material, for each primitive shown of a mesh of several.
static void record_primitives(const model *model, cog_command_buffer buffer, uint32_t index) {
    const gltf_file *file = &model->file;
    const uint32_t mesh = file->nodes[index].mesh;
    if (mesh == GLTF_NONE || file->meshes[mesh].primitive_count < 2) return;
    for (uint32_t i = 0; i < file->meshes[mesh].primitive_count; i++) {
        const shown_primitive shown = get_shown(model, index, i);
        if (!is_shown(&shown)) continue;
        const uint32_t material = get_primitive(file, mesh, i)->material;
        const char *name = material == GLTF_NONE ? nullptr : gltf_copy_text(file, file->materials[material].name);
        loaded_components loaded;
        begin_loaded(&loaded, model->entities[index], unmoved, shown);
        record_entity(buffer, &loaded, name);
    }
}

// ---- custom properties

constexpr uint32_t most_ignored_names = 24; // that a line of the log holds

// The custom properties of a model's nodes being read, each node's once every node has its entity.
typedef struct property_reading {
    const model *model;
    cog_component_reading reading;
    uint32_t node;         // whose are being read
    const char *node_name; // "" for none
    named_node *named;     // those with an entity, by their names, once a field names one; NULL until then
    uint32_t named_count;
    cog_json_string ignored[most_ignored_names]; // each name once
    uint32_t ignored_count;
    bool has_more_ignored;
} property_reading;

// A component written on the node being read, in the thread's arena.
typedef struct written_component {
    struct written_component *next;
    cog_component component;
    void *value;
} written_component;

static void list_named_nodes(property_reading *with) {
    const model *model = with->model;
    const gltf_file *file = &model->file;
    named_node *nodes = core_api->resource_alloc(model->res, file->tree_count * sizeof *nodes);
    for (uint32_t i = 0; i < file->tree_count; i++) {
        const uint32_t node = file->tree[i];
        const char *name = model->entities[node].index ? get_entity_name(model, node) : nullptr;
        if (name && *name) nodes[with->named_count++] = (named_node){name, node};
    }
    named_node *spare = core_api->resource_alloc(model->res, with->named_count * sizeof *spare);
    with->named = sort_named_nodes(nodes, spare, with->named_count);
}

// The entity of the first node of that name in tree order; {0} for none.
static cog_entity find_named_node(property_reading *with, const char *name) {
    if (!with->named) list_named_nodes(with);
    uint32_t first = 0, end = with->named_count;
    while (first < end) {
        const uint32_t middle = first + (end - first) / 2;
        if (strcmp(with->named[middle].name, name) < 0) first = middle + 1;
        else end = middle;
    }
    const bool is_found = first < with->named_count && strcmp(with->named[first].name, name) == 0;
    return is_found ? with->model->entities[with->named[first].node] : (cog_entity){};
}

static cog_entity read_named_entity(void *payload, cog_json *in) {
    property_reading *with = payload;
    in->file = in->at; // a problem's line, which nobody reads, is counted from here
    const cog_json_string string = cog_json_read_string(in);
    if (in->problem[0]) return (cog_entity){};
    const char *name = gltf_copy_text(&with->model->file, string);
    const cog_entity entity = name ? find_named_node(with, name) : (cog_entity){};
    if (!entity.index)
        cog_json_fail(in, "no node is named \"%.*s\"", get_shown_size(string), string.ptr);
    return entity;
}

static void warn_of_property(void *payload, cog_json *, const char *text) {
    const property_reading *with = payload;
    core_api->log(COG_LOG_WARN, "\"%s\": nodes[%" PRIu32 "] \"%.*s\": %s", with->model->id, with->node, most_name_bytes,
                  with->node_name, text);
}

// Keeps the name of a property that is no component, for the log.
static void note_ignored(property_reading *with, cog_json_string name) {
    for (uint32_t i = 0; i < with->ignored_count; i++)
        if (with->ignored[i].size == name.size && memcmp(with->ignored[i].ptr, name.ptr, name.size) == 0) return;
    if (with->ignored_count < most_ignored_names) with->ignored[with->ignored_count++] = name;
    else with->has_more_ignored = true;
}

static void log_ignored(const property_reading *with) {
    if (!with->ignored_count) return;
    char names[most_ignored_names * (most_name_bytes + 2) + 1];
    for (uint32_t i = 0, used = 0; i < with->ignored_count; i++) {
        const cog_json_string name = with->ignored[i];
        used += (uint32_t)snprintf(names + used, sizeof names - used, "%s%.*s", i ? ", " : "",
                                   get_shown_size(name), name.ptr);
    }
    core_api->log(COG_LOG_DEBUG, "\"%s\": custom properties that name no described component, ignored: %s%s",
                  with->model->id, names, with->has_more_ignored ? " and others" : "");
}

// The component that a property names, with its description; 0 for none, for one that no file holds, and for cog_node,
// since the tree is the file's.
static cog_component find_written_component(const model *model, cog_json_string name, cog_component_desc *desc) {
    const char *text = gltf_copy_text(&model->file, name);
    const cog_component component = text ? ecs_api->component_find(text) : 0;
    if (!component || component == scene_api->node_component()) return 0;
    if (!ecs_api->component_get_desc(component, desc)) return 0;
    return desc->field_count || !desc->inspected_count ? component : 0;
}

// Whether the artist wrote a component on the node at index.
static bool has_component_property(const model *model, uint32_t index) {
    cog_json in = cog_json_open(model->file.nodes[index].extras);
    if (cog_json_get_type(&in) != COG_JSON_OBJECT) return false;
    cog_json_string name;
    cog_json_begin_object(&in);
    while (cog_json_take_field(&in, &name)) {
        cog_component_desc desc;
        if (find_written_component(model, name, &desc)) return true;
        cog_json_skip(&in);
    }
    return false;
}

// What a component is written over: a copy of what the loader set of it on the node, or of its default.
static void *copy_initial_value(const property_reading *with, cog_component component, const cog_component_desc *desc) {
    uint32_t size = 0;
    ecs_api->component_info(component, nullptr, &size);
    void *value = core_api->arena_alloc(core_api->get_thread_arena(), size ? size : 1, alignof(max_align_t));
    if (!size) return value;
    loaded_components loaded;
    gather_node_components(with->model, (cog_entity){}, with->node, true, &loaded);
    const void *initial = desc->default_value;
    for (uint32_t i = 0; i < loaded.count; i++)
        if (loaded.components[i] == component) initial = loaded.values[i];
    return memcpy(value, initial, size);
}

// Whether the node being read has a light in the file that the loader left out. What the artist wrote changes that
// light, so it is left out too, and does not become a light of cog's defaults.
static bool is_light_left_out(const property_reading *with) {
    const gltf_file *file = &with->model->file;
    const uint32_t index = file->nodes[with->node].light;
    cog_light light;
    return index != GLTF_NONE && !make_light(with->model, &file->lights[index], &light);
}

// Reads the value due of a property, over what it was given before where the node has it twice.
static void read_property(property_reading *with, cog_json *in, cog_json_string name, written_component **written) {
    cog_component_desc desc;
    const cog_component component = find_written_component(with->model, name, &desc);
    if (!component) {
        note_ignored(with, name);
        cog_json_skip(in);
        return;
    }
    if (component == scene_api->light_component() && is_light_left_out(with)) {
        cog_json_skip(in);
        return;
    }
    written_component *found = *written;
    while (found && found->component != component) found = found->next;
    if (!found) {
        found = COG_ARENA_ALLOC_ARRAY(core_api->get_thread_arena(), written_component, 1);
        *found = (written_component){*written, component, copy_initial_value(with, component, &desc)};
        *written = found;
    }
    cog_json value = *in;
    value.file = value.at; // as read_named_entity has it
    cog_component_read_json(component, &value, found->value, &with->reading);
    // JSON it is, so this is a resource written in place that cannot be made.
    if (value.problem[0]) warn_of_property(with, &value, strstr(value.problem, ": ") + 2); // past "line 1: "
    cog_json_skip(in);
}

static void read_node_properties(property_reading *with, cog_command_buffer buffer, uint32_t index) {
    const gltf_node *node = &with->model->file.nodes[index];
    cog_json in = cog_json_open(node->extras);
    if (cog_json_get_type(&in) != COG_JSON_OBJECT) return;
    cog_arena *arena = core_api->get_thread_arena();
    const size_t mark = core_api->arena_mark(arena);
    const char *node_name = gltf_copy_text(&with->model->file, node->name);
    with->node = index;
    with->node_name = node_name ? node_name : "";
    written_component *written = nullptr;
    cog_json_string name;
    cog_json_begin_object(&in);
    while (cog_json_take_field(&in, &name)) read_property(with, &in, name, &written);
    for (; written; written = written->next)
        ecs_api->command_buffer_set_or_add(buffer, &with->model->entities[index], 1, written->component,
                                           written->value);
    core_api->arena_reset_to(arena, mark);
}

// Records what the artist wrote on the nodes, over all that the loader set: last, when every node has its entity, so
// that a field may name any. A bone with no entity has no component either, but names for the log.
static void record_properties(const model *model, cog_command_buffer buffer) {
    property_reading with = {.model = model};
    with.reading = (cog_component_reading){
        .res = model->res, .payload = &with, .read_entity = read_named_entity, .warn = warn_of_property};
    for (uint32_t i = 0; i < model->file.tree_count; i++) {
        const uint32_t node = model->file.tree[i];
        if (model->file.nodes[node].extras.ptr) read_node_properties(&with, buffer, node);
    }
    log_ignored(&with);
}

// ---- the prefab

// Names in the log the scenes that the model leaves out, as many as fit a line.
static void log_scenes_left_out(const model *model) {
    if (model->file.scene_count < 2) return;
    char names[512] = "";
    for (uint32_t i = 0, used = 0; i < model->file.scene_count && used < sizeof names; i++) {
        if (i == model->file.scene) continue;
        const char *name = gltf_copy_text(&model->file, model->file.scenes[i].name);
        used += (uint32_t)snprintf(names + used, sizeof names - used, "%sscenes[%" PRIu32 "] \"%s\"",
                                   used ? ", " : "", i, name ? name : "");
    }
    core_api->log(COG_LOG_INFO, "\"%s\" is made of scenes[%" PRIu32 "], and leaves out %s", model->id,
                  model->file.scene, names);
}

// The entity of the character of a skeleton, root for that of the root that the loader adds.
static cog_entity get_character(const model *model, uint32_t skeleton, cog_entity root) {
    const uint32_t character = model->skeletons.items[skeleton].character;
    return character == GLTF_NONE ? root : model->places[character];
}

// Gives each character its skeleton.
static void record_skeletons(const model *model, cog_command_buffer buffer, cog_entity root) {
    for (uint32_t i = 0; i < model->skeletons.count; i++) {
        const cog_entity character = get_character(model, i, root);
        const cog_skeleton skeleton = {get_part_id(model, "skeleton", i).id};
        ecs_api->command_buffer_set_or_add(buffer, &character, 1, mesh_anim_api->skeleton_component(), &skeleton);
    }
}

// Records the entities at the places of the nodes that have one, below root where they are at the top.
static void record_places(model *model, cog_command_buffer buffer, cog_entity root) {
    const gltf_file *file = &model->file;
    for (uint32_t i = 0; i < file->tree_count; i++) {
        const uint32_t index = file->tree[i], above = file->nodes[index].parent;
        if (!model->has_place[index]) continue;
        const cog_entity parent = is_bone(model, index) ? get_character(model, get_joint_skeleton(model, index), root)
                                  : above == GLTF_NONE  ? root
                                                        : model->places[above];
        if (is_mesh_apart(model, index)) {
            loaded_components loaded;
            begin_place(model, parent, index, (shown_primitive){}, &loaded);
            model->places[index] = record_entity(buffer, &loaded, nullptr);
        } else model->places[index] = model->entities[index] = record_node(model, buffer, parent, index);
    }
}

static void create_prefab(model *model) {
    const gltf_file *file = &model->file;
    log_scenes_left_out(model);
    warn_of_skewed_nodes(model);
    find_places(model);
    model->entities = allocate(model, file->node_count * sizeof *model->entities);
    model->places = allocate(model, file->node_count * sizeof *model->places);
    const cog_command_buffer buffer = ecs_api->prefab_get_command_buffer();
    cog_entity root = {};
    if (file->top_count != 1) {
        loaded_components loaded;
        begin_loaded(&loaded, (cog_entity){}, unmoved, (shown_primitive){});
        root = record_entity(buffer, &loaded, nullptr);
    }
    record_places(model, buffer, root);
    // Siblings stand as they are recorded: the skinned meshes after what else is below their character, and the
    // primitives after the nodes' own children.
    for (uint32_t i = 0; i < file->tree_count; i++) {
        const uint32_t index = file->tree[i];
        if (is_mesh_apart(model, index))
            model->entities[index] =
                record_node(model, buffer, get_character(model, get_mesh_skeleton(model, index), root), index);
    }
    for (uint32_t i = 0; i < file->tree_count; i++) record_primitives(model, buffer, file->tree[i]);
    record_skeletons(model, buffer, root);
    record_properties(model, buffer);
    ecs_api->prefab_create(model->res, buffer, file->top_count == 1 ? model->places[file->tree[0]] : root);
}

// ---- loading

// The api that a model needs and the game did not register, or NULL.
static const char *find_missing_api(void) {
    return !cog_ecs_api_get() ? COG_ECS_API : !cog_scene_api_get() ? COG_SCENE_API : !cog_gfx_api_get() ? COG_GFX_API
                                                                                                      : nullptr;
}

// Ends one of the model's parts, or the wait for the images beside it. The last makes what is made of them all.
static void end_part(model *model) {
    if (__atomic_sub_fetch(&model->open_part_count, 1, __ATOMIC_ACQ_REL)) return;
    for (uint32_t i = 0; i < model->file.image_count; i++)
        if (model->images[i].path) check_image_file(model, i);
    create_skins(model);
    find_skin_scales(model);
    create_made_lods(model);
    create_mesh_lods(model);
    create_material_lods(model);
    log_lost_area(model);
    create_materials(model);
    create_prefab(model);
}

// The piece of the work of the part at index. One that fails the model never ends, so nothing more is made of it.
static void create_part(void *payload, cog_resource, uint32_t index) {
    model *model = payload;
    model_part *part = &model->parts[index];
    bool is_right = false;
    switch (part->kind) {
    case PRIMITIVE_PART: is_right = create_primitive_mesh(model, part); break;
    case LEVEL_PART: is_right = create_level_mesh(model, part); break;
    case IMAGE_PART: is_right = create_image(model, part->index); break;
    case SKIN_PART: is_right = read_skin(model, part->index); break;
    case CLIP_PART: is_right = gltf_create_motion(&model->clips, part->index); break;
    }
    if (is_right) end_part(model);
}

// The piece of the work of the packed view at index in the model's list. The last begins the parts, which lie in them.
static void unpack_view(void *payload, cog_resource res, uint32_t index) {
    model *model = payload;
    const uint32_t view = model->packed_views[index];
    if (!gltf_unpack_model_view(res, &model->file, view)) return;
    if (__atomic_sub_fetch(&model->open_view_count, 1, __ATOMIC_ACQ_REL)) return;
    core_api->resource_run(res, create_part, model, model->part_count);
}

// Lists the views packed by meshopt, and not unpacked yet, that the model's meshes, skins, images and motions lie in,
// and none that only what is not read does.
static void list_packed_views(model *model) {
    model->packed_views = allocate(model, model->file.view_count * sizeof *model->packed_views);
    for (uint32_t i = 0; i < model->file.view_count; i++) {
        const gltf_view *view = &model->file.views[i];
        if (view->packing != GLTF_NOT_PACKED && view->is_used && !view->unpacked)
            model->packed_views[model->open_view_count++] = i;
    }
}

static void add_part(model *model, model_part part) {
    model->parts[model->part_count++] = part;
}

// Lists the primitives of the mesh at index, and those that its levels have in their place.
static void list_mesh_parts(model *model, uint32_t mesh) {
    if (model->levels.is_left_out && model->levels.is_left_out[mesh]) return;
    const gltf_run levels = gltf_get_levels(&model->levels, mesh);
    for (uint32_t i = 0; i < model->file.meshes[mesh].primitive_count; i++) {
        if (!gltf_has_triangles(get_primitive(&model->file, mesh, i))) continue;
        add_part(model, (model_part){PRIMITIVE_PART, i, mesh});
        for (uint32_t level = 1; level <= levels.count; level++)
            if (gltf_get_level(&model->levels, mesh, level)->parts[i] != GLTF_NONE)
                add_part(model, (model_part){LEVEL_PART, i, mesh, level});
    }
}

// Lists the images inside the file, which the system decodes while the meshes are made, then the primitives, the skins
// and the clips.
static void list_parts(model *model) {
    const gltf_file *file = &model->file;
    size_t most_parts = (size_t)file->image_count + file->primitive_count + file->skin_count + file->clip_count;
    for (uint32_t mesh = 0; mesh < file->mesh_count; mesh++)
        most_parts += (size_t)gltf_get_levels(&model->levels, mesh).count * file->meshes[mesh].primitive_count;
    model->parts = allocate(model, most_parts * sizeof *model->parts);
    for (uint32_t i = 0; i < file->image_count; i++)
        if (file->images[i].slots && gltf_is_image_inside(&file->images[i]))
            add_part(model, (model_part){IMAGE_PART, i});
    for (uint32_t mesh = 0; mesh < file->mesh_count; mesh++) list_mesh_parts(model, mesh);
    for (uint32_t i = 0; model->skeletons.count && i < file->skin_count; i++)
        if (model->skeletons.skin_skeletons[i] != GLTF_NONE) add_part(model, (model_part){SKIN_PART, i});
    for (uint32_t i = 0; model->clips.motions && i < file->clip_count; i++)
        if (model->clips.motions[i].skeleton != GLTF_NONE) add_part(model, (model_part){CLIP_PART, i});
}

// Ends the wait once each image beside the model is made or has failed, and those that a shader of the game's own draws
// have decoded.
static void take_image_files(void *payload, cog_resource res, const bool *, uint32_t) {
    model *model = payload;
    const char *decoding = find_decoding_image(model);
    if (decoding) core_api->resources_wait(res, &decoding, 1, take_image_files, model);
    else end_part(model);
}

// Finds which images are inside the file and which beside it, and lists the paths of these. Gives how many they are.
static uint32_t find_images(model *model, const char **paths) {
    const uint32_t count = model->file.image_count;
    uint32_t path_count = 0;
    for (uint32_t i = 0; i < model->file.material_count; i++) {
        for (uint32_t slot = 0; has_trait_shader(model->given[i]) && slot < GLTF_SLOT_COUNT; slot++) {
            const uint32_t image = gltf_get_slot_image(&model->file, &model->file.materials[i], slot);
            if (image != GLTF_NONE) model->images[image].is_own = true;
        }
    }
    for (uint32_t i = 0; i < count; i++) {
        if (!model->file.images[i].slots) continue;
        if (gltf_is_image_inside(&model->file.images[i])) warn_of_mixed_use(model, i);
        else find_image_file(model, i);
        if (model->images[i].path) paths[path_count++] = model->images[i].path;
    }
    return path_count;
}

// Leaves out all of the file but its nodes' places, its skeletons and its clips: its meshes once the skeletons and the
// motions are found, since a character is above those too, and a clip of their targets is by them on its skeleton.
static void leave_out_body(model *model) {
    gltf_file *file = &model->file;
    file->mesh_count = file->primitive_count = file->material_count = file->image_count = file->skin_count = 0;
    for (uint32_t i = 0; i < file->node_count; i++) {
        gltf_node *node = &file->nodes[i];
        node->mesh = node->skin = node->light = node->camera = GLTF_NONE;
        node->extras = (cog_bytes){};
        if (model->skeletons.count) model->skeletons.mesh_skeletons[i] = GLTF_NONE;
    }
}

// Begins the pieces that the model is made in, once the textures that the materials draw are known, and waits for the
// images beside it, whose paths' resources are made as their files have been read.
static void create_parts(model *model) {
    if (!model->has_motions_alone) {
        warn_of_primitives(model);
        log_unread_extensions(model);
        warn_of_textures(model);
    }
    if (!gltf_find_artist_levels(&model->file, model->res, model->id, model->has_motions_alone, &model->levels)) return;
    gltf_log_unread_clips(&model->file, model->id);
    find_targets(model);
    if (!find_skeletons(model) || !create_skeletons(model)) return;
    find_motions(model);
    if (model->has_motions_alone) leave_out_body(model);
    place_levels(model);
    const uint32_t image_count = model->file.image_count;
    model->images = allocate(model, image_count * sizeof *model->images);
    const char **paths = allocate(model, image_count * sizeof *paths);
    const uint32_t path_count = find_images(model, paths);
    list_packed_views(model);
    list_parts(model);
    model->made_levels = allocate(model, model->file.primitive_count * sizeof *model->made_levels);
    model->vertex_memories =
        allocate(model, (core_api->job_get_worker_count() + (size_t)1) * sizeof *model->vertex_memories);
    model->open_part_count = model->part_count + 1;
    // A piece may run and end before resource_run returns, but the wait's one keeps the last from being it.
    const uint32_t view_count = model->open_view_count;
    if (view_count) core_api->resource_run(model->res, unpack_view, model, view_count);
    else core_api->resource_run(model->res, create_part, model, model->part_count);
    if (path_count) core_api->resources_wait(model->res, paths, path_count, take_image_files, model);
    else end_part(model);
}

// The id that the model waits for before it is made with what the traits give.
static const char *const *get_waited_id(const trait_material *given) {
    return given->trait->file ? &given->trait->file : &given->form.shader;
}

// Makes the model once the shaders that its traits' materials are on have compiled and the materials' files that they
// name are ready: one is made before that, so the one that is not is waited for again until then. One that failed fails
// the model.
static void take_trait_materials(void *payload, cog_resource res, const bool *, uint32_t) {
    model *model = payload;
    for (; model->waited; model->waited = model->waited->next) {
        trait_material *given = model->waited;
        switch (given->trait->file ? take_material_file(model, given) : scene_material_form_take_shader(&given->form)) {
        case COG_RESOURCE_PENDING:
            core_api->resources_wait(res, get_waited_id(given), 1, take_trait_materials, model);
            return;
        case COG_RESOURCE_FAILED: return;
        case COG_RESOURCE_READY: break;
        }
        if (given->trait->file) continue;
        scene_material_form_load_parts(&given->form);
        note_given(given);
    }
    choose_declared_textures(model);
    create_parts(model);
}

// Waits for the shaders and the files that the traits' materials need, where there are any, then makes the model.
static void create_model(model *model) {
    if (!model->has_motions_alone) choose_trait_materials(model);
    if (!model->trait_materials) {
        create_parts(model);
        return;
    }
    // scene embeds its shaders, and the sources that others include, at its first call for a material.
    scene_api->material_get("cog:materials/default");
    uint32_t count = 0;
    for (const trait_material *given = model->trait_materials; given; given = given->next) count++;
    const char **ids = allocate(model, count * sizeof *ids);
    uint32_t i = 0;
    for (const trait_material *given = model->trait_materials; given; given = given->next)
        ids[i++] = *get_waited_id(given);
    model->waited = model->trait_materials;
    core_api->resources_wait(model->res, ids, count, take_trait_materials, model);
}

// Gives the next buffer its bytes. False where they are too few, which fails the model.
static bool set_next_buffer(model *model, cog_bytes bytes) {
    if (gltf_set_buffer(&model->file, model->found_buffer_count, bytes)) {
        model->found_buffer_count++;
        return true;
    }
    core_api->resource_fail(model->res, "%s", model->file.problem);
    return false;
}

// Finds the bytes of the next buffer in the model's own file. False where they are not there, which fails the model.
static bool find_own_buffer(model *model) {
    const cog_json_string uri = model->file.buffers[model->found_buffer_count].uri;
    const cog_bytes bytes = uri.ptr ? gltf_decode_data_uri(&model->file, uri) : model->file.packed;
    if (bytes.ptr) return set_next_buffer(model, bytes);
    core_api->resource_fail(model->res,
                            uri.ptr ? "buffers[%" PRIu32 "]: its data is not in base64"
                                    : "buffers[%" PRIu32 "] has no uri, and nothing is packed in the file",
                            model->found_buffer_count);
    return false;
}

static void take_buffer_file(void *payload, cog_resource res, cog_file_state state, cog_bytes bytes);

// Starts reading the next buffer from the file its uri names. One that names none fails the model.
static void read_buffer_file(model *model) {
    const char *problem;
    model->path = gltf_make_path(&model->file, model->id, model->file.buffers[model->found_buffer_count].uri, &problem);
    if (model->path) fs_api->resource_read(model->res, model->path, take_buffer_file, model);
    else core_api->resource_fail(model->res, "buffers[%" PRIu32 "]: its uri %s", model->found_buffer_count, problem);
}

// Finds the buffers left, but for those that nothing reads, then makes the model. A file's bytes last until the work
// begun in its read's callback has ended, so each read begins the next, and all of them are there for the last.
static void find_buffers(model *model) {
    while (model->found_buffer_count < model->file.buffer_count) {
        const gltf_buffer *buffer = &model->file.buffers[model->found_buffer_count];
        if (!buffer->is_read) {
            model->found_buffer_count++;
            continue;
        }
        if (buffer->uri.ptr && !gltf_is_data_uri(buffer->uri)) {
            read_buffer_file(model);
            return;
        }
        if (!find_own_buffer(model)) return;
    }
    create_model(model);
}

static void take_buffer_file(void *payload, cog_resource res, cog_file_state state, cog_bytes bytes) {
    model *model = payload;
    if (state != COG_FILE_READY) {
        core_api->resource_fail(res, "buffers[%" PRIu32 "]: its file \"%s\" %s", model->found_buffer_count, model->path,
                                state == COG_FILE_NOT_FOUND ? "is not found" : "could not be read");
        return;
    }
    if (set_next_buffer(model, bytes)) find_buffers(model);
}

// ---- what a loaded model was made by

// Held while a kept one is read, and while one is freed, which a game's unload may do on another thread meanwhile.
static cog_mutex kept_lock;

static void free_kept_settings(void *object) {
    core_api->mutex_lock(&kept_lock);
    core_api->free(object);
    core_api->mutex_unlock(&kept_lock);
}

static const cog_resource_type kept_settings_type = {.name = "gltf_settings", .destroy = free_kept_settings};

// Has a model whose device was lost made again by the settings that made it, whatever the game has set since: there have
// to be as many levels, and glass as clear. They are kept with the model, under a sub-id, from when it first loads.
static void keep_settings(model *model) {
    const cog_resource res = core_api->resource_id(write_text(model, "%s#settings", model->id));
    if (model->is_reloaded) {
        bool is_lost;
        core_api->mutex_lock(&kept_lock);
        const cog_gltf_settings *kept = core_api->resource_awaited(res.id, &kept_settings_type, &is_lost);
        if (kept) model->settings = *kept;
        core_api->mutex_unlock(&kept_lock);
        if (kept) core_api->resource_keep(res.id, kept);
        return;
    }
    if (model->has_motions_alone) return; // nothing of it is lost with the device
    cog_gltf_settings *kept = core_api->alloc(sizeof *kept);
    *kept = model->settings;
    core_api->resource_put(res, &kept_settings_type, kept, COG_RESOURCE_READY, "cog_gltf_loader_register");
}

// ---- the loader

static void load_model(void *, cog_resource res, const char *, cog_bytes bytes, cog_bytes traits,
                       bool is_reloaded) {
    const char *missing = find_missing_api();
    if (missing) {
        core_api->resource_fail(res, "a model needs %s, which is not registered", missing);
        return;
    }
    model *model = core_api->resource_alloc(res, sizeof *model);
    model->res = res;
    model->id = core_api->resource_id_of(res.id); // the one given may not outlast this call
    model->is_reloaded = is_reloaded;
    model->settings = cog_gltf_loader_get_settings();
    if (!gltf_open(&model->file, bytes, (gltf_memory){.alloc = allocate, .payload = model}))
        core_api->resource_fail(res, "%s", model->file.problem);
    else if (read_traits(model, traits)) {
        if (model->has_motions_alone) gltf_note_clip_views_alone(&model->file);
        keep_settings(model);
        find_buffers(model);
    }
}

void cog_gltf_loader_register(void) {
    core_api->loader_register("*.gltf", COG_LOADER_READ_FILE | COG_LOADER_READ_TRAITS, load_model, nullptr);
    core_api->loader_register("*.glb", COG_LOADER_READ_FILE | COG_LOADER_READ_TRAITS, load_model, nullptr);
}
