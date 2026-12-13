// Packing: an atlas page cut into shelves, and the cells sprites take from them, and an atlas's pages, a packer each
// (gfx.h's Packing; architecture.md, Graphics, Atlases). The Go engine's canvas atlas's shelf allocator, as etagere
// packs under WebRender and glyphon.

#include "core/core.h"
#include "gfx/gfx.h"

#include <string.h>

// Makes room for one more element of size bytes at index in *array of *count, growing *capacity, and gives it.
static void *insert_at(void **array, uint32_t *count, uint32_t *capacity, size_t size, uint32_t index) {
    if (*count == *capacity) {
        *capacity = *capacity ? *capacity * 2 : 4;
        *array = cog_realloc(*array, *capacity * size);
    }
    char *at = (char *)*array + index * size;
    memmove(at + size, at, (*count - index) * size);
    (*count)++;
    return at;
}

static void insert_shelf(cog_gfx_packer *packer, uint32_t index, cog_gfx_shelf shelf) {
    *(cog_gfx_shelf *)insert_at((void **)&packer->shelves, &packer->count, &packer->capacity, sizeof shelf, index) =
        shelf;
}

static void insert_item(cog_gfx_shelf *shelf, uint32_t index, cog_gfx_shelf_item item) {
    *(cog_gfx_shelf_item *)insert_at((void **)&shelf->items, &shelf->count, &shelf->capacity, sizeof item, index) =
        item;
}

// An empty shelf, of rows a cell of any height up to its own cuts a new shelf from: one free item as wide as the page.
static cog_gfx_shelf empty_shelf(const cog_gfx_packer *packer, int32_t y, int32_t height) {
    cog_gfx_shelf shelf = {.y = y, .height = height};
    insert_item(&shelf, 0, (cog_gfx_shelf_item){.width = packer->page_size});
    return shelf;
}

static bool is_empty(const cog_gfx_packer *packer, const cog_gfx_shelf *shelf) {
    return shelf->count == 1 && !shelf->items[0].taken && shelf->items[0].width == packer->page_size;
}

void cog_gfx_packer_init(cog_gfx_packer *packer, int32_t page_size, int32_t padding) {
    *packer = (cog_gfx_packer){.page_size = page_size, .padding = padding};
    insert_shelf(packer, 0, empty_shelf(packer, 0, page_size));
}

void cog_gfx_packer_release(cog_gfx_packer *packer) {
    for (uint32_t i = 0; i < packer->count; i++) cog_free(packer->shelves[i].items);
    cog_free(packer->shelves);
    *packer = (cog_gfx_packer){};
}

// The cell of a sprite of size in *width and *height, and whether it fits on an empty page.
static bool cell_of(const cog_gfx_packer *packer, cog_size size, int32_t *width, int32_t *height) {
    int64_t w = (int64_t)size.w + 2 * (int64_t)packer->padding, h = (int64_t)size.h + 2 * (int64_t)packer->padding;
    if (size.w <= 0 || size.h <= 0 || w > packer->page_size || h > packer->page_size) return false;
    *width = (int32_t)w;
    *height = (int32_t)h;
    return true;
}

bool cog_gfx_packer_fits(const cog_gfx_packer *packer, cog_size size) {
    int32_t width, height;
    return cell_of(packer, size, &width, &height);
}

bool cog_gfx_packer_place(cog_gfx_packer *packer, cog_size size, int32_t *x, int32_t *y) {
    int32_t width, height;
    if (!cell_of(packer, size, &width, &height)) return false;
    // The best shelf wastes the fewest rows: an empty one wastes none, as the cell cuts a shelf of its own height from
    // it, and an existing one of the same waste is taken first, keeping empty ones whole.
    uint32_t best = UINT32_MAX, best_item = 0;
    int32_t best_waste = 0;
    bool best_empty = false;
    for (uint32_t i = 0; i < packer->count; i++) {
        const cog_gfx_shelf *shelf = &packer->shelves[i];
        if (shelf->height < height) continue;
        bool empty = is_empty(packer, shelf);
        int32_t waste = empty ? 0 : shelf->height - height;
        if (best != UINT32_MAX && (waste > best_waste || (waste == best_waste && (empty || !best_empty)))) continue;
        uint32_t item = 0;
        while (item < shelf->count && (shelf->items[item].taken || shelf->items[item].width < width)) item++;
        if (item == shelf->count) continue;
        best = i;
        best_item = item;
        best_waste = waste;
        best_empty = empty;
    }
    if (best == UINT32_MAX) return false;
    cog_gfx_shelf *shelf = &packer->shelves[best];
    if (best_empty && shelf->height > height) {
        // The cell cuts a shelf of its height from the top of the empty one, the rest staying empty below it.
        cog_gfx_shelf rest = empty_shelf(packer, shelf->y + height, shelf->height - height);
        shelf->height = height;
        insert_shelf(packer, best + 1, rest);
        shelf = &packer->shelves[best];
    }
    cog_gfx_shelf_item *item = &shelf->items[best_item];
    if (item->width > width) {
        cog_gfx_shelf_item rest = {.x = item->x + width, .width = item->width - width};
        item->width = width;
        insert_item(shelf, best_item + 1, rest);
        item = &shelf->items[best_item];
    }
    item->taken = true;
    *x = item->x + packer->padding;
    *y = shelf->y + packer->padding;
    return true;
}

void cog_gfx_pages_init(cog_gfx_pages *pages, int32_t page_size, int32_t padding, uint32_t max) {
    *pages = (cog_gfx_pages){.page_size = page_size,
                             .padding = padding,
                             .packers = cog_alloc(sizeof *pages->packers),
                             .count = 1,
                             .max = max};
    cog_gfx_packer_init(&pages->packers[0], page_size, padding);
}

void cog_gfx_pages_release(cog_gfx_pages *pages) {
    for (uint32_t i = 0; i < pages->count; i++) cog_gfx_packer_release(&pages->packers[i]);
    cog_free(pages->packers);
    *pages = (cog_gfx_pages){};
}

bool cog_gfx_pages_fits(const cog_gfx_pages *pages, cog_size size) {
    return cog_gfx_packer_fits(&(cog_gfx_packer){.page_size = pages->page_size, .padding = pages->padding}, size);
}

bool cog_gfx_pages_place(cog_gfx_pages *pages, cog_size size, uint32_t *page, int32_t *x, int32_t *y) {
    if (!cog_gfx_pages_fits(pages, size)) return false;
    for (uint32_t i = 0; i < pages->count; i++) {
        if (!cog_gfx_packer_place(&pages->packers[i], size, x, y)) continue;
        *page = i;
        return true;
    }
    if (pages->count == pages->max) return false;
    pages->packers = cog_realloc(pages->packers, (pages->count + 1) * sizeof *pages->packers);
    cog_gfx_packer *added = &pages->packers[pages->count];
    cog_gfx_packer_init(added, pages->page_size, pages->padding);
    *page = pages->count++;
    // An empty page holds any cell that fits a page.
    return cog_gfx_packer_place(added, size, x, y);
}
