// cog/plugins/audio.h: audio's api: sounds, voices, buses and the listener. Transcribed from docs/api.md, audio; a
// change here changes api.md in the same commit.

#ifndef COG_PUBLIC_AUDIO_H
#define COG_PUBLIC_AUDIO_H

#include "core.h"
#include "../math.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct cog_sound { uint64_t id; } cog_sound;   // a resource: audio data
typedef struct cog_voice { uint64_t id; } cog_voice;   // one instance of a sound, playing or kept to play
typedef struct cog_bus   { uint64_t id; } cog_bus;     // a mixing group; 0 = master

#define COG_SOUND_STREAM_SIZE (1024 * 1024)   // audio's sound loaders: files larger than this are streamed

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

typedef struct cog_audio_api {
    // Sounds. data: an encoded file (Ogg Vorbis, MP3 or WAV), copied.
    // stream: keep it compressed and decode while playing (music); otherwise decode once up front (effects).
    COG_THREADSAFE cog_sound (*sound_create)(cog_resource res, cog_bytes data, bool stream);
    COG_THREADSAFE float (*sound_get_duration)(cog_sound sound);   // seconds; 0 until it reads READY
    COG_THREADSAFE cog_resource_state (*sound_get_state)(cog_sound sound);   // PENDING until decoded, or opened if streamed; FAILED if not
    COG_THREADSAFE cog_sound (*sound_get)(const char *id);   // loads on first use; 0 if the id holds another type
    COG_THREADSAFE void (*sound_destroy)(cog_sound sound);   // stops its voices

    // Voices.
    COG_THREADSAFE cog_voice (*sound_play)(cog_sound sound, const cog_voice_desc *desc);   // desc may be NULL; a voice of a sound still loading starts once it is ready; 0 if the sound failed or the bus is destroyed
    COG_THREADSAFE cog_voice (*voice_create)(cog_sound sound, const cog_voice_desc *desc);   // as sound_play, but silent until played; it stays when its sound ends, until destroyed
    COG_THREADSAFE void (*voice_play)(cog_voice voice);   // from the start, at its volume, also while playing, cutting what it played; its pitch, pan, position and pause kept
    COG_THREADSAFE void (*voice_destroy)(cog_voice voice);   // stops it at once; its handle goes stale
    COG_THREADSAFE void (*voice_stop)(cog_voice voice, float fade_seconds);   // fades to silence, then ends it, a created one ready to play again; at once if paused or not yet started
    COG_THREADSAFE void (*voice_set_volume)(cog_voice voice, float volume, float fade_seconds);   // fades from the volume now; ignored while a stop fades
    COG_THREADSAFE void (*voice_set_pitch)(cog_voice voice, float pitch);   // more than 0: 2 is an octave up, in half the time
    COG_THREADSAFE void (*voice_set_pan)(cog_voice voice, float pan);
    COG_THREADSAFE void (*voice_set_position)(cog_voice voice, cog_vec3 position);   // a spatial voice's; never its pitch: no doppler
    COG_THREADSAFE void (*voice_set_paused)(cog_voice voice, bool paused);   // silent, holding its place and its fade
    COG_THREADSAFE bool (*voice_is_playing)(cog_voice voice);   // from its play until it ends, paused or not

    // Buses: a tree under the master bus.
    COG_THREADSAFE cog_bus (*bus_create)(cog_bus parent);   // 0 = under master; 0 if parent is destroyed
    COG_THREADSAFE void (*bus_destroy)(cog_bus bus);   // stops its voices; child buses move to its parent; 0, the master, stays
    COG_THREADSAFE void (*bus_set_volume)(cog_bus bus, float volume, float fade_seconds);   // 0 = master; a voice plays at its volume times its buses'
    COG_THREADSAFE void (*bus_set_paused)(cog_bus bus, bool paused);   // holds every voice and bus under it; their own pauses stay

    // Listener for spatial voices, facing -Z with +Y up as a camera does; usually the camera.
    COG_THREADSAFE void (*set_listener)(cog_vec3 position, cog_quat orientation);

    // The mix's start and stop, the main thread's: cog_run calls these; a game does not. start opens the mix as the loop
    // starts, to the system's default output, opened once the first voice is played or created, or with device false
    // without one; stop closes it as the loop stops, ending its voices; suspend holds it as the app suspends, its output
    // closed, and resume goes on at the resume, on the default output opened anew.
    void (*start)(bool device);
    void (*stop)(void);
    void (*suspend)(void);
    void (*resume)(void);

    // Tests: with cog_test_desc's no_audio, renders the next frames of the mix into samples, interleaved stereo at
    // 48 kHz, from cog_test_run's body. Silence while the app is suspended, its voices holding their places. Returns
    // the frames written.
    uint32_t (*test_render)(float *samples, uint32_t frames);
} cog_audio_api;

#define COG_AUDIO_API         "cog.audio"
#define COG_AUDIO_API_VERSION COG_VERSION_NUM(1, 0, 0)

static inline const cog_audio_api *cog_audio_api_get(void);   // the registered audio at this header's version, or NULL

// audio's plugin constructor, which cog_plugin_register_builtins registers under COG_AUDIO_API, after gfx's: it
// replaces current with cog's audio, and registers audio's loaders for "*.ogg", "*.mp3" and "*.wav". Requires core and
// platform.
COG_API void *cog_audio_builtin_plugin(const void *current, uint32_t *out_version);

// audio's headless constructor, registered in the builtin's place: it replaces current with an audio that plays nothing,
// for a server, a tool or a test with no sound card, and registers the same loaders. Sounds decode, and voices start,
// loop, fade, pause and end as builtin's, moving on by platform_api->loop_time once a frame. Requires core and platform.
COG_API void *cog_audio_headless_plugin(const void *current, uint32_t *out_version);

static inline const cog_audio_api *cog_audio_api_get(void) {
    return (const cog_audio_api *)cog_plugin_get(COG_AUDIO_API, COG_AUDIO_API_VERSION);
}

#ifdef __cplusplus
}
#endif

#endif // COG_PUBLIC_AUDIO_H
