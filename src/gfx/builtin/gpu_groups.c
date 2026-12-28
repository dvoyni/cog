// Bind groups through webgpu.h on every system, cached (architecture.md, Graphics, Bindings): one made for each layout
// and set of entries a draw asks for, and kept for every later draw asking for the same, a data binding's entry naming
// its uniform block and size but not its offset where the layout gives the binding a dynamic offset. An entry goes once
// an object it holds is unmade or its GPU object replaced, or once no shader shares its layout; one a pipeline
// outliving its shader makes after that stays until an object in it goes. All of it is the main thread's.

#include "gfx/builtin/gfx.h"
#include "gfx/builtin/gpu.h"
#include "core/api.h"

#include <stdio.h>
#include <string.h>

typedef struct cached {
    struct cached *next; // in its bucket
    uint64_t hash;
    WGPUBindGroupLayout layout;
    WGPUBindGroup group;
    uint32_t count;
    cog_gfx_group_entry entries[];
} cached;

static struct {
    cached **buckets;
    uint32_t bucket_count; // a power of two
    uint32_t count;
} cache;

uint32_t cog_gfx_bind_group_count(void) {
    return cache.count;
}

static uint64_t mix(uint64_t hash, uint64_t value) {
    return (hash ^ value) * 0x100000001b3ull;
}

static uint64_t hash_of(WGPUBindGroupLayout layout, const cog_gfx_group_entry *entries, uint32_t count) {
    uint64_t hash = mix(0xcbf29ce484222325ull, (uintptr_t)layout);
    for (uint32_t i = 0; i < count; i++) {
        const WGPUBindGroupEntry *e = &entries[i].entry;
        hash = mix(hash, e->binding);
        hash = mix(hash, (uintptr_t)e->buffer);
        hash = mix(hash, e->offset);
        hash = mix(hash, e->size);
        hash = mix(hash, (uintptr_t)e->sampler);
        hash = mix(hash, (uintptr_t)e->textureView);
    }
    return hash;
}

static bool same(const cached *c, uint64_t hash, WGPUBindGroupLayout layout, const cog_gfx_group_entry *entries,
                 uint32_t count) {
    if (c->hash != hash || c->layout != layout || c->count != count) return false;
    for (uint32_t i = 0; i < count; i++) {
        const WGPUBindGroupEntry *a = &c->entries[i].entry, *b = &entries[i].entry;
        if (a->binding != b->binding || a->buffer != b->buffer || a->offset != b->offset || a->size != b->size ||
            a->sampler != b->sampler || a->textureView != b->textureView)
            return false;
    }
    return true;
}

// Doubles the buckets, from 64, once there are more entries than buckets.
static void grow(void) {
    if (cache.count < cache.bucket_count) return;
    uint32_t count = cache.bucket_count ? cache.bucket_count * 2 : 64;
    cached **buckets = core_api->alloc_zero(count * sizeof *buckets);
    for (uint32_t i = 0; i < cache.bucket_count; i++)
        for (cached *c = cache.buckets[i], *next; c; c = next) {
            next = c->next;
            cached **into = &buckets[c->hash & (count - 1)];
            c->next = *into;
            *into = c;
        }
    core_api->free(cache.buckets);
    cache.buckets = buckets;
    cache.bucket_count = count;
}

WGPUBindGroup cog_gfx_bind_group(WGPUBindGroupLayout layout, const cog_gfx_group_entry *entries, uint32_t count,
                                 char why[cog_gfx_why_size]) {
    uint64_t hash = hash_of(layout, entries, count);
    if (cache.bucket_count)
        for (cached *c = cache.buckets[hash & (cache.bucket_count - 1)]; c; c = c->next)
            if (same(c, hash, layout, entries, count)) return c->group;
    WGPUBindGroupEntry made[count + 1];
    for (uint32_t i = 0; i < count; i++) made[i] = entries[i].entry;
    cog_gfx_catch_errors();
    WGPUBindGroup group = wgpuDeviceCreateBindGroup(
        cog_gfx_device(), &(WGPUBindGroupDescriptor){.layout = layout, .entryCount = count, .entries = made});
    bool accepted = cog_gfx_caught(why);
    if (!accepted || !group) {
        if (group) wgpuBindGroupRelease(group);
        if (accepted) snprintf(why, cog_gfx_why_size, "the device made none");
        return nullptr;
    }
    grow();
    cached *c = core_api->alloc(sizeof *c + count * sizeof c->entries[0]);
    // Held, so no layout made later takes its address while an entry names it.
    wgpuBindGroupLayoutAddRef(layout);
    *c = (cached){.hash = hash, .layout = layout, .group = group, .count = count};
    if (count) memcpy(c->entries, entries, count * sizeof entries[0]);
    cached **into = &cache.buckets[hash & (cache.bucket_count - 1)];
    c->next = *into;
    *into = c;
    cache.count++;
    return group;
}

// Drops every entry for which drop is true.
static void drop_where(bool (*drop)(const cached *c, const void *what), const void *what) {
    for (uint32_t i = 0; i < cache.bucket_count; i++)
        for (cached **at = &cache.buckets[i]; *at;) {
            cached *c = *at;
            if (!drop(c, what)) {
                at = &c->next;
                continue;
            }
            *at = c->next;
            // A pass it was set in holds it until the pass ends.
            wgpuBindGroupRelease(c->group);
            wgpuBindGroupLayoutRelease(c->layout);
            core_api->free(c);
            cache.count--;
            cog_gfx_forget_pass_state();
        }
}

static bool holds(const cached *c, const void *object) {
    for (uint32_t i = 0; i < c->count; i++)
        if (c->entries[i].object == object) return true;
    return false;
}

static bool of_layout(const cached *c, const void *layout) {
    return c->layout == layout;
}

void cog_gfx_bind_groups_forget(const cog_gfx_object *object) {
    drop_where(holds, object);
}

void cog_gfx_bind_groups_forget_layout(WGPUBindGroupLayout layout) {
    drop_where(of_layout, layout);
}

static bool any(const cached *, const void *) {
    return true;
}

void cog_gfx_bind_groups_forget_all(void) {
    drop_where(any, nullptr);
}
