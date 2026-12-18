// ui objects over scenes, and their update (api.md, ui; architecture.md, UI).
//
// A ui object is one per scene, found in ui's own list of them; the scene knows nothing of it. Each update gathers the
// tree under each orthographic camera into one flat array, depth first, lays each root out in its camera's viewport,
// inside the window's safe area where the camera draws into the window, and writes back, through the object's own
// command buffer, applied at once, only the positions and boxes that changed, so a still screen writes and stamps
// nothing. Its arrays are kept from update to update, grown only, so a still screen allocates nothing either.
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
    if (element_component && box_component) return true;
    cog_fail_at_call(call, "cog_ui_element or cog_ui_box is a component's name already");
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

// Where a root's area lies: its camera's viewport, from its top left in the camera's units, the area within it, and
// half the viewport's size, which turns a root's box into its position under the camera.
typedef struct root_view {
    cog_rect area;
    cog_vec2 half;
} root_view;

typedef struct ui {
    cog_ui handle;
    cog_scene scene;
    cog_world world;
    cog_command_buffer buffer;
    cog_query cameras; // cog_camera and cog_node, read-only
    cog_query removed; // the rows that lost cog_ui_element
    ui_item *items;    // the flat array, every root's subtree after the one before
    uint32_t *parents; // each item's parent's index, UINT32_MAX for a root
    uint32_t count, capacity, parent_capacity;
    uint32_t kept; // the items the last update left in the array, whose widths wrapped to a ratio are kept
    bool logged;   // whether a mistake in an element was logged: only the first is
    bool logged_widths; // whether one text wrapped at two widths was logged: only the first is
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

// Records into u's buffer taking away the box of each entity that lost its element since the last update, and still
// lacks it: whether it recorded any.
static bool forget_removed(ui *u) {
    uint32_t count;
    const cog_chunk *chunks = cog_query_chunks(u->removed, &count);
    bool written = false;
    for (uint32_t i = 0; i < count; i++) {
        const cog_entity *ids = (const cog_entity *)((const char *)chunks[i].base + chunks[i].offsets[0]);
        for (uint32_t row = 0; row < chunks[i].count; row++) {
            if (cog_entity_read(u->world, ids[row], box_component) &&
                !cog_entity_read(u->world, ids[row], element_component)) {
                cog_command_buffer_remove(u->buffer, &ids[row], 1, box_component);
                written = true;
            }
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
    u->items[u->count] = (ui_item){
        .entity = entity,
        .element = cog_entity_read(u->world, entity, element_component),
        .length = 1,
        .baseline = -1,
        .ratio = ratio,
        .wrapped = -1};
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
    root_view view = {.area = {0, 0, viewport.w * unit, viewport.h * unit},
                      .half = {viewport.w * unit / 2, viewport.h * unit / 2}};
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

// Records into u's buffer item's position and box where they changed: a root's under its camera, from view, and any
// other's under its parent, +Y up, a transform added where it has none.
static bool write_back(ui *u, uint32_t i, root_view view) {
    const ui_item *item = &u->items[i];
    uint32_t parent = u->parents[i];
    cog_vec3 position = parent == UINT32_MAX
                            ? (cog_vec3){item->box.rect.x - view.half.x, view.half.y - item->box.rect.y, 0}
                            : (cog_vec3){item->box.rect.x - u->items[parent].box.rect.x,
                                         u->items[parent].box.rect.y - item->box.rect.y, 0};
    bool written = false;
    const cog_transform *transform = cog_entity_read(u->world, item->entity, cog_transform_component());
    if (!transform) {
        const cog_transform added = {position, cog_quat_identity(), {1, 1, 1}};
        cog_command_buffer_add(u->buffer, &item->entity, 1, cog_transform_component(), &added);
        written = true;
    } else if (transform->position.x != position.x || transform->position.y != position.y ||
               transform->position.z != position.z) {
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
                ui_layout(&u->items[start], view.area, &u->logged);
                for (uint32_t i = start; i < u->count; i++) written |= write_back(u, i, view);
                root = element_from(u, node_of(u, root)->next_sibling);
            }
        }
    }
    u->kept = u->count;
    check_widths(u);
    if (written) ecs_command_buffer_apply(u->buffer, __func__);
}
