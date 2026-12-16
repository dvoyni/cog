// miniaudio, with its MP3 and WAV decoders and stb_vorbis, compiled into cog
// with internal linkage, so that a game with its own copies links without a
// clash (architecture.md, Libraries). Internal linkage reaches no other file,
// so the audio code that calls them belongs in this one, at its end: sounds'
// decoding and the mix (audio.h). Both allocate through cog's allocator
// (architecture.md, Errors).

#if defined(__wasm__)
// libc's assert prints through WASI, which game.wasm never imports (architecture.md, Build), so on the web the
// libraries' own checks are left out, as in a release build.
#define NDEBUG
#endif

#include "cog.h"

// stb_vorbis has no switch for internal linkage. Its header part declares the
// API extern, so it is read with extern meaning static, and the definitions
// that follow miniaudio keep that linkage. The standard headers that part
// includes come first, so that the macro never reaches them, nor the ones
// below that give stb_vorbis cog's allocator.
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#if defined(_WIN32)
#include <malloc.h> // stb_vorbis includes it on Windows
#endif
#if defined(__wasi__)
#include <alloca.h> // stb_vorbis includes it only on Linux
#endif

#if defined(__wasm__)
// cog decodes from memory, but the decoders' tables name their file calls too, and libc's fopen would import from
// WASI, which game.wasm never does (architecture.md, Build): on the web it opens nothing, so libc's other file calls,
// which reach WASI only through what fopen opens, import nothing either. The standard header that declares it was
// included above, so the macro reaches only the libraries' calls.
#include <errno.h>
static FILE *open_no_file(const char *, const char *) {
    errno = ENOENT;
    return nullptr;
}
#define fopen(path, mode) open_no_file((path), (mode))
#endif

#define STB_VORBIS_HEADER_ONLY
#define extern static
#include "stb_vorbis.c"
#undef extern
#undef STB_VORBIS_HEADER_ONLY

#define MA_API static
// cog decodes sounds itself, from memory, and reads no files.
#define MA_NO_RESOURCE_MANAGER
#if defined(__APPLE__)
// Frameworks loaded at run time may fail Apple's notarization, so they are
// linked (architecture.md, Platform code).
#define MA_NO_RUNTIME_LINKING
#include <TargetConditionals.h>
#if TARGET_OS_IPHONE && !defined(__OBJC__)
#error "miniaudio's iOS build compiles from ios/miniaudio.m, as Objective-C"
#endif
#endif
#if defined(__ANDROID__)
// AAudio alone, there since API 26, below the oldest Android cog builds for, so OpenSL ES is left out
// (architecture.md, Audio). miniaudio loads libaaudio at run time.
#define MA_NO_OPENSL
#endif
#if defined(__wasm__)
// The browser plays the sound; on the web only the decoders run here
// (architecture.md, External libraries).
#define MA_NO_DEVICE_IO
#define MA_NO_THREADING
#endif
#define MA_MALLOC(size) cog_alloc(size)
#define MA_REALLOC(ptr, size) cog_realloc((ptr), (size))
#define MA_FREE(ptr) cog_free(ptr)
#define MA_DR_WAV_MALLOC(size) cog_alloc(size)
#define MA_DR_WAV_REALLOC(ptr, size) cog_realloc((ptr), (size))
#define MA_DR_WAV_FREE(ptr) cog_free(ptr)
#define MA_DR_FLAC_MALLOC(size) cog_alloc(size)
#define MA_DR_FLAC_REALLOC(ptr, size) cog_realloc((ptr), (size))
#define MA_DR_FLAC_FREE(ptr) cog_free(ptr)
#define MA_DR_MP3_MALLOC(size) cog_alloc(size)
#define MA_DR_MP3_REALLOC(ptr, size) cog_realloc((ptr), (size))
#define MA_DR_MP3_FREE(ptr) cog_free(ptr)
#if defined(__linux__) && !defined(__ANDROID__)
// miniaudio's ALSA backend frees by name what ALSA allocated, which goes back
// to libc, not to cog's allocator: through a function of another file, so
// that this one calls none of malloc's family itself.
#include "audio/linux/linux.h"
#define free(ptr) cog_audio_free_from_system(ptr)
#endif
#define MINIAUDIO_IMPLEMENTATION
#include "miniaudio.h"
#undef free

// stb_vorbis calls malloc's family by name, with no switch to replace them.
// The standard headers that declare them were included above, so these
// macros reach only its calls.
#define malloc(size) cog_alloc(size)
#define realloc(ptr, size) cog_realloc((ptr), (size))
#define free(ptr) cog_free(ptr)
#include "stb_vorbis.c"
#undef malloc
#undef realloc
#undef free

// ---- cog's code calling them.

#include "audio/audio.h"
#include "core/core.h"
#include "platform/platform.h"

#include <inttypes.h>
#include <string.h>

// ---- Readers: miniaudio's decoders, its Vorbis one stb_vorbis's, for Ogg Vorbis by its first page's capture pattern,
// and its WAV then its MP3 one for the rest, each of which takes only its own format's bytes.

struct cog_audio_reader {
    ma_decoder decoder;
    uint32_t channels;
    const char *name; // the format's, in why
};

static bool open_decoder(cog_audio_reader *reader, const void *file, size_t size, ma_encoding_format encoding,
                         cog_audio_format *format) {
    ma_decoder_config config = ma_decoder_config_init(ma_format_f32, 0, 0);
    config.encodingFormat = encoding;
    if (ma_decoder_init_memory(file, size, &config, &reader->decoder) != MA_SUCCESS) return false;
    ma_uint32 channels, sample_rate;
    ma_decoder_get_data_format(&reader->decoder, nullptr, &channels, &sample_rate, nullptr, 0);
    if (channels > 2) {
        // The pan law has two sides, so the decoder mixes more channels down to them.
        ma_decoder_uninit(&reader->decoder);
        config.channels = channels = 2;
        if (ma_decoder_init_memory(file, size, &config, &reader->decoder) != MA_SUCCESS) return false;
    }
    ma_uint64 length = 0;
    if (format) {
        ma_decoder_get_length_in_pcm_frames(&reader->decoder, &length);
        // stb_vorbis gives 0 for a file whose last page it cannot find.
        if (!length && encoding == ma_encoding_format_vorbis) {
            ma_decoder_uninit(&reader->decoder);
            return false;
        }
        *format = (cog_audio_format){channels, sample_rate, length};
    }
    static const char *const names[] = {
        [ma_encoding_format_wav] = "WAV", [ma_encoding_format_mp3] = "MP3", [ma_encoding_format_vorbis] = "Ogg Vorbis"};
    reader->channels = channels;
    reader->name = names[encoding];
    return true;
}

cog_audio_reader *cog_audio_reader_open(const void *file, size_t size, cog_audio_format *format,
                                        char why[cog_audio_why_size]) {
    cog_audio_reader *reader = cog_alloc(sizeof *reader);
    bool ogg = size >= 4 && memcmp(file, "OggS", 4) == 0;
    if (ogg ? open_decoder(reader, file, size, ma_encoding_format_vorbis, format)
            : open_decoder(reader, file, size, ma_encoding_format_wav, format) ||
                  open_decoder(reader, file, size, ma_encoding_format_mp3, format))
        return reader;
    cog_free(reader);
    snprintf(why, cog_audio_why_size, "not Ogg Vorbis, MP3 or WAV");
    return nullptr;
}

bool cog_audio_reader_read(cog_audio_reader *reader, float *out, uint64_t frames, uint64_t *read,
                           char why[cog_audio_why_size]) {
    *read = 0;
    while (*read < frames) {
        ma_uint64 got = 0;
        ma_result result =
            ma_decoder_read_pcm_frames(&reader->decoder, out + *read * reader->channels, frames - *read, &got);
        *read += got;
        if (result == MA_AT_END || (result == MA_SUCCESS && !got)) break;
        if (result != MA_SUCCESS) {
            snprintf(why, cog_audio_why_size, "the %s file does not decode: %s", reader->name,
                     ma_result_description(result));
            return false;
        }
    }
    return true;
}

bool cog_audio_reader_rewind(cog_audio_reader *reader) {
    return ma_decoder_seek_to_pcm_frame(&reader->decoder, 0) == MA_SUCCESS;
}

void cog_audio_reader_close(cog_audio_reader *reader) {
    ma_decoder_uninit(&reader->decoder);
    cog_free(reader);
}

// On the web the mix is WebAudio's (web/mix.c), and only the readers above run here.
#if !defined(__wasm__)

// The mix: miniaudio's engine, run without a device of its own at 48 kHz, each voice a node of its graph that renders
// it with cog's own pitch, gain and pan (voice.c), since cog computes them itself (architecture.md, Audio). A node with
// no inputs renders only the frames asked of it, where an engine sound reads its source ahead, so a call applied
// before a render reaches that render's first frame; and the voice's own resampler gives its sound back sample for
// sample at pitch 1, where miniaudio's delays it by a frame. Each bus is a node too, which its voices and child buses
// are mixed into and which applies its gain (bus.c), the master's mixed into the engine's endpoint: miniaudio's sound
// groups would fade by their own clock, and a node of cog's own fades in the mix's frames, as voices do. A bus's node
// processes every frame asked of it, so its fade goes on with nothing mixed into it, and a bus paused stops its node,
// which then reads nothing mixed into it, holding every voice and bus under it where they were. Voices queued from any
// thread join the mix as it next renders, on its output's thread or a test's, which alone reads its engine, voices and
// buses from then on, until it stops on the main thread. The output is apart from the engine, so the main thread can
// close it and open another, or none while suspended, with the voices and buses kept where they were.

constexpr uint32_t mix_channels = 2, mix_rate = 48000;

// A voice in the engine: its node, which renders it.
typedef struct playing {
    ma_node_base node;
    cog_audio_voice *voice;
} playing;

static void render_voice(ma_node *node, const float **, ma_uint32 *, float **out, ma_uint32 *frames);
static const ma_node_vtable voice_node = {.onProcess = render_voice, .inputBusCount = 0, .outputBusCount = 1};

// A bus in the engine: its node, which mixes what is mixed into it with its gain.
typedef struct mixing {
    ma_node_base node;
    cog_audio_bus *bus;
} mixing;

static void render_bus(ma_node *node, const float **in, ma_uint32 *frames_in, float **out, ma_uint32 *frames_out);
static const ma_node_vtable bus_node = {
    .onProcess = render_bus,
    .inputBusCount = 1,
    .outputBusCount = 1,
    .flags = MA_NODE_FLAG_CONTINUOUS_PROCESSING,
};

typedef enum mix_mode { STOPPED, ON_DEVICE, WITHOUT_DEVICE } mix_mode;

static struct {
    cog_mutex lock; // guards the mode, output_asked and the voices queued, which other threads hand the mix
    mix_mode mode;
    bool output_asked;       // a voice was played on a device: its output's opening is queued, or done
    cog_audio_voice *queued; // the last queued first
    bool suspended;          // atomic: set and cleared by the main thread, read by the rendering one
    bool following;          // atomic: a notice's move to the default output is queued
    bool closing;            // atomic: the main thread is closing the output, so the notices it raises are ignored
    // The main thread's.
    bool output_open; // the system's default output, or the stand-in
    bool warned;      // that there is no output, since one last opened
    // The rendering thread's, the engine made and ended by the main thread around it.
    bool open;      // the engine is
    bool on_render; // without a device: streamed voices decode on the rendering thread
    ma_engine engine;
    cog_audio_voice *voices; // started, or waiting for their sound
} mix;

// Moves the voices queued to the mix's, in the order they were queued, each finding its bus: one destroyed by then
// ends it.
static void take_queued(void) {
    cog_mutex_lock(&mix.lock);
    cog_audio_voice *queued = mix.queued;
    mix.queued = nullptr;
    cog_mutex_unlock(&mix.lock);
    while (queued) {
        cog_audio_voice *next = queued->next;
        queued->bus = cog_audio_bus_of(queued->bus_handle);
        queued->ended |= !queued->bus;
        queued->next = mix.voices;
        mix.voices = queued;
        queued = next;
    }
}

static void render_voice(ma_node *node, const float **, ma_uint32 *, float **out, ma_uint32 *frames) {
    *frames = cog_audio_voice_read(((playing *)node)->voice, out[0], *frames, mix_rate);
}

static void render_bus(ma_node *node, const float **in, ma_uint32 *frames_in, float **out, ma_uint32 *frames_out) {
    *frames_in = *frames_out = *frames_in < *frames_out ? *frames_in : *frames_out;
    cog_audio_bus_read(((mixing *)node)->bus, in[0], out[0], *frames_out);
}

// The node bus is mixed into: its parent's, or the engine's endpoint for the master; NULL for a parent whose node
// failed.
static ma_node *mixed_into(const cog_audio_bus *bus) {
    if (!bus->parent) return ma_engine_get_endpoint(&mix.engine);
    return bus->parent->node;
}

// Makes node with config, base being its first member, mixed into the node into: false if miniaudio could not, or there
// is no node to mix it into.
static ma_result make_node(ma_node_base *base, const ma_node_config *config, ma_node *into) {
    if (!into) return MA_INVALID_OPERATION;
    ma_result result = ma_node_init(ma_engine_get_node_graph(&mix.engine), config, nullptr, base);
    if (result != MA_SUCCESS) return result;
    result = ma_node_attach_output_bus(base, 0, into, 0);
    if (result != MA_SUCCESS) ma_node_uninit(base, nullptr);
    return result;
}

// Starts voice in the engine, its node mixed into its bus's, with a stream of its sound where it is streamed: false if
// miniaudio could not, logged.
static bool start(cog_audio_voice *voice) {
    playing *p = cog_alloc(sizeof *p);
    p->voice = voice;
    ma_node_config config = ma_node_config_init();
    config.vtable = &voice_node;
    config.pOutputChannels = &mix_channels;
    ma_result result = make_node(&p->node, &config, voice->bus->node);
    if (result != MA_SUCCESS) {
        cog_free(p);
        cog_fail_later("sound 0x%016" PRIx64 ": its voice does not start: %s", voice->sound_handle,
                       ma_result_description(result));
        return false;
    }
    voice->playing = p;
    if (voice->sound->streamed) voice->stream = cog_audio_stream_create(voice->sound, voice->loop, mix.on_render);
    return true;
}

// Brings voice up to date before a render: its sound taken once its id has created it, and started once READY.
// Whether it ends instead: ended already, as by its bus's destroy, or its sound failed, or went.
static bool ends_before_render(cog_audio_voice *voice) {
    if (voice->ended) return true;
    if (!voice->sound) {
        cog_resource_state state;
        voice->sound = cog_audio_sound_take(voice->sound_handle, nullptr, &state);
        if (!voice->sound) return state != COG_RESOURCE_PENDING;
    }
    if (__atomic_load_n(&voice->sound->released, __ATOMIC_ACQUIRE)) return true;
    uint32_t state = __atomic_load_n(&voice->sound->state, __ATOMIC_ACQUIRE);
    if (state == COG_RESOURCE_FAILED) return true;
    return !(voice->playing || state == COG_RESOURCE_PENDING || start(voice));
}

static void end(cog_audio_voice *voice) {
    playing *p = voice->playing;
    if (p) {
        ma_node_uninit(&p->node, nullptr);
        cog_free(p);
    }
    cog_audio_voice_end(voice);
}

static bool ended(cog_audio_voice *voice) {
    return voice->ended;
}

// Ends the mix's voices for which ends holds.
static void end_where(bool (*ends)(cog_audio_voice *voice)) {
    for (cog_audio_voice **at = &mix.voices; *at;) {
        cog_audio_voice *voice = *at;
        if (ends(voice)) {
            *at = voice->next;
            end(voice);
        } else {
            at = &voice->next;
        }
    }
}

// The buses' calls are applied just before the voices are brought up to date, which ends those marked.
void cog_audio_mix_end_voices_on(const cog_audio_bus *bus) {
    for (cog_audio_voice *voice = mix.voices; voice; voice = voice->next) voice->ended |= voice->bus == bus;
}

void cog_audio_mix_bus_make(cog_audio_bus *bus) {
    mixing *m = cog_alloc(sizeof *m);
    m->bus = bus;
    ma_node_config config = ma_node_config_init();
    config.vtable = &bus_node;
    config.pInputChannels = &mix_channels;
    config.pOutputChannels = &mix_channels;
    ma_result result = make_node(&m->node, &config, mixed_into(bus));
    if (result != MA_SUCCESS) {
        cog_free(m);
        cog_fail_later("bus 0x%016" PRIx64 ": its node is not made: %s", bus->handle, ma_result_description(result));
        return;
    }
    bus->node = m;
}

void cog_audio_mix_bus_move(cog_audio_bus *bus) {
    ma_node *into = mixed_into(bus);
    if (bus->node && into) ma_node_attach_output_bus(bus->node, 0, into, 0);
}

void cog_audio_mix_bus_pause(cog_audio_bus *bus) {
    if (bus->node) ma_node_set_state(bus->node, bus->paused ? ma_node_state_stopped : ma_node_state_started);
}

void cog_audio_mix_bus_unmake(cog_audio_bus *bus) {
    mixing *m = bus->node;
    if (!m) return;
    ma_node_uninit(&m->node, nullptr);
    cog_free(m);
    bus->node = nullptr;
}

// Renders the next frames: the voices queued joined, the buses' calls applied, the voices brought up to date and their
// calls applied, the engine read, and the voices stopped or played to their end ended. Silence while suspended, with
// nothing moved on.
static void render(float *samples, uint32_t frames) {
    if (__atomic_load_n(&mix.suspended, __ATOMIC_ACQUIRE)) {
        memset(samples, 0, (size_t)frames * mix_channels * sizeof *samples);
        return;
    }
    take_queued();
    cog_audio_buses_apply(mix_rate);
    end_where(ends_before_render);
    cog_audio_voices_apply(mix_rate);
    ma_engine_read_pcm_frames(&mix.engine, samples, frames, nullptr);
    end_where(ended);
}

// ---- Outputs: miniaudio's devices, pulling the mix at its rate and format, which they convert to the output's.

#ifndef COG_SINGLE_THREAD

static struct {
    ma_context context;
    ma_device device;
} device;

static void render_to_device(ma_device *, void *samples, const void *, ma_uint32 frames) {
    render(samples, frames);
}

// The system's notices, and whether the mix opens the default output by id: a system whose notices move the mix to
// a new default does, so that miniaudio does not follow it as well, macOS. iOS's notices are its audio session's
// interruptions, and its output follows the route by itself.
#if defined(__APPLE__) && TARGET_OS_OSX
#define SYSTEM_WATCH cog_audio_macos_watch
#define OPENS_DEFAULT_BY_ID true
#elif defined(__APPLE__) && TARGET_OS_IPHONE
#define SYSTEM_WATCH cog_audio_ios_watch
#define OPENS_DEFAULT_BY_ID false
#else
#define SYSTEM_WATCH nullptr
#define OPENS_DEFAULT_BY_ID false
#endif

// The default output's id, or false with why.
static bool default_output(ma_context *context, ma_device_id *id, char why[cog_audio_why_size]) {
    ma_device_info *outputs;
    ma_uint32 count;
    ma_result result = ma_context_get_devices(context, &outputs, &count, nullptr, nullptr);
    if (result != MA_SUCCESS) {
        snprintf(why, cog_audio_why_size, "%s", ma_result_description(result));
        return false;
    }
    for (ma_uint32 i = 0; i < count; i++) {
        if (!outputs[i].isDefault) continue;
        *id = outputs[i].id;
        return true;
    }
    snprintf(why, cog_audio_why_size, "the system has no default output");
    return false;
}

#if defined(__ANDROID__)
// Android's notices are AAudio's: a route change, such as headphones unplugged, disconnects the output's stream, which
// its error callback tells. cog's callback, cog_audio_android_stream_error, is given in place of miniaudio's, which
// would reopen the stream itself, so the mix moves as on any system's notice. The context's AAudio calls are its own,
// so its builder's setErrorCallback is replaced by one passing cog's callback on to AAudio's.

static ma_proc aaudio_set_error_callback;

static void set_cogs_error_callback(ma_AAudioStreamBuilder *builder, ma_AAudioStream_errorCallback, void *payload) {
    ((MA_PFN_AAudioStreamBuilder_setErrorCallback)aaudio_set_error_callback)(
        builder, (ma_AAudioStream_errorCallback)cog_audio_android_stream_error, payload);
}

static void send_stream_errors_to_cog(ma_context *context) {
    if (context->backend != ma_backend_aaudio) return;
    aaudio_set_error_callback = context->aaudio.AAudioStreamBuilder_setErrorCallback;
    context->aaudio.AAudioStreamBuilder_setErrorCallback = (ma_proc)set_cogs_error_callback;
}
#endif

static bool open_device(bool silent, char why[cog_audio_why_size]) {
    // The system's backends are every one but the null backend, which stands in silently.
    ma_backend backends[ma_backend_null], null = ma_backend_null;
    for (int i = 0; i < ma_backend_null; i++) backends[i] = (ma_backend)i;
    ma_context_config context = ma_context_config_init();
    // iOS's session category is cog's, set as the mix starts, where miniaudio's own would be PlayAndRecord.
    context.coreaudio.sessionCategory = ma_ios_session_category_none;
    ma_result result = silent ? ma_context_init(&null, 1, nullptr, &device.context)
                              : ma_context_init(backends, ma_backend_null, &context, &device.context);
    if (result != MA_SUCCESS) {
        snprintf(why, cog_audio_why_size, "%s", ma_result_description(result));
        return false;
    }
#if defined(__ANDROID__)
    send_stream_errors_to_cog(&device.context);
#endif
    ma_device_config config = ma_device_config_init(ma_device_type_playback);
    config.playback.format = ma_format_f32;
    config.playback.channels = mix_channels;
    config.sampleRate = mix_rate;
    config.dataCallback = render_to_device;
    ma_device_id id;
    if (!silent && OPENS_DEFAULT_BY_ID) {
        if (!default_output(&device.context, &id, why)) goto fail;
        config.playback.pDeviceID = &id;
    }
    result = ma_device_init(&device.context, &config, &device.device);
    if (result == MA_SUCCESS) {
        result = ma_device_start(&device.device);
        if (result == MA_SUCCESS) return true;
        ma_device_uninit(&device.device);
    }
    snprintf(why, cog_audio_why_size, "%s", ma_result_description(result));
fail:
    ma_context_uninit(&device.context);
    return false;
}

static void close_device(void) {
    // Its thread has rendered for the last time once it is uninitialised.
    ma_device_uninit(&device.device);
    ma_context_uninit(&device.context);
}

cog_audio_outputs cog_audio_output = {open_device, close_device, SYSTEM_WATCH};

#else

// The device's thread would call into cog, whose locks single-thread mode leaves out.
cog_audio_outputs cog_audio_output = {};

#endif

// Opens the default output, or the stand-in, warning once that there is none. The main thread's.
static void open_output(void) {
    if (!cog_audio_output.open) {
        if (!mix.warned) cog_log(COG_LOG_WARN, "audio: single-thread mode plays no sound");
        mix.warned = true;
        return;
    }
    char why[cog_audio_why_size] = "";
    mix.output_open = cog_audio_output.open(false, why);
    if (mix.output_open) {
        mix.warned = false;
        return;
    }
    if (!mix.warned) cog_log(COG_LOG_WARN, "audio: no output, so no sound until one appears: %s", why);
    mix.warned = true;
    mix.output_open = cog_audio_output.open(true, why);
    if (!mix.output_open) cog_log(COG_LOG_WARN, "audio: no silent output either, so voices hold: %s", why);
}

static void close_output(void) {
    if (!mix.output_open) return;
    __atomic_store_n(&mix.closing, true, __ATOMIC_SEQ_CST);
    cog_audio_output.close();
    __atomic_store_n(&mix.closing, false, __ATOMIC_SEQ_CST);
    mix.output_open = false;
}

// Closes the output, and opens the default anew if the mix is to play on one now: on a device, a voice played, and
// the app not suspended. The main thread's.
static void reopen_output(void) {
    close_output();
    cog_mutex_lock(&mix.lock);
    bool wanted = mix.mode == ON_DEVICE && mix.output_asked;
    cog_mutex_unlock(&mix.lock);
    if (wanted && !__atomic_load_n(&mix.suspended, __ATOMIC_RELAXED)) open_output();
}

// The first voice's opening of the output, queued to the main thread.
static void open_asked(void *) {
    reopen_output();
}

// A system's notice, applied on the main thread, once for all those that came before it.
static void follow_output(void *) {
    __atomic_store_n(&mix.following, false, __ATOMIC_SEQ_CST);
    reopen_output();
}

void cog_audio_output_changed(void) {
    if (__atomic_load_n(&mix.closing, __ATOMIC_SEQ_CST)) return;
    if (!__atomic_exchange_n(&mix.following, true, __ATOMIC_SEQ_CST)) cog_loop_queue(follow_output, nullptr, 0);
}

void cog_audio_start(bool device) {
    ma_engine_config config = ma_engine_config_init();
    config.channels = mix_channels;
    config.sampleRate = mix_rate;
    config.noDevice = MA_TRUE;
    ma_result result = ma_engine_init(&config, &mix.engine);
    if (result != MA_SUCCESS) cog_log(COG_LOG_FATAL, "audio: the mix does not start: %s", ma_result_description(result));
    mix.open = true;
    mix.on_render = !device;
    cog_mutex_lock(&mix.lock);
    mix.mode = device ? ON_DEVICE : WITHOUT_DEVICE;
    bool open_now = device && mix.queued;
    mix.output_asked = open_now;
    cog_mutex_unlock(&mix.lock);
    if (device && cog_audio_output.watch) cog_audio_output.watch(true);
    if (open_now) open_output();
}

void cog_audio_mix_add(cog_audio_voice *voice) {
    cog_mutex_lock(&mix.lock);
    voice->next = mix.queued;
    mix.queued = voice;
    bool ask = mix.mode == ON_DEVICE && !mix.output_asked;
    mix.output_asked |= ask;
    cog_mutex_unlock(&mix.lock);
    if (ask) cog_loop_queue(open_asked, nullptr, 0);
}

uint32_t cog_audio_render(float *samples, uint32_t frames) {
    render(samples, frames);
    return frames;
}

void cog_audio_suspend(void) {
    __atomic_store_n(&mix.suspended, true, __ATOMIC_RELEASE);
    close_output();
}

void cog_audio_resume(void) {
    __atomic_store_n(&mix.suspended, false, __ATOMIC_RELEASE);
    reopen_output();
}

static bool always(cog_audio_voice *) {
    return true;
}

void cog_audio_stop(void) {
    cog_mutex_lock(&mix.lock);
    bool on_device = mix.mode == ON_DEVICE;
    mix.mode = STOPPED;
    mix.output_asked = false;
    cog_mutex_unlock(&mix.lock);
    if (on_device && cog_audio_output.watch) cog_audio_output.watch(false);
    close_output();
    mix.warned = false;
    __atomic_store_n(&mix.suspended, false, __ATOMIC_RELAXED);
    if (!mix.open) return;
    // The engine's sounds go before it.
    take_queued();
    end_where(always);
    cog_audio_buses_stop();
    ma_engine_uninit(&mix.engine);
    mix.open = false;
}

#endif
