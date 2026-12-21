// Android's notices that its outputs changed: AAudio's, which tells of a route change, such as headphones unplugged,
// by disconnecting the output's stream (audio.h, Outputs).

#include "audio/builtin/audio.h"

// On a thread of AAudio's, where the stream must not be closed: the main thread closes it and opens the default anew.
void cog_audio_android_stream_error(AAudioStream *, void *, aaudio_result_t) {
    cog_audio_output_changed();
}
