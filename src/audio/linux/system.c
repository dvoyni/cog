// What audio frees for the system's libraries on Linux (linux.h).

#include "audio/linux/linux.h"
#include "core/core.h"

#include <stdlib.h>

void cog_audio_free_from_system(void *ptr) {
    free(ptr);
}
