// cog/plugins/audio.h: audio's api: sounds, voices, buses and the listener. Transcribed from docs/api.md, audio; a
// change here changes api.md in the same commit.

#ifndef COG_PUBLIC_AUDIO_H
#define COG_PUBLIC_AUDIO_H

#include "../core.h"
#include "../math.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct cog_sound { uint64_t id; } cog_sound;   // a resource: audio data
typedef struct cog_voice { uint64_t id; } cog_voice;   // one instance of a sound, playing or kept to play
typedef struct cog_bus   { uint64_t id; } cog_bus;     // a mixing group; 0 = master

#define COG_SOUND_STREAM_SECONDS 10.0f   // sounds longer than this are streamed by their length

// Whether a sound is kept compressed and decoded while playing, as music is, or decoded once up front, as effects are.
typedef enum cog_sound_streaming {
    COG_SOUND_STREAM_BY_LENGTH,   // streamed where it is longer than COG_SOUND_STREAM_SECONDS
    COG_SOUND_STREAM_ALWAYS,
    COG_SOUND_STREAM_NEVER,
} cog_sound_streaming;

// A sound file's, which its traits give too. NULL or all zero = defaults: streamed by its length
typedef struct cog_sound_desc {
    cog_sound_streaming streaming;
} cog_sound_desc;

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

// A voice as the mix last left it, but for is_playing, which is audio_api->voice_is_playing's: a change made since, or
// while the loop is paused, shows once the mix has taken it.
typedef struct cog_voice_info {
    cog_sound sound;
    cog_bus   bus;
    float     place;        // seconds into the sound; 0 while it does not play, or waits to begin; on the web a streamed sound's is up to 0.1 s behind, a pause through
    float     volume;       // its own, the last set, whatever fades and its bus's volume
    bool      is_playing;   // from its play until it ends, paused or not
    bool      is_looping;
    bool      is_paused;    // itself, or by a bus it is under
} cog_voice_info;

typedef struct cog_audio_api {
    // Sounds. data: an encoded file, copied, read by the registered decoders; one none takes, or of more than
    // 2 channels, fails.
    COG_THREADSAFE cog_sound (*sound_create)(cog_resource res, cog_bytes data, const cog_sound_desc *desc);
    // Reads the traits of the sound at path, a loader's traits or "<path>.traits" read by fs_api->resource_read, into
    // desc: JSON, {"stream": true}, always streamed, or false, never; left out, desc's own stays. traits.ptr NULL, as
    // where there are none, leaves it whole. What cog does not know is skipped, logged as a warning with its line, but
    // for a game's own traits, under "game". False where they are no JSON or hold a wrong value: res's id has failed,
    // logged with the traits' path and the line, desc is of no use, and a create into the id makes nothing.
    COG_THREADSAFE bool (*sound_read_traits)(cog_resource res, const char *path, cog_bytes traits, cog_sound_desc *desc);
    COG_THREADSAFE float (*sound_get_duration)(cog_sound sound);   // seconds; 0 until it reads READY
    COG_THREADSAFE cog_resource_state (*sound_get_state)(cog_sound sound);   // PENDING until decoded, or opened if streamed; FAILED if not
    COG_THREADSAFE cog_sound (*sound_get)(const char *id);   // loads on first use; 0 if the id holds another type
    COG_THREADSAFE void (*sound_destroy)(cog_sound sound);   // stops its voices

    // Voices. While the loop is paused and no step runs, all that plays holds its place, and the calls made meanwhile,
    // a play or a stop among them, take effect once the loop goes on or steps.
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

    // Tests: with cog_test_desc's no_audio, renders the next frames of the mix into samples, interleaved stereo at
    // 48 kHz, from cog_test_run's body. Silence while the app is suspended, or the loop paused, its voices holding
    // their places. Returns the frames written.
    uint32_t (*test_render)(float *samples, uint32_t frames);

    // What there is to hear. A bus or a sound destroyed takes its voices off at once.
    COG_THREADSAFE uint32_t (*get_voices)(cog_voice *out_voices, uint32_t capacity);   // those there are, in the order made, created ones that are silent too: fills up to capacity, 0 for none, and returns how many there are
    COG_THREADSAFE bool (*voice_get_info)(cog_voice voice, cog_voice_info *out_info);   // false for a voice that is gone, out_info left as it was
    COG_THREADSAFE bool (*has_output)(void);   // a device to play on: true until the first voice, which opens it, finds none; false on headless, in a test with no_audio and in native single-thread mode
} cog_audio_api;

#define COG_AUDIO_API         "cog.audio"
#define COG_AUDIO_API_VERSION COG_VERSION_NUM(3, 0, 0)

static inline const cog_audio_api *cog_audio_api_get(void);   // the registered audio at this header's version, or NULL

// Registers audio's plugin, which cog_plugin_register_builtins does after network's: cog's audio, under COG_AUDIO_API,
// in the place of whatever is there, and audio's loaders for "*.opus", "*.ogg", "*.mp3" and "*.wav". Requires core and platform.
COG_API void cog_audio_builtin_register(void);

// Registers headless audio's plugin, called in the builtin's place, never after it: an audio that plays nothing, for a
// server, a tool or a test with no sound card, and the same loaders. Sounds decode, and voices start,
// loop, fade, pause and end as builtin's, moving on by platform_api->loop_time once a frame. Requires core and platform.
COG_API void cog_audio_headless_register(void);

// Registers audio's tool for agents, audio_voices, with MCP: called after MCP's plugin is registered and before cog_run;
// without MCP registered it ends the game with a fatal log. A game that does not call it links none of it. Requires
// audio and mcp.
COG_API void cog_audio_mcp_register(void);

static inline const cog_audio_api *cog_audio_api_get(void) {
    return (const cog_audio_api *)cog_api_get(COG_AUDIO_API, COG_AUDIO_API_VERSION);
}

#ifdef __cplusplus
}
#endif

#endif // COG_PUBLIC_AUDIO_H
