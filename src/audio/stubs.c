// audio's functions as stubs: each does nothing and returns its zero value until its ticket implements it,
// moving it out of this file.

#include "core/core.h"
#include "cog.h"

// audio
float cog_sound_get_duration(cog_sound) { return 0; }
void cog_voice_set_position(cog_voice, cog_vec3) {}
void cog_set_listener(cog_vec3, cog_quat) {}
