// ui objects over scenes, and their update (api.md, ui; architecture.md, UI).
//
// A ui object is one per scene, found in ui's own list of them; the scene knows nothing of it. Each update gathers the
// tree under each orthographic camera into one flat array, depth first, lays each root out in its camera's viewport on
// whole pixels, inside the window's safe area where the camera draws into the window unless the root covers the
// screen, then each free root, an element with neither an element nor an orthographic camera for a parent, at its own
// size, cuts each element to what those around it leave, and writes back, through the object's own command buffer,
// applied at once, only the positions, boxes, clips and what the elements show that changed, so a still screen writes
// and stamps nothing. An element showing something is placed where its sprite's or text's pivot lies, and its children
// around that point; what it shows ui marks, so it takes away only what it derived. An element shows what the look for
// the highest of its states replaces, its own, ui's and its parent's, with the material set nearest at or above it and
// a copy of its setter's instance component. A free root's position is the game's. Its arrays are kept from update to
// update, grown only, so a still screen allocates nothing either. Each update also keeps the cameras drawing into the
// window, topmost first, through which the pointer reaches the roots, and sets the cursor's shape the elements give.
// What is hidden through cog_visibility, or under a node hidden so, is left out of the flat array.
//
// ui's calls are not thread-safe, as scene's are not: the game calls them from its update.

#include "ecs/api.h"
#include "gfx/api.h"
#include "platform/api.h"
#include "scene/api.h"
#include "ui/builtin/ui.h"
#include "cog.h"
#include "core/api.h"

#include <inttypes.h>
#include <math.h>
#include <string.h>

// ui's components (api.md, ui; architecture.md, UI), registered at the first ui_api->create in the process: 0 before.
static cog_component element_component, box_component, state_component, looks_component, neighbours_component,
    name_component, scroll_component;

// ui's mark on an entity it derived a cog_sprite or a cog_text on, which it takes away with them once the element
// shows nothing or loses cog_ui_element, so an entity without it keeps the game's own. Its own, which cog.h leaves out,
// registered with the others.
typedef struct ui_shown {
    bool clipped;  // whether ui derived its cog_clip too
    bool material; // whether ui derived its cog_material, from a material set at or above it
    cog_component copied; // the instance component ui copied onto it from the element that set it, 0 for none
} ui_shown;

static cog_component shown_component;

static cog_kept_metric update_time = {"cog.ui.update", COG_METRIC_SECONDS, false}; // pointer.c's too
static cog_kept_metric elements_laid_out = {"cog.ui.elements", COG_METRIC_COUNT, false};

cog_component ui_element_component(void) {
    return element_component;
}

cog_component ui_box_component(void) {
    return box_component;
}

cog_component ui_state_component(void) {
    return state_component;
}

cog_component ui_looks_component(void) {
    return looks_component;
}

cog_component ui_neighbours_component(void) {
    return neighbours_component;
}

cog_component ui_name_component(void) {
    return name_component;
}

cog_component ui_scroll_component(void) {
    return scroll_component;
}

// Registers ui's components, once: false, failing call, where a name is taken.
ui_scene_components ui_scene;

static bool register_components(const char *call) {
    if (!ui_scene.node)
        ui_scene = (ui_scene_components){.transform = scene_api->transform_component(),
                                         .node = scene_api->node_component(),
                                         .visibility = scene_api->visibility_component(),
                                         .draw_order = scene_api->draw_order_component(),
                                         .material = scene_api->material_component(),
                                         .camera = scene_api->camera_component(),
                                         .sprite = scene_api->sprite_component(),
                                         .text = scene_api->text_component(),
                                         .clip = scene_api->clip_component()};
    if (!element_component) element_component = ecs_api->component_register("cog_ui_element", sizeof(cog_ui_element));
    if (!box_component) box_component = ecs_api->component_register("cog_ui_box", sizeof(cog_ui_box));
    if (!state_component) state_component = ecs_api->component_register("cog_ui_state", sizeof(cog_ui_state));
    if (!looks_component) looks_component = ecs_api->component_register("cog_ui_looks", sizeof(cog_ui_looks));
    if (!neighbours_component)
        neighbours_component = ecs_api->component_register("cog_ui_neighbours", sizeof(cog_ui_neighbours));
    if (!name_component) name_component = ecs_api->component_register("cog_ui_name", sizeof(cog_ui_name));
    if (!shown_component) shown_component = ecs_api->component_register("cog_ui_shown", sizeof(ui_shown));
    if (!scroll_component) scroll_component = ecs_api->component_register("cog_ui_scroll", sizeof(cog_ui_scroll));
    bool fields = ui_field_register();
    if (element_component && box_component && state_component && looks_component && neighbours_component &&
        name_component && shown_component && scroll_component && fields)
        return true;
    core_api->fail_at_call(call, "cog_ui_element, cog_ui_box, cog_ui_state, cog_ui_looks, cog_ui_neighbours, cog_ui_name, "
                           "cog_ui_shown, cog_ui_scroll, cog_ui_field or cog_ui_selection is a component's name already");
    return false;
}

static uint64_t allocations;

uint64_t ui_allocations(void) {
    return allocations;
}

void *ui_grow(void *items, uint32_t *capacity, uint32_t count, size_t size) {
    if (count <= *capacity) return items;
    uint32_t grown = *capacity ? *capacity : 64;
    while (grown < count) grown *= 2;
    *capacity = grown;
    allocations++;
    return core_api->realloc(items, grown * size);
}

static cog_handles objects = {.name = "ui"};

// The live objects, in the order made, which a scene's is found among.
static struct {
    cog_ui *uis;
    uint32_t count, capacity;
} created;

// The object id names, NULL silently for 0, and for a stale one, failing call.
static ui_object *find_ui(cog_ui id, const char *call) {
    return id.id ? cog_handle_get(&objects, id.id, call, nullptr) : nullptr;
}

cog_ui ui_create(cog_scene scene) {
    cog_world world = scene_api->get_world(scene, "ui_api->create");
    if (!world.id || !register_components("ui_api->create")) return (cog_ui){};
    for (uint32_t i = 0; i < created.count; i++) {
        if (find_ui(created.uis[i], nullptr)->scene.id == scene.id) {
            core_api->fail_at_call("ui_api->create", "scene 0x%016" PRIx64 " has a ui already, ui 0x%016" PRIx64, scene.id,
                             created.uis[i].id);
            return (cog_ui){};
        }
    }
    ui_object *u = core_api->alloc_zero(sizeof *u);
    allocations++;
    u->handle = (cog_ui){core_api->handle_make(&objects, u)};
    u->scene = scene;
    u->world = world;
    u->ecs = ecs_api->world_head(world, "ui_api->create");
    u->buffer = ecs_api->world_get_command_buffer(world);
    ui_focus_init(&u->focus);
    u->habits = ui_read_habits();
    u->cameras = ecs_api->query_create(
        world,
        (const cog_term[]){{ui_scene.camera, COG_TERM_READONLY}, {ui_scene.node, COG_TERM_READONLY}}, 2);
    u->removed = ecs_api->query_create(world, (const cog_term[]){{element_component, COG_TERM_REMOVED}}, 1);
    u->elements = ecs_api->query_create(
        world, (const cog_term[]){{element_component, COG_TERM_READONLY}, {ui_scene.node, COG_TERM_READONLY}},
        2);
    created.uis = ui_grow(created.uis, &created.capacity, created.count + 1, sizeof *created.uis);
    created.uis[created.count++] = u->handle;
    return u->handle;
}

void ui_destroy(cog_ui id) {
    if (!id.id) return;
    ui_object *u = core_api->handle_retire(&objects, id.id, "ui_api->destroy");
    if (!u) return;
    ui_give_cursor_back(u);
    uint32_t i = 0;
    while (created.uis[i].id != id.id) i++;
    memmove(&created.uis[i], &created.uis[i + 1], (--created.count - i) * sizeof *created.uis);
    // A world destroyed took the buffer and the queries with it.
    if (ecs_api->world_head(u->world, nullptr)) {
        ecs_api->command_buffer_discard(u->buffer);
        ecs_api->query_destroy(u->cameras);
        ecs_api->query_destroy(u->removed);
        ecs_api->query_destroy(u->elements);
    }
    core_api->free(u->items);
    core_api->free(u->parents);
    core_api->free(u->roots);
    core_api->free(u->window_cameras);
    core_api->free(u->seen);
    core_api->free(u->interactions);
    core_api->free(u->glides);
    core_api->free(u->into_view);
    ui_field_destroy(u);
    core_api->free(u->focus.keepers);
    core_api->free(u->drag.areas);
    core_api->free(u);
}

const cog_ui *ui_get_uis(uint32_t *count) {
    if (count) *count = created.count;
    return created.uis;
}

cog_scene ui_get_scene(cog_ui id) {
    const ui_object *u = find_ui(id, "ui_api->get_scene");
    return u ? u->scene : (cog_scene){};
}

const void *ui_read(const ui_object *u, cog_entity entity, cog_component component) {
    return cog_record_value(cog_world_record(u->ecs, entity), component);
}

// The object id names, with its scene usable: NULL otherwise, failing call.
ui_object *ui_usable(cog_ui id, const char *call) {
    ui_object *u = find_ui(id, call);
    return u && scene_api->get_world(u->scene, call).id ? u : nullptr;
}

// item's component, through its record: NULL where it lacks it.
static const void *item_read(const ui_item *item, cog_component component) {
    return cog_record_value(item->record, component);
}

// Records into u's buffer the removal of entity's component, where it has it, record being the entity's: whether it
// recorded it.
static bool remove_present(ui_object *u, cog_entity entity, const cog_record *record, cog_component component) {
    if (!cog_record_value(record, component)) return false;
    ecs_api->command_buffer_remove(u->buffer, &entity, 1, component);
    return true;
}

// Records into u's buffer taking away from entity what ui derived on it, where its mark says it did: its cog_sprite or
// cog_text, its cog_clip, cog_material and the instance component it copied where ui derived those too, and the mark.
// Whether it recorded any. record is the entity's.
static bool take_away(ui_object *u, cog_entity entity, const cog_record *record) {
    const ui_shown *shown = cog_record_value(record, shown_component);
    if (!shown) return false;
    if (shown->clipped) remove_present(u, entity, record, ui_scene.clip);
    if (shown->material) remove_present(u, entity, record, ui_scene.material);
    if (shown->copied) remove_present(u, entity, record, shown->copied);
    remove_present(u, entity, record, ui_scene.sprite);
    remove_present(u, entity, record, ui_scene.text);
    ecs_api->command_buffer_remove(u->buffer, &entity, 1, shown_component);
    return true;
}

// Records into u's buffer taking away the box, and what ui derived, of each entity that lost its element since the
// last update, and still lacks it: whether it recorded any.
static bool forget_removed(ui_object *u) {
    uint32_t count;
    const cog_chunk *chunks = ecs_api->query_chunks(u->removed, &count);
    bool written = false;
    for (uint32_t i = 0; i < count; i++) {
        const cog_entity *ids = (const cog_entity *)((const char *)chunks[i].base + chunks[i].offsets[0]);
        for (uint32_t row = 0; row < chunks[i].count; row++) {
            const cog_record *record = cog_world_record(u->ecs, ids[row]);
            if (cog_record_value(record, element_component)) continue;
            written |= remove_present(u, ids[row], record, box_component);
            written |= remove_present(u, ids[row], record, state_component);
            written |= take_away(u, ids[row], record);
        }
    }
    return written;
}

// entity's cog_node, which every entity of the tree has.
static const cog_node *node_of(const ui_object *u, cog_entity entity) {
    return ui_read(u, entity, ui_scene.node);
}

// Whether the entity whose record this is is hidden through its own cog_visibility.
static bool hidden(const cog_record *record) {
    const cog_visibility *visibility = cog_record_value(record, ui_scene.visibility);
    return visibility && !visibility->visible;
}

// The first element among link and the siblings after it, {0} for none, its element into *element. A hidden one is
// left out, with all inside it, so it takes no room, no pointer and no focus.
static cog_entity element_from(const ui_object *u, cog_entity link, const cog_ui_element **element) {
    while (link.index) {
        const cog_record *record = cog_world_record(u->ecs, link);
        *element = cog_record_value(record, element_component);
        if (*element && !hidden(record)) break;
        link = ((const cog_node *)cog_record_value(record, ui_scene.node))->next_sibling;
    }
    return link;
}

// Appends the item of entity, showing element, under parent, UINT32_MAX for a root, giving its index, and its node
// into *node.
static uint32_t append(ui_object *u, cog_entity entity, const cog_ui_element *element, uint32_t parent,
                       const cog_node **node) {
    u->items = ui_grow(u->items, &u->capacity, u->count + 1, sizeof *u->items);
    u->parents = ui_grow(u->parents, &u->parent_capacity, u->count + 1, sizeof *u->parents);
    // The same entity at the same place as in the last update keeps the width it wrapped its text to a ratio at.
    const ui_item *before = &u->items[u->count];
    ui_ratio ratio = u->count < u->kept && before->entity.index == entity.index &&
                             before->entity.generation == entity.generation
                         ? before->ratio
                         : (ui_ratio){};
    const cog_record *record = cog_world_record(u->ecs, entity);
    *node = cog_record_value(record, ui_scene.node);
    u->items[u->count] = (ui_item){.entity = entity,
                                   .element = element,
                                   .next_sibling = (*node)->next_sibling,
                                   .record = record,
                                   .length = 1,
                                   .baseline = -1,
                                   .ratio = ratio,
                                   .wrapped = -1};
    // A sprite's size is its content's, in units of its design pixels, and its ratio is kept but with a 9-slice.
    if (element->sprite.id) {
        cog_gfx_sprite_info info = gfx_api->sprite_get_info(element->sprite);
        cog_insets slice = info.desc.nine_slice;
        cog_size design = info.design_size;
        u->items[u->count].visual = (cog_vec2){(float)design.w, (float)design.h};
        if (design.h && !slice.left && !slice.top && !slice.right && !slice.bottom)
            u->items[u->count].visual_ratio = (float)design.w / (float)design.h;
    }
    ui_field_read(u, &u->items[u->count]);
    ui_read_scroll(u, &u->items[u->count]);
    u->parents[u->count] = parent;
    return u->count++;
}

// Gathers root's subtree of elements, root showing element, into the flat array, depth first, with no recursion: a
// node that is no element is left out with everything below it.
static void gather(ui_object *u, cog_entity root, const cog_ui_element *element) {
    uint32_t start = u->count;
    const cog_node *node;
    for (uint32_t at = append(u, root, element, UINT32_MAX, &node);;) {
        cog_entity next = element_from(u, node->first_child, &element);
        uint32_t parent = at;
        // With no child, the next sibling of the item, or of the nearest of its ancestors below the root with one.
        while (!next.index && at != start) {
            parent = u->parents[at];
            next = element_from(u, u->items[at].next_sibling, &element);
            at = parent;
        }
        if (!next.index) break;
        at = append(u, next, element, parent, &node);
    }
    // Each item's length and children, from the last up, its parent's coming before it.
    for (uint32_t i = u->count - 1; i > start; i--) {
        u->items[u->parents[i]].length += u->items[i].length;
        u->items[u->parents[i]].children++;
    }
}

// The view of the roots under camera, an orthographic one: its viewport in the window, or in its target texture,
// whose size gives its pixels, in its units, and the window's safe area within it where it draws into the window. Its
// near plane is scene's default, -1000, where 0.
static ui_view view_of(const cog_camera *camera) {
    cog_size size = camera->target.id ? gfx_api->texture_get_size(camera->target) : platform_api->get_window_size();
    cog_rect viewport = scene_api->camera_viewport(camera, size);
    float unit = camera->height && viewport.h ? camera->height / viewport.h : 1;
    ui_view view = {.whole = {0, 0, viewport.w * unit, viewport.h * unit},
                    .half = {viewport.w * unit / 2, viewport.h * unit / 2},
                    .pixels = 1 / unit,
                    .viewport = viewport,
                    .depth = camera->near_plane ? -camera->near_plane : 1000};
    view.area = view.whole;
    if (!camera->target.id) {
        cog_rect safe = platform_api->get_window_safe_area();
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

cog_vec2 ui_pivot_in(cog_rect rect, cog_vec2 pivot) {
    return (cog_vec2){rect.x + (0.5f + pivot.x) * rect.w, rect.y + (0.5f - pivot.y) * rect.h};
}

// item's fit: an unknown one counts as stretch, and the first mistake an object meets is logged.
static uint8_t fit_of(ui_object *u, const ui_item *item) {
    uint8_t fit = item->element->fit;
    if (fit <= COG_UI_FIT_COVER) return fit;
    if (!u->logged) {
        core_api->log(COG_LOG_ERROR, "ui_api->update: entity %u: fit %u is unknown, counted as 0", item->entity.index, fit);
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

// Records into u's buffer item's cog_sprite showing sprite over rect in color, where it changed or restamp is set:
// whether it recorded any. Gives item its anchor, where the sprite's pivot lies.
static bool derive_sprite(ui_object *u, ui_item *item, cog_gfx_sprite sprite, cog_vec2 pivot, cog_rect rect, cog_color color,
                          bool restamp) {
    item->anchor = ui_pivot_in(rect, pivot);
    // A sprite of no area shows nothing, where a size of 0 would draw it at its pixels'.
    const cog_sprite derived = {sprite, {rect.w, rect.h}, rect.w > 0 && rect.h > 0 ? color : (cog_color){}};
    bool written = remove_present(u, item->entity, item->record, ui_scene.text);
    const cog_sprite *sprite_now = item_read(item, ui_scene.sprite);
    if (restamp || !sprite_now || sprite_now->sprite.id != derived.sprite.id || sprite_now->size.x != derived.size.x ||
        sprite_now->size.y != derived.size.y || memcmp(&sprite_now->color, &derived.color, sizeof derived.color)) {
        ecs_api->command_buffer_set_or_add(u->buffer, &item->entity, 1, ui_scene.sprite, &derived);
        written = true;
    }
    return written;
}

// Records into u's buffer item's cog_text showing text in color, where it changed or restamp is set: whether it
// recorded any. Gives item its anchor, where the text's pivot lies on the block layout placed.
static bool derive_text(ui_object *u, ui_item *item, cog_gfx_text text, cog_color color, bool restamp) {
    item->anchor = ui_pivot_in(item->text, gfx_api->text_get_info(text).style.pivot);
    const cog_text derived = {.text = text, .color = color};
    bool written = remove_present(u, item->entity, item->record, ui_scene.sprite);
    const cog_text *text_now = item_read(item, ui_scene.text);
    if (restamp || !text_now || text_now->text.id != derived.text.id ||
        memcmp(&text_now->color, &derived.color, sizeof color) ||
        memcmp(&text_now->outline_color, &derived.outline_color, sizeof color) || text_now->outline_width != 0) {
        ecs_api->command_buffer_set_or_add(u->buffer, &item->entity, 1, ui_scene.text, &derived);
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

// The entry of looks for the highest of states it has one for, the last for that state among several: NULL for none.
static const cog_ui_look *look_for(const cog_ui_looks *looks, uint32_t states) {
    for (uint32_t state = 1u << 31; looks && state; state >>= 1) {
        if (!(states & state)) continue;
        for (uint32_t i = 4; i-- > 0;)
            if (looks->looks[i].states & state) return &looks->looks[i];
    }
    return nullptr;
}

// Records into u's buffer item's cog_material, where it changed, the one the item at from set, UINT32_MAX for none,
// text telling its text_material from its material, with a copy of the instance component the material's desc names
// from that item, onto *shown, ui's mark, which it brings up to date: or, where none is set, taking away what ui
// derived. Whether it recorded any.
static bool derive_material(ui_object *u, const ui_item *item, uint32_t from, bool text, ui_shown *shown) {
    bool written = false;
    cog_component copy = 0;
    const void *source = nullptr;
    if (from != UINT32_MAX) {
        const ui_item *setter = &u->items[from];
        cog_material material = text ? setter->element->text_material : setter->element->material;
        const cog_material *now = item_read(item, ui_scene.material);
        if (!now || now->id != material.id) {
            ecs_api->command_buffer_set_or_add(u->buffer, &item->entity, 1, ui_scene.material, &material);
            written = true;
        }
        shown->material = true;
        cog_material_desc desc;
        // The setter's own is the game's; a desc not loaded yet names none until it is.
        if (setter != item && scene_api->material_desc(material, &desc, "ui_api->update") && desc.instance_component) {
            copy = desc.instance_component;
            source = item_read(setter, copy);
        }
    } else if (shown->material) {
        written |= remove_present(u, item->entity, item->record, ui_scene.material);
        shown->material = false;
    }
    if (shown->copied && (shown->copied != copy || !source))
        written |= remove_present(u, item->entity, item->record, shown->copied);
    shown->copied = 0;
    if (!source) return written;
    const void *now = item_read(item, copy);
    if (!now || memcmp(now, source, cog_table_size(item->record->table, copy))) {
        ecs_api->command_buffer_set_or_add(u->buffer, &item->entity, 1, copy, source);
        written = true;
    }
    shown->copied = copy;
    return written;
}

// The clip of what is inside a scroll area and not cut: one that cuts nothing.
static const cog_rect uncut = {-1e30f, -1e30f, 2e30f, 2e30f};

// Records into u's buffer item's cog_clip, where it changed: what ui_clip left it, cut to its content box where cover
// is set, or to its box where it scrolls what it shows or is a field whose text sticks out of it, in its own space around its anchor, +Y up, and empty where it
// is wholly clipped away, so it does not change as the element moves; inside a scroll area, one that cuts nothing where
// it is not cut, so a row that scrolls into or out of a cut keeps its archetype and its chunk; or, where it is not cut,
// taking away the clip ui derived, as *shown, ui's mark, says. Brings *shown up to date. Whether it recorded any.
static bool derive_clip(ui_object *u, ui_item *item, bool cover, ui_shown *shown) {
    bool before = shown->clipped,
         scrolled = item->range.x > 0 || item->range.y > 0 || (item->field && ui_field_cuts_text(item));
    shown->clipped = item->clipped || cover || scrolled || item->in_scroll;
    if (!shown->clipped) return before && remove_present(u, item->entity, item->record, ui_scene.clip);
    bool to_own = cover || scrolled;
    cog_rect own = cover ? item->box.content : item->box.rect;
    cog_rect cut = item->clipped ? (to_own ? ui_intersection(own, item->clip) : item->clip) : own;
    const cog_clip clip = {!item->clipped && !to_own ? uncut
                           : cut.w > 0 && cut.h > 0
                               ? (cog_rect){cut.x - item->anchor.x, item->anchor.y - cut.y - cut.h, cut.w, cut.h}
                               : (cog_rect){0}};
    const cog_clip *clip_now = item_read(item, ui_scene.clip);
    if (clip_now && !memcmp(clip_now, &clip, sizeof clip)) return false;
    ecs_api->command_buffer_set_or_add(u->buffer, &item->entity, 1, ui_scene.clip, &clip);
    return true;
}

// Records into u's buffer what item shows, where it changed, with ui's mark and its clip: its sprite in its content box
// as its fit says, or a colour panel's white sprite over its box, or its text, in its colour times its tint, each as
// the look for its states replaces them, and the material set nearest at or above it for what it shows; or, where it
// shows nothing, taking away what ui derived. Whether it recorded any. Gives item its anchor: where what it shows has
// its pivot, else anchor_of's, free_root saying whether it is a free root.
static bool derive_shown(ui_object *u, ui_item *item, bool free_root) {
    const cog_ui_element *element = item->element;
    item->anchor = anchor_of(item, free_root);
    bool panel = !element->sprite.id && !element->text.id;
    if (panel && is_zero(element->color)) return take_away(u, item->entity, item->record);
    if (element->sprite.id && element->text.id && !u->logged) {
        core_api->log(COG_LOG_ERROR, "ui_api->update: entity %u shows a sprite and a text: the sprite draws",
                item->entity.index);
        u->logged = true;
    }
    const cog_ui_look *look =
        look_for(item->states ? item_read(item, looks_component) : nullptr, item->states);
    cog_color color = look && !is_zero(look->color) ? look->color : element->color;
    color = multiply(white_for_zero(color), item->tint);
    const ui_shown *before = item_read(item, shown_component);
    ui_shown shown = before ? *before : (ui_shown){};
    bool text = !panel && !element->sprite.id;
    uint32_t from = text ? item->text_material_from : item->material_from;
    // A material ui takes away leaves the entity none: what it shows is stamped again, so scene gives it its own.
    bool restamp = shown.material && from == UINT32_MAX;
    bool written = derive_material(u, item, from, text, &shown);
    bool cover = false;
    if (!text) {
        if (panel && !u->white.id) u->white = gfx_api->sprite_get("cog:sprites/white");
        cog_gfx_sprite sprite = look && look->sprite.id ? look->sprite : panel ? u->white : element->sprite;
        cog_gfx_sprite_info info = gfx_api->sprite_get_info(sprite);
        uint8_t fit = panel ? COG_UI_FIT_STRETCH : fit_of(u, item);
        cover = fit == COG_UI_FIT_COVER;
        cog_rect rect = fitted(panel ? item->box.rect : item->inner, info.design_size, fit);
        written |= derive_sprite(u, item, sprite, info.desc.pivot, rect, color, restamp);
    } else {
        written |= derive_text(u, item, element->text, color, restamp);
    }
    written |= derive_clip(u, item, cover, &shown);
    if (!before || before->clipped != shown.clipped || before->material != shown.material ||
        before->copied != shown.copied) {
        ecs_api->command_buffer_set_or_add(u->buffer, &item->entity, 1, shown_component, &shown);
        written = true;
    }
    return written;
}

// Records into u's buffer item's position, box and what it shows where they changed: a root's position under its
// camera, from view, and any other's under its parent's anchor, +Y up, a transform added where it has none. The
// position of a free root, where free_root says the subtree is under one, is the game's, a transform at the origin
// added where it has none.
static bool write_back(ui_object *u, uint32_t i, ui_view view, bool free_root) {
    ui_item *item = &u->items[i];
    uint32_t parent = u->parents[i];
    const ui_item *above = parent == UINT32_MAX ? nullptr : &u->items[parent];
    item->tint = multiply(white_for_zero(item->element->tint), above ? above->tint : white);
    // Its own states, ui's, and its parent's, of which a floating element takes none, and a scrollbar's track neither
    // hovered nor pressed, which the pointer on it alone gives it.
    uint32_t inherited = above && !(item->element->flags & COG_UI_FLOATING) ? above->states : 0;
    if (ui_is_track(item))
        inherited &= ~(uint32_t)(COG_UI_HOVERED | COG_UI_PRESSED);
    item->states = item->element->states | item->ui_states | inherited;
    item->material_from = item->element->material.id ? i : above ? above->material_from : UINT32_MAX;
    item->text_material_from = item->element->text_material.id ? i : above ? above->text_material_from : UINT32_MAX;
    bool placed_by_the_game = free_root && parent == UINT32_MAX;
    bool written = derive_shown(u, item, placed_by_the_game);
    if (item->flags & UI_SCROLLS) written |= ui_write_scroll(u, i);
    cog_vec2 origin = parent == UINT32_MAX ? view.half : u->items[parent].anchor;
    cog_vec3 position = {item->anchor.x - origin.x, origin.y - item->anchor.y, 0};
    const cog_transform *transform = item_read(item, ui_scene.transform);
    if (!transform) {
        const cog_transform added = {placed_by_the_game ? (cog_vec3){0, 0, 0} : position, cog_quat_identity(),
                                     {1, 1, 1}};
        ecs_api->command_buffer_add(u->buffer, &item->entity, 1, ui_scene.transform, &added);
        written = true;
    } else if (!placed_by_the_game && !item->out_of_sight &&
               (transform->position.x != position.x || transform->position.y != position.y ||
                transform->position.z != position.z)) {
        // What is out of sight keeps its transform until it shows again, so a scroll stamps none of it.
        cog_transform moved = *transform;
        moved.position = position;
        ecs_api->command_buffer_set(u->buffer, &item->entity, 1, ui_scene.transform, &moved);
        written = true;
    }
    const cog_ui_box *box = item_read(item, box_component);
    if (!box || memcmp(box, &item->box, sizeof *box)) {
        ecs_api->command_buffer_set_or_add(u->buffer, &item->entity, 1, box_component, &item->box);
        written = true;
    }
    return written;
}

// Logs, once an object, a text that two elements wrapped at two widths in this update, each overwriting the other's.
static void check_widths(ui_object *u) {
    for (uint32_t i = 0; i < u->count && !u->logged_widths; i++) {
        const ui_item *item = &u->items[i];
        if (item->wrapped < 0) continue;
        for (uint32_t j = i + 1; j < u->count; j++) {
            const ui_item *other = &u->items[j];
            if (other->wrapped < 0 || other->element->text.id != item->element->text.id ||
                other->wrapped == item->wrapped)
                continue;
            core_api->log(COG_LOG_ERROR,
                    "ui_api->update: entities %u and %u wrap one text at %g and %g, each overwriting the other: two "
                    "widths need two texts",
                    item->entity.index, other->entity.index, (double)item->wrapped, (double)other->wrapped);
            u->logged_widths = true;
            break;
        }
    }
}

// Whether parent, an element's, is an orthographic camera, which makes the element a root laid out in its viewport.
static bool is_camera_root_parent(const ui_object *u, cog_entity parent) {
    const cog_camera *camera = parent.index ? ui_read(u, parent, ui_scene.camera) : nullptr;
    return camera && camera->projection == COG_CAMERA_ORTHOGRAPHIC;
}

// item's offset, or 0 for one not finite, the first mistake an object meets logged.
static cog_vec2 offset_of(ui_object *u, const ui_item *item) {
    cog_vec2 offset = item->element->offset;
    if (isfinite(offset.x) && isfinite(offset.y)) return offset;
    if (!u->logged) {
        core_api->log(COG_LOG_ERROR, "ui_api->update: entity %u: an offset that is not finite counts as 0", item->entity.index);
        u->logged = true;
    }
    return (cog_vec2){};
}

// Slides each item of the root at start, just laid out, by its offset and its ancestors', unrounded: its box, its
// content box and its text's block. A free root's own offset does nothing, as the game places it.
static void slide(ui_object *u, uint32_t start, bool free_root) {
    for (uint32_t i = start; i < start + u->items[start].length; i++) {
        ui_item *item = &u->items[i];
        uint32_t parent = u->parents[i];
        cog_vec2 own = free_root && parent == UINT32_MAX ? (cog_vec2){} : offset_of(u, item);
        cog_vec2 above = parent == UINT32_MAX ? (cog_vec2){} : u->items[parent].slid;
        item->slid = (cog_vec2){above.x + own.x, above.y + own.y};
        if (!item->slid.x && !item->slid.y) continue;
        cog_rect *rects[] = {&item->box.rect, &item->box.content, &item->text, &item->inner};
        for (uint32_t r = 0; r < 4; r++) rects[r]->x += item->slid.x, rects[r]->y += item->slid.y;
    }
}

// Reads for each item of the root at start, the root index'th, what ui_api->input's hit tests need of it, a parent's
// before its children's, and ui's states as cog_ui_state holds them. A cursor that is no cog_cursor counts as none of
// its own, the first mistake an object meets logged.
static void prepare(ui_object *u, uint32_t start, uint32_t root) {
    for (uint32_t i = start; i < start + u->items[start].length; i++) {
        ui_item *item = &u->items[i];
        const cog_ui_element *element = item->element;
        uint32_t parent = u->parents[i];
        item->root = root;
        // A field takes focus, and what takes focus or is dragged is a target, as a scrollbar's part is.
        item->flags = ui_layout_flags(item) | (item->field ? COG_UI_FOCUSABLE : 0);
        item->flags |= item->flags & (COG_UI_FOCUSABLE | COG_UI_DRAGGABLE) || item->part ? COG_UI_TARGET : 0;
        item->cursor = element->cursor;
        if (item->flags & COG_UI_OWN_CURSOR && element->cursor > COG_CURSOR_MOVE) {
            item->flags &= ~(uint32_t)COG_UI_OWN_CURSOR;
            if (!u->logged)
                core_api->log(COG_LOG_ERROR, "ui_api->update: entity %u: cursor %u is no cog_cursor, counted as none",
                        item->entity.index, element->cursor);
            u->logged = true;
        }
        item->shows = element->sprite.id || element->text.id || !is_zero(element->color);
        item->disabled = (element->states & COG_UI_DISABLED) ||
                         (parent != UINT32_MAX && !(element->flags & COG_UI_FLOATING) && u->items[parent].disabled);
        const cog_draw_order *order = item_read(item, ui_scene.draw_order);
        item->draw_order = order ? order->order : 0;
        const cog_ui_state *state = item_read(item, state_component);
        item->ui_states = state ? state->states : 0;
    }
}

// Where a free root's transform lies in its box's space, +Y down, before write_back derives what it shows: the pivot
// of its own sprite, colour panel or text, where it shows one, else its own pivot, as write_back finds with no look. So
// the pointer meets the root's plane where it lies from the layout's first hit tests, which come before write_back.
static cog_vec2 free_root_anchor(ui_object *u, const ui_item *item) {
    const cog_ui_element *element = item->element;
    if (element->text.id && !element->sprite.id)
        return ui_pivot_in(item->text, gfx_api->text_get_info(element->text).style.pivot);
    bool panel = !element->sprite.id && !is_zero(element->color);
    if (!element->sprite.id && !panel) return anchor_of(item, true);
    if (panel && !u->white.id) u->white = gfx_api->sprite_get("cog:sprites/white");
    cog_gfx_sprite_info info = gfx_api->sprite_get_info(panel ? u->white : element->sprite);
    cog_rect rect = panel ? item->box.rect : fitted(item->box.content, info.design_size, fit_of(u, item));
    return ui_pivot_in(rect, info.desc.pivot);
}

// Whether item, cut by ui_clip, is wholly clipped away.
static bool clipped_away(const ui_item *item) {
    return item->clipped && (item->clip.w <= 0 || item->clip.h <= 0);
}

void ui_place_root(ui_object *u, uint32_t root) {
    uint32_t start = u->roots[root].start;
    ui_view view = u->roots[root].view;
    bool free_root = !u->roots[root].camera.index;
    const cog_ui_element *element = u->items[start].element;
    ui_layout(&u->items[start],
              free_root ? (cog_rect){} : element->flags & COG_UI_COVER_SCREEN ? view.whole : view.area,
              free_root ? 0 : view.pixels, &u->logged);
    slide(u, start, free_root);
    ui_clip(&u->items[start]);
    if (free_root) u->items[start].anchor = free_root_anchor(u, &u->items[start]);
    ui_find_out_of_sight(u, start);
}

void ui_find_out_of_sight(ui_object *u, uint32_t start) {
    // From the last item up: wholly clipped away with each child.
    for (uint32_t i = start + u->items[start].length; i-- > start;) {
        ui_item *item = &u->items[i];
        item->out_of_sight = clipped_away(item);
        for (uint32_t child = i + 1, n = 0; item->out_of_sight && n < item->children; n++, child += u->items[child].length)
            item->out_of_sight = u->items[child].out_of_sight;
    }
}

// Lays out the root gathered at start in view, slides and cuts each item, and records the root, under camera, an
// orthographic one's entity, {0} for a free root's.
static void lay_out(ui_object *u, uint32_t start, ui_view view, cog_entity camera) {
    const cog_visibility *visibility = item_read(&u->items[start], ui_scene.visibility);
    u->roots = ui_grow(u->roots, &u->root_capacity, u->root_count + 1, sizeof *u->roots);
    u->roots[u->root_count] = (ui_root){
        .start = start, .view = view, .camera = camera, .layers = visibility ? visibility->layers : 1};
    ui_place_root(u, u->root_count);
    prepare(u, start, u->root_count++);
}

// Whether entity or a node above it is hidden.
static bool hidden_above(const ui_object *u, cog_entity entity) {
    for (; entity.index; entity = node_of(u, entity)->parent)
        if (hidden(cog_world_record(u->ecs, entity))) return true;
    return false;
}

// Gathers and lays out each free root, an element whose parent is neither an element nor an orthographic camera, at
// its own size, unless it or a node above it is hidden.
static void lay_out_free_roots(ui_object *u) {
    uint32_t chunk_count;
    const cog_chunk *chunks = ecs_api->query_chunks(u->elements, &chunk_count);
    for (uint32_t c = 0; c < chunk_count; c++) {
        const cog_entity *ids = (const cog_entity *)((const char *)chunks[c].base + chunks[c].offsets[0]);
        const cog_ui_element *elements = cog_chunk_column(&chunks[c], 0);
        const cog_node *nodes = cog_chunk_column(&chunks[c], 1);
        for (uint32_t row = 0; row < chunks[c].count; row++) {
            cog_entity parent = nodes[row].parent;
            if (parent.index && ui_read(u, parent, element_component)) continue;
            if (is_camera_root_parent(u, parent) || hidden_above(u, ids[row])) continue;
            uint32_t start = u->count;
            gather(u, ids[row], &elements[row]);
            lay_out(u, start, (ui_view){}, (cog_entity){});
        }
    }
}

// Keeps camera among the object's cameras drawing into the window, topmost first: by order, then the later entity, as
// scene draws them.
static void keep_window_camera(ui_object *u, ui_camera camera) {
    u->window_cameras =
        ui_grow(u->window_cameras, &u->window_camera_capacity, u->window_camera_count + 1, sizeof *u->window_cameras);
    uint32_t at = u->window_camera_count++;
    for (; at > 0; at--) {
        const ui_camera *above = &u->window_cameras[at - 1];
        if (above->order > camera.order || (above->order == camera.order && above->entity.index > camera.entity.index))
            break;
        u->window_cameras[at] = *above;
    }
    u->window_cameras[at] = camera;
}

void ui_update(cog_ui id) {
    ui_object *u = ui_usable(id, "ui_api->update");
    if (!u) return;
    cog_scene_tree *tree = scene_api->get_tree(u->scene, "ui_api->update");
    // Its pending stamps landed, as ecs_api->entity_read lands them, for the reads through ui_read.
    if (!ecs_api->world_head(u->world, "ui_api->update")) return;
    double began = metric_begin_timing(&update_time);
    scene_api->tree_settle(tree, u->ecs);
    bool written = forget_removed(u);
    u->count = 0;
    u->root_count = 0;
    u->window_camera_count = 0;
    uint32_t chunk_count;
    const cog_chunk *chunks = ecs_api->query_chunks(u->cameras, &chunk_count);
    for (uint32_t c = 0; c < chunk_count; c++) {
        const cog_entity *ids = (const cog_entity *)((const char *)chunks[c].base + chunks[c].offsets[0]);
        const cog_camera *cameras = cog_chunk_column(&chunks[c], 0);
        const cog_node *nodes = cog_chunk_column(&chunks[c], 1);
        for (uint32_t row = 0; row < chunks[c].count; row++) {
            const cog_camera *camera = &cameras[row];
            if (!camera->target.id)
                keep_window_camera(u, (ui_camera){.entity = ids[row],
                                                  .order = camera->order,
                                                  .layers = camera->layers ? camera->layers : 1,
                                                  .viewport = scene_api->camera_viewport(camera, platform_api->get_window_size())});
            if (camera->projection != COG_CAMERA_ORTHOGRAPHIC || hidden_above(u, ids[row])) continue;
            ui_view view = view_of(camera);
            const cog_ui_element *element;
            for (cog_entity root = element_from(u, nodes[row].first_child, &element); root.index;) {
                uint32_t start = u->count;
                gather(u, root, element);
                lay_out(u, start, view, ids[row]);
                root = element_from(u, u->items[start].next_sibling, &element);
            }
        }
    }
    lay_out_free_roots(u);
    ui_field_settle(u);
    ui_focus_settle(u);
    ui_settle_into_view(u);
    written |= ui_field_place(u, platform_api->loop_time());
    written |= ui_settle_states(u);
    for (uint32_t r = 0; r < u->root_count; r++) {
        const ui_root *root = &u->roots[r];
        bool free_root = !root->camera.index;
        for (uint32_t i = root->start; i < root->start + u->items[root->start].length; i++)
            written |= write_back(u, i, root->view, free_root);
    }
    u->kept = u->count;
    check_widths(u);
    if (written) ecs_api->command_buffer_apply(u->buffer, "ui_api->update");
    // With the free roots' anchors as write_back found them.
    ui_settle_cursor(u);
    metric_count(&elements_laid_out, u->count);
    metric_end_timing(&update_time, began);
}
