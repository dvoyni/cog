// scene's private header: its attachment kinds' tables and what each kind offers the rest of scene (architecture.md,
// Scene).

#ifndef COG_SCENE_H
#define COG_SCENE_H

#include "cog.h"

#include <stddef.h>
#include <stdint.h>

// Attachments. Each kind keeps its records in a table of its own per scene, packed: removing a record moves the last
// into its place. A node holds a bit per kind it carries and the index of its record in that kind's table. Adding a
// kind is a new entry here and its record's size in scene.c.
typedef enum cog_scene_kind {
    COG_SCENE_CAMERA, // a cog_camera
    COG_SCENE_KIND_COUNT,
} cog_scene_kind;

typedef struct cog_scene_table {
    unsigned char *records; // count records of the kind's size, packed
    cog_node *nodes;        // each record's node
    uint32_t count, capacity;
} cog_scene_table;

// Each of these is a node or scene call, named call in its messages. Handle 0 does nothing silently. A stale handle, or
// a call from a background job's item, does nothing and fails call.

// node's record of kind, added zero-filled if it had none. NULL if node cannot be used.
void *cog_scene_attach(cog_node node, cog_scene_kind kind, const char *call);

// Removes node's record of kind, if it has one.
void cog_scene_detach(cog_node node, cog_scene_kind kind, const char *call);

// node's record of kind: NULL if it has none or cannot be used.
void *cog_scene_get_record(cog_node node, cog_scene_kind kind, const char *call);

// scene's table of kind, NULL if scene cannot be used.
const cog_scene_table *cog_scene_get_table(cog_scene scene, cog_scene_kind kind, const char *call);

// Whether a view whose layers are layers, 0 meaning 1, draws node: node and every node above it are visible, and its
// layers share a bit with layers. False, silently, for a node that cannot be used. Render calls it, so it never logs.
bool cog_scene_node_drawn(cog_node node, uint32_t layers);

// How many world transforms have been computed so far, across every scene: for tests, which see a read of an unchanged
// node compute none.
uint64_t cog_scene_world_transforms_computed(void);

// Cameras.

// camera's projection over a whole target of width by height pixels: its defaults applied, and orthographic height 0
// the target's height, so one unit is one pixel.
cog_mat4 cog_scene_camera_projection(const cog_camera *camera, float width, float height);

#endif // COG_SCENE_H
