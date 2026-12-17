// Texts (api.md, scene; architecture.md, Scene, Text): what each scene update derives from the cog_text components of
// its world, through scene's own buffer, and the legacy text nodes over them.
//
// A scene keeps one glyph mesh per cog_gfx_text its entities show, sorted by the text's handle, counting the entities
// holding it: made from the text's first whole layout, updated in place for each later one, and only then, an update
// looking at them only where some text has a new whole layout, glyphs were still coming or the device went, and made
// again in its handle after a device loss once the font's glyphs are all back, so its entities draw nothing until
// then and never part of a text. A text drawing nothing, such as " ", has a mesh of one empty triangle, so its handle
// stays. A text that failed, or went, keeps the mesh it drew, laid out no more. A glyph mesh no entity holds goes at
// the end of the update.
//
// A CHANGED query hands out the chunks whose cog_text was stamped since the last update. Each of their entities whose
// text has a glyph mesh gets it, the text material of the font unless its material is its own, one that is none of
// the materials scene keeps, and its cog_text_data, each only where it differs from what it has: its data written in
// place where it has some, stamping that column alone, else added through the buffer. A mesh the game set holds while
// the entity shows the same text and data. An entity whose text has no glyph mesh yet loses its mesh and waits: each
// update derives the entities waiting again once the glyph meshes are brought up to date. One whose text is 0, or
// failed or stale before it was ever whole, the stale one logged, loses what scene derived, as on the removal of its
// cog_text, which a REMOVED query finds: its cog_text_data, its glyph mesh and a material scene keeps, a material of
// its own staying.
//
// Scene keeps one text material per font, cog_scene_atlas_material's for the font's atlas: "cog:shaders/text", alpha
// blending, the atlas's texture and a sampler of its filter, which is nearest for a pixel font.
//
// A legacy text node owns a cog_gfx_text, laid out by the font it was given, and writes its entity's cog_text: the
// same font updates the text, and another takes a text of its own.

#include "core/core.h"
#include "ecs/ecs.h"
#include "gfx/gfx.h"
#include "scene/scene.h"
#include "cog.h"

#include <inttypes.h>
#include <math.h>
#include <string.h>

static const char call[] = "cog_scene_update";

// A corner of a glyph's quad: its position in the entity, its UV on its atlas's page, and the page, at the locations
// cog:shaders/text reads.
typedef struct glyph_vertex {
    float position[3];
    float uv[2];
    uint32_t page;
} glyph_vertex;

static const cog_mesh_layout glyph_layout = {
    .formats = {[0] = COG_GFX_VERTEX_FLOAT32X3, [2] = COG_GFX_VERTEX_FLOAT32X2, [7] = COG_GFX_VERTEX_UINT32}};

// The terms of the CHANGED query, in order.
enum { TEXT_TERM, MESH_TERM, MATERIAL_TERM, DATA_TERM };

static const cog_term changed_terms[] = {
    [TEXT_TERM] = {COG_TEXT, COG_TERM_READONLY | COG_TERM_CHANGED},
    [MESH_TERM] = {COG_MESH, COG_TERM_READONLY | COG_TERM_OPTIONAL},
    [MATERIAL_TERM] = {COG_MATERIAL, COG_TERM_READONLY | COG_TERM_OPTIONAL},
    [DATA_TERM] = {COG_TEXT_DATA, COG_TERM_READONLY | COG_TERM_OPTIONAL},
};

static const cog_term removed_terms[] = {{COG_TEXT, COG_TERM_REMOVED}};

// The glyph mesh of a text.
typedef struct glyph_mesh {
    cog_gfx_text text;
    cog_mesh mesh;       // 0 before the text's first whole layout
    cog_gfx_font font;   // the font of the layout built, 0 before
    uint64_t built;      // the generation of the layout built, 0 for none or after a device loss
    uint32_t holders;    // the entities holding it
    bool ended;          // its text failed or went: laid out no more
} glyph_mesh;

// The text an entity holds a glyph mesh of, by its index, with its generation, 0 for none.
typedef struct held {
    uint32_t generation;
    cog_gfx_text text;
} held;

struct cog_scene_texts {
    cog_world world;
    cog_query changed, removed;
    glyph_mesh *meshes; // sorted by their texts' handles
    uint32_t mesh_count, mesh_capacity;
    held *held; // by entity index
    uint32_t held_capacity;
    cog_scene_waiting waiting; // entities whose text has no glyph mesh yet
    uint64_t losses;           // the device losses seen
    uint64_t layouts;          // the texts' whole layouts seen, cog_gfx_text_layouts_made's count
    bool behind;               // a glyph mesh waits for the glyphs of a whole layout
};

static uint64_t meshes_built;

uint64_t cog_scene_text_meshes_built(void) {
    return meshes_built;
}

cog_scene_texts *cog_scene_texts_make(cog_world world) {
    cog_scene_texts *system = cog_alloc_zero(sizeof *system);
    system->world = world;
    system->changed = cog_query_create(world, changed_terms, sizeof changed_terms / sizeof *changed_terms);
    system->removed = cog_query_create(world, removed_terms, 1);
    cog_gfx_lost_since(&system->losses);
    return system;
}

void cog_scene_texts_free(cog_scene_texts *system) {
    cog_query_destroy(system->changed);
    cog_query_destroy(system->removed);
    for (uint32_t i = 0; i < system->mesh_count; i++) cog_mesh_destroy(system->meshes[i].mesh);
    cog_free(system->meshes);
    cog_free(system->held);
    cog_scene_waiting_free(&system->waiting);
    cog_free(system);
}

// Glyph meshes.

// The place of text's glyph mesh among system's, or where it would go.
static uint32_t place_of(const cog_scene_texts *system, cog_gfx_text text) {
    uint32_t low = 0, high = system->mesh_count;
    while (low < high) {
        uint32_t middle = low + (high - low) / 2;
        if (system->meshes[middle].text.id < text.id) low = middle + 1;
        else high = middle;
    }
    return low;
}

static glyph_mesh *find(cog_scene_texts *system, cog_gfx_text text) {
    uint32_t at = place_of(system, text);
    return at < system->mesh_count && system->meshes[at].text.id == text.id ? &system->meshes[at] : nullptr;
}

// Builds glyphs' mesh from layout, whole: made, updated in place, or made again in its handle after a device loss.
static void build(glyph_mesh *glyphs, const cog_gfx_text_layout *layout) {
    cog_arena *arena = cog_get_thread_arena();
    size_t start = cog_arena_mark(arena);
    // One empty triangle at least, for a text drawing nothing.
    glyph_vertex *vertices = COG_ARENA_ALLOC_ARRAY(arena, glyph_vertex, layout->count ? layout->count * 6 : 3);
    uint32_t vertex_count = 0;
    for (uint32_t i = 0; i < layout->count; i++) {
        const cog_gfx_text_glyph *glyph = &layout->glyphs[i];
        if (!glyph->sprite.id) continue;
        cog_gfx_sprite_info info = cog_gfx_sprite_get_info(glyph->sprite);
        cog_rect r = glyph->rect, uv = info.uv;
        // Counter-clockwise seen from +Z; the rect's +Y is up and the UV's down.
        float left = r.x, right = r.x + r.w, bottom = r.y, top = r.y + r.h;
        float u0 = uv.x, u1 = uv.x + uv.w, v_top = uv.y, v_bottom = uv.y + uv.h;
        glyph_vertex corners[4] = {
            {{left, bottom, 0}, {u0, v_bottom}, info.layer},
            {{right, bottom, 0}, {u1, v_bottom}, info.layer},
            {{right, top, 0}, {u1, v_top}, info.layer},
            {{left, top, 0}, {u0, v_top}, info.layer},
        };
        static const uint8_t triangles[] = {0, 1, 2, 0, 2, 3};
        for (int j = 0; j < 6; j++) vertices[vertex_count++] = corners[triangles[j]];
    }
    if (!vertex_count) {
        memset(vertices, 0, 3 * sizeof *vertices);
        vertex_count = 3;
    }
    cog_bytes bytes = {vertices, (size_t)vertex_count * sizeof *vertices};
    if (glyphs->mesh.id && !cog_scene_mesh_lost(glyphs->mesh)) {
        cog_mesh_update(glyphs->mesh, bytes, (cog_bytes){});
    } else {
        cog_resource res = glyphs->mesh.id ? (cog_resource){glyphs->mesh.id} : cog_new_resource_id();
        glyphs->mesh = cog_mesh_create(res, glyph_layout, bytes, (cog_bytes){});
    }
    cog_arena_reset_to(arena, start);
    meshes_built++;
    glyphs->built = layout->generation;
    glyphs->font = layout->font;
}

// Brings glyphs up to its text's last whole layout, where its glyphs are all there, noting in system a layout whose
// glyphs are not; a text that failed or went, the stale one logged, ends it.
static void refresh(cog_scene_texts *system, glyph_mesh *glyphs) {
    if (glyphs->ended) return;
    bool settled;
    const cog_gfx_text_layout *layout = cog_gfx_text_hold_layout(glyphs->text, call, &settled);
    uint32_t from = 0;
    if (!layout && settled) glyphs->ended = true;
    else if (layout && layout->generation != glyphs->built) {
        if (cog_gfx_text_layout_pending(layout, &from)) system->behind = true;
        else build(glyphs, layout);
    }
    cog_gfx_text_layout_drop(layout);
}

// text's glyph mesh, made where system has none, and brought up to its last whole layout.
static glyph_mesh *mesh_for(cog_scene_texts *system, cog_gfx_text text) {
    glyph_mesh *glyphs = find(system, text);
    if (glyphs) return glyphs;
    uint32_t at = place_of(system, text);
    if (system->mesh_count == system->mesh_capacity) {
        system->mesh_capacity = system->mesh_capacity ? system->mesh_capacity * 2 : 16;
        system->meshes = cog_realloc(system->meshes, system->mesh_capacity * sizeof *system->meshes);
    }
    memmove(&system->meshes[at + 1], &system->meshes[at], (system->mesh_count++ - at) * sizeof *system->meshes);
    glyphs = &system->meshes[at];
    *glyphs = (glyph_mesh){.text = text};
    refresh(system, glyphs);
    return glyphs;
}

// Lets go of the glyph meshes no entity holds.
static void sweep(cog_scene_texts *system) {
    uint32_t kept = 0;
    for (uint32_t i = 0; i < system->mesh_count; i++) {
        if (system->meshes[i].holders) system->meshes[kept++] = system->meshes[i];
        else cog_mesh_destroy(system->meshes[i].mesh);
    }
    system->mesh_count = kept;
}

// The text entity holds a glyph mesh of, 0 for none.
static cog_gfx_text held_by(const cog_scene_texts *system, cog_entity entity) {
    const held *holding = entity.index < system->held_capacity ? &system->held[entity.index] : nullptr;
    return holding && holding->generation == entity.generation ? holding->text : (cog_gfx_text){};
}

// Makes entity hold text's glyph mesh, 0 for none, letting go of the one it held: whether it held another.
static bool hold(cog_scene_texts *system, cog_entity entity, cog_gfx_text text) {
    cog_gfx_text was = held_by(system, entity);
    if (was.id == text.id) return false;
    glyph_mesh *glyphs = was.id ? find(system, was) : nullptr;
    if (glyphs) glyphs->holders--;
    if (entity.index >= system->held_capacity) {
        uint32_t capacity = system->held_capacity ? system->held_capacity : 64;
        while (capacity <= entity.index) capacity *= 2;
        system->held = cog_realloc(system->held, capacity * sizeof *system->held);
        memset(system->held + system->held_capacity, 0, (capacity - system->held_capacity) * sizeof *system->held);
        system->held_capacity = capacity;
    }
    glyphs = text.id ? find(system, text) : nullptr;
    if (glyphs) glyphs->holders++;
    system->held[entity.index] = text.id ? (held){entity.generation, text} : (held){};
    return true;
}

// Entities.

// What an entity has of what scene derives for its text, each NULL where it lacks it.
typedef struct derived {
    const cog_mesh *mesh;
    const cog_material *material;
    const cog_text_data *data;
} derived;

static derived derived_of(cog_world world, cog_entity entity) {
    return (derived){cog_entity_read(world, entity, COG_MESH), cog_entity_read(world, entity, COG_MATERIAL),
                     cog_entity_read(world, entity, COG_TEXT_DATA)};
}

// "cog:shaders/text": embedded, so loaded for good.
static cog_gfx_shader text_shader(void) {
    static cog_gfx_shader shader;
    if (!shader.id) shader = cog_gfx_shader_get("cog:shaders/text");
    return shader;
}

// Records into buffer the removal of what scene derived for entity's text, of what it has, letting go of the glyph mesh
// it held: true where it recorded any.
static bool strip(cog_scene_texts *system, cog_command_buffer buffer, cog_entity entity, derived has) {
    glyph_mesh *glyphs = find(system, held_by(system, entity));
    hold(system, entity, (cog_gfx_text){});
    bool any = false;
    if (has.data) cog_command_buffer_remove(buffer, &entity, 1, COG_TEXT_DATA), any = true;
    if (has.mesh && glyphs && has.mesh->id == glyphs->mesh.id)
        cog_command_buffer_remove(buffer, &entity, 1, COG_MESH), any = true;
    if (has.material && cog_scene_material_kept(*has.material))
        cog_command_buffer_remove(buffer, &entity, 1, COG_MATERIAL), any = true;
    return any;
}

// The CogText of text drawn in font: its colours made linear, and its outline clamped to the font's max_outline, which
// only an SDF font has.
static cog_text_data data_of(const cog_text *text, cog_gfx_font font) {
    cog_gfx_font_face how = cog_gfx_font_get_face(font);
    float max_outline = how.rendering == COG_GFX_FONT_SDF && how.raster_size ? how.spread / how.raster_size : 0;
    cog_color c = text->color, o = text->outline_color;
    return (cog_text_data){
        .color = {cog_scene_linear(c.r), cog_scene_linear(c.g), cog_scene_linear(c.b), c.a / 255.0f},
        .outline_color = {cog_scene_linear(o.r), cog_scene_linear(o.g), cog_scene_linear(o.b), o.a / 255.0f},
        // A negative width, or not a number, is none.
        .outline_width = fminf(fmaxf(text->outline_width, 0), max_outline),
        .max_outline = max_outline,
        .rendering = how.rendering,
    };
}

// Records into buffer what entity of world, carrying text and has, needs to draw it, but for its cog_text_data's new
// value where it has one, written in place with cog_entity_write, which stamps that column of its chunk alone: true
// where it recorded any. *waits says whether its text has no glyph mesh yet.
static bool derive(cog_scene_texts *system, cog_command_buffer buffer, cog_entity entity, const cog_text *text,
                   derived has, bool *waits) {
    *waits = false;
    glyph_mesh *glyphs = text->text.id ? mesh_for(system, text->text) : nullptr;
    if (!glyphs || (glyphs->ended && !glyphs->mesh.id)) return strip(system, buffer, entity, has);
    bool moved = hold(system, entity, text->text);
    if (!glyphs->mesh.id) {
        *waits = true;
        if (!has.mesh) return false;
        cog_command_buffer_remove(buffer, &entity, 1, COG_MESH);
        return true;
    }
    bool any = false;
    cog_text_data data = data_of(text, glyphs->font);
    bool same = has.data && !memcmp(has.data, &data, sizeof data);
    if (!same && has.data) {
        *(cog_text_data *)cog_entity_write(system->world, entity, COG_TEXT_DATA) = data;
    } else if (!same) {
        cog_command_buffer_add(buffer, &entity, 1, COG_TEXT_DATA, &data);
        any = true;
    }
    if (!has.mesh || ((moved || !same) && has.mesh->id != glyphs->mesh.id)) {
        cog_command_buffer_set_or_add(buffer, &entity, 1, COG_MESH, &glyphs->mesh);
        any = true;
    }
    if (!has.material || !has.material->id || cog_scene_material_kept(*has.material)) {
        cog_material material = cog_scene_atlas_material(cog_gfx_font_get_atlas(glyphs->font), text_shader(), 0, call);
        if (!has.material || has.material->id != material.id) {
            cog_command_buffer_set_or_add(buffer, &entity, 1, COG_MATERIAL, &material);
            any = true;
        }
    }
    return any;
}

void cog_scene_texts_update(cog_scene_texts *system, cog_command_buffer buffer) {
    ecs_world *world = ecs_world_use(system->world, call);
    if (!world) return;
    bool recorded = false;
    uint32_t count;
    const cog_chunk *chunks = cog_query_chunks(system->removed, &count);
    for (uint32_t i = 0; i < count; i++)
        for (uint32_t row = 0; row < chunks[i].count; row++) {
            cog_entity entity = ecs_chunk_ids(chunks[i].base)[row];
            // A destroyed entity only lets go of its glyph mesh, and one given cog_text again since keeps what it has.
            if (!ecs_entity_record(world, entity)) hold(system, entity, (cog_gfx_text){});
            else if (!cog_entity_read(system->world, entity, COG_TEXT))
                recorded |= strip(system, buffer, entity, derived_of(system->world, entity));
        }
    chunks = cog_query_chunks(system->changed, &count);
    for (uint32_t i = 0; i < count; i++) {
        const cog_chunk *chunk = &chunks[i];
        const cog_text *texts = cog_chunk_column(chunk, TEXT_TERM);
        const cog_mesh *meshes = cog_chunk_column(chunk, MESH_TERM);
        const cog_material *materials = cog_chunk_column(chunk, MATERIAL_TERM);
        const cog_text_data *data = cog_chunk_column(chunk, DATA_TERM);
        for (uint32_t row = 0; row < chunk->count; row++) {
            cog_entity entity = ecs_chunk_ids(chunk->base)[row];
            derived has = {meshes ? &meshes[row] : nullptr, materials ? &materials[row] : nullptr,
                           data ? &data[row] : nullptr};
            bool waits;
            recorded |= derive(system, buffer, entity, &texts[row], has, &waits);
            if (waits) cog_scene_waiting_add(&system->waiting, world->next_index, entity);
        }
    }
    // The glyph meshes held, brought up to their texts' layouts, those lost with the device made again: only where a
    // text has a new whole layout, one's glyphs were not all there, or the device went, so a still frame takes no lock.
    sweep(system);
    bool lost = cog_gfx_lost_since(&system->losses);
    uint64_t layouts = cog_gfx_text_layouts_made();
    if (lost || system->behind || layouts != system->layouts) {
        system->layouts = layouts;
        system->behind = false;
        for (uint32_t i = 0; i < system->mesh_count; i++) {
            glyph_mesh *glyphs = &system->meshes[i];
            if (lost && glyphs->mesh.id && cog_scene_mesh_lost(glyphs->mesh)) glyphs->built = 0;
            refresh(system, glyphs);
        }
    }
    // The entities waiting, those of changed chunks among them, derived again, and listed again where they still wait.
    uint32_t waiting = cog_scene_waiting_take(&system->waiting);
    for (uint32_t i = 0; i < waiting; i++) {
        cog_entity entity = system->waiting.entities[i];
        const cog_text *text = cog_entity_read(system->world, entity, COG_TEXT);
        bool waits;
        if (!text) continue;
        recorded |= derive(system, buffer, entity, text, derived_of(system->world, entity), &waits);
        if (waits) cog_scene_waiting_add(&system->waiting, world->next_index, entity);
    }
    if (recorded) ecs_command_buffer_apply(buffer, call);
}

// Legacy text nodes.

void cog_scene_text_release(void *mesh_record) {
    cog_scene_node_mesh *record = mesh_record;
    cog_gfx_text_destroy(record->text);
    *record = (cog_scene_node_mesh){};
}

// font's state: READY to lay out with, PENDING while its id still loads, and FAILED for one that failed, and for a
// stale font, failing call.
static cog_resource_state font_state(cog_gfx_font font, const char *call) {
    cog_resource_state state;
    cog_resource_object(font.id, &cog_gfx_font_resource, call, &state, nullptr);
    return state;
}

void cog_legacy_node_set_text(cog_legacy_node node, cog_gfx_font font, const char *text, const cog_gfx_text_style *style) {
    static const char call[] = "cog_legacy_node_set_text";
    if (!font.id || !cog_scene_node_usable(node, call)) return;
    if (!text || !style) {
        cog_fail_at_call(call, "%s is NULL", !text ? "text" : "style");
        return;
    }
    // A stale or failed font changes nothing; one whose id still loads is laid out once it is ready.
    if (font_state(font, call) == COG_RESOURCE_FAILED) return;
    cog_scene_attach(node, COG_SCENE_MESH, call);
    cog_scene_node_mesh *record = cog_scene_get_record(node, COG_SCENE_MESH, call);
    // The same font lays the text out again, which the same text and style leave as it is; another font takes a text
    // of its own.
    if (record->text.id && record->font.id == font.id) {
        cog_gfx_text_update(record->text, text, style);
        return;
    }
    cog_gfx_text_destroy(record->text);
    record->text = cog_gfx_text_create(cog_new_resource_id(), font, text, style);
    record->font = font;
    const cog_text *was = cog_scene_node_get(node, COG_TEXT, call);
    cog_text value = was ? *was : (cog_text){.color = {255, 255, 255, 255}};
    value.text = record->text;
    cog_scene_node_write(node, COG_TEXT, &value, call);
}

// node's cog_text, NULL for 0 silently, and, failing call, for a node that cannot be used or has no text.
static const cog_text *text_of(cog_legacy_node node, const char *call) {
    if (!cog_scene_node_usable(node, call)) return nullptr;
    const cog_text *text = cog_scene_node_get(node, COG_TEXT, call);
    if (!text) cog_fail_at_call(call, "node 0x%016" PRIx64 " has no text", node.id);
    return text;
}

void cog_legacy_node_set_text_color(cog_legacy_node node, cog_color color) {
    const cog_text *text = text_of(node, __func__);
    if (!text) return;
    cog_text value = *text;
    value.color = color;
    cog_scene_node_write(node, COG_TEXT, &value, __func__);
}

void cog_legacy_node_set_text_outline(cog_legacy_node node, cog_color color, float width) {
    const cog_text *text = text_of(node, __func__);
    if (!text) return;
    cog_text value = *text;
    value.outline_color = color;
    value.outline_width = width;
    cog_scene_node_write(node, COG_TEXT, &value, __func__);
}

void cog_scene_text_end(cog_legacy_node node, const char *call) {
    cog_scene_node_mesh *record = cog_scene_get_record(node, COG_SCENE_MESH, call);
    if (!record || !record->text.id) return;
    cog_scene_text_release(record);
    cog_scene_node_write(node, COG_TEXT, nullptr, call);
}
