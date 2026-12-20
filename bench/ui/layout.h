// Layout's time alone, as Go's 56 µs measures it, read through ui's private header, which libcog.a carries though cog.h
// leaves it out: bench-ui's C and Go sides link layout.c to time it, as a game cannot.

#ifndef LAYOUT_H
#define LAYOUT_H

#include <cog.h>

// What one layout of every root took, in seconds: with each text's info from gfx's cached gfx_api->text_get_info, and
// with a stand-in that hands back what that gave, as Go stood its text in, the difference being text's share.
typedef struct layout_times {
    double real, stood_in;
} layout_times;

// Lays out again each root of ui's flat array as its last cog_ui_update gathered it, in the area that update gave it,
// with nothing gathered or written back, timing ui_layout alone, once with each text's info.
layout_times layout_measure(cog_ui ui);

#endif // LAYOUT_H
