// Text fields (api.md, ui; architecture.md, UI, Text fields): editing apart from focus, typing, Backspace and Delete
// into the entity's own string, the text ui makes each field to show it, the limits, the selection, text input, the
// caret and selection children, the caret and selection moved by keys, by the system's habits, by words, lines and
// pages, and by the pointer's presses, clicks and drags, a single line sliding to keep the caret in view, a multi-line
// field scrolling to, Enter breaking its lines or submitting, the game inserting and deleting as typing does, an IME's
// composition shown in the text and underlined, its commit going to the field left mid-composition, the candidates'
// place, and the field edited kept clear of the on-screen keyboard.
//
// Go's rules at 6986f91c (libs/ui/textfield.go, editedtext.go, textdrag.go, textselection.go, the settling of edits in
// declaredelement.go, tree.go's InsertText and DeleteBackward, the plugin's editedtextfieldteller.go and
// editingaction.go, the drags in interface.go, and KeepEditedFieldClear and keepClearOf), with entities in place of its
// IDs and cog_ui_field's string in place of the one Go's game held and answered edits to: ui writes the edit into it
// itself, so typing costs the game no calls. A character is gfx's, cog_gfx_next_character's. What ui_api->input does to
// editing is told at once, among the pointer's and focus's interactions in the order it happened; what the game's calls
// and a layout do between inputs is told at the next, as the difference between what the game was last told is edited
// and what is.

#include "ecs/api.h"
#include "gfx/api.h"
#include "platform/api.h"
#include "ui/builtin/ui.h"
#include "cog.h"
#include "core/api.h"

#include <math.h>
#include <string.h>

// Go's defaults: the caret shows, then hides, for this many seconds each, and a drag past a field's side selects on as
// far as the pointer is past it in this many.
static const float default_caret_blink_time = 0.53f, default_text_drag_scroll_time = 0.2f;

// Shows the composition in the text of the field edited, at its caret, where it is composing, and takes it off the text
// it was shown in otherwise, or where that is another.
static void show_composition(ui_object *u);

// Whether the field edited is composing.
static bool composing(const ui_editing *e);

// ---- the text ui makes each field

// Where entity's text is among u's fields', which stand by entity index, or would be.
static uint32_t find_place(const ui_object *u, cog_entity entity) {
    uint32_t from = 0, to = u->field_text_count;
    while (from < to) {
        uint32_t middle = from + (to - from) / 2;
        if (u->field_texts[middle].entity.index < entity.index) from = middle + 1;
        else to = middle;
    }
    return from;
}

// entity's text's place among u's fields', UINT32_MAX for none.
static uint32_t find_text(const ui_object *u, cog_entity entity) {
    uint32_t place = find_place(u, entity);
    return place < u->field_text_count && cog_entity_equal(u->field_texts[place].entity, entity) ? place : UINT32_MAX;
}

// Destroys text, which no field has any more, {0} for none, the composition it shows moved to the text its field has.
static void destroy_text(ui_object *u, cog_gfx_text text) {
    if (!text.id) return;
    if (u->editing.composed.id == text.id) show_composition(u);
    gfx_api->text_destroy(text);
}

// What field, NULL for none, holds: "" where that is NULL.
static const char *get_typed(const cog_ui_field *field) {
    return field && field->string ? field->string : "";
}

// Brings the text of the field entity, of element and field, up to its string and to the font and the style of its
// element's text, making it where it has none: the text, {0} where the element's gives no font, being none, not loaded
// yet or failed. One that wraps keeps the width layout wrapped it at.
static cog_gfx_text match_text(ui_object *u, cog_entity entity, const cog_ui_element *element,
                               const cog_ui_field *field) {
    cog_gfx_text_info shared = element->text.id ? gfx_api->text_get_info(element->text) : (cog_gfx_text_info){};
    uint32_t place = find_text(u, entity);
    if (place == UINT32_MAX) {
        if (!shared.font.id) return (cog_gfx_text){};
        place = find_place(u, entity);
        u->field_texts =
            ui_grow(u->field_texts, &u->field_text_capacity, u->field_text_count + 1, sizeof *u->field_texts);
        memmove(&u->field_texts[place + 1], &u->field_texts[place],
                (u->field_text_count++ - place) * sizeof *u->field_texts);
        u->field_texts[place] = (ui_own_text){.entity = entity};
    }
    ui_own_text *own = &u->field_texts[place];
    if (own->font.id != shared.font.id) {
        cog_gfx_text before = own->text;
        own->font = shared.font;
        own->text = shared.font.id ? gfx_api->text_create(core_api->new_resource_id(), shared.font, get_typed(field),
                                                          &shared.style)
                                   : (cog_gfx_text){};
        destroy_text(u, before);
    } else if (own->text.id) {
        if (field->flags & COG_UI_FIELD_MULTILINE || element->flags & COG_UI_WRAP)
            shared.style.max_width = gfx_api->text_get_info(own->text).style.max_width;
        // The same string and style change nothing.
        gfx_api->text_update(own->text, get_typed(field), &shared.style);
    }
    return own->text;
}

void ui_field_read(ui_object *u, ui_item *item) {
    const cog_ui_field *field = cog_record_value(item->record, ui_components.field);
    item->field = field;
    if (!field) return;
    item->multiline = field->flags & COG_UI_FIELD_MULTILINE;
    item->field_text = match_text(u, item->entity, item->element, field);
}

// Records into u's buffer taking text off entity, where it still shows it: whether it recorded it.
static bool take_text_off(ui_object *u, cog_entity entity, cog_gfx_text text) {
    const cog_text *shown = ui_read(u, entity, ui_scene.text);
    if (!shown || shown->text.id != text.id) return false;
    ecs_api->command_buffer_remove(u->buffer, &entity, 1, ui_scene.text);
    return true;
}

bool ui_field_forget_removed(ui_object *u) {
    uint32_t count;
    const cog_chunk *chunks = ecs_api->query_chunks(u->removed_fields, &count);
    bool recorded = false;
    for (uint32_t i = 0; i < count; i++) {
        const cog_entity *ids = (const cog_entity *)((const char *)chunks[i].base + chunks[i].offsets[0]);
        for (uint32_t row = 0; row < chunks[i].count; row++) {
            uint32_t place = find_text(u, ids[row]);
            if (place == UINT32_MAX || ui_read(u, ids[row], ui_components.field)) continue;
            cog_gfx_text text = u->field_texts[place].text;
            recorded |= take_text_off(u, ids[row], text);
            memmove(&u->field_texts[place], &u->field_texts[place + 1],
                    (--u->field_text_count - place) * sizeof *u->field_texts);
            destroy_text(u, text);
        }
    }
    return recorded;
}

void ui_field_destroy(ui_object *u) {
    if (u->editing.entity.index) text_input_api->set_text_input(COG_TEXT_INPUT_OFF);
    u->editing.entity = (cog_entity){};
    show_composition(u);
    bool has_world = ecs_api->world_head(u->world, nullptr), recorded = false;
    for (uint32_t i = 0; i < u->field_text_count; i++) {
        const ui_own_text *own = &u->field_texts[i];
        if (has_world) recorded |= take_text_off(u, own->entity, own->text);
        destroy_text(u, own->text);
    }
    if (recorded) ecs_api->command_buffer_apply(u->buffer, "ui_api->destroy");
    core_api->free(u->field_texts);
    core_api->free(u->editing.composition);
    core_api->free(u->editing.typed);
    core_api->free(u->editing.result);
    core_api->free(u->editing.requests);
    core_api->free(u->editing.request_text);
}

bool ui_field_edits(const ui_object *u, cog_entity entity) {
    return u->editing.entity.index && cog_entity_equal(u->editing.entity, entity);
}

// ---- the system's habits

ui_habits ui_read_habits(void) {
    cog_platform_info info = platform_api->get_platform_info();
    const char *os = info.platform == COG_PLATFORM_WEB && info.os_name ? info.os_name : "";
    if (info.platform == COG_PLATFORM_MACOS || info.platform == COG_PLATFORM_IOS || !strcmp(os, "macOS") ||
        !strcmp(os, "iOS"))
        return UI_HABITS_MACOS;
    if (info.platform == COG_PLATFORM_WINDOWS || !strcmp(os, "Windows")) return UI_HABITS_WINDOWS;
    return UI_HABITS_LINUX;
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

// The start of the character after the one at offset, a character's start: offset itself at the string's end.
static uint32_t character_after(const char *string, uint32_t offset) {
    const char *at = string + offset;
    if (*at) cog_gfx_next_character(&at);
    return (uint32_t)(at - string);
}

// What a character is to words, by its first code point: of a word, an ideograph, a word of its own, or what splits
// words, a space or punctuation.
typedef enum word_kind { WORD_LETTER, WORD_IDEOGRAPH, WORD_SPLIT } word_kind;

static word_kind word_kind_of(uint32_t code_point) {
    // Spaces, controls, and the punctuation and symbols of ASCII, Latin-1, general punctuation, CJK and the full-width
    // forms.
    static const uint32_t splits[][2] = {
        {0x00, 0x2F},     {0x3A, 0x40},     {0x5B, 0x60},     {0x7B, 0xA9},     {0xAB, 0xB4},     {0xB6, 0xB9},
        {0xBB, 0xBF},     {0xD7, 0xD7},     {0xF7, 0xF7},     {0x2000, 0x206F}, {0x3000, 0x303F}, {0xFE30, 0xFE4F},
        {0xFF01, 0xFF0F}, {0xFF1A, 0xFF20}, {0xFF3B, 0xFF40}, {0xFF5B, 0xFF65},
    };
    static const uint32_t ideographs[][2] = {
        {0x3400, 0x4DBF}, {0x4E00, 0x9FFF}, {0xF900, 0xFAFF}, {0x20000, 0x3FFFF}};
    for (uint32_t i = 0; i < sizeof splits / sizeof splits[0]; i++)
        if (code_point >= splits[i][0] && code_point <= splits[i][1]) return WORD_SPLIT;
    for (uint32_t i = 0; i < sizeof ideographs / sizeof ideographs[0]; i++)
        if (code_point >= ideographs[i][0] && code_point <= ideographs[i][1]) return WORD_IDEOGRAPH;
    return WORD_LETTER;
}

// What the character starting at offset in string is to words.
static word_kind word_kind_at(const char *string, uint32_t offset) {
    const char *at = string + offset;
    return word_kind_of(cog_gfx_next_codepoint(&at));
}

// Where the word before offset in string starts, or the one offset is in: the string's start where none is.
static uint32_t previous_word_start(const char *string, uint32_t offset) {
    // Back over what splits words, then over one ideograph or the letters of a word, each character found once.
    uint32_t at = offset;
    bool in_word = false;
    while (at) {
        uint32_t before = character_before(string, at);
        word_kind kind = word_kind_at(string, before);
        if (kind == WORD_SPLIT ? in_word : kind == WORD_IDEOGRAPH && in_word) break;
        at = before;
        if (kind == WORD_IDEOGRAPH) break;
        in_word |= kind == WORD_LETTER;
    }
    return at;
}

// Where the word offset in string is in, or the next one, ends: the string's end where none is.
static uint32_t next_word_end(const char *string, uint32_t offset) {
    uint32_t at = offset;
    while (string[at] && word_kind_at(string, at) == WORD_SPLIT) at = character_after(string, at);
    if (string[at] && word_kind_at(string, at) == WORD_IDEOGRAPH) return character_after(string, at);
    while (string[at] && word_kind_at(string, at) == WORD_LETTER) at = character_after(string, at);
    return at;
}

// Where the word after the one offset in string is in starts: the string's end where none is.
static uint32_t next_word_start(const char *string, uint32_t offset) {
    uint32_t at = offset;
    if (string[at] && word_kind_at(string, at) == WORD_IDEOGRAPH) at = character_after(string, at);
    else
        while (string[at] && word_kind_at(string, at) == WORD_LETTER) at = character_after(string, at);
    while (string[at] && word_kind_at(string, at) == WORD_SPLIT) at = character_after(string, at);
    return at;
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

// The cog_ui_field of entity, as the world holds it now, since the game may have drained its buffers since the last
// layout: NULL where it is gone or no field.
static const cog_ui_field *read_field(const ui_object *u, cog_entity entity) {
    return ecs_api->entity_read(u->world, entity, ui_components.field);
}

// The text ui made the field entity: {0} where it is gone, no field or has none.
static cog_gfx_text text_of(const ui_object *u, cog_entity entity) {
    uint32_t place = read_field(u, entity) ? find_text(u, entity) : UINT32_MAX;
    return place == UINT32_MAX ? (cog_gfx_text){} : u->field_texts[place].text;
}

// The string of text, "" for none.
static const char *string_of(cog_gfx_text text) {
    const char *string = text.id ? gfx_api->text_get_info(text).string : nullptr;
    return string ? string : "";
}

// Whether the item at i can be edited: a field, not disabled, laid out where the window's pointer reaches it, showing a
// text.
static bool editable(const ui_object *u, uint32_t i) {
    const ui_item *item = &u->items[i];
    return item->field && !item->disabled && ui_focus_can_keep(u, i) && text_of(u, item->entity).id;
}

// Gives focus back to what had it before a click gave it field, where field still has it: told at once where
// ui_api->input runs. Focus stays on field where what had it is gone, out of sight or outside the innermost focus keeper.
static void give_focus_back(ui_object *u, cog_entity field) {
    ui_editing *e = &u->editing;
    if (!e->gives_back) return;
    e->gives_back = false;
    if (!cog_entity_equal(u->focus.entity, field)) return;
    uint32_t item = UINT32_MAX;
    if (e->focus_back.index) {
        item = ui_find_item(u, e->focus_back, UINT32_MAX);
        if (item == UINT32_MAX || !ui_focus_can_keep(u, item)) return;
    }
    if (e->in_input) ui_focus_move(u, item);
    else ui_focus_place(u, item);
}

// Ends editing, the field submitted first where submit says: told at once where ui_api->input runs, and otherwise at the
// next. Turns text input off, and gives focus back where a click gave it the field.
static void stop(ui_object *u, bool submit) {
    ui_editing *e = &u->editing;
    cog_entity field = e->entity;
    if (!field.index) return;
    // Text input off commits a composition, which comes as typed text, into the field left.
    e->last = composing(e) ? field : (cog_entity){};
    e->entity = (cog_entity){};
    text_input_api->set_text_input(COG_TEXT_INPUT_OFF);
    if (e->composition) e->composition[0] = 0;
    show_composition(u);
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
    if (!ecs_api->entity_read(u->world, e->written, ui_element_component())) return;
    const cog_ui_selection *now = ecs_api->entity_read(u->world, e->written, ui_components.selection);
    if (now && !memcmp(now, &e->selection, sizeof *now)) return;
    ecs_api->command_buffer_set_or_add(u->buffer, &e->written, 1, ui_components.selection, &e->selection);
    e->recorded = true;
}

// Takes what write_selection recorded since it was last taken: whether it recorded any.
static bool take_recorded(ui_editing *e) {
    bool recorded = e->recorded;
    e->recorded = false;
    return recorded;
}

// Sets the selection of the field edited, which moves its caret.
static void set_selection(ui_editing *e, cog_ui_selection selection) {
    e->selection = selection;
    e->written = e->entity;
    e->dirty = true;
    e->caret_moved = true;
}

// Turns text input on, of field's kind: again where it is on already, which brings back an on-screen keyboard the player
// closed.
static void turn_text_input_on(ui_object *u, cog_entity field) {
    const cog_ui_field *declared = read_field(u, field);
    cog_text_input kind = declared ? declared->kind : COG_TEXT_INPUT_OFF;
    if (kind == COG_TEXT_INPUT_OFF)
        kind = gfx_api->text_get_info(text_of(u, field)).style.mask ? COG_TEXT_INPUT_PASSWORD : COG_TEXT_INPUT_TEXT;
    text_input_api->set_text_input(kind);
}

// Starts editing the field at item, ending another's, its selection as given, now: the keys held then type nothing
// until they are released. Told at once where ui_api->input runs, and otherwise at the next. Of the field edited
// already, sets its selection and asks for text input again.
static void start(ui_object *u, uint32_t item, cog_ui_selection selection, double now) {
    ui_editing *e = &u->editing;
    cog_entity field = u->items[item].entity;
    e->typed_at = now;
    if (ui_field_edits(u, field)) {
        set_selection(e, selection);
        turn_text_input_on(u, field);
        return;
    }
    stop(u, false);
    // The selection of a field edited before is kept, written before this one's.
    write_selection(u);
    e->entity = field;
    e->item = item;
    e->last = (cog_entity){};
    e->gives_back = false;
    e->taken = true;
    e->drag_clicks = 0;
    e->has_column = false;
    e->slide = 0;
    memcpy(e->used, e->held, sizeof e->used);
    set_selection(e, selection);
    turn_text_input_on(u, field);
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

// Replaces the bytes of string, the field entity's, from from up to to, with count bytes of inserted: writes the
// result into the field and its text, and tells COG_UI_EDIT of entity.
static void replace(ui_object *u, cog_entity entity, const char *string, uint32_t from, uint32_t to,
                    const char *inserted, uint32_t count) {
    const char *result = spliced(&u->editing, string, from, to, inserted, count);
    cog_ui_field *field = ecs_api->entity_write(u->world, entity, ui_components.field);
    ecs_api->string_set(&field->string, result);
    gfx_api->text_update(text_of(u, entity), result, nullptr);
    tell(u, entity, COG_UI_EDIT);
}

// selection in string, its start in *from and its end in *to, each snapped to a character's start.
static void selected(cog_ui_selection selection, const char *string, uint32_t *from, uint32_t *to) {
    uint32_t anchor = snap(string, selection.anchor), caret = snap(string, selection.caret);
    *from = anchor < caret ? anchor : caret;
    *to = anchor < caret ? caret : anchor;
}

// Types utf8 into the field entity over *selection: each code point the field allows that is ever typed, or a line
// break in a multi-line field, as many as fit within its maximum length. Whether anything changed, *selection then a
// caret after what was typed; where none is left, nothing changes and the selection stays.
static bool insert_into(ui_object *u, cog_entity entity, cog_ui_selection *selection, const char *utf8) {
    ui_editing *e = &u->editing;
    const cog_ui_field *field = read_field(u, entity);
    if (!field) return false;
    bool multiline = field->flags & COG_UI_FIELD_MULTILINE;
    // What is typed, re-encoded, so a byte that starts no code point is U+FFFD.
    uint32_t count = 0;
    e->typed = ui_grow(e->typed, &e->typed_capacity, (uint32_t)strlen(utf8) * 3 + 1, 1);
    for (const char *at = utf8; *at;) {
        uint32_t code_point = cog_gfx_next_codepoint(&at);
        if ((is_never_typed(code_point) && !(multiline && code_point == '\n')) ||
            (field->allow && !field->allow(field->allow_payload, code_point)))
            continue;
        count += encode(code_point, e->typed + count);
    }
    const char *string = get_typed(field);
    uint32_t from, to;
    selected(*selection, string, &from, &to);
    // The longest start of what is typed the maximum length leaves room for, shortened a code point at a time: a mark
    // is of the character before it, so it adds none.
    while (count && field->max_length) {
        if (count_characters(spliced(e, string, from, to, e->typed, count)) <= field->max_length) break;
        do count--;
        while (count && (e->typed[count] & 0xC0) == 0x80);
    }
    if (!count) return false;
    replace(u, entity, string, from, to, e->typed, count);
    *selection = caret_at(from + count);
    return true;
}

// The field edited changed by an edit, now, its selection then selection: the caret shows solid, and a drag that
// selects and the column moves up and down keep end.
static void edited(ui_object *u, cog_ui_selection selection, double now) {
    ui_editing *e = &u->editing;
    set_selection(e, selection);
    e->typed_at = now;
    e->drag_clicks = 0;
    e->has_column = false;
}

// Types utf8 into the field edited over its selection, now, as insert_into does.
static void insert(ui_object *u, const char *utf8, double now) {
    ui_editing *e = &u->editing;
    cog_ui_selection selection = e->selection;
    if (insert_into(u, e->entity, &selection, utf8)) edited(u, selection, now);
}

// ---- the keys

// What a key does in a field, beside what it types: nothing; a shortcut of the game's or the system's, which types
// nothing; a move of the caret, by a character, a word, a line, a page, to the line's ends or the text's, or selecting
// all, which Shift has select from where the caret was; or a deletion of the selection, or where it is a bare caret, of
// what lies between the caret and where it is moved by a character, a word or to the line's start.
typedef enum edit_action {
    EDIT_NONE,
    EDIT_SHORTCUT,
    EDIT_LEFT,
    EDIT_RIGHT,
    EDIT_WORD_LEFT,
    EDIT_WORD_RIGHT,
    EDIT_UP,
    EDIT_DOWN,
    EDIT_PAGE_UP,
    EDIT_PAGE_DOWN,
    EDIT_LINE_START,
    EDIT_LINE_END,
    EDIT_TEXT_START,
    EDIT_TEXT_END,
    EDIT_SELECT_ALL,
    EDIT_DELETE_BACKWARD,
    EDIT_DELETE_FORWARD,
    EDIT_DELETE_WORD_BACKWARD,
    EDIT_DELETE_WORD_FORWARD,
    EDIT_DELETE_TO_LINE_START,
} edit_action;

// A key, with exactly the modifiers but Shift held with it, and what it does.
typedef struct edit_key {
    uint16_t key;
    uint8_t modifiers;
    uint8_t action;
} edit_key;

// Go's table: what keys do on every system, those common, the keys that edit, whatever is held with them; and what
// others do on macOS, and on the rest.
static const edit_key common_keys[] = {
    {COG_KEY_LEFT, 0, EDIT_LEFT},           {COG_KEY_RIGHT, 0, EDIT_RIGHT},
    {COG_KEY_UP, 0, EDIT_UP},               {COG_KEY_DOWN, 0, EDIT_DOWN},
    {COG_KEY_PAGE_UP, 0, EDIT_PAGE_UP},     {COG_KEY_PAGE_DOWN, 0, EDIT_PAGE_DOWN},
    {COG_KEY_HOME, 0, EDIT_LINE_START},     {COG_KEY_END, 0, EDIT_LINE_END},
    {COG_KEY_BACKSPACE, 0, EDIT_DELETE_BACKWARD}, {COG_KEY_DELETE, 0, EDIT_DELETE_FORWARD},
};
static const edit_key macos_keys[] = {
    {COG_KEY_LEFT, COG_MODIFIER_ALT, EDIT_WORD_LEFT},
    {COG_KEY_RIGHT, COG_MODIFIER_ALT, EDIT_WORD_RIGHT},
    {COG_KEY_LEFT, COG_MODIFIER_SUPER, EDIT_LINE_START},
    {COG_KEY_RIGHT, COG_MODIFIER_SUPER, EDIT_LINE_END},
    {COG_KEY_UP, COG_MODIFIER_SUPER, EDIT_TEXT_START},
    {COG_KEY_DOWN, COG_MODIFIER_SUPER, EDIT_TEXT_END},
    {COG_KEY_BACKSPACE, COG_MODIFIER_ALT, EDIT_DELETE_WORD_BACKWARD},
    {COG_KEY_DELETE, COG_MODIFIER_ALT, EDIT_DELETE_WORD_FORWARD},
    {COG_KEY_BACKSPACE, COG_MODIFIER_SUPER, EDIT_DELETE_TO_LINE_START},
};
static const edit_key other_keys[] = {
    {COG_KEY_LEFT, COG_MODIFIER_CTRL, EDIT_WORD_LEFT},
    {COG_KEY_RIGHT, COG_MODIFIER_CTRL, EDIT_WORD_RIGHT},
    {COG_KEY_HOME, COG_MODIFIER_CTRL, EDIT_TEXT_START},
    {COG_KEY_END, COG_MODIFIER_CTRL, EDIT_TEXT_END},
    {COG_KEY_BACKSPACE, COG_MODIFIER_CTRL, EDIT_DELETE_WORD_BACKWARD},
    {COG_KEY_DELETE, COG_MODIFIER_CTRL, EDIT_DELETE_WORD_FORWARD},
};

// What key, with modifiers held, does among the count of keys: EDIT_NONE where it is not there.
static edit_action look_up(const edit_key *keys, uint32_t count, uint16_t key, uint8_t modifiers) {
    for (uint32_t i = 0; i < count; i++)
        if (keys[i].key == key && keys[i].modifiers == modifiers) return (edit_action)keys[i].action;
    return EDIT_NONE;
}

// Whether key is one that edits, whatever is held with it, so it acts on nothing else while a field is edited.
static bool edits_by_key(uint16_t key) {
    for (uint32_t i = 0; i < sizeof common_keys / sizeof common_keys[0]; i++)
        if (common_keys[i].key == key) return true;
    return false;
}

// Whether what is typed with modifiers held is a shortcut's, and types nothing: with Cmd or the Windows key, or with
// Ctrl but for Ctrl with Alt, which AltGr may be told as.
static bool is_shortcut(uint8_t modifiers) {
    return modifiers & COG_MODIFIER_SUPER || (modifiers & (COG_MODIFIER_CTRL | COG_MODIFIER_ALT)) == COG_MODIFIER_CTRL;
}

// What key, with modifiers held, does in a field by habits: select all by the A key's place with Ctrl, or Cmd on
// macOS, since cog's keys are places, and no label tells the letter.
static edit_action action_of(uint16_t key, uint8_t modifiers, ui_habits habits) {
    uint8_t held = modifiers & (COG_MODIFIER_CTRL | COG_MODIFIER_ALT | COG_MODIFIER_SUPER);
    edit_action action = look_up(common_keys, sizeof common_keys / sizeof common_keys[0], key, held);
    if (action) return action;
    bool macos = habits == UI_HABITS_MACOS;
    action = macos ? look_up(macos_keys, sizeof macos_keys / sizeof macos_keys[0], key, held)
                   : look_up(other_keys, sizeof other_keys / sizeof other_keys[0], key, held);
    if (action) return action;
    if (held == (macos ? COG_MODIFIER_SUPER : COG_MODIFIER_CTRL) && !(modifiers & COG_MODIFIER_SHIFT) &&
        key == COG_KEY_A)
        return EDIT_SELECT_ALL;
    return is_shortcut(held) ? EDIT_SHORTCUT : EDIT_NONE;
}

// Where action, a move by a character, a word or to the line's or the text's ends, or a deletion, goes from offset, a
// character's start, in string, text's, by habits.
static uint32_t destination_of(edit_action action, cog_gfx_text text, const char *string, uint32_t offset,
                               ui_habits habits) {
    switch (action) {
    case EDIT_LEFT:
    case EDIT_DELETE_BACKWARD: return character_before(string, offset);
    case EDIT_RIGHT:
    case EDIT_DELETE_FORWARD: return character_after(string, offset);
    case EDIT_WORD_LEFT:
    case EDIT_DELETE_WORD_BACKWARD: return previous_word_start(string, offset);
    case EDIT_WORD_RIGHT:
    case EDIT_DELETE_WORD_FORWARD:
        return habits == UI_HABITS_WINDOWS ? next_word_start(string, offset) : next_word_end(string, offset);
    case EDIT_LINE_START:
    case EDIT_DELETE_TO_LINE_START: return gfx_api->text_get_line(text, offset).first;
    case EDIT_LINE_END: return gfx_api->text_get_line(text, offset).last;
    case EDIT_TEXT_END: return (uint32_t)strlen(string);
    default: return 0;
    }
}

// How high the content box of the field edited is, in its text's units, which are its root's: 0 where it is not laid
// out.
static float shown_height(const ui_object *u) {
    uint32_t item = ui_find_item(u, u->editing.entity, u->editing.item);
    return item == UINT32_MAX ? 0 : u->items[item].box.content.h;
}

// Where a move up or down by a line or a page, by action, goes from the caret at offset in string, text's, to the place
// nearest across to where the first of several such moves started, never past the last character of a line that wraps
// with no space, whose next place is the next line's first: a page by as many lines as show whole in the field's
// content box, at least one, no further than the first line or the last, and from those nowhere; a line from the first
// line and the last nowhere, or on macOS to the text's ends. Go's moveByLines.
static uint32_t move_by_line(ui_object *u, edit_action action, cog_gfx_text text, const char *string,
                             uint32_t offset) {
    ui_editing *e = &u->editing;
    cog_rect caret = gfx_api->text_get_caret(text, offset);
    if (!e->has_column) e->column = caret.x;
    e->has_column = true;
    bool down = action == EDIT_DOWN || action == EDIT_PAGE_DOWN;
    bool page = action == EDIT_PAGE_UP || action == EDIT_PAGE_DOWN;
    float distance = caret.h;
    // A line that fits exactly counts, whatever arithmetic leaves of its height.
    if (page && caret.h > 0) distance *= fmaxf(floorf(shown_height(u) / caret.h + 1.0f / 64), 1);
    uint32_t length = (uint32_t)strlen(string);
    // A text's units are +Y up, so the line below is lower, and the first line is the highest.
    float top = gfx_api->text_get_caret(text, 0).y + caret.h, bottom = gfx_api->text_get_caret(text, length).y;
    float y = caret.y + caret.h / 2 + (down ? -distance : distance);
    if (page) y = cog_clamp(y, bottom + caret.h / 2, top - caret.h / 2);
    if (y > caret.y && y < caret.y + caret.h) return offset;
    if (y > bottom && y < top) {
        uint32_t place = gfx_api->text_get_offset_at(text, (cog_vec2){e->column, y});
        cog_rect at = gfx_api->text_get_caret(text, place);
        return at.y + at.h < y ? character_before(string, place) : place;
    }
    return u->habits != UI_HABITS_MACOS ? offset : down ? length : 0;
}

// Whether the field edited is a multi-line one.
static bool edits_multiline(const ui_object *u) {
    const cog_ui_field *field = read_field(u, u->editing.entity);
    return field && field->flags & COG_UI_FIELD_MULTILINE;
}

// Moves the caret of the field edited by action, selecting from where it was where selects says, now: without it, a
// move by a character leaves a selection at its side that way, and any other goes on from the caret. Ends a drag that
// selects, and brings the caret into view, though it goes nowhere. A move by a page does nothing in a field of one
// line.
static void move(ui_object *u, edit_action action, bool selects, double now) {
    ui_editing *e = &u->editing;
    cog_gfx_text text = text_of(u, e->entity);
    bool page = action == EDIT_PAGE_UP || action == EDIT_PAGE_DOWN;
    if (!text.id || (page && !edits_multiline(u))) return;
    const char *string = string_of(text);
    cog_ui_selection from = {snap(string, e->selection.anchor), snap(string, e->selection.caret)};
    e->drag_clicks = 0;
    e->typed_at = now;
    e->caret_moved = true;
    bool by_line = action == EDIT_UP || action == EDIT_DOWN || page;
    if (!by_line) e->has_column = false;
    if (action == EDIT_SELECT_ALL) {
        set_selection(e, (cog_ui_selection){0, (uint32_t)strlen(string)});
        return;
    }
    uint32_t caret = by_line ? move_by_line(u, action, text, string, from.caret)
                             : destination_of(action, text, string, from.caret, u->habits);
    if (selects) {
        set_selection(e, (cog_ui_selection){from.anchor, caret});
    } else if (from.anchor == from.caret || (action != EDIT_LEFT && action != EDIT_RIGHT)) {
        set_selection(e, caret_at(caret));
    } else {
        bool right = action == EDIT_RIGHT;
        uint32_t side = (from.anchor < from.caret) == right ? from.caret : from.anchor;
        set_selection(e, caret_at(side));
    }
}

// Deletes from the field entity *selection, or where it is a bare caret, what lies between the caret and where action
// moves it. Whether anything changed, *selection then a caret where it was.
static bool delete_in(ui_object *u, cog_entity entity, cog_ui_selection *selection, edit_action action) {
    const char *string = get_typed(read_field(u, entity));
    uint32_t from, to;
    selected(*selection, string, &from, &to);
    if (from == to) {
        uint32_t destination = destination_of(action, text_of(u, entity), string, from, u->habits);
        if (destination < from) from = destination;
        else to = destination;
    }
    if (from == to) return false;
    replace(u, entity, string, from, to, "", 0);
    *selection = caret_at(from);
    return true;
}

// Deletes from the field edited as delete_in does, now, bringing the caret into view, though nothing changes.
static void delete(ui_object *u, edit_action action, double now) {
    ui_editing *e = &u->editing;
    cog_ui_selection selection = e->selection;
    e->typed_at = now;
    e->caret_moved = true;
    if (delete_in(u, e->entity, &selection, action)) edited(u, selection, now);
}

// Whether Enter, with modifiers held, submits the field edited: on one line, and in a multi-line one with
// COG_UI_FIELD_SUBMIT_ON_ENTER but with Shift, where it breaks the line otherwise.
static bool enter_submits(const ui_object *u, uint8_t modifiers) {
    const cog_ui_field *field = read_field(u, u->editing.entity);
    uint32_t flags = field ? field->flags : 0;
    if (!(flags & COG_UI_FIELD_MULTILINE)) return true;
    return flags & COG_UI_FIELD_SUBMIT_ON_ENTER && !(modifiers & COG_MODIFIER_SHIFT);
}

// ---- ui_api->input

static bool has_key(const uint64_t *keys, uint16_t key) {
    return keys[key / 64] >> (key % 64) & 1;
}

static void set_key(uint64_t *keys, uint16_t key, bool down) {
    if (down) keys[key / 64] |= 1ull << (key % 64);
    else keys[key / 64] &= ~(1ull << (key % 64));
}

// Whether the field entity, of element, is disabled: as the last layout had it, or by its own states where that did
// not lay it out.
static bool disabled_field(const ui_object *u, cog_entity entity, const cog_ui_element *element) {
    uint32_t item = ui_find_item(u, entity, UINT32_MAX);
    return item == UINT32_MAX ? element->states & COG_UI_DISABLED : u->items[item].disabled;
}

// Edits the field entity as typing does, now: utf8 typed, or where it is NULL, Backspace, at the caret of the field
// edited, or the selection a field not edited kept, or the end of one never edited, which keeps none. A field gone, or
// disabled, takes none.
static void edit_field(ui_object *u, cog_entity entity, const char *utf8, double now) {
    ui_editing *e = &u->editing;
    const cog_ui_element *element = ecs_api->entity_read(u->world, entity, ui_element_component());
    if (!element || !read_field(u, entity) || disabled_field(u, entity, element)) return;
    bool edits = ui_field_edits(u, entity);
    const cog_ui_selection *kept = edits ? &e->selection : ecs_api->entity_read(u->world, entity, ui_components.selection);
    cog_ui_selection selection = kept ? *kept : caret_at(UINT32_MAX);
    bool changed = utf8 ? insert_into(u, entity, &selection, utf8)
                        : delete_in(u, entity, &selection, EDIT_DELETE_BACKWARD);
    if (edits) {
        e->typed_at = now;
        e->caret_moved = true;
        if (changed) edited(u, selection, now);
    } else if (changed && kept) {
        // Written at once, so the next edit reads it.
        ecs_api->command_buffer_set(u->buffer, &entity, 1, ui_components.selection, &selection);
        ecs_api->command_buffer_apply(u->buffer, "ui_api->input");
    }
}

// Does what the game asked of fields since the last ui_api->input, in order, now, as edit_field does.
static void do_requests(ui_object *u, double now) {
    ui_editing *e = &u->editing;
    for (uint32_t i = 0; i < e->request_count; i++) {
        const ui_field_request *request = &e->requests[i];
        edit_field(u, request->entity, request->text == UINT32_MAX ? nullptr : e->request_text + request->text, now);
    }
    e->request_count = e->request_text_size = 0;
}

void ui_field_begin(ui_object *u) {
    ui_editing *e = &u->editing;
    e->in_input = true;
    e->taken = e->entity.index;
    // What the game and the layouts did since the last.
    if (!cog_entity_equal(e->told, e->entity)) {
        if (e->told.index) ui_tell(u, e->told, COG_UI_EDIT_END, 0, pointer_at(u, e->told, UINT32_MAX));
        if (e->entity.index) tell(u, e->entity, COG_UI_EDIT_START);
        e->told = e->entity;
    }
    // Focus the game or a layout moved off the field ends editing, before that focus is told of.
    const ui_focus_state *f = &u->focus;
    if (e->entity.index && !cog_entity_equal(f->told, f->entity) && !cog_entity_equal(f->entity, e->entity))
        stop(u, false);
    // The carets and the keys go by the text, so a string the game set since the last layout reaches it first.
    const cog_ui_element *element =
        e->entity.index ? ecs_api->entity_read(u->world, e->entity, ui_element_component()) : nullptr;
    const cog_ui_field *field = element ? read_field(u, e->entity) : nullptr;
    if (field) match_text(u, e->entity, element, field);
    double now = platform_api->loop_time();
    const cog_ui_selection *selection =
        e->entity.index && !e->dirty ? ecs_api->entity_read(u->world, e->entity, ui_components.selection) : nullptr;
    if (selection && memcmp(selection, &e->selection, sizeof *selection)) {
        // A selection the game set ends a drag that selects, and the column moves up and down keep, and brings the
        // caret into view, showing it solid.
        e->selection = *selection;
        e->drag_clicks = 0;
        e->has_column = false;
        e->caret_moved = true;
        e->typed_at = now;
    }
    do_requests(u, now);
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
    edit_action action = action_of(key, event->modifiers, u->habits);
    if (action >= EDIT_DELETE_BACKWARD) {
        delete(u, action, now);
    } else if (action >= EDIT_LEFT) {
        move(u, action, event->modifiers & COG_MODIFIER_SHIFT, now);
    } else if (edits_by_key(key)) {
        // Held with what makes it do nothing, it still edits, so it acts on nothing else.
    } else if (key == COG_KEY_ENTER || key == COG_KEY_KP_ENTER) {
        // A repeat never submits, and breaks a line as a press does.
        if (!enter_submits(u, event->modifiers)) insert(u, "\n", now);
        else if (pressed) stop(u, true);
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
    if (!event->text) return;
    // What is typed with Ctrl or Cmd held is a shortcut's.
    if (is_shortcut(event->modifiers)) return;
    // What comes while no field is edited is the commit of the composition the field left was in, if any.
    if (!e->entity.index) {
        if (e->last.index) edit_field(u, e->last, event->text, now);
        return;
    }
    // What a key held as editing started types is not typed.
    if (e->last_key != COG_KEY_UNKNOWN && has_key(e->used, e->last_key)) return;
    insert(u, event->text, now);
}

void ui_field_composition(ui_object *u, const cog_input_event *event, double now) {
    ui_editing *e = &u->editing;
    // While none is edited, a change of it follows the commit of the field left, which then takes no more.
    if (!e->entity.index) {
        e->last = (cog_entity){};
        return;
    }
    const char *text = event->text ? event->text : "";
    uint32_t length = (uint32_t)strlen(text);
    // One starting over a selection deletes it first.
    if (length && !(e->composition && e->composition[0]) && e->selection.anchor != e->selection.caret) {
        cog_ui_selection selection = e->selection;
        if (delete_in(u, e->entity, &selection, EDIT_DELETE_BACKWARD)) edited(u, selection, now);
    }
    e->composition = ui_grow(e->composition, &e->composition_capacity, length + 1, 1);
    memcpy(e->composition, text, length + 1);
    e->composition_end = event->selection_end < length ? event->selection_end : length;
    e->typed_at = now;
    e->caret_moved = true;
}

// Whether the field edited is composing.
static bool composing(const ui_editing *e) {
    return e->entity.index && e->composition && e->composition[0];
}

static void show_composition(ui_object *u) {
    ui_editing *e = &u->editing;
    cog_gfx_text text = composing(e) ? text_of(u, e->entity) : (cog_gfx_text){};
    if (e->composed.id && e->composed.id != text.id) gfx_api->text_set_composition(e->composed, 0, nullptr);
    e->composed = text;
    if (text.id) gfx_api->text_set_composition(text, snap(string_of(text), e->selection.caret), e->composition);
}

// The pointer in the units of the text of the field at item, from its origin, +Y up.
static cog_vec2 text_point(const ui_object *u, uint32_t item) {
    const ui_item *field = &u->items[item];
    cog_vec2 origin = ui_pivot_in(field->text, gfx_api->text_get_info(text_of(u, field->entity)).style.pivot);
    cog_vec2 point = pointer_in(u, item);
    return (cog_vec2){point.x - origin.x, origin.y - point.y};
}

// The character of string, text's, that point, in the text's units, is inside, or where it is inside none, the one
// before it on its line.
static uint32_t character_under(cog_gfx_text text, const char *string, cog_vec2 point) {
    uint32_t place = gfx_api->text_get_offset_at(text, point);
    cog_gfx_text_line line = gfx_api->text_get_line(text, place);
    bool before = place >= line.last || point.x < gfx_api->text_get_caret(text, place).x;
    return place > line.first && before ? character_before(string, place) : place;
}

// What a press at point, in the units of text, selects, the last of clicks clicks: nothing, with the caret at the
// nearest place; with two, the word of the character under it, all of a masked text, which shows no words; with
// three and more, its line. The caret is at its end.
static cog_ui_selection selection_at(cog_gfx_text text, cog_vec2 point, uint32_t clicks) {
    if (clicks < 2) return caret_at(gfx_api->text_get_offset_at(text, point));
    const char *string = string_of(text);
    if (clicks == 2 && gfx_api->text_get_info(text).style.mask) return (cog_ui_selection){0, (uint32_t)strlen(string)};
    uint32_t character = character_under(text, string, point);
    if (clicks > 2) {
        cog_gfx_text_line line = gfx_api->text_get_line(text, character);
        return (cog_ui_selection){line.first, line.last};
    }
    uint32_t from = previous_word_start(string, character_after(string, character));
    return (cog_ui_selection){from, next_word_end(string, from)};
}

// The selection of pressed and reached together, the caret at its start where reached is further only there, and at
// its end otherwise: Go's extendTo.
static cog_ui_selection extended(cog_ui_selection pressed, cog_ui_selection reached) {
    uint32_t pressed_from = pressed.anchor < pressed.caret ? pressed.anchor : pressed.caret;
    uint32_t pressed_to = pressed.anchor < pressed.caret ? pressed.caret : pressed.anchor;
    uint32_t reached_from = reached.anchor < reached.caret ? reached.anchor : reached.caret;
    uint32_t reached_to = reached.anchor < reached.caret ? reached.caret : reached.anchor;
    uint32_t from = reached_from < pressed_from ? reached_from : pressed_from;
    uint32_t to = reached_to > pressed_to ? reached_to : pressed_to;
    if (from < pressed_from && to == pressed_to) return (cog_ui_selection){to, from};
    return (cog_ui_selection){from, to};
}

void ui_field_pressed(ui_object *u, uint32_t item, uint8_t button, uint32_t clicks, uint8_t modifiers, double now) {
    ui_editing *e = &u->editing;
    bool on_field = item != UINT32_MAX && ui_field_edits(u, u->items[item].entity);
    if (e->entity.index && !on_field) stop(u, false);
    if (button != COG_MOUSE_LEFT || item == UINT32_MAX || !editable(u, item)) return;
    cog_gfx_text text = text_of(u, u->items[item].entity);
    cog_ui_selection reached = selection_at(text, text_point(u, item), clicks);
    // Shift on the field edited selects from the selection's end the caret is not at.
    cog_ui_selection pressed = reached;
    if (on_field && modifiers & COG_MODIFIER_SHIFT) pressed = caret_at(snap(string_of(text), e->selection.anchor));
    start(u, item, extended(pressed, reached), now);
    e->drag_clicks = clicks;
    e->pressed = pressed;
    e->drag_moved = false;
    e->past = 0;
}

// Where a drag gets to along the line, or up and down a multi-line field, in the text's units, with the pointer at
// place along it, of which from start on as much as length shows, passed seconds later: while the pointer is past
// either end of that, the drag goes on by itself from there, as far as it is past it in time seconds. Go's
// textDrag.reach.
static float reach(ui_editing *e, float place, float start, float length, float passed, float time) {
    float inside = cog_clamp(place, start, start + length);
    float past = place - inside;
    if (past * e->past <= 0) e->reached = inside;
    e->past = past;
    e->reached += past * passed / time;
    return e->reached;
}

void ui_field_drag(ui_object *u, const ui_hold *hold, float passed, double now) {
    ui_editing *e = &u->editing;
    if (!e->drag_clicks || hold->button != COG_MOUSE_LEFT || !ui_field_edits(u, hold->entity)) return;
    cog_vec2 pointer = u->pointer.position;
    if (!e->drag_moved && pointer.x == hold->point.x && pointer.y == hold->point.y) return;
    uint32_t item = ui_find_item(u, e->entity, e->item);
    if (item == UINT32_MAX) return;
    e->drag_moved = true;
    const ui_item *field = &u->items[item];
    cog_gfx_text text = text_of(u, field->entity);
    cog_vec2 origin = ui_pivot_in(field->text, gfx_api->text_get_info(text).style.pivot);
    cog_vec2 point = text_point(u, item);
    float time = u->settings.text_drag_scroll_time ? u->settings.text_drag_scroll_time : default_text_drag_scroll_time;
    // A multi-line field's text is not slid across, so past a side the drag stays on its line; past its top or its
    // bottom it goes on, the text's units being +Y up.
    const cog_rect *content = &field->box.content;
    if (field->multiline) point.y = reach(e, point.y, origin.y - content->y - content->h, content->h, passed, time);
    else point.x = reach(e, point.x, content->x - origin.x, content->w, passed, time);
    const char *string = string_of(text);
    cog_ui_selection pressed = {snap(string, e->pressed.anchor), snap(string, e->pressed.caret)};
    cog_ui_selection selection = extended(pressed, selection_at(text, point, e->drag_clicks));
    if (!memcmp(&selection, &e->selection, sizeof selection)) return;
    set_selection(e, selection);
    e->typed_at = now;
}

void ui_field_clicked(ui_object *u, uint32_t item) {
    ui_editing *e = &u->editing;
    if (!ui_field_edits(u, u->items[item].entity) || cog_entity_equal(u->focus.entity, e->entity)) return;
    e->focus_back = u->focus.entity;
    e->gives_back = true;
}

void ui_field_focus_clicked(ui_object *u, uint32_t item, double now) {
    if (!editable(u, item) || ui_field_edits(u, u->items[item].entity)) return;
    start(u, item, caret_at((uint32_t)strlen(get_typed(read_field(u, u->items[item].entity)))), now);
}

bool ui_field_act(ui_object *u, cog_ui_action action, bool repeat) {
    ui_editing *e = &u->editing;
    if (!e->entity.index) return false;
    if (action == COG_UI_ACTION_PRESS) {
        // The press action presses what has focus, unless that is the field edited, which it ends, submitting where
        // Enter would.
        if (!cog_entity_equal(u->focus.entity, e->entity)) return false;
        if (!repeat) stop(u, enter_submits(u, 0));
        return true;
    }
    if (action != COG_UI_ACTION_DISMISS) return false;
    // The first cancel ends editing and is used up; the next reaches a keeper.
    if (!repeat) stop(u, false);
    return true;
}

void ui_field_focus_moves(ui_object *u, uint32_t i) {
    ui_editing *e = &u->editing;
    if (e->entity.index && (i == UINT32_MAX || !cog_entity_equal(u->items[i].entity, e->entity))) stop(u, false);
}

bool ui_field_end(ui_object *u) {
    ui_editing *e = &u->editing;
    e->in_input = false;
    show_composition(u);
    write_selection(u);
    if (take_recorded(e)) ecs_api->command_buffer_apply(u->buffer, "ui_api->input");
    return e->taken || e->entity.index;
}

// ---- ui_api->update

// Whether the caret shows, now: steadily, or in the first half of each blink since the field was last typed into.
static bool caret_shown(const ui_object *u, double now) {
    if (u->settings.steady_caret) return true;
    float blink = u->settings.caret_blink_time ? u->settings.caret_blink_time : default_caret_blink_time;
    return (uint64_t)floor((float)(now - u->editing.typed_at) / blink) % 2 == 0;
}

// Places the item at i, a child of the field at field, over rect, in the root's units, cut to the field's box, with
// what is inside it laid out in it, slid by its offsets and cut, as layout would have had it been that box; or hides
// it, cut to nothing with all inside it, where rect is NULL.
static void place_child(ui_object *u, uint32_t i, uint32_t field, const cog_rect *rect) {
    ui_item *child = &u->items[i];
    const ui_item *owner = &u->items[field];
    if (!rect) {
        child->clipped = true;
        child->clip = (cog_rect){child->box.rect.x, child->box.rect.y, 0, 0};
    } else {
        ui_layout_within(child, *rect, &u->logged);
        // The offsets inside it, its own taken away: rect places it.
        for (uint32_t j = i + 1; j < i + child->length; j++) {
            ui_item *item = &u->items[j];
            cog_vec2 by = {item->slid.x - child->slid.x, item->slid.y - child->slid.y};
            cog_rect *rects[] = {&item->box.rect, &item->box.content, &item->text, &item->inner};
            for (uint32_t r = 0; r < 4; r++) rects[r]->x += by.x, rects[r]->y += by.y;
        }
        cog_rect seen = owner->clipped ? ui_intersection(owner->box.rect, owner->clip) : owner->box.rect;
        cog_rect cut = ui_intersection(seen, *rect);
        child->clipped = cut.x != rect->x || cut.y != rect->y || cut.w != rect->w || cut.h != rect->h;
        child->clip = cut;
    }
    ui_clip_inside(child);
    ui_find_out_of_sight(u, i);
}

// rect, in the units of the text the item at field shows, +Y up from its origin, in its root's units, +Y down.
static cog_rect in_root(const ui_object *u, uint32_t field, cog_gfx_text text, cog_rect rect) {
    cog_vec2 origin = ui_pivot_in(u->items[field].text, gfx_api->text_get_info(text).style.pivot);
    return (cog_rect){origin.x + rect.x, origin.y - rect.y - rect.h, rect.w, rect.h};
}

// Where the caret of the field edited stands in text, its text, as shown: at the composition's caret, the end of its
// range, where it is composing.
static uint32_t shown_caret(const ui_editing *e, cog_gfx_text text) {
    return snap(string_of(text), e->selection.caret) + (composing(e) ? e->composition_end : 0);
}

// The rectangles of what lies from from up to to in text, the text the field at field shows, in its root's units, into
// rects: the rest of its first line, the block of whole lines between, as wide as the text's block, and the start of
// its last, or one where it lies on one line, none where it is empty. How many.
static uint32_t range_rects(const ui_object *u, uint32_t field, cog_gfx_text text, uint32_t from, uint32_t to,
                            cog_rect rects[3]) {
    if (from == to) return 0;
    cog_rect start = gfx_api->text_get_caret(text, from), end = gfx_api->text_get_caret(text, to);
    cog_gfx_text_line first = gfx_api->text_get_line(text, from), last = gfx_api->text_get_line(text, to);
    if (first.index == last.index) {
        rects[0] = in_root(u, field, text, (cog_rect){start.x, start.y, end.x - start.x, start.h});
        return 1;
    }
    float first_end = gfx_api->text_get_caret(text, first.last).x, last_start = gfx_api->text_get_caret(text, last.first).x;
    rects[0] = in_root(u, field, text, (cog_rect){start.x, start.y, first_end - start.x, start.h});
    cog_rect closing = in_root(u, field, text, (cog_rect){last_start, end.y, end.x - last_start, end.h});
    if (last.index == first.index + 1) {
        rects[1] = closing;
        return 2;
    }
    const cog_rect *block = &u->items[field].text;
    float top = rects[0].y + rects[0].h;
    rects[1] = (cog_rect){block->x, top, block->w, closing.y - top};
    rects[2] = closing;
    return 3;
}

// Scrolls the multi-line field at i, edited, at once just far enough to show its caret's line, on whole pixels, ending
// any glide or coast of it, and places its root anew where it moved: no area around it moves. Go's scrollToCaret.
static void scroll_to_caret(ui_object *u, uint32_t i) {
    ui_item *field = &u->items[i];
    cog_gfx_text text = text_of(u, field->entity);
    cog_rect line = in_root(u, i, text, gfx_api->text_get_caret(text, shown_caret(&u->editing, text)));
    // The line on whole pixels.
    if (field->pixels > 0) {
        float top = roundf(line.y * field->pixels) / field->pixels;
        line.h = roundf((line.y + line.h) * field->pixels) / field->pixels - top;
        line.y = top;
    }
    float shown = field->box.content.h, earlier = field->scroll.y;
    // Where the line lies in the content, from its start.
    float start = line.y - field->box.content.y + field->scrolled.y, destination = earlier;
    if (line.h > shown || start < earlier) destination = start;
    else if (start + line.h > earlier + shown) destination = start + line.h - shown;
    ui_scroll_jump(u, i, 1, destination);
    destination = ui_scroll_position(u, i, 1);
    if (destination == earlier) return;
    field->scroll.y = destination;
    ui_place_root(u, field->root);
}

// Whether text's carets answer of its string and style as they are: gfx lays a text out apart, so they answer of what
// it had until its layout of the last change is made.
static bool carets_settled(cog_gfx_text text) {
    bool settled = false;
    gfx_api->text_layout_drop(gfx_api->text_hold_layout(text, "ui_api->update", &settled));
    return settled;
}

void ui_field_settle(ui_object *u) {
    ui_editing *e = &u->editing;
    bool moved = e->caret_moved;
    e->caret_moved = false;
    if (!e->entity.index) return;
    uint32_t item = ui_find_item(u, e->entity, e->item);
    if (item == UINT32_MAX || !editable(u, item)) {
        stop(u, false);
        return;
    }
    e->item = item;
    if (!moved || !u->items[item].multiline) return;
    // A caret moved by an edit is brought into view once gfx has laid out the text it is in.
    if (carets_settled(text_of(u, e->entity))) scroll_to_caret(u, item);
    else e->caret_moved = true;
}

// How a field's text may lie past its content box and still fit, as Go's stickOutTolerance allows.
static const float tolerance = 0.01f;

bool ui_field_cuts_text(const ui_item *item) {
    // A sprite shows in a text's place.
    if (!item->field_text.id || item->element->sprite.id) return false;
    cog_rect text = item->text, box = item->box.rect;
    return text.x < box.x - tolerance || text.y < box.y - tolerance || text.x + text.w > box.x + box.w + tolerance ||
           text.y + text.h > box.y + box.h + tolerance;
}

// The width of the first caret child of the field at i, as the game set it: 0 for none.
static float caret_width(const ui_object *u, uint32_t i) {
    for (uint32_t child = i + 1; child < i + u->items[i].length; child += u->items[child].length)
        if (u->items[child].flags & COG_UI_CARET) return u->items[child].box.rect.w;
    return 0;
}

// Slides the text of the field edited at i, of one line, to the left just far enough from where it was to keep the
// caret in view, with room for the caret behind the text's end, on whole pixels: a text that fits is not slid. Go's
// settleEdit.
static void slide_line(ui_object *u, uint32_t i) {
    ui_editing *e = &u->editing;
    ui_item *field = &u->items[i];
    cog_gfx_text text = text_of(u, field->entity);
    cog_rect content = field->box.content;
    // Across from the content box's left, in the root's units.
    float origin = ui_pivot_in(field->text, gfx_api->text_get_info(text).style.pivot).x - content.x;
    float caret = origin + gfx_api->text_get_caret(text, shown_caret(e, text)).x;
    float left = field->text.x - content.x, width = field->text.w, furthest = content.w - caret_width(u, i);
    float slide = 0;
    if (width > content.w + tolerance) {
        slide = cog_clamp(e->slide, fminf(left, 0), fmaxf(left + width - furthest, 0));
        // Until gfx has laid out the text's last change its carets are of the text before, and the line stays.
        if (carets_settled(text)) slide = fminf(fmaxf(slide, caret - furthest), caret);
        if (field->pixels > 0) slide = roundf(slide * field->pixels) / field->pixels;
    }
    e->slide = slide;
    field->text.x -= slide;
}

// The rectangles of the selection, for kind 0, or of the composition, for kind 1, of the field edited, at field, in its
// root's units, into rects, as range_rects finds them. How many.
static uint32_t shown_rects(const ui_object *u, uint32_t field, uint32_t kind, cog_rect rects[3]) {
    const ui_editing *e = &u->editing;
    cog_gfx_text text = text_of(u, u->items[field].entity);
    if (!text.id) return 0;
    uint32_t from, to;
    if (kind) {
        if (!composing(e)) return 0;
        from = snap(string_of(text), e->selection.caret);
        to = from + (uint32_t)strlen(e->composition);
    } else {
        selected(e->selection, string_of(text), &from, &to);
    }
    return range_rects(u, field, text, from, to, rects);
}

// Keeps the field edited, at i, clear of the on-screen keyboard, where the keyboard covers part of it across: the scroll
// areas around it scroll it above the keyboard's top, and where it still reaches below that, its root, under an
// orthographic camera and not covering the screen, is laid out again higher by the rest, on whole pixels, for this
// update alone. Go's keepClearOf.
static void keep_clear(ui_object *u, uint32_t i) {
    cog_rect covered = text_input_api->get_keyboard_area();
    ui_sight sight;
    uint32_t root = u->items[i].root;
    if (!(covered.w > 0 && covered.h > 0) || ui_root_rank(u, root, &sight) == UINT32_MAX) return;
    // The keyboard's top edge in the root's units: what lies below it is covered.
    cog_vec2 left = ui_position_in(u, &sight, (cog_vec2){covered.x, covered.y});
    cog_vec2 right = ui_position_in(u, &sight, (cog_vec2){covered.x + covered.w, covered.y});
    cog_rect box = u->items[i].box.rect;
    if (box.x >= fmaxf(left.x, right.x) || box.x + box.w <= fminf(left.x, right.x)) return;
    float edge = fminf(left.y, right.y);
    cog_rect shown;
    ui_bring_into_view(u, i, edge, &shown);
    ui_root *at = &u->roots[root];
    float shift = shown.y + shown.h - edge;
    if (!(shift > 0) || !at->camera.index || u->items[at->start].element->flags & COG_UI_COVER_SCREEN) return;
    // A shift a hair over a whole pixel, as arithmetic leaves it, takes no more.
    float pixels = at->view.pixels;
    if (pixels > 0) shift = ceilf(shift * pixels - 1.0f / 64) / pixels;
    at->view.area.y -= shift;
    ui_place_root(u, root);
}

// Gives platform the line of the field edited, at i, across its content box, and its caret's distance in from the
// line's left, in window pixels, through the topmost camera that shows its root.
static void give_text_input_area(ui_object *u, uint32_t i) {
    const ui_item *field = &u->items[i];
    cog_gfx_text text = text_of(u, field->entity);
    if (!text.id) return;
    cog_rect caret = in_root(u, i, text, gfx_api->text_get_caret(text, shown_caret(&u->editing, text)));
    cog_rect line = {field->box.content.x, caret.y, field->box.content.w, caret.h}, area, at;
    if (!ui_window_rect_of(u, field->root, line, &area) || !ui_window_rect_of(u, field->root, caret, &at)) return;
    text_input_api->set_text_input_area(area, at.x - area.x);
}

bool ui_field_place(ui_object *u, double now) {
    ui_editing *e = &u->editing;
    if (e->entity.index) {
        keep_clear(u, e->item);
        if (!u->items[e->item].multiline) slide_line(u, e->item);
    }
    bool shown = e->entity.index && caret_shown(u, now);
    // The rectangles of the selection and of the composition, found at the first child of each.
    cog_rect rects[2][3];
    uint32_t rect_count[2] = {UINT32_MAX, UINT32_MAX}, used[2] = {0, 0};
    for (uint32_t i = 0; i < u->count; i++) {
        uint32_t field = u->parents[i];
        uint32_t flags = u->items[i].flags & (COG_UI_CARET | COG_UI_SELECTION | COG_UI_COMPOSITION);
        if (!flags || field == UINT32_MAX) continue;
        bool edited = e->entity.index && field == e->item && ui_field_edits(u, u->items[field].entity);
        if (flags & (COG_UI_SELECTION | COG_UI_COMPOSITION)) {
            uint32_t kind = flags & COG_UI_SELECTION ? 0 : 1;
            if (edited && rect_count[kind] == UINT32_MAX) rect_count[kind] = shown_rects(u, field, kind, rects[kind]);
            place_child(u, i, field, edited && used[kind] < rect_count[kind] ? &rects[kind][used[kind]++] : nullptr);
            continue;
        }
        if (!edited || !shown) {
            place_child(u, i, field, nullptr);
            continue;
        }
        // As wide as the game set it, and as high as its line, inside the content box where it fits across, at its
        // left where it does not.
        cog_gfx_text text = text_of(u, u->items[field].entity);
        cog_rect at = gfx_api->text_get_caret(text, shown_caret(e, text));
        float width = u->items[i].box.rect.w;
        cog_rect caret = in_root(u, field, text, (cog_rect){at.x, at.y, width, at.h});
        const cog_rect *content = &u->items[field].box.content;
        caret.x = fmaxf(fminf(caret.x, content->x + content->w - width), content->x);
        place_child(u, i, field, &caret);
    }
    if (e->entity.index) give_text_input_area(u, e->item);
    write_selection(u);
    return take_recorded(e);
}

// ---- the calls

// Whether entity is an element with cog_ui_field, failing the call named function where it is not.
static bool is_field(const ui_object *u, cog_entity entity, const char *function) {
    if (ecs_api->entity_read(u->world, entity, ui_element_component()) && read_field(u, entity)) return true;
    core_api->fail_at_call(function, "entity %u is no element with cog_ui_field", entity.index);
    return false;
}

void ui_start_editing(cog_ui id, cog_entity entity) {
    ui_object *u = ui_usable(id, "ui_api->start_editing");
    if (!u) return;
    if (!is_field(u, entity, "ui_api->start_editing")) return;
    uint32_t item = ui_find_item(u, entity, UINT32_MAX);
    if (item == UINT32_MAX || !editable(u, item) || ui_field_edits(u, entity)) return;
    const cog_ui_selection *selection = ecs_api->entity_read(u->world, entity, ui_components.selection);
    cog_ui_selection kept =
        selection ? *selection : caret_at((uint32_t)strlen(get_typed(read_field(u, u->items[item].entity))));
    start(u, item, kept, platform_api->loop_time());
}

void ui_stop_editing(cog_ui id) {
    ui_object *u = ui_usable(id, "ui_api->stop_editing");
    if (u) stop(u, false);
}

cog_entity ui_get_editing(cog_ui id) {
    ui_object *u = ui_usable(id, "ui_api->get_editing");
    return u ? u->editing.entity : (cog_entity){};
}

// Keeps what the game asks of the field entity for the next ui_api->input: utf8 inserted, or a deletion where it is
// NULL.
static void ask(ui_object *u, cog_entity entity, const char *utf8) {
    ui_editing *e = &u->editing;
    uint32_t text = UINT32_MAX;
    if (utf8) {
        uint32_t size = (uint32_t)strlen(utf8) + 1;
        e->request_text = ui_grow(e->request_text, &e->request_text_capacity, e->request_text_size + size, 1);
        memcpy(e->request_text + e->request_text_size, utf8, size);
        text = e->request_text_size;
        e->request_text_size += size;
    }
    e->requests = ui_grow(e->requests, &e->request_capacity, e->request_count + 1, sizeof *e->requests);
    e->requests[e->request_count++] = (ui_field_request){entity, text};
}

void ui_insert_text(cog_ui id, cog_entity entity, const char *utf8) {
    ui_object *u = ui_usable(id, "ui_api->insert_text");
    if (!u) return;
    if (!utf8) {
        core_api->fail_at_call("ui_api->insert_text", "utf8 is NULL");
        return;
    }
    if (is_field(u, entity, "ui_api->insert_text")) ask(u, entity, utf8);
}

void ui_delete_backward(cog_ui id, cog_entity entity) {
    ui_object *u = ui_usable(id, "ui_api->delete_backward");
    if (u && is_field(u, entity, "ui_api->delete_backward")) ask(u, entity, nullptr);
}
