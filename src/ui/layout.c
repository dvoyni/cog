// Layout over the flat array (architecture.md, UI, Layout): a root at its area's top left, and each element's children
// laid over its content box from its top left, each of its exact size, a negative one counting as 0. One loop over the
// array, parents before their children, and no recursion.

#include "ui/ui.h"
#include "cog.h"

// A size, a negative one or NaN counting as 0.
static float size_of(float size) {
    return size > 0 ? size : 0;
}

// The box of element at x, y: its rect, and its content box inside its padding, no smaller than 0.
static cog_ui_box box_at(const cog_ui_element *element, float x, float y) {
    float width = size_of(element->width), height = size_of(element->height);
    const cog_insets *padding = &element->padding;
    float left = size_of(padding->left), top = size_of(padding->top);
    return (cog_ui_box){
        .rect = {x, y, width, height},
        .content = {x + left, y + top, size_of(width - left - size_of(padding->right)),
                    size_of(height - top - size_of(padding->bottom))},
    };
}

void ui_layout(ui_item *items, cog_rect area) {
    items[0].box = box_at(items[0].element, area.x, area.y);
    for (uint32_t i = 0; i < items[0].length; i++) {
        const cog_rect *content = &items[i].box.content;
        for (uint32_t child = i + 1, n = 0; n < items[i].children; child += items[child].length, n++)
            items[child].box = box_at(items[child].element, content->x, content->y);
    }
}
