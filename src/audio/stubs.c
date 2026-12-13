// audio's functions as stubs: each does nothing and returns its zero value until its ticket implements it,
// moving it out of this file.

#include "core/core.h"
#include "cog.h"

// audio
float cog_sound_get_duration(cog_sound) { return 0; }
void cog_voice_stop(cog_voice, float) {}
void cog_voice_set_volume(cog_voice, float, float) {}
void cog_voice_set_pitch(cog_voice, float) {}
void cog_voice_set_pan(cog_voice, float) {}
void cog_voice_set_position(cog_voice, cog_vec3) {}
void cog_voice_set_paused(cog_voice, bool) {}
cog_bus cog_bus_create(cog_bus) { return (cog_bus){}; }
void cog_bus_destroy(cog_bus) {}
void cog_bus_set_volume(cog_bus, float, float) {}
void cog_bus_set_paused(cog_bus, bool) {}
void cog_set_listener(cog_vec3, cog_quat) {}
