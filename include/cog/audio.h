// cog/audio.h: audio's part of the Cog API: sounds, voices, buses and the listener. Transcribed from docs/api.md,
// audio; a change here changes api.md in the same commit.

#ifndef COG_PUBLIC_AUDIO_H
#define COG_PUBLIC_AUDIO_H

#include "core.h"
#include "math.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct cog_sound { uint64_t id; } cog_sound;   // a resource: audio data
typedef struct cog_voice { uint64_t id; } cog_voice;   // one instance of a sound, playing or kept to play
typedef struct cog_bus   { uint64_t id; } cog_bus;     // a mixing group; 0 = master

// Sounds. data: an encoded file (Ogg Vorbis, MP3 or WAV), copied.
// stream: keep it compressed and decode while playing (music); otherwise decode once up front (effects).
COG_API COG_THREADSAFE cog_sound cog_sound_create(cog_resource res, cog_bytes data, bool stream);
COG_API COG_THREADSAFE float     cog_sound_get_duration(cog_sound sound); // seconds; 0 until it reads READY
COG_API COG_THREADSAFE cog_resource_state cog_sound_get_state(cog_sound sound);   // PENDING until decoded, or opened if streamed; FAILED if not
COG_API COG_THREADSAFE cog_sound cog_sound_get(const char *id);          // loads on first use; 0 if the id holds another type
COG_API COG_THREADSAFE void      cog_sound_destroy(cog_sound sound);      // stops its voices

// Voices. A played voice ends by itself unless looping, and its handle is then stale; a created one is the game's own,
// played whenever it likes, until it destroys it. A voice plays one sound at a time: overlapping sounds are several voices.
typedef struct cog_voice_desc {
    cog_bus  bus;            // 0 = master
    float    volume;         // 0 = default 1
    float    pitch;          // 0 = default 1
    float    pan;            // -1..1: equal power for mono sounds, a balance for stereo ones; ignored when spatial
    bool     loop;
    bool     spatial;        // positioned in 3D relative to the listener
    cog_vec3 position;       // where a spatial voice is, in the listener's space
    float    min_distance;   // full volume up to here; 0 = default 1
    float    max_distance;   // no further attenuation beyond here, not below min_distance; 0 = default 100
} cog_voice_desc;

COG_API COG_THREADSAFE cog_voice cog_sound_play(cog_sound sound, const cog_voice_desc *desc);   // desc may be NULL; a voice of a sound still loading starts once it is ready; 0 if the sound failed or the bus is destroyed
COG_API COG_THREADSAFE cog_voice cog_voice_create(cog_sound sound, const cog_voice_desc *desc);   // as cog_sound_play, but silent until played; it stays when its sound ends, until destroyed
COG_API COG_THREADSAFE void      cog_voice_play(cog_voice voice);      // from the start, at its volume, also while playing, cutting what it played; its pitch, pan, position and pause kept
COG_API COG_THREADSAFE void      cog_voice_destroy(cog_voice voice);   // stops it at once; its handle goes stale
COG_API COG_THREADSAFE void      cog_voice_stop(cog_voice voice, float fade_seconds);   // fades to silence, then ends it, a created one ready to play again; at once if paused or not yet started
COG_API COG_THREADSAFE void      cog_voice_set_volume(cog_voice voice, float volume, float fade_seconds);   // fades from the volume now; ignored while a stop fades
COG_API COG_THREADSAFE void      cog_voice_set_pitch(cog_voice voice, float pitch);   // more than 0: 2 is an octave up, in half the time
COG_API COG_THREADSAFE void      cog_voice_set_pan(cog_voice voice, float pan);
COG_API COG_THREADSAFE void      cog_voice_set_position(cog_voice voice, cog_vec3 position);   // a spatial voice's; never its pitch: no doppler
COG_API COG_THREADSAFE void      cog_voice_set_paused(cog_voice voice, bool paused);   // silent, holding its place and its fade
COG_API COG_THREADSAFE bool      cog_voice_is_playing(cog_voice voice);   // from its play until it ends, paused or not

// Buses: a tree under the master bus
COG_API COG_THREADSAFE cog_bus cog_bus_create(cog_bus parent);   // 0 = under master; 0 if parent is destroyed
COG_API COG_THREADSAFE void    cog_bus_destroy(cog_bus bus);     // stops its voices; child buses move to its parent; 0, the master, stays
COG_API COG_THREADSAFE void    cog_bus_set_volume(cog_bus bus, float volume, float fade_seconds);   // 0 = master; a voice plays at its volume times its buses'
COG_API COG_THREADSAFE void    cog_bus_set_paused(cog_bus bus, bool paused);   // holds every voice and bus under it; their own pauses stay

// Listener for spatial voices, facing -Z with +Y up as a camera does; usually the camera
COG_API COG_THREADSAFE void cog_set_listener(cog_vec3 position, cog_quat orientation);

#ifdef __cplusplus
}
#endif

#endif // COG_PUBLIC_AUDIO_H
