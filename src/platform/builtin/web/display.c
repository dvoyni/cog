// The display on the web (architecture.md, Window: Display): the screen the page is on, its size in pixels its size in
// CSS pixels times the device pixel ratio, and its refresh rate measured from the animation frames' timestamps, since
// browsers tell none. It is reported as each frame of cog_run and of a windowed test begins, the window open or not.

#include "platform/builtin/platform.h"
#include "platform/builtin/web/web.h"

// cog.js's: the screen's size in pixels now, written into *pixels; gives the refresh rate measured so far, 0 until two
// animation frames have come.
COG_JS("measure_display") double cog_web_measure_display(cog_size *pixels);

void cog_web_report_display(void) {
    cog_display_state display;
    display.refresh_rate = (float)cog_web_measure_display(&display.size);
    cog_display_report(&display);
}
