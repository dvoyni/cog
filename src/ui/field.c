// Text fields (api.md, ui; architecture.md, UI, Text fields): editing apart from focus, typing, Backspace and Delete
// into the game's own cog_gfx_text, the limits, the selection, platform's text input, and the caret children.
//
// Go's rules at 6986f91c (libs/ui/textfield.go, editedtext.go and the plugin's editedtextfieldteller.go), with entities
// in place of its IDs and the game's text in place of the string Go's game held and answered edits to: ui writes the
// edit into the text itself, so typing costs the game no calls. A character is gfx's, cog_gfx_next_character's. What
// cog_ui_input does to editing is told at once, among the pointer's and focus's interactions in the order it happened;
// what the game's calls and a layout do between inputs is told at the next, as the difference between what the game
// was last told is edited and what is.

#include "core/core.h"
#include "ecs/ecs.h"
#include "gfx/gfx.h"
#include "platform/platform.h"
#include "scene/scene.h"
#include "ui/ui.h"
#include "cog.h"

#include <math.h>
#include <string.h>

// Go's default: the caret shows, then hides, for this many seconds each.
static const float default_caret_blink_time = 0.53f;

void (*ui_set_text_input)(cog_text_input kind) = cog_set_text_input;

static cog_component field_component, selection_component;

cog_component cog_ui_field_component(void) {
    return field_component;
}

cog_component cog_ui_selection_component(void) {
    return selection_component;
}

bool ui_field_register(void) {
    if (!field_component) field_component = cog_component_register("cog_ui_field", sizeof(cog_ui_field));
    if (!selection_component)
        selection_component = cog_component_register("cog_ui_selection", sizeof(cog_ui_selection));
    return field_component && selection_component;
}

void ui_field_destroy(ui_object *u) {
    if (u->editing.entity.index) ui_set_text_input(COG_TEXT_INPUT_OFF);
    cog_free(u->editing.typed);
    cog_free(u->editing.result);
}

bool ui_field_edits(const ui_object *u, cog_entity entity) {
    return u->editing.entity.index && scene_same_entity(u->editing.entity, entity);
}

// ---- the string, by gfx's characters

// The start of the character holding offset in string, an offset past its end standing for the end.
static uint32_t snap(const char *string, uint32_t offset) {
    const char *at = string;
    while (*at) {
        const char *next = at;
        cog_gfx_next_character(&next);
        if ((uint32_t)(next - string) > offset) break;
        at = next;
    }
    return (uint32_t)(at - string);
}

// The start of the character before the one at offset, a character's start: offset itself at the string's start.
static uint32_t character_before(const char *string, uint32_t offset) {
    uint32_t before = 0;
    for (const char *at = string; (uint32_t)(at - string) < offset;) {
        before = (uint32_t)(at - string);
        cog_gfx_next_character(&at);
    }
    return before;
}

static uint32_t count_characters(const char *string) {
    uint32_t count = 0;
    for (const char *at = string; *at; count++) cog_gfx_next_character(&at);
    return count;
}

// Whether code_point is never typed: a control character, or a line or paragraph separator.
static bool is_never_typed(uint32_t code_point) {
    return code_point < 0x20 || (code_point >= 0x7F && code_point < 0xA0) || code_point == 0x2028 ||
           code_point == 0x2029;
}

// Writes code_point as UTF-8 at out, which has room for 4 bytes: how many it wrote.
static uint32_t encode(uint32_t code_point, char *out) {
    if (code_point < 0x80) {
        out[0] = (char)code_point;
        return 1;
    }
    if (code_point < 0x800) {
        out[0] = (char)(0xC0 | code_point >> 6);
        out[1] = (char)(0x80 | (code_point & 0x3F));
        return 2;
    }
    if (code_point < 0x10000) {
        out[0] = (char)(0xE0 | code_point >> 12);
        out[1] = (char)(0x80 | (code_point >> 6 & 0x3F));
        out[2] = (char)(0x80 | (code_point & 0x3F));
        return 3;
    }
    out[0] = (char)(0xF0 | code_point >> 18);
    out[1] = (char)(0x80 | (code_point >> 12 & 0x3F));
    out[2] = (char)(0x80 | (code_point >> 6 & 0x3F));
    out[3] = (char)(0x80 | (code_point & 0x3F));
    return 4;
}

// ---- telling

// The pointer, in the units of the item at item's root, through the topmost camera that shows it: {0, 0} where it is
// gone or none shows it.
static cog_vec2 pointer_in(const ui_object *u, uint32_t item) {
    ui_sight sight;
    if (item == UINT32_MAX || ui_root_rank(u, u->items[item].root, &sight) == UINT32_MAX) return (cog_vec2){0, 0};
    return ui_position_in(u, &sight, u->pointer.position);
}

// The pointer, in the units of the root of entity, at hint in the flat array where it still is there.
static cog_vec2 pointer_at(const ui_object *u, cog_entity entity, uint32_t hint) {
    return pointer_in(u, ui_find_item(u, entity, hint));
}

static void tell(ui_object *u, cog_entity entity, cog_ui_interaction_kind kind) {
    ui_tell(u, entity, kind, 0, pointer_at(u, entity, u->editing.item));
}

// ---- starting and ending

// The text entity shows, as the world holds it now, since the game may have drained its buffers since the last layout:
// {0} where it is gone or shows none.
static cog_gfx_text text_of(const ui_object *u, cog_entity entity) {
    const cog_ui_element *element = cog_entity_read(u->world, entity, cog_ui_element_component());
    return element ? element->text : (cog_gfx_text){};
}

// The string of text, "" for none.
static const char *string_of(cog_gfx_text text) {
    const char *string = text.id ? ui_text_get_info(text).string : nullptr;
    return string ? string : "";
}

// Whether the item at i can be edited: a field, not disabled, laid out where the window's pointer reaches it, showing a
// text.
static bool editable(const ui_object *u, uint32_t i) {
    const ui_item *item = &u->items[i];
    return item->field && !item->disabled && ui_focus_can_keep(u, i) && text_of(u, item->entity).id;
}

// Gives focus back to what had it before a click gave it field, where field still has it: told at once where
// cog_ui_input runs. Focus stays on field where what had it is gone, out of sight or outside the innermost focus keeper.
static void give_focus_back(ui_object *u, cog_entity field) {
    ui_editing *e = &u->editing;
    if (!e->gives_back) return;
    e->gives_back = false;
    if (!scene_same_entity(u->focus.entity, field)) return;
    uint32_t item = UINT32_MAX;
    if (e->focus_back.index) {
        item = ui_find_item(u, e->focus_back, UINT32_MAX);
        if (item == UINT32_MAX || !ui_focus_can_keep(u, item)) return;
    }
    if (e->in_input) ui_focus_move(u, item);
    else ui_focus_place(u, item);
}

// Ends editing, the field submitted first where submit says: told at once where cog_ui_input runs, and otherwise at the
// next. Turns text input off, and gives focus back where a click gave it the field.
static void stop(ui_object *u, bool submit) {
    ui_editing *e = &u->editing;
    cog_entity field = e->entity;
    if (!field.index) return;
    e->entity = (cog_entity){};
    ui_set_text_input(COG_TEXT_INPUT_OFF);
    if (e->in_input) {
        if (submit) tell(u, field, COG_UI_SUBMIT);
        tell(u, field, COG_UI_EDIT_END);
        e->told = (cog_entity){};
    }
    give_focus_back(u, field);
}

// Records into u's buffer the selection, where it changed, onto the field it is of, while that is an element.
static void write_selection(ui_object *u) {
    ui_editing *e = &u->editing;
    if (!e->dirty) return;
    e->dirty = false;
    if (!cog_entity_read(u->world, e->written, cog_ui_element_component())) return;
    const cog_ui_selection *now = cog_entity_read(u->world, e->written, selection_component);
    if (now && !memcmp(now, &e->selection, sizeof *now)) return;
    cog_command_buffer_set_or_add(u->buffer, &e->written, 1, selection_component, &e->selection);
    e->recorded = true;
}

// Takes what write_selection recorded since it was last taken: whether it recorded any.
static bool take_recorded(ui_editing *e) {
    bool recorded = e->recorded;
    e->recorded = false;
    return recorded;
}

static void set_selection(ui_editing *e, cog_ui_selection selection) {
    e->selection = selection;
    e->written = e->entity;
    e->dirty = true;
}

// Starts editing the field at item, ending another's, its selection as given, now: the keys held then type nothing
// until they are released. Told at once where cog_ui_input runs, and otherwise at the next. Of the field edited
// already, sets its selection alone.
static void start(ui_object *u, uint32_t item, cog_ui_selection selection, double now) {
    ui_editing *e = &u->editing;
    cog_entity field = u->items[item].entity;
    e->typed_at = now;
    if (ui_field_edits(u, field)) {
        set_selection(e, selection);
        return;
    }
    stop(u, false);
    // The selection of a field edited before is kept, written before this one's.
    write_selection(u);
    e->entity = field;
    e->item = item;
    e->gives_back = false;
    e->taken = true;
    memcpy(e->used, e->held, sizeof e->used);
    set_selection(e, selection);
    const cog_ui_field *declared = cog_entity_read(u->world, field, field_component);
    cog_text_input kind = declared ? declared->kind : COG_TEXT_INPUT_OFF;
    if (kind == COG_TEXT_INPUT_OFF)
        kind = ui_text_get_info(text_of(u, field)).style.mask ? COG_TEXT_INPUT_PASSWORD : COG_TEXT_INPUT_TEXT;
    ui_set_text_input(kind);
    if (!e->in_input) return;
    tell(u, field, COG_UI_EDIT_START);
    e->told = field;
}

// A bare caret at offset.
static cog_ui_selection caret_at(uint32_t offset) {
    return (cog_ui_selection){offset, offset};
}

// ---- editing the string

// string with its bytes from from up to to replaced by count bytes of inserted, built in the editing's scratch.
static const char *spliced(ui_editing *e, const char *string, uint32_t from, uint32_t to, const char *inserted,
                           uint32_t count) {
    uint32_t length = (uint32_t)strlen(string);
    e->result = ui_grow(e->result, &e->result_capacity, length - (to - from) + count + 1, 1);
    memcpy(e->result, string, from);
    memcpy(e->result + from, inserted, count);
    memcpy(e->result + from + count, string + to, length - to + 1);
    return e->result;
}

// Replaces the bytes of string, the field edited's text's, from from up to to, with count bytes of inserted, now:
// writes the result into the text, puts the caret after what was inserted, and tells COG_UI_EDIT.
static void replace(ui_object *u, cog_gfx_text text, const char *string, uint32_t from, uint32_t to,
                    const char *inserted, uint32_t count, double now) {
    ui_editing *e = &u->editing;
    ui_text_update(text, spliced(e, string, from, to, inserted, count), nullptr);
    set_selection(e, caret_at(from + count));
    e->typed_at = now;
    tell(u, e->entity, COG_UI_EDIT);
}

// The selection of the field edited in string, its start in *from and its end in *to, each snapped to a character's
// start.
static void selected(const ui_editing *e, const char *string, uint32_t *from, uint32_t *to) {
    uint32_t anchor = snap(string, e->selection.anchor), caret = snap(string, e->selection.caret);
    *from = anchor < caret ? anchor : caret;
    *to = anchor < caret ? caret : anchor;
}

// Types utf8 into the field edited over its selection, now: each code point the field allows that is ever typed, as
// many as fit within its maximum length. Where none is left, nothing changes and the selection stays.
static void insert(ui_object *u, const char *utf8, double now) {
    ui_editing *e = &u->editing;
    cog_gfx_text text = text_of(u, e->entity);
    const cog_ui_field *field = cog_entity_read(u->world, e->entity, field_component);
    if (!text.id || !field) return;
    // What is typed, re-encoded, so a byte that starts no code point is U+FFFD.
    uint32_t count = 0;
    e->typed = ui_grow(e->typed, &e->typed_capacity, (uint32_t)strlen(utf8) * 3 + 1, 1);
    for (const char *at = utf8; *at;) {
        uint32_t code_point = cog_gfx_next_codepoint(&at);
        if (is_never_typed(code_point) || (field->allow && !field->allow(field->allow_payload, code_point))) continue;
        count += encode(code_point, e->typed + count);
    }
    const char *string = string_of(text);
    uint32_t from, to;
    selected(e, string, &from, &to);
    // The longest start of what is typed the maximum length leaves room for, shortened a code point at a time: a mark
    // is of the character before it, so it adds none.
    while (count && field->max_length) {
        if (count_characters(spliced(e, string, from, to, e->typed, count)) <= field->max_length) break;
        do count--;
        while (count && (e->typed[count] & 0xC0) == 0x80);
    }
    if (count) replace(u, text, string, from, to, e->typed, count, now);
}

// Deletes the selection of the field edited, or where it is a bare caret, the character after it, forward, or before
// it, now.
static void delete(ui_object *u, bool forward, double now) {
    ui_editing *e = &u->editing;
    cog_gfx_text text = text_of(u, e->entity);
    if (!text.id) return;
    const char *string = string_of(text);
    uint32_t from, to;
    selected(e, string, &from, &to);
    if (from == to && forward) {
        const char *at = string + from;
        if (*at) cog_gfx_next_character(&at);
        to = (uint32_t)(at - string);
    } else if (from == to) {
        from = character_before(string, from);
    }
    if (from != to) replace(u, text, string, from, to, "", 0, now);
}

// ---- cog_ui_input

static bool has_key(const uint64_t *keys, uint16_t key) {
    return keys[key / 64] >> (key % 64) & 1;
}

static void set_key(uint64_t *keys, uint16_t key, bool down) {
    if (down) keys[key / 64] |= 1ull << (key % 64);
    else keys[key / 64] &= ~(1ull << (key % 64));
}

void ui_field_begin(ui_object *u) {
    ui_editing *e = &u->editing;
    e->in_input = true;
    e->taken = e->entity.index;
    // What the game and the layouts did since the last.
    if (!scene_same_entity(e->told, e->entity)) {
        if (e->told.index) ui_tell(u, e->told, COG_UI_EDIT_END, 0, pointer_at(u, e->told, UINT32_MAX));
        if (e->entity.index) tell(u, e->entity, COG_UI_EDIT_START);
        e->told = e->entity;
    }
    // Focus the game or a layout moved off the field ends editing, before that focus is told of.
    const ui_focus *f = &u->focus;
    if (e->entity.index && !scene_same_entity(f->told, f->entity) && !scene_same_entity(f->entity, e->entity))
        stop(u, false);
    if (!e->entity.index || e->dirty) return;
    const cog_ui_selection *selection = cog_entity_read(u->world, e->entity, selection_component);
    if (selection) e->selection = *selection;
}

bool ui_field_key(ui_object *u, const cog_input_event *event, double now) {
    ui_editing *e = &u->editing;
    uint16_t key = event->key;
    if (key == COG_KEY_UNKNOWN || key >= COG_KEY_COUNT) return false;
    bool used = has_key(e->used, key);
    switch (event->kind) {
    case COG_INPUT_KEY_PRESS:
        // Pressed anew, its release went unseen.
        set_key(e->used, key, false);
        used = false;
        [[fallthrough]];
    case COG_INPUT_KEY_REPEAT:
        set_key(e->held, key, true);
        e->last_key = key;
        break;
    default:
        set_key(e->held, key, false);
        set_key(e->used, key, false);
        if (e->last_key == key) e->last_key = COG_KEY_UNKNOWN;
        return false;
    }
    if (!e->entity.index) return false;
    if (used) return true;
    bool pressed = event->kind == COG_INPUT_KEY_PRESS;
    const cog_ui_binding *actions = u->focus.bindings.actions;
    if (key == COG_KEY_BACKSPACE || key == COG_KEY_DELETE) {
        delete(u, key == COG_KEY_DELETE, now);
    } else if (key == COG_KEY_ENTER || key == COG_KEY_KP_ENTER) {
        // A repeat never submits.
        if (pressed) stop(u, true);
    } else if (ui_binds_key(&actions[COG_UI_ACTION_DISMISS], key)) {
        // The first cancel ends editing and is used up; the next reaches a keeper.
        if (pressed) stop(u, false);
    } else if (ui_binds_key(&actions[COG_UI_ACTION_NEXT], key) ||
               ui_binds_key(&actions[COG_UI_ACTION_PREVIOUS], key)) {
        // Next and previous move focus, which ends editing.
        return false;
    }
    // The keys that type or edit are the field's, so the rest act on nothing else.
    return true;
}

void ui_field_text(ui_object *u, const cog_input_event *event, double now) {
    ui_editing *e = &u->editing;
    if (!e->entity.index || !event->text) return;
    // What a key held as editing started types is not typed.
    if (e->last_key != COG_KEY_UNKNOWN && has_key(e->used, e->last_key)) return;
    insert(u, event->text, now);
}

// The caret place nearest the pointer in the text of the field at item.
static uint32_t offset_at_pointer(const ui_object *u, uint32_t item) {
    const ui_item *field = &u->items[item];
    cog_gfx_text text = text_of(u, field->entity);
    cog_vec2 origin = ui_pivot_in(field->text, ui_text_get_info(text).style.pivot);
    cog_vec2 point = pointer_in(u, item);
    return cog_gfx_text_get_offset_at(text, (cog_vec2){point.x - origin.x, origin.y - point.y});
}

void ui_field_pressed(ui_object *u, uint32_t item, uint8_t button, double now) {
    ui_editing *e = &u->editing;
    bool on_field = item != UINT32_MAX && ui_field_edits(u, u->items[item].entity);
    if (e->entity.index && !on_field) stop(u, false);
    if (button != COG_MOUSE_LEFT || item == UINT32_MAX || !editable(u, item)) return;
    start(u, item, caret_at(offset_at_pointer(u, item)), now);
}

void ui_field_clicked(ui_object *u, uint32_t item) {
    ui_editing *e = &u->editing;
    if (!ui_field_edits(u, u->items[item].entity) || scene_same_entity(u->focus.entity, e->entity)) return;
    e->focus_back = u->focus.entity;
    e->gives_back = true;
}

void ui_field_focus_clicked(ui_object *u, uint32_t item, double now) {
    if (!editable(u, item) || ui_field_edits(u, u->items[item].entity)) return;
    start(u, item, caret_at((uint32_t)strlen(string_of(text_of(u, u->items[item].entity)))), now);
}

bool ui_field_act(ui_object *u, cog_ui_action action, bool repeat) {
    ui_editing *e = &u->editing;
    if (!e->entity.index) return false;
    if (action == COG_UI_ACTION_PRESS) {
        // The press action presses what has focus, unless that is the field edited.
        if (!scene_same_entity(u->focus.entity, e->entity)) return false;
        if (!repeat) stop(u, true);
        return true;
    }
    if (action != COG_UI_ACTION_DISMISS) return false;
    // The first cancel ends editing and is used up; the next reaches a keeper.
    if (!repeat) stop(u, false);
    return true;
}

void ui_field_focus_moves(ui_object *u, uint32_t i) {
    ui_editing *e = &u->editing;
    if (e->entity.index && (i == UINT32_MAX || !scene_same_entity(u->items[i].entity, e->entity))) stop(u, false);
}

bool ui_field_end(ui_object *u) {
    ui_editing *e = &u->editing;
    e->in_input = false;
    write_selection(u);
    if (take_recorded(e)) ecs_command_buffer_apply(u->buffer, "cog_ui_input");
    return e->taken || e->entity.index;
}

// ---- cog_ui_update

// Whether the caret shows, now: steadily, or in the first half of each blink since the field was last typed into.
static bool caret_shown(const ui_object *u, double now) {
    if (u->settings.steady_caret) return true;
    float blink = u->settings.caret_blink_time ? u->settings.caret_blink_time : default_caret_blink_time;
    return (uint64_t)floor((float)(now - u->editing.typed_at) / blink) % 2 == 0;
}

// Places the item at i, a caret child of the field at field, at the caret of the field's text, as high as its line,
// cut to the field's box, where shows says, and hides it otherwise, cut to nothing.
static void place_caret(ui_object *u, uint32_t i, uint32_t field, bool shows) {
    ui_item *caret = &u->items[i];
    const ui_item *owner = &u->items[field];
    if (!shows) {
        caret->clipped = true;
        caret->clip = (cog_rect){caret->box.rect.x, caret->box.rect.y, 0, 0};
        return;
    }
    cog_gfx_text text = text_of(u, owner->entity);
    cog_vec2 origin = ui_pivot_in(owner->text, ui_text_get_info(text).style.pivot);
    cog_rect at = cog_gfx_text_get_caret(text, snap(string_of(text), u->editing.selection.caret));
    caret->box.rect = (cog_rect){origin.x + at.x, origin.y - at.y - at.h, caret->box.rect.w, at.h};
    caret->box.content = caret->box.rect;
    cog_rect seen = owner->clipped ? ui_intersection(owner->box.rect, owner->clip) : owner->box.rect;
    cog_rect cut = ui_intersection(seen, caret->box.rect);
    caret->clipped = cut.x != caret->box.rect.x || cut.y != caret->box.rect.y || cut.w != caret->box.rect.w ||
                     cut.h != caret->box.rect.h;
    caret->clip = cut;
}

bool ui_field_settle(ui_object *u, double now) {
    ui_editing *e = &u->editing;
    if (e->entity.index) {
        uint32_t item = ui_find_item(u, e->entity, e->item);
        if (item == UINT32_MAX || !editable(u, item)) stop(u, false);
        else e->item = item;
    }
    bool shown = e->entity.index && caret_shown(u, now);
    for (uint32_t i = 0; i < u->count; i++) {
        uint32_t field = u->parents[i];
        if (!(u->items[i].flags & COG_UI_CARET) || field == UINT32_MAX) continue;
        place_caret(u, i, field, shown && field == e->item && ui_field_edits(u, u->items[field].entity));
    }
    write_selection(u);
    return take_recorded(e);
}

// ---- the calls

void cog_ui_start_editing(cog_ui id, cog_entity entity) {
    ui_object *u = ui_usable(id, __func__);
    if (!u) return;
    if (!cog_entity_read(u->world, entity, cog_ui_element_component()) ||
        !cog_entity_read(u->world, entity, field_component)) {
        cog_fail_at_call(__func__, "entity %u is no element with cog_ui_field", entity.index);
        return;
    }
    uint32_t item = ui_find_item(u, entity, UINT32_MAX);
    if (item == UINT32_MAX || !editable(u, item) || ui_field_edits(u, entity)) return;
    const cog_ui_selection *selection = cog_entity_read(u->world, entity, selection_component);
    cog_ui_selection kept =
        selection ? *selection : caret_at((uint32_t)strlen(string_of(text_of(u, u->items[item].entity))));
    start(u, item, kept, cog_hooks.clock());
}

void cog_ui_stop_editing(cog_ui id) {
    ui_object *u = ui_usable(id, __func__);
    if (u) stop(u, false);
}

cog_entity cog_ui_get_editing(cog_ui id) {
    ui_object *u = ui_usable(id, __func__);
    return u ? u->editing.entity : (cog_entity){};
}
