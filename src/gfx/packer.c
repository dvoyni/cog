// Packing: an atlas page cut into shelves, the cells sprites take from them and give back, aligned for mips, and their
// padding filled from the sprite's edges or wrapped, and an atlas's pages, a packer each (gfx.h's Packing;
// architecture.md, Graphics, Atlases). The Go engine's canvas atlas's shelf allocator, as etagere packs under WebRender
// and glyphon, freed cells merged as it merges them, and its gutters, cells on a grid of 2^(levels-1) texels.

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

// Takes the element of size bytes at index out of array, of *count.
static void remove_at(void *array, uint32_t *count, size_t size, uint32_t index) {
    char *at = (char *)array + index * size;
    memmove(at, at + size, (*count - index - 1) * size);
    (*count)--;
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
    insert_item(&shelf, 0, (cog_gfx_shelf_item){.width = packer->cells.page_size});
    return shelf;
}

static bool is_empty(const cog_gfx_packer *packer, const cog_gfx_shelf *shelf) {
    return shelf->count == 1 && !shelf->items[0].taken && shelf->items[0].width == packer->cells.page_size;
}

void cog_gfx_packer_init(cog_gfx_packer *packer, cog_gfx_cells cells) {
    *packer = (cog_gfx_packer){.cells = cells};
    insert_shelf(packer, 0, empty_shelf(packer, 0, cells.page_size));
}

void cog_gfx_packer_release(cog_gfx_packer *packer) {
    for (uint32_t i = 0; i < packer->count; i++) cog_free(packer->shelves[i].items);
    cog_free(packer->shelves);
    *packer = (cog_gfx_packer){};
}

// n rounded up to a multiple of align.
static int64_t aligned(int64_t n, int32_t align) {
    return (n + align - 1) / align * align;
}

// The cell's lead: the padding before a sprite, rounded up to the alignment.
static int32_t lead_of(cog_gfx_cells cells) {
    return (int32_t)aligned(cells.padding, cells.align);
}

bool cog_gfx_cell_of(cog_gfx_cells cells, cog_size size, cog_gfx_cell *cell) {
    int64_t lead = lead_of(cells);
    int64_t w = aligned(lead + size.w + cells.padding, cells.align);
    int64_t h = aligned(lead + size.h + cells.padding, cells.align);
    if (size.w <= 0 || size.h <= 0 || w > cells.page_size || h > cells.page_size) return false;
    *cell = (cog_gfx_cell){.size = {(int32_t)w, (int32_t)h}, .lead = (int32_t)lead};
    return true;
}

// The sprite's pixel, across or down, of a sprite size pixels long, that its cell's pixel at, from the sprite's first,
// takes.
static int32_t source(int32_t at, int32_t size, bool wrap) {
    if (wrap) return (at % size + size) % size;
    return at < 0 ? 0 : at < size ? at : size - 1;
}

// Fills a cell's row to, pixels from up to end, with the pixels of the sprite's row from that fall there, the sprite
// width pixels wide at lead.
static void pad(char *to, const char *from, int32_t x, int32_t end, int32_t lead, int32_t width, uint32_t pixel_bytes,
                bool wrap) {
    for (; x < end; x++)
        memcpy(to + (size_t)x * pixel_bytes, from + (size_t)source(x - lead, width, wrap) * pixel_bytes, pixel_bytes);
}

void cog_gfx_fill_cell(void *cell_pixels, cog_gfx_cell cell, const void *pixels, cog_size size, uint32_t pixel_bytes,
                       bool wrap) {
    size_t row = (size_t)size.w * pixel_bytes;
    for (int32_t y = 0; y < cell.size.h; y++) {
        const char *from = (const char *)pixels + (size_t)source(y - cell.lead, size.h, wrap) * row;
        char *to = (char *)cell_pixels + (size_t)y * (size_t)cell.size.w * pixel_bytes;
        pad(to, from, 0, cell.lead, cell.lead, size.w, pixel_bytes, wrap);
        memcpy(to + (size_t)cell.lead * pixel_bytes, from, row);
        pad(to, from, cell.lead + size.w, cell.size.w, cell.lead, size.w, pixel_bytes, wrap);
    }
}

bool cog_gfx_packer_place(cog_gfx_packer *packer, cog_size size, int32_t *x, int32_t *y) {
    cog_gfx_cell cell;
    if (!cog_gfx_cell_of(packer->cells, size, &cell)) return false;
    int32_t width = cell.size.w, height = cell.size.h;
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
    *x = item->x + cell.lead;
    *y = shelf->y + cell.lead;
    return true;
}

// Merges the shelf at index, empty, into the empty shelf below it, and the one above it, empty, into it.
static void merge_empty(cog_gfx_packer *packer, uint32_t index) {
    cog_gfx_shelf *shelves = packer->shelves;
    if (index + 1 < packer->count && is_empty(packer, &shelves[index + 1])) {
        shelves[index].height += shelves[index + 1].height;
        cog_free(shelves[index + 1].items);
        remove_at(shelves, &packer->count, sizeof *shelves, index + 1);
    }
    if (index > 0 && is_empty(packer, &shelves[index - 1])) {
        shelves[index - 1].height += shelves[index].height;
        cog_free(shelves[index].items);
        remove_at(shelves, &packer->count, sizeof *shelves, index);
    }
}

void cog_gfx_packer_free(cog_gfx_packer *packer, int32_t x, int32_t y) {
    int32_t lead = lead_of(packer->cells), cell_x = x - lead, cell_y = y - lead;
    uint32_t index = 0;
    while (index < packer->count && packer->shelves[index].y != cell_y) index++;
    COG_ASSERT(index < packer->count);
    if (index == packer->count) return;
    cog_gfx_shelf *shelf = &packer->shelves[index];
    uint32_t item = 0;
    while (item < shelf->count && (shelf->items[item].x != cell_x || !shelf->items[item].taken)) item++;
    COG_ASSERT(item < shelf->count);
    if (item == shelf->count) return;
    shelf->items[item].taken = false;
    // Merged with the free items beside it.
    if (item + 1 < shelf->count && !shelf->items[item + 1].taken) {
        shelf->items[item].width += shelf->items[item + 1].width;
        remove_at(shelf->items, &shelf->count, sizeof *shelf->items, item + 1);
    }
    if (item > 0 && !shelf->items[item - 1].taken) {
        shelf->items[item - 1].width += shelf->items[item].width;
        remove_at(shelf->items, &shelf->count, sizeof *shelf->items, item);
    }
    if (is_empty(packer, shelf)) merge_empty(packer, index);
}

void cog_gfx_pages_init(cog_gfx_pages *pages, cog_gfx_cells cells, uint32_t max) {
    *pages = (cog_gfx_pages){.cells = cells,
                             .packers = cog_alloc(sizeof *pages->packers),
                             .count = 1,
                             .max = max};
    cog_gfx_packer_init(&pages->packers[0], cells);
}

void cog_gfx_pages_release(cog_gfx_pages *pages) {
    for (uint32_t i = 0; i < pages->count; i++) cog_gfx_packer_release(&pages->packers[i]);
    cog_free(pages->packers);
    *pages = (cog_gfx_pages){};
}

bool cog_gfx_pages_place(cog_gfx_pages *pages, cog_size size, uint32_t *page, int32_t *x, int32_t *y) {
    cog_gfx_cell cell;
    if (!cog_gfx_cell_of(pages->cells, size, &cell)) return false;
    for (uint32_t i = 0; i < pages->count; i++) {
        if (!cog_gfx_packer_place(&pages->packers[i], size, x, y)) continue;
        *page = i;
        return true;
    }
    if (pages->count == pages->max) return false;
    pages->packers = cog_realloc(pages->packers, (pages->count + 1) * sizeof *pages->packers);
    cog_gfx_packer *added = &pages->packers[pages->count];
    cog_gfx_packer_init(added, pages->cells);
    *page = pages->count++;
    // An empty page holds any cell that fits a page.
    return cog_gfx_packer_place(added, size, x, y);
}

void cog_gfx_pages_free(cog_gfx_pages *pages, uint32_t page, int32_t x, int32_t y) {
    COG_ASSERT(page < pages->count);
    if (page < pages->count) cog_gfx_packer_free(&pages->packers[page], x, y);
}
