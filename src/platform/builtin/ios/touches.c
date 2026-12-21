// iOS's touches, as the CAMetalLayer view hands each UITouch, into the shared input's fingers (platform.h's iOS's
// touches; architecture.md, Input). C, with no UIKit, so its tests reach it through the private header.

#include "platform/builtin/platform.h"

void cog_ios_read_touch(cog_ios_touch_phase phase, uint64_t id, cog_vec2 points, float scale) {
    cog_vec2 pixels = cog_vec2_scale(points, scale);
    switch (phase) {
    case COG_IOS_TOUCH_BEGAN: cog_input_touch_down(id, pixels); return;
    case COG_IOS_TOUCH_MOVED: cog_input_touch_move(id, pixels); return;
    case COG_IOS_TOUCH_ENDED:
        cog_input_touch_move(id, pixels);
        cog_input_touch_up(id);
        return;
    case COG_IOS_TOUCH_CANCELLED:
        cog_input_touch_move(id, pixels);
        cog_input_touch_cancel(id);
        return;
    }
}
