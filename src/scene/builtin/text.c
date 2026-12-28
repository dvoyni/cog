// Texts (api.md, scene; architecture.md, Scene, Text): what each scene update derives from the cog_text components of
// its world, through scene's own buffer.
//
// A scene keeps one glyph mesh per cog_gfx_text its entities show, sorted by the text's handle, counting the entities
// holding it: made from the text's first whole layout, updated in place for each later one, and only then, an update
// looking at them only where some text has a new whole layout, glyphs were still coming or the device went, and built
// again after a device loss once the font's glyphs are all back, so its entities draw nothing until then and never
// part of a text. Its quads are a run of the scene's one glyph buffer (glyphs.c), of which the frame's first draw
// uploads what updates wrote, so texts laid out again make no buffer, however many. An icon is a quad of it too, its
// page marked as its icons' atlas's, that of the text's first icon, or the white sprite's for a text with none. A text
// drawing nothing, such as " ", has a mesh of one empty quad, so its handle stays. A text that failed, or went, keeps
// the mesh it drew, laid out no more. A glyph mesh no entity holds goes at the end of the update.
//
// A CHANGED query hands out the chunks whose cog_text was stamped since the last update. Each of their entities whose
// text has a glyph mesh gets it, scene's text material unless its material is its own, one that is none of the
// materials scene keeps, its cog_text_data and the scene_atlas of its glyph mesh's font's atlas and its icons', which
// render binds in group 3 for its batch, each only where it differs from what it has: its data written in place where
// it has some, stamping that column alone, else added through the buffer. A mesh the game set holds while the entity
// shows the same text and data. An entity whose text has no glyph mesh yet loses its mesh and waits: each update
// derives the entities waiting again once the glyph meshes are brought up to date, and with them those showing a text
// whose new layout takes its icons from another atlas. One whose text is 0, or failed or stale before it was ever
// whole, the stale one logged, loses what scene derived, as on the removal of its cog_text, which a REMOVED query
// finds: its cog_text_data, its glyph mesh, a material scene keeps, a material of its own staying, and its
// scene_atlas.
//
// Scene keeps one text material, scene_kept_material's for "cog:shaders/text", serving every font.

#include "gfx/api.h"
#include "scene/builtin/scene.h"
#include "cog.h"
#include "core/api.h"

#include <inttypes.h>
#include <math.h>
#include <string.h>

static const char call[] = "scene_api->update";

// cog:wgsl/text's COG_TEXT_ICON.
constexpr uint32_t icon_page = 0x80000000u;

// A scene_glyph_corner's: its position's z, which it lacks, reads as 0.
static const cog_mesh_layout glyph_layout = {
    .formats = {[0] = COG_GFX_VERTEX_FLOAT32X2, [2] = COG_GFX_VERTEX_FLOAT32X2, [7] = COG_GFX_VERTEX_UINT32}};

// The terms of the CHANGED query, in order.
enum { TEXT_TERM, MESH_TERM, MATERIAL_TERM, DATA_TERM, ATLAS_TERM };

// The glyph mesh of a text.
typedef struct glyph_mesh {
    cog_gfx_text text;
    cog_mesh mesh;       // 0 before the text's first whole layout
    scene_run quads;     // its place among the scene's glyphs
    uint32_t count;      // the quads of quads it draws
    cog_box bounds;      // theirs
    cog_gfx_font font;   // the font of the layout built, 0 before
    scene_atlas icons;   // the atlas of its icons, the white sprite's where it has none
    uint64_t built;      // the generation of the layout built, 0 for none or after a device loss
    uint32_t holders;    // the entities holding it
    bool ended;          // its text failed or went: laid out no more
    bool icons_moved;    // the update's refresh gave it another icons' atlas, so the entities holding it need it too
} glyph_mesh;

// The text an entity holds a glyph mesh of, by its index, with its generation, 0 for none.
typedef struct held {
    uint32_t generation;
    cog_gfx_text text;
} held;

struct scene_texts {
    cog_world world;
    cog_query changed, removed;
    glyph_mesh *meshes; // sorted by their texts' handles
    uint32_t mesh_count, mesh_capacity;
    held *held; // by entity index
    uint32_t held_capacity;
    scene_glyphs *glyphs;
    scene_waiting waiting;     // entities whose text has no glyph mesh yet, or whose icons moved to another atlas
    uint64_t losses;           // the device losses seen
    uint64_t layouts;          // the texts' whole layouts seen, cog_gfx_text_layouts_made's count
    bool behind;               // a glyph mesh waits for the glyphs of a whole layout, or for a device loss's
};

static uint64_t meshes_built;

uint64_t scene_text_meshes_built(void) {
    return meshes_built;
}

scene_texts *scene_texts_make(cog_world world) {
    const cog_term changed_terms[] = {
        [TEXT_TERM] = {scene_components.text, COG_TERM_READONLY | COG_TERM_CHANGED},
        [MESH_TERM] = {scene_components.mesh, COG_TERM_READONLY | COG_TERM_OPTIONAL},
        [MATERIAL_TERM] = {scene_components.material, COG_TERM_READONLY | COG_TERM_OPTIONAL},
        [DATA_TERM] = {scene_components.text_data, COG_TERM_READONLY | COG_TERM_OPTIONAL},
        [ATLAS_TERM] = {scene_components.atlas, COG_TERM_READONLY | COG_TERM_OPTIONAL},
    };

    const cog_term removed_terms[] = {{scene_components.text, COG_TERM_REMOVED}};

    scene_texts *system = core_api->alloc_zero(sizeof *system);
    system->world = world;
    system->changed = ecs_api->query_create(world, changed_terms, sizeof changed_terms / sizeof *changed_terms);
    system->removed = ecs_api->query_create(world, removed_terms, 1);
    system->glyphs = scene_glyphs_make();
    gfx_api->lost_since(&system->losses);
    return system;
}

void scene_texts_free(scene_texts *system) {
    scene_query_destroy(system->world, system->changed);
    scene_query_destroy(system->world, system->removed);
    for (uint32_t i = 0; i < system->mesh_count; i++) scene_mesh_destroy(system->meshes[i].mesh);
    scene_glyphs_free(system->glyphs);
    core_api->free(system->meshes);
    core_api->free(system->held);
    scene_waiting_free(&system->waiting);
    core_api->free(system);
}

// Glyph meshes.

// The place of text's glyph mesh among system's, or where it would go.
static uint32_t place_of(const scene_texts *system, cog_gfx_text text) {
    uint32_t low = 0, high = system->mesh_count;
    while (low < high) {
        uint32_t middle = low + (high - low) / 2;
        if (system->meshes[middle].text.id < text.id) low = middle + 1;
        else high = middle;
    }
    return low;
}

static glyph_mesh *find(const scene_texts *system, cog_gfx_text text) {
    uint32_t at = place_of(system, text);
    return at < system->mesh_count && system->meshes[at].text.id == text.id ? &system->meshes[at] : nullptr;
}

// The atlas of "cog:sprites/white", bound as the icons' for a text with none: embedded, so there for good.
static scene_atlas white_atlas_get(void) {
    static scene_atlas atlas;
    if (!atlas.texture.id)
        atlas = scene_atlas_of(gfx_api->sprite_get_info(gfx_api->sprite_get("cog:sprites/white")).atlas, call);
    return atlas;
}

// Places glyphs' mesh where its quads are, or nowhere where a device loss took them.
static void place(const scene_texts *system, const glyph_mesh *glyphs) {
    scene_mesh_part part = {};
    if (glyphs->built) part = scene_glyphs_part(system->glyphs, glyphs->quads.start, glyphs->count);
    scene_mesh_place(glyphs->mesh, part, glyphs->bounds);
}

// Builds glyphs' mesh from layout, whole, its quads written among system's glyphs, for the next sync to upload.
static void build(scene_texts *system, glyph_mesh *glyphs, const cog_gfx_text_layout *layout) {
    // One quad at least, empty for a text drawing nothing.
    scene_glyph_quad *quads = scene_glyphs_reserve(system->glyphs, &glyphs->quads, layout->count ? layout->count : 1);
    uint32_t count = 0;
    cog_vec2 min = {INFINITY, INFINITY}, max = {-INFINITY, -INFINITY};
    cog_gfx_atlas letters = gfx_api->font_get_atlas(layout->font), icons = {};
    for (uint32_t i = 0; i < layout->count; i++) {
        const cog_gfx_text_glyph *glyph = &layout->glyphs[i];
        // A space.
        if (!glyph->sprite.id) continue;
        cog_rect r = glyph->rect, uv = layout->glyph_places[i].uv;
        uint32_t page = layout->glyph_places[i].layer;
        // An icon, or a letter whose place the layout does not hold, or of a font gone since, with its atlas.
        if (!uv.w || !letters.id) {
            cog_gfx_sprite_info info;
            cog_resource_state state;
            // One that failed, or went since it was laid out.
            if (!scene_sprite_get_placement(glyph->sprite, nullptr, &info, &state)) continue;
            bool is_icon = info.atlas.id != letters.id;
            if (is_icon && !icons.id) icons = info.atlas;
            // One whose atlas was not yet known to be another than the first's when it was laid out.
            if (is_icon && info.atlas.id != icons.id) continue;
            uv = info.uv;
            page = info.layer | (is_icon ? icon_page : 0);
        }
        // Counter-clockwise seen from +Z; the rect's +Y is up and the UV's down.
        float left = r.x, right = r.x + r.w, bottom = r.y, top = r.y + r.h;
        float u0 = uv.x, u1 = uv.x + uv.w, v_top = uv.y, v_bottom = uv.y + uv.h;
        quads[count++] = (scene_glyph_quad){{
            {{left, bottom}, {u0, v_bottom}, page},
            {{right, bottom}, {u1, v_bottom}, page},
            {{right, top}, {u1, v_top}, page},
            {{left, top}, {u0, v_top}, page},
        }};
        min = (cog_vec2){fminf(min.x, left), fminf(min.y, bottom)};
        max = (cog_vec2){fmaxf(max.x, right), fmaxf(max.y, top)};
    }
    if (!count) quads[count++] = (scene_glyph_quad){};
    scene_glyphs_mark(system->glyphs, glyphs->quads.start, count);
    bool drawn = min.x <= max.x && min.y <= max.y;
    glyphs->count = count;
    glyphs->bounds = drawn ? (cog_box){{min.x, min.y, 0}, {max.x, max.y, 0}} : (cog_box){};
    glyphs->built = layout->generation;
    glyphs->font = layout->font;
    glyphs->icons = icons.id ? scene_atlas_of(icons, call) : white_atlas_get();
    if (!glyphs->mesh.id) glyphs->mesh = scene_mesh_create_placed(glyph_layout, call);
    place(system, glyphs);
    meshes_built++;
}

// Brings glyphs up to its text's last whole layout, where its glyphs are all there, noting in system a layout whose
// glyphs are not; a text that failed or went, the stale one logged, ends it.
static void refresh(scene_texts *system, glyph_mesh *glyphs) {
    if (glyphs->ended) return;
    bool settled;
    const cog_gfx_text_layout *layout = gfx_api->text_hold_layout(glyphs->text, call, &settled);
    if (!layout && settled) glyphs->ended = true;
    else if (layout && layout->generation != glyphs->built) {
        if (gfx_api->text_layout_pending(layout)) system->behind = true;
        else build(system, glyphs, layout);
    }
    gfx_api->text_layout_drop(layout);
}

// text's glyph mesh, made where system has none, and brought up to its last whole layout.
static glyph_mesh *mesh_for(scene_texts *system, cog_gfx_text text) {
    glyph_mesh *glyphs = find(system, text);
    if (glyphs) return glyphs;
    uint32_t at = place_of(system, text);
    if (system->mesh_count == system->mesh_capacity) {
        system->mesh_capacity = system->mesh_capacity ? system->mesh_capacity * 2 : 16;
        system->meshes = core_api->realloc(system->meshes, system->mesh_capacity * sizeof *system->meshes);
    }
    memmove(&system->meshes[at + 1], &system->meshes[at], (system->mesh_count++ - at) * sizeof *system->meshes);
    glyphs = &system->meshes[at];
    *glyphs = (glyph_mesh){.text = text};
    refresh(system, glyphs);
    return glyphs;
}

// Lets go of the glyph meshes no entity holds.
static void sweep(scene_texts *system) {
    uint32_t kept = 0;
    for (uint32_t i = 0; i < system->mesh_count; i++) {
        glyph_mesh *glyphs = &system->meshes[i];
        if (glyphs->holders) {
            system->meshes[kept++] = *glyphs;
            continue;
        }
        scene_mesh_destroy(glyphs->mesh);
        scene_glyphs_give_back(system->glyphs, &glyphs->quads);
    }
    system->mesh_count = kept;
}

// After a device loss, by whichever of an update and a sync sees it first: every glyph mesh draws nothing until its
// text's glyphs are back in their atlas, when an update builds it again.
static void lose(scene_texts *system) {
    if (!gfx_api->lost_since(&system->losses)) return;
    scene_glyphs_lose(system->glyphs);
    for (uint32_t i = 0; i < system->mesh_count; i++) {
        glyph_mesh *glyphs = &system->meshes[i];
        glyphs->built = 0;
        if (glyphs->mesh.id) place(system, glyphs);
    }
    system->behind = true;
}

void scene_texts_upload(scene_texts *system) {
    lose(system);
    if (!scene_glyphs_sync(system->glyphs)) return;
    for (uint32_t i = 0; i < system->mesh_count; i++)
        if (system->meshes[i].built) place(system, &system->meshes[i]);
}

// The text entity holds a glyph mesh of, 0 for none.
static cog_gfx_text held_by(const scene_texts *system, cog_entity entity) {
    const held *holding = entity.index < system->held_capacity ? &system->held[entity.index] : nullptr;
    return holding && holding->generation == entity.generation ? holding->text : (cog_gfx_text){};
}

bool scene_texts_is_mesh_given(const scene_texts *system, cog_entity entity, cog_mesh mesh) {
    const glyph_mesh *glyphs = find(system, held_by(system, entity));
    return glyphs && glyphs->mesh.id == mesh.id;
}

// Makes entity hold text's glyph mesh, 0 for none, letting go of the one it held: whether it held another.
static bool hold(scene_texts *system, cog_entity entity, cog_gfx_text text) {
    cog_gfx_text was = held_by(system, entity);
    if (was.id == text.id) return false;
    glyph_mesh *glyphs = was.id ? find(system, was) : nullptr;
    if (glyphs) glyphs->holders--;
    if (entity.index >= system->held_capacity) {
        uint32_t capacity = system->held_capacity ? system->held_capacity : 64;
        while (capacity <= entity.index) capacity *= 2;
        system->held = core_api->realloc(system->held, capacity * sizeof *system->held);
        memset(system->held + system->held_capacity, 0, (capacity - system->held_capacity) * sizeof *system->held);
        system->held_capacity = capacity;
    }
    glyphs = text.id ? find(system, text) : nullptr;
    if (glyphs) glyphs->holders++;
    system->held[entity.index] = text.id ? (held){entity.generation, text} : (held){};
    return true;
}

// Lists the entities holding a glyph mesh whose icons moved to another atlas among those waiting, to be derived again.
static void await_holders(scene_texts *system, uint32_t index_count) {
    for (uint32_t i = 0; i < system->held_capacity; i++) {
        const held *holding = &system->held[i];
        const glyph_mesh *glyphs = holding->generation ? find(system, holding->text) : nullptr;
        if (glyphs && glyphs->icons_moved)
            scene_waiting_add(&system->waiting, index_count, (cog_entity){i, holding->generation});
    }
}

// Entities.

// What an entity has of what scene derives for its text, each NULL where it lacks it.
typedef struct derived {
    const cog_mesh *mesh;
    const cog_material *material;
    const cog_text_data *data;
    const scene_atlas *atlas;
} derived;

static derived derived_of(cog_world world, cog_entity entity) {
    return (derived){ecs_api->entity_read(world, entity, scene_components.mesh),
                     ecs_api->entity_read(world, entity, scene_components.material),
                     ecs_api->entity_read(world, entity, scene_components.text_data),
                     ecs_api->entity_read(world, entity, scene_components.atlas)};
}

// "cog:shaders/text": embedded, so loaded for good.
static cog_gfx_shader text_shader(void) {
    static cog_gfx_shader shader;
    if (!shader.id) shader = gfx_api->shader_get("cog:shaders/text");
    return shader;
}

// Records into buffer the removal of what scene derived for entity's text, of what it has, letting go of the glyph mesh
// it held: true where it recorded any.
static bool strip(scene_texts *system, cog_command_buffer buffer, cog_entity entity, derived has) {
    bool has_given_mesh = has.mesh && scene_texts_is_mesh_given(system, entity, *has.mesh);
    hold(system, entity, (cog_gfx_text){});
    bool any = false;
    if (has.data) ecs_api->command_buffer_remove(buffer, &entity, 1, scene_components.text_data), any = true;
    if (has_given_mesh)
        ecs_api->command_buffer_remove(buffer, &entity, 1, scene_components.mesh), any = true;
    if (has.material && scene_material_kept(*has.material))
        ecs_api->command_buffer_remove(buffer, &entity, 1, scene_components.material), any = true;
    if (has.atlas) ecs_api->command_buffer_remove(buffer, &entity, 1, scene_components.atlas), any = true;
    return any;
}

// The CogText of text drawn in font: its colours made linear, and its outline clamped to the font's max_outline, which
// only an SDF font has.
static cog_text_data data_of(const cog_text *text, cog_gfx_font font) {
    cog_gfx_font_face how = cog_gfx_font_raster(
        core_api->resource_object(font.id, gfx_resource_type_get(COG_GFX_RESOURCE_FONT), call, nullptr, nullptr));
    float max_outline = how.rendering == COG_GFX_FONT_SDF && how.raster_size ? how.spread / how.raster_size : 0;
    cog_color c = text->color, o = text->outline_color;
    return (cog_text_data){
        .color = {scene_linear(c.r), scene_linear(c.g), scene_linear(c.b), c.a / 255.0f},
        .outline_color = {scene_linear(o.r), scene_linear(o.g), scene_linear(o.b), o.a / 255.0f},
        // A negative width, or not a number, is none.
        .outline_width = fminf(fmaxf(text->outline_width, 0), max_outline),
        .max_outline = max_outline,
        .rendering = how.rendering,
    };
}

// Records into buffer what entity of world, carrying text and has, needs to draw it, but for its cog_text_data's new
// value where it has one, written in place with ecs_api->entity_write, which stamps that column of its chunk alone:
// true where it recorded any. *waits says whether its text has no glyph mesh yet.
static bool derive(scene_texts *system, cog_command_buffer buffer, cog_entity entity, const cog_text *text,
                   derived has, bool *waits) {
    *waits = false;
    glyph_mesh *glyphs = text->text.id ? mesh_for(system, text->text) : nullptr;
    if (!glyphs || (glyphs->ended && !glyphs->mesh.id)) return strip(system, buffer, entity, has);
    bool moved = hold(system, entity, text->text);
    if (!glyphs->mesh.id) {
        *waits = true;
        if (!has.mesh) return false;
        ecs_api->command_buffer_remove(buffer, &entity, 1, scene_components.mesh);
        return true;
    }
    bool any = false;
    cog_text_data data = data_of(text, glyphs->font);
    bool same = has.data && !memcmp(has.data, &data, sizeof data);
    if (!same && has.data) {
        *(cog_text_data *)ecs_api->entity_write(system->world, entity, scene_components.text_data) = data;
    } else if (!same) {
        ecs_api->command_buffer_add(buffer, &entity, 1, scene_components.text_data, &data);
        any = true;
    }
    if (!has.mesh || ((moved || !same) && has.mesh->id != glyphs->mesh.id)) {
        ecs_api->command_buffer_set_or_add(buffer, &entity, 1, scene_components.mesh, &glyphs->mesh);
        any = true;
    }
    if (!has.material || !has.material->id || scene_material_kept(*has.material)) {
        cog_material material = scene_kept_material(text_shader());
        if (!has.material || has.material->id != material.id) {
            ecs_api->command_buffer_set_or_add(buffer, &entity, 1, scene_components.material, &material);
            any = true;
        }
    }
    scene_atlas atlas = scene_atlas_of(gfx_api->font_get_atlas(glyphs->font), call);
    atlas.icon_texture = glyphs->icons.texture;
    atlas.icon_sampler = glyphs->icons.sampler;
    if (!has.atlas || memcmp(has.atlas, &atlas, sizeof atlas)) {
        ecs_api->command_buffer_set_or_add(buffer, &entity, 1, scene_components.atlas, &atlas);
        any = true;
    }
    return any;
}

void scene_texts_update(scene_texts *system, cog_command_buffer buffer) {
    const cog_world_head *world = ecs_api->world_head(system->world, call);
    if (!world) return;
    lose(system);
    bool recorded = false;
    uint32_t count;
    const cog_chunk *chunks = ecs_api->query_chunks(system->removed, &count);
    for (uint32_t i = 0; i < count; i++)
        for (uint32_t row = 0; row < chunks[i].count; row++) {
            cog_entity entity = cog_chunk_ids(&chunks[i])[row];
            // A destroyed entity only lets go of its glyph mesh, and one given cog_text again since keeps what it has.
            if (!cog_world_record(world, entity)) hold(system, entity, (cog_gfx_text){});
            else if (!ecs_api->entity_read(system->world, entity, scene_components.text))
                recorded |= strip(system, buffer, entity, derived_of(system->world, entity));
        }
    chunks = ecs_api->query_chunks(system->changed, &count);
    for (uint32_t i = 0; i < count; i++) {
        const cog_chunk *chunk = &chunks[i];
        const cog_text *texts = cog_chunk_column(chunk, TEXT_TERM);
        const cog_mesh *meshes = cog_chunk_column(chunk, MESH_TERM);
        const cog_material *materials = cog_chunk_column(chunk, MATERIAL_TERM);
        const cog_text_data *data = cog_chunk_column(chunk, DATA_TERM);
        const scene_atlas *atlases = cog_chunk_column(chunk, ATLAS_TERM);
        for (uint32_t row = 0; row < chunk->count; row++) {
            cog_entity entity = cog_chunk_ids(chunk)[row];
            derived has = {meshes ? &meshes[row] : nullptr, materials ? &materials[row] : nullptr,
                           data ? &data[row] : nullptr, atlases ? &atlases[row] : nullptr};
            bool waits;
            recorded |= derive(system, buffer, entity, &texts[row], has, &waits);
            if (waits) scene_waiting_add(&system->waiting, world->next_index, entity);
        }
    }
    // The glyph meshes held, brought up to their texts' layouts: only where a text has a new whole layout, one's glyphs
    // were not all there, or the device went, so a still frame takes no lock.
    sweep(system);
    uint64_t layouts = gfx_api->text_layouts_made();
    if (system->behind || layouts != system->layouts) {
        system->layouts = layouts;
        system->behind = false;
        bool moved = false;
        for (uint32_t i = 0; i < system->mesh_count; i++) {
            glyph_mesh *glyphs = &system->meshes[i];
            uint64_t icons = glyphs->icons.texture.id;
            refresh(system, glyphs);
            glyphs->icons_moved = icons && glyphs->icons.texture.id != icons;
            moved |= glyphs->icons_moved;
        }
        if (moved) await_holders(system, world->next_index);
    }
    // The entities waiting, those of changed chunks among them, derived again, and listed again where they still wait.
    uint32_t waiting = scene_waiting_take(&system->waiting);
    for (uint32_t i = 0; i < waiting; i++) {
        cog_entity entity = system->waiting.entities[i];
        const cog_text *text = ecs_api->entity_read(system->world, entity, scene_components.text);
        bool waits;
        if (!text) continue;
        recorded |= derive(system, buffer, entity, text, derived_of(system->world, entity), &waits);
        if (waits) scene_waiting_add(&system->waiting, world->next_index, entity);
    }
    if (recorded) ecs_api->command_buffer_apply(buffer, call);
}
