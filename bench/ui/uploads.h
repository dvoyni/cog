// What a scene's frames upload to its GPU mirror, read through scene's private inspection hook, which libcog.a carries
// though cog.h leaves it out: bench-ui's C and Go sides link uploads.c to count it, as a game cannot.

#ifndef UPLOADS_H
#define UPLOADS_H

#include <cog.h>

#include <stdint.h>

// What frames uploaded: the entities whose world transforms were copied, and the bytes over every column.
typedef struct uploads {
    uint64_t entities, bytes;
} uploads;

// Renders scene alone, through scene_api->render_forward, adding what each frame's first draw uploaded to its mirror;
// {0} puts the default render back.
void uploads_count(cog_scene scene);

// What was uploaded since the last take.
uploads uploads_take(void);

#endif // UPLOADS_H
