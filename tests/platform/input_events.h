// What the input tests share to read the ordered events (api.md, Input; architecture.md, Input): the update's list as
// words, each event its kind, the mouse's own button or the finger's touch id as #id, its position, and "mouse" where
// it is the mouse's, joined by " | ".

#pragma once

#include "cog.h"

#include <stdio.h>

// Each cog_mouse_button's name, as the words give it.
static const char *const input_button_names[COG_MOUSE_BUTTON_COUNT] = {"left", "right", "middle", "back", "forward"};

static inline void describe_input_events(char *words, size_t size) {
    static const char *const kinds[] = {"press", "release", "move", "cancel"};
    uint32_t count = 0;
    const cog_input_event *events = cog_get_input_events(&count);
    size_t length = 0;
    words[0] = 0;
    for (uint32_t i = 0; i < count && length < size; i++) {
        const cog_input_event *event = &events[i];
        char who[24];
        if (event->touch) snprintf(who, sizeof who, "#%llu", (unsigned long long)event->touch);
        else snprintf(who, sizeof who, "%s", input_button_names[event->button]);
        length += (size_t)snprintf(words + length, size - length, "%s%s %s %g,%g%s", i ? " | " : "",
                                   kinds[event->kind], who, (double)event->position.x, (double)event->position.y,
                                   event->mouse ? " mouse" : "");
    }
}
