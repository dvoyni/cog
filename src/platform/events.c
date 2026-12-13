// Events, shared by every system: the main thread records them as they happen, the update job takes those recorded
// before it starts, and delivers them at its start, before the update callback, in order, each to the callback set
// then (api.md, Window events and lifecycle; architecture.md, Window events and lifecycle; platform.h).
//
// The recorded list is the main thread's, and the taken one the update job's: the main thread swaps them only while
// no update runs. The callbacks are set from any thread under the lock.

#include "core/core.h"
#include "platform/platform.h"
#include "cog.h"

// An event's list, grown from cog_alloc.
typedef struct event_list {
    cog_event *events;
    uint32_t count, capacity;
} event_list;

// The callbacks set.
typedef struct callbacks {
    cog_event_fn close;
    void *close_payload;
    cog_window_resize_fn resize;
    void *resize_payload;
    cog_window_focus_fn focus;
    void *focus_payload;
    cog_gamepad_fn gamepad;
    void *gamepad_payload;
} callbacks;

static struct {
    cog_mutex lock; // guards set
    callbacks set;
    event_list recorded; // the main thread's
    event_list taken;    // the update job's, while it runs
} events;

void cog_on_window_close(cog_event_fn fn, void *payload) {
    cog_mutex_lock(&events.lock);
    events.set.close = fn;
    events.set.close_payload = payload;
    cog_mutex_unlock(&events.lock);
}

void cog_on_window_resize(cog_window_resize_fn fn, void *payload) {
    cog_mutex_lock(&events.lock);
    events.set.resize = fn;
    events.set.resize_payload = payload;
    cog_mutex_unlock(&events.lock);
}

void cog_on_window_focus(cog_window_focus_fn fn, void *payload) {
    cog_mutex_lock(&events.lock);
    events.set.focus = fn;
    events.set.focus_payload = payload;
    cog_mutex_unlock(&events.lock);
}

void cog_on_gamepad_connect(cog_gamepad_fn fn, void *payload) {
    cog_mutex_lock(&events.lock);
    events.set.gamepad = fn;
    events.set.gamepad_payload = payload;
    cog_mutex_unlock(&events.lock);
}

void cog_event_record(cog_event event) {
    event_list *list = &events.recorded;
    if (list->count == list->capacity) {
        list->capacity = list->capacity ? list->capacity * 2 : 8;
        list->events = cog_realloc(list->events, list->capacity * sizeof *list->events);
    }
    list->events[list->count++] = event;
}

bool cog_events_recorded(void) {
    return events.recorded.count;
}

void cog_events_take(void) {
    event_list taken = events.taken;
    events.taken = events.recorded;
    events.recorded = (event_list){taken.events, 0, taken.capacity};
}

// Calls the callback set now for event, or, for a close with none, quits.
static void deliver(const cog_event *event) {
    cog_mutex_lock(&events.lock);
    callbacks set = events.set;
    cog_mutex_unlock(&events.lock);
    switch (event->kind) {
    case COG_EVENT_CLOSE:
        if (set.close)
            set.close(set.close_payload);
        else
            cog_quit();
        break;
    case COG_EVENT_RESIZE:
        if (set.resize) set.resize(set.resize_payload, event->size);
        break;
    case COG_EVENT_FOCUS:
        if (set.focus) set.focus(set.focus_payload, event->focused);
        break;
    case COG_EVENT_GAMEPAD:
        if (set.gamepad) set.gamepad(set.gamepad_payload, event->gamepad.slot, event->gamepad.connected);
        break;
    }
}

void cog_events_deliver(void) {
    for (uint32_t i = 0; i < events.taken.count; i++) deliver(&events.taken.events[i]);
    events.taken.count = 0;
}
