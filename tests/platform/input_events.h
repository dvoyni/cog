// What the input tests share to read the ordered events (api.md, Input; architecture.md, Input): the update's list as
// words, joined by " | ". A pointer's event is its kind, the mouse's own button or the finger's touch id as #id, its
// position, and "mouse" where it is the mouse's; a key's its kind and the key's label, as "key-press A"; typed text
// "text" and the text quoted; a wheel's turn "wheel", its notches, "at" its position, "mouse", and "precise" where it
// is, a turn of -0 notches reading 0; the composition "composition", its text quoted and its selection as start-end.
// Each ends with the modifiers in force, as "+shift", where any are.

#pragma once

#include "test.h"

#include "cog.h"

#include <stdio.h>

// Each cog_mouse_button's name, as the words give it.
static const char *const input_button_names[COG_MOUSE_BUTTON_COUNT] = {"left", "right", "middle", "back", "forward"};

static inline void describe_input_events(char *words, size_t size) {
    static const char *const kinds[] = {"press",      "release",     "move",       "cancel", "key-press",
                                        "key-repeat", "key-release", "key-cancel", "text",   "wheel",
                                        "composition"};
    static const char *const modifiers[] = {"shift", "ctrl", "alt", "super"};
    uint32_t count = 0;
    const cog_input_event *events = platform_api->get_input_events(&count);
    size_t length = 0;
    words[0] = 0;
    for (uint32_t i = 0; i < count && length < size; i++) {
        const cog_input_event *event = &events[i];
        length += (size_t)snprintf(words + length, size - length, "%s%s", i ? " | " : "", kinds[event->kind]);
        if (length >= size) break;
        if (event->kind == COG_INPUT_TEXT) {
            length += (size_t)snprintf(words + length, size - length, " \"%s\"", event->text);
        } else if (event->kind == COG_INPUT_COMPOSITION) {
            length += (size_t)snprintf(words + length, size - length, " \"%s\" %u-%u", event->text,
                                       event->selection_start, event->selection_end);
        } else if (event->kind >= COG_INPUT_KEY_PRESS && event->kind <= COG_INPUT_KEY_CANCEL) {
            length += (size_t)snprintf(words + length, size - length, " %s", platform_api->key_get_label(event->key));
        } else if (event->kind == COG_INPUT_WHEEL) {
            length += (size_t)snprintf(words + length, size - length, " %g,%g at %g,%g mouse%s",
                                       (double)event->notches.x + 0.0, (double)event->notches.y + 0.0,
                                       (double)event->position.x, (double)event->position.y,
                                       event->precise ? " precise" : "");
        } else {
            char who[24];
            if (event->touch) snprintf(who, sizeof who, "#%llu", (unsigned long long)event->touch);
            else snprintf(who, sizeof who, "%s", input_button_names[event->button]);
            length += (size_t)snprintf(words + length, size - length, " %s %g,%g%s", who, (double)event->position.x,
                                       (double)event->position.y, event->mouse ? " mouse" : "");
        }
        for (uint32_t bit = 0; bit < 4 && length < size; bit++)
            if (event->modifiers & 1u << bit)
                length += (size_t)snprintf(words + length, size - length, " +%s", modifiers[bit]);
    }
}
