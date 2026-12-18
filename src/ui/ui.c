// ui objects over scenes, and their update (api.md, ui; architecture.md, UI).
//
// A ui object is one per scene, found in ui's own list of them; the scene knows nothing of it. Each update gathers the
// tree under each orthographic camera into one flat array, depth first, lays each root out in its camera's viewport on
// whole pixels, inside the window's safe area where the camera draws into the window unless the root covers the
// screen, then each free root, an element with neither an element nor an orthographic camera for a parent, at its own
// size, and writes back, through the object's own command buffer, applied at once, only the positions, boxes and what
// the elements show that changed, so a still screen writes and stamps nothing. An element showing something is placed
// where its sprite's or text's pivot lies, and its children around that point; what it shows ui marks, so it takes
// away only what it derived. A free root's position is the game's. Its arrays are kept from update to update, grown
// only, so a still screen allocates nothing either.
//
// ui's calls are not thread-safe, as scene's are not: the game calls them from its update.

#include "core/core.h"
#include "ecs/ecs.h"
#include "scene/scene.h"
#include "ui/ui.h"
#include "cog.h"

#include <inttypes.h>
#include <math.h>
#include <string.h>

// ui's components (api.md, ui; architecture.md, UI), registered at the first cog_ui_create in the process: 0 before.
static cog_component element_component, box_component;

// ui's mark on an entity it derived a cog_sprite or a cog_text on, which it takes away with them once the element
// shows nothing or loses cog_ui_element, so an entity without it keeps the game's own. Its own, which cog.h leaves out,
// registered with the others.
typedef struct ui_shown {
    bool clipped; // whether ui derived its cog_clip too, cutting a covering sprite to its content box
} ui_shown;

static cog_component shown_component;

cog_component cog_ui_element_component(void) {
    return element_component;
}

cog_component cog_ui_box_component(void) {
    return box_component;
}

// Registers ui's components, once: false, failing call, where a name is taken.
static bool register_components(const char *call) {
    if (!element_component) element_component = cog_component_register("cog_ui_element", sizeof(cog_ui_element));
    if (!box_component) box_component = cog_component_register("cog_ui_box", sizeof(cog_ui_box));
    if (!shown_component) shown_component = cog_component_register("cog_ui_shown", sizeof(ui_shown));
    if (element_component && box_component && shown_component) return true;
    cog_fail_at_call(call, "cog_ui_element, cog_ui_box or cog_ui_shown is a component's name already");
    return false;
}

static uint64_t allocations;

uint64_t ui_allocations(void) {
    return allocations;
}

// Grows an array of capacity items of size to hold count, counting the allocation.
static void *grow(void *items, uint32_t *capacity, uint32_t count, size_t size) {
    if (count <= *capacity) return items;
    uint32_t grown = *capacity ? *capacity : 64;
    while (grown < count) grown *= 2;
    *capacity = grown;
    allocations++;
    return cog_realloc(items, grown * size);
}

// Where a root's area lies: its camera's viewport, from its top left in the camera's units, the area within it, the
// whole viewport, which a root that covers the screen has, half the viewport's size, which turns a root's box into its
// position under the camera, and the pixels to a unit, by which boxes lie on whole pixels.
typedef struct root_view {
    cog_rect area, whole;
    cog_vec2 half;
    float pixels;
} root_view;

typedef struct ui {
    cog_ui handle;
    cog_scene scene;
    cog_world world;
    cog_command_buffer buffer;
    cog_query cameras; // cog_camera and cog_node, read-only
    cog_query removed; // the rows that lost cog_ui_element
    cog_query elements; // cog_ui_element and cog_node, read-only, among which free roots are found
    ui_item *items;    // the flat array, every root's subtree after the one before
    uint32_t *parents; // each item's parent's index, UINT32_MAX for a root
    uint32_t count, capacity, parent_capacity;
    uint32_t kept; // the items the last update left in the array, whose widths wrapped to a ratio are kept
    bool logged;   // whether a mistake in an element was logged: only the first is
    bool logged_widths; // whether one text wrapped at two widths was logged: only the first is
    cog_gfx_sprite white; // cog:sprites/white, which colour panels show, got at the first
} ui;

static cog_handles objects = {.name = "ui"};

// The live objects, which a scene's is found among.
static struct {
    ui **objects;
    uint32_t count, capacity;
} created;

// The object id names, NULL silently for 0, and for a stale one, failing call.
static ui *find_ui(cog_ui id, const char *call) {
    return id.id ? cog_handle_get(&objects, id.id, call, nullptr) : nullptr;
}

cog_ui cog_ui_create(cog_scene scene) {
    cog_world world = scene_get_world(scene, __func__);
    if (!world.id || !register_components(__func__)) return (cog_ui){};
    for (uint32_t i = 0; i < created.count; i++) {
        if (created.objects[i]->scene.id == scene.id) {
            cog_fail_at_call(__func__, "scene 0x%016" PRIx64 " has a ui already, ui 0x%016" PRIx64, scene.id,
                             created.objects[i]->handle.id);
            return (cog_ui){};
        }
    }
    ui *u = cog_alloc_zero(sizeof *u);
    allocations++;
    u->handle = (cog_ui){cog_handle_make(&objects, u)};
    u->scene = scene;
    u->world = world;
    u->buffer = cog_world_get_command_buffer(world);
    u->cameras = cog_query_create(
        world,
        (const cog_term[]){{cog_camera_component(), COG_TERM_READONLY}, {cog_node_component(), COG_TERM_READONLY}}, 2);
    u->removed = cog_query_create(world, (const cog_term[]){{element_component, COG_TERM_REMOVED}}, 1);
    u->elements = cog_query_create(
        world, (const cog_term[]){{element_component, COG_TERM_READONLY}, {cog_node_component(), COG_TERM_READONLY}},
        2);
    created.objects = grow(created.objects, &created.capacity, created.count + 1, sizeof *created.objects);
    created.objects[created.count++] = u;
    return u->handle;
}

void cog_ui_destroy(cog_ui id) {
    if (!id.id) return;
    ui *u = cog_handle_retire(&objects, id.id, __func__);
    if (!u) return;
    uint32_t i = 0;
    while (created.objects[i] != u) i++;
    memmove(&created.objects[i], &created.objects[i + 1], (--created.count - i) * sizeof *created.objects);
    // A world destroyed took the buffer and the queries with it.
    if (ecs_world_get(u->world, nullptr)) {
        cog_command_buffer_discard(u->buffer);
        cog_query_destroy(u->cameras);
        cog_query_destroy(u->removed);
        cog_query_destroy(u->elements);
    }
    cog_free(u->items);
    cog_free(u->parents);
    cog_free(u);
}

// The object id names, with its scene usable: NULL otherwise, failing call.
static ui *usable_ui(cog_ui id, const char *call) {
    ui *u = find_ui(id, call);
    return u && scene_get_world(u->scene, call).id ? u : nullptr;
}

void cog_ui_input(cog_ui id) {
    usable_ui(id, __func__);
}

// Records into u's buffer the removal of entity's component, where it has it: whether it recorded it.
static bool remove_present(ui *u, cog_entity entity, cog_component component) {
    if (!cog_entity_read(u->world, entity, component)) return false;
    cog_command_buffer_remove(u->buffer, &entity, 1, component);
    return true;
}

// Records into u's buffer taking away from entity what ui derived on it, where its mark says it did: its cog_sprite or
// cog_text, its cog_clip where ui derived that too, and the mark. Whether it recorded any.
static bool take_away(ui *u, cog_entity entity) {
    const ui_shown *shown = cog_entity_read(u->world, entity, shown_component);
    if (!shown) return false;
    if (shown->clipped) remove_present(u, entity, cog_clip_component());
    remove_present(u, entity, cog_sprite_component());
    remove_present(u, entity, cog_text_component());
    cog_command_buffer_remove(u->buffer, &entity, 1, shown_component);
    return true;
}

// Records into u's buffer taking away the box, and what ui derived, of each entity that lost its element since the
// last update, and still lacks it: whether it recorded any.
static bool forget_removed(ui *u) {
    uint32_t count;
    const cog_chunk *chunks = cog_query_chunks(u->removed, &count);
    bool written = false;
    for (uint32_t i = 0; i < count; i++) {
        const cog_entity *ids = (const cog_entity *)((const char *)chunks[i].base + chunks[i].offsets[0]);
        for (uint32_t row = 0; row < chunks[i].count; row++) {
            if (cog_entity_read(u->world, ids[row], element_component)) continue;
            written |= remove_present(u, ids[row], box_component);
            written |= take_away(u, ids[row]);
        }
    }
    return written;
}

// entity's cog_node, which every entity of the tree has.
static const cog_node *node_of(const ui *u, cog_entity entity) {
    return cog_entity_read(u->world, entity, cog_node_component());
}

// The first element among link and the siblings after it, {0} for none.
static cog_entity element_from(const ui *u, cog_entity link) {
    while (link.index && !cog_entity_read(u->world, link, element_component)) link = node_of(u, link)->next_sibling;
    return link;
}

// Appends the item of an element under parent, UINT32_MAX for a root, giving its index.
static uint32_t append(ui *u, cog_entity entity, uint32_t parent) {
    u->items = grow(u->items, &u->capacity, u->count + 1, sizeof *u->items);
    u->parents = grow(u->parents, &u->parent_capacity, u->count + 1, sizeof *u->parents);
    // The same entity at the same place as in the last update keeps the width it wrapped its text to a ratio at.
    const ui_item *before = &u->items[u->count];
    ui_ratio ratio = u->count < u->kept && before->entity.index == entity.index &&
                             before->entity.generation == entity.generation
                         ? before->ratio
                         : (ui_ratio){};
    const cog_ui_element *element = cog_entity_read(u->world, entity, element_component);
    u->items[u->count] =
        (ui_item){.entity = entity, .element = element, .length = 1, .baseline = -1, .ratio = ratio, .wrapped = -1};
    // A sprite's size is its content's, in units of its pixels, and its ratio is kept but with a 9-slice.
    if (element->sprite.id) {
        cog_gfx_sprite_info info = cog_gfx_sprite_get_info(element->sprite);
        cog_insets slice = info.desc.nine_slice;
        u->items[u->count].visual = (cog_vec2){(float)info.size.w, (float)info.size.h};
        if (info.size.h && !slice.left && !slice.top && !slice.right && !slice.bottom)
            u->items[u->count].visual_ratio = (float)info.size.w / (float)info.size.h;
    }
    u->parents[u->count] = parent;
    return u->count++;
}

// Gathers root's subtree of elements into the flat array, depth first, with no recursion: a node that is no element is
// left out with everything below it.
static void gather(ui *u, cog_entity root) {
    uint32_t start = u->count;
    for (uint32_t at = append(u, root, UINT32_MAX);;) {
        cog_entity next = element_from(u, node_of(u, u->items[at].entity)->first_child);
        uint32_t parent = at;
        // With no child, the next sibling of the item, or of the nearest of its ancestors below the root with one.
        while (!next.index && at != start) {
            parent = u->parents[at];
            next = element_from(u, node_of(u, u->items[at].entity)->next_sibling);
            at = parent;
        }
        if (!next.index) break;
        at = append(u, next, parent);
    }
    // Each item's length and children, from the last up, its parent's coming before it.
    for (uint32_t i = u->count - 1; i > start; i--) {
        u->items[u->parents[i]].length += u->items[i].length;
        u->items[u->parents[i]].children++;
    }
}

// The view of the roots under camera: its viewport in the window, or in its target texture, whose size gives its
// pixels, in its units, and the window's safe area within it where it draws into the window.
static root_view view_of(const cog_camera *camera) {
    cog_size size = camera->target.id ? cog_gfx_texture_get_size(camera->target) : cog_get_window_size();
    cog_rect viewport = scene_camera_viewport(camera, size);
    float unit = camera->height && viewport.h ? camera->height / viewport.h : 1;
    root_view view = {.whole = {0, 0, viewport.w * unit, viewport.h * unit},
                      .half = {viewport.w * unit / 2, viewport.h * unit / 2},
                      .pixels = 1 / unit};
    view.area = view.whole;
    if (!camera->target.id) {
        cog_rect safe = cog_get_window_safe_area();
        float left = fmaxf(safe.x, viewport.x), top = fmaxf(safe.y, viewport.y);
        float right = fminf(safe.x + safe.w, viewport.x + viewport.w);
        float bottom = fminf(safe.y + safe.h, viewport.y + viewport.h);
        view.area = (cog_rect){(left - viewport.x) * unit, (top - viewport.y) * unit, fmaxf(right - left, 0) * unit,
                               fmaxf(bottom - top, 0) * unit};
    }
    return view;
}

static const cog_color white = {255, 255, 255, 255};

static bool is_zero(cog_color color) {
    return !(color.r | color.g | color.b | color.a);
}

// color, but white for 0.
static cog_color white_for_zero(cog_color color) {
    return is_zero(color) ? white : color;
}

static uint8_t multiply_byte(uint8_t a, uint8_t b) {
    return (uint8_t)((a * b + 127) / 255);
}

static cog_color multiply(cog_color a, cog_color b) {
    return (cog_color){multiply_byte(a.r, b.r), multiply_byte(a.g, b.g), multiply_byte(a.b, b.b),
                       multiply_byte(a.a, b.a)};
}

// The point of rect, +Y down, that pivot names: from its centre, in shares of its size, +Y up, as a sprite's or a
// text's.
static cog_vec2 pivot_in(cog_rect rect, cog_vec2 pivot) {
    return (cog_vec2){rect.x + (0.5f + pivot.x) * rect.w, rect.y + (0.5f - pivot.y) * rect.h};
}

// item's fit: an unknown one counts as stretch, and the first mistake an object meets is logged.
static uint8_t fit_of(ui *u, const ui_item *item) {
    uint8_t fit = item->element->fit;
    if (fit <= COG_UI_FIT_COVER) return fit;
    if (!u->logged) {
        cog_log(COG_LOG_ERROR, "cog_ui_update: entity %u: fit %u is unknown, counted as 0", item->entity.index, fit);
        u->logged = true;
    }
    return COG_UI_FIT_STRETCH;
}

// Where a sprite of size lies in box as fit says, in its own ratio where it contains or covers, in box's middle: box
// itself where it stretches, or where either has no area.
static cog_rect fitted(cog_rect box, cog_size size, uint8_t fit) {
    if (fit == COG_UI_FIT_STRETCH || box.w <= 0 || box.h <= 0 || !size.w || !size.h) return box;
    float wide = box.w / (float)size.w, high = box.h / (float)size.h;
    float scale = fit == COG_UI_FIT_COVER ? fmaxf(wide, high) : fminf(wide, high);
    float w = (float)size.w * scale, h = (float)size.h * scale;
    return (cog_rect){box.x + (box.w - w) / 2, box.y + (box.h - h) / 2, w, h};
}

// Records into u's buffer item's cog_sprite showing sprite over rect in color, where it changed, cut to item's content
// box where cover is set, its cog_clip in its own space: whether it recorded any. Gives item its anchor, where the
// sprite's pivot lies.
static bool derive_sprite(ui *u, ui_item *item, cog_gfx_sprite sprite, cog_vec2 pivot, cog_rect rect, cog_color color,
                          bool cover) {
    item->anchor = pivot_in(rect, pivot);
    // A sprite of no area shows nothing, where a size of 0 would draw it at its pixels'.
    const cog_sprite derived = {sprite, {rect.w, rect.h}, rect.w > 0 && rect.h > 0 ? color : (cog_color){}};
    bool written = remove_present(u, item->entity, cog_text_component());
    const cog_sprite *sprite_now = cog_entity_read(u->world, item->entity, cog_sprite_component());
    if (!sprite_now || sprite_now->sprite.id != derived.sprite.id || sprite_now->size.x != derived.size.x ||
        sprite_now->size.y != derived.size.y || memcmp(&sprite_now->color, &derived.color, sizeof derived.color)) {
        cog_command_buffer_set_or_add(u->buffer, &item->entity, 1, cog_sprite_component(), &derived);
        written = true;
    }
    if (!cover) return written;
    cog_rect content = item->box.content;
    const cog_clip clip = {
        {content.x - item->anchor.x, item->anchor.y - content.y - content.h, content.w, content.h}};
    const cog_clip *clip_now = cog_entity_read(u->world, item->entity, cog_clip_component());
    if (!clip_now || memcmp(clip_now, &clip, sizeof clip)) {
        cog_command_buffer_set_or_add(u->buffer, &item->entity, 1, cog_clip_component(), &clip);
        written = true;
    }
    return written;
}

// Records into u's buffer item's cog_text showing text in color, where it changed: whether it recorded any. Gives item
// its anchor, where the text's pivot lies on the block layout placed.
static bool derive_text(ui *u, ui_item *item, cog_gfx_text text, cog_color color) {
    item->anchor = pivot_in(item->text, ui_text_get_info(text).style.pivot);
    const cog_text derived = {.text = text, .color = color};
    bool written = remove_present(u, item->entity, cog_sprite_component());
    const cog_text *text_now = cog_entity_read(u->world, item->entity, cog_text_component());
    if (!text_now || text_now->text.id != derived.text.id || memcmp(&text_now->color, &derived.color, sizeof color) ||
        memcmp(&text_now->outline_color, &derived.outline_color, sizeof color) || text_now->outline_width != 0) {
        cog_command_buffer_set_or_add(u->buffer, &item->entity, 1, cog_text_component(), &derived);
        written = true;
    }
    return written;
}

// The point of item's box its transform lies at where it shows nothing, +Y down: its top left, but a free root's pivot,
// where free_root says it is one, in shares of its size from its top left.
static cog_vec2 anchor_of(const ui_item *item, bool free_root) {
    cog_vec2 pivot = item->element->pivot;
    if (!free_root || !isfinite(pivot.x) || !isfinite(pivot.y)) pivot = (cog_vec2){0, 0};
    return (cog_vec2){item->box.rect.x + pivot.x * item->box.rect.w, item->box.rect.y + pivot.y * item->box.rect.h};
}

// Records into u's buffer what item shows, where it changed, with ui's mark: its sprite in its content box as its fit
// says, or a colour panel's white sprite over its box, or its text, in its colour times its tint; or, where it shows
// nothing, taking away what ui derived. Whether it recorded any. Gives item its anchor: where what it shows has its
// pivot, else anchor_of's, free_root saying whether it is a free root.
static bool derive_shown(ui *u, ui_item *item, bool free_root) {
    const cog_ui_element *element = item->element;
    item->anchor = anchor_of(item, free_root);
    bool panel = !element->sprite.id && !element->text.id;
    if (panel && is_zero(element->color)) return take_away(u, item->entity);
    if (element->sprite.id && element->text.id && !u->logged) {
        cog_log(COG_LOG_ERROR, "cog_ui_update: entity %u shows a sprite and a text: the sprite draws",
                item->entity.index);
        u->logged = true;
    }
    cog_color color = multiply(white_for_zero(element->color), item->tint);
    if (panel && !u->white.id) u->white = cog_gfx_sprite_get("cog:sprites/white");
    bool written, cover = false;
    if (panel || element->sprite.id) {
        cog_gfx_sprite sprite = panel ? u->white : element->sprite;
        cog_gfx_sprite_info info = cog_gfx_sprite_get_info(sprite);
        uint8_t fit = panel ? COG_UI_FIT_STRETCH : fit_of(u, item);
        cover = fit == COG_UI_FIT_COVER;
        cog_rect rect = fitted(panel ? item->box.rect : item->box.content, info.size, fit);
        written = derive_sprite(u, item, sprite, info.desc.pivot, rect, color, cover);
    } else {
        written = derive_text(u, item, element->text, color);
    }
    const ui_shown *shown = cog_entity_read(u->world, item->entity, shown_component);
    if (shown && shown->clipped && !cover) written |= remove_present(u, item->entity, cog_clip_component());
    if (!shown || shown->clipped != cover) {
        cog_command_buffer_set_or_add(u->buffer, &item->entity, 1, shown_component, &(ui_shown){cover});
        written = true;
    }
    return written;
}

// Records into u's buffer item's position, box and what it shows where they changed: a root's position under its
// camera, from view, and any other's under its parent's anchor, +Y up, a transform added where it has none. The
// position of a free root, where free_root says the subtree is under one, is the game's, a transform at the origin
// added where it has none.
static bool write_back(ui *u, uint32_t i, root_view view, bool free_root) {
    ui_item *item = &u->items[i];
    uint32_t parent = u->parents[i];
    bool placed_by_the_game = free_root && parent == UINT32_MAX;
    item->tint = multiply(white_for_zero(item->element->tint), parent == UINT32_MAX ? white : u->items[parent].tint);
    bool written = derive_shown(u, item, placed_by_the_game);
    cog_vec2 origin = parent == UINT32_MAX ? view.half : u->items[parent].anchor;
    cog_vec3 position = {item->anchor.x - origin.x, origin.y - item->anchor.y, 0};
    const cog_transform *transform = cog_entity_read(u->world, item->entity, cog_transform_component());
    if (!transform) {
        const cog_transform added = {placed_by_the_game ? (cog_vec3){0, 0, 0} : position, cog_quat_identity(),
                                     {1, 1, 1}};
        cog_command_buffer_add(u->buffer, &item->entity, 1, cog_transform_component(), &added);
        written = true;
    } else if (!placed_by_the_game &&
               (transform->position.x != position.x || transform->position.y != position.y ||
                transform->position.z != position.z)) {
        cog_transform moved = *transform;
        moved.position = position;
        cog_command_buffer_set(u->buffer, &item->entity, 1, cog_transform_component(), &moved);
        written = true;
    }
    const cog_ui_box *box = cog_entity_read(u->world, item->entity, box_component);
    if (!box || memcmp(box, &item->box, sizeof *box)) {
        cog_command_buffer_set_or_add(u->buffer, &item->entity, 1, box_component, &item->box);
        written = true;
    }
    return written;
}

// Logs, once an object, a text that two elements wrapped at two widths in this update, each overwriting the other's.
static void check_widths(ui *u) {
    for (uint32_t i = 0; i < u->count && !u->logged_widths; i++) {
        const ui_item *item = &u->items[i];
        if (item->wrapped < 0) continue;
        for (uint32_t j = i + 1; j < u->count; j++) {
            const ui_item *other = &u->items[j];
            if (other->wrapped < 0 || other->element->text.id != item->element->text.id ||
                other->wrapped == item->wrapped)
                continue;
            cog_log(COG_LOG_ERROR,
                    "cog_ui_update: entities %u and %u wrap one text at %g and %g, each overwriting the other: two "
                    "widths need two texts",
                    item->entity.index, other->entity.index, (double)item->wrapped, (double)other->wrapped);
            u->logged_widths = true;
            break;
        }
    }
}

// Whether parent, an element's, is an orthographic camera, which makes the element a root laid out in its viewport.
static bool is_camera_root_parent(const ui *u, cog_entity parent) {
    const cog_camera *camera = parent.index ? cog_entity_read(u->world, parent, cog_camera_component()) : nullptr;
    return camera && camera->projection == COG_CAMERA_ORTHOGRAPHIC;
}

// Gathers and lays out each free root, an element whose parent is neither an element nor an orthographic camera, at
// its own size, recording into u's buffer what changed below it: whether it recorded any.
static bool lay_out_free_roots(ui *u) {
    bool written = false;
    uint32_t chunk_count;
    const cog_chunk *chunks = cog_query_chunks(u->elements, &chunk_count);
    for (uint32_t c = 0; c < chunk_count; c++) {
        const cog_entity *ids = (const cog_entity *)((const char *)chunks[c].base + chunks[c].offsets[0]);
        const cog_node *nodes = cog_chunk_column(&chunks[c], 1);
        for (uint32_t row = 0; row < chunks[c].count; row++) {
            cog_entity parent = nodes[row].parent;
            if (parent.index && cog_entity_read(u->world, parent, element_component)) continue;
            if (is_camera_root_parent(u, parent)) continue;
            uint32_t start = u->count;
            gather(u, ids[row]);
            ui_layout(&u->items[start], (cog_rect){}, 0, &u->logged);
            for (uint32_t i = start; i < u->count; i++) written |= write_back(u, i, (root_view){}, true);
        }
    }
    return written;
}

void cog_ui_update(cog_ui id) {
    ui *u = usable_ui(id, __func__);
    if (!u) return;
    scene_tree *tree = scene_get_tree(u->scene, __func__);
    scene_tree_settle(tree, ecs_world_get(u->world, __func__));
    bool written = forget_removed(u);
    u->count = 0;
    uint32_t chunk_count;
    const cog_chunk *chunks = cog_query_chunks(u->cameras, &chunk_count);
    for (uint32_t c = 0; c < chunk_count; c++) {
        const cog_camera *cameras = cog_chunk_column(&chunks[c], 0);
        const cog_node *nodes = cog_chunk_column(&chunks[c], 1);
        for (uint32_t row = 0; row < chunks[c].count; row++) {
            if (cameras[row].projection != COG_CAMERA_ORTHOGRAPHIC) continue;
            root_view view = view_of(&cameras[row]);
            for (cog_entity root = element_from(u, nodes[row].first_child); root.index;) {
                uint32_t start = u->count;
                gather(u, root);
                const cog_ui_element *element = u->items[start].element;
                ui_layout(&u->items[start], element->flags & COG_UI_COVER_SCREEN ? view.whole : view.area,
                          view.pixels, &u->logged);
                for (uint32_t i = start; i < u->count; i++) written |= write_back(u, i, view, false);
                root = element_from(u, node_of(u, root)->next_sibling);
            }
        }
    }
    written |= lay_out_free_roots(u);
    u->kept = u->count;
    check_widths(u);
    if (written) ecs_command_buffer_apply(u->buffer, __func__);
}
