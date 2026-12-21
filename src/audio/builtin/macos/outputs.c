// macOS's notices that its outputs changed: Core Audio's, as the default output becomes another, as when headphones
// are plugged in or out, appears where there was none, or goes (audio.h, Outputs).

#include "audio/builtin/audio.h"

#include <CoreAudio/CoreAudio.h>

static const AudioObjectPropertyAddress default_output = {
    kAudioHardwarePropertyDefaultOutputDevice, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain};

// On a thread of Core Audio's.
static OSStatus changed(AudioObjectID, UInt32, const AudioObjectPropertyAddress *, void *) {
    cog_audio_output_changed();
    return noErr;
}

void cog_audio_macos_watch(bool watching) {
    if (watching) AudioObjectAddPropertyListener(kAudioObjectSystemObject, &default_output, changed, nullptr);
    else AudioObjectRemovePropertyListener(kAudioObjectSystemObject, &default_output, changed, nullptr);
}
