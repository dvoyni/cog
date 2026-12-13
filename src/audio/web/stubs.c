// audio's functions this system still stubs where another implements them: each does nothing and returns its zero
// value until its ticket implements it here, moving it out of this file.
// The web's decoded sounds come with #1635, and its voices and buses with #1628.

#include "core/core.h"
#include "cog.h"

cog_sound cog_sound_create(cog_resource, cog_bytes, bool) { return (cog_sound){}; }
float cog_sound_get_duration(cog_sound) { return 0; }
cog_resource_state cog_sound_get_state(cog_sound) { return 0; }
cog_sound cog_sound_get(const char *) { return (cog_sound){}; }
void cog_sound_destroy(cog_sound) {}
cog_voice cog_sound_play(cog_sound, const cog_voice_desc *) { return (cog_voice){}; }
void cog_voice_stop(cog_voice, float) {}
void cog_voice_set_volume(cog_voice, float, float) {}
void cog_voice_set_pitch(cog_voice, float) {}
void cog_voice_set_pan(cog_voice, float) {}
void cog_voice_set_paused(cog_voice, bool) {}
void cog_voice_set_position(cog_voice, cog_vec3) {}
bool cog_voice_is_playing(cog_voice) { return false; }
cog_bus cog_bus_create(cog_bus) { return (cog_bus){}; }
void cog_bus_destroy(cog_bus) {}
void cog_bus_set_volume(cog_bus, float, float) {}
void cog_bus_set_paused(cog_bus, bool) {}
void cog_set_listener(cog_vec3, cog_quat) {}
