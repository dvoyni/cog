// What audio frees for the system's libraries on Linux (linux.h).

#include "audio/builtin/linux/linux.h"
#include "core/api.h"

#include <stdlib.h>

void cog_audio_free_from_system(void *ptr) {
    free(ptr);
}
