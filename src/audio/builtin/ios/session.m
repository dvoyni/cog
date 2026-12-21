// iOS's audio session: its category, Ambient, and its interruptions, which are iOS's notices (architecture.md, Audio;
// audio.h, Outputs).
//
// The category is set as the mix starts, and miniaudio, which would make it PlayAndRecord, is told to leave it, so the
// game's sound mixes with other apps' audio and follows the silent switch. miniaudio activates the session as it opens
// the output and deactivates it as it closes it.
//
// An interruption, such as a call, Siri or an alarm, stops the output: Core Audio stops it as it begins, and miniaudio
// stops its device with it, but only reports its end. That end is a notice, as a system's that its outputs changed:
// the main thread closes the output and opens the default anew, which reactivates the session and starts the device.
// An end that never comes is covered by the resume, which opens the default anew too. A route change, such as
// headphones unplugged, needs no notice: the output follows the route by itself.

#import <AVFoundation/AVFoundation.h>

#include "audio/builtin/audio.h"
#include "core/api.h"

#include <stdio.h>

// The interruptions' observer, while the mix runs on a device.
static id interruptions;

void cog_audio_ios_watch(bool watching) {
    @autoreleasepool {
        if (!watching) {
            [NSNotificationCenter.defaultCenter removeObserver:interruptions];
            interruptions = nil;
            return;
        }
        AVAudioSession *session = AVAudioSession.sharedInstance;
        NSError *error = nil;
        if (![session setCategory:AVAudioSessionCategoryAmbient error:&error])
            core_api->log(COG_LOG_WARN, "audio: the session's category is not Ambient: %s",
                    error.localizedDescription.UTF8String);
        // On the thread posting it, which the notice may come from.
        interruptions = [NSNotificationCenter.defaultCenter
            addObserverForName:AVAudioSessionInterruptionNotification
                        object:session
                         queue:nil
                    usingBlock:^(NSNotification *notification) {
                      NSNumber *type = notification.userInfo[AVAudioSessionInterruptionTypeKey];
                      if (type.unsignedIntegerValue == AVAudioSessionInterruptionTypeEnded) cog_audio_output_changed();
                    }];
    }
}

void cog_audio_ios_post_interruption(bool began) {
    @autoreleasepool {
        NSDictionary *info =
            began ? @{AVAudioSessionInterruptionTypeKey : @(AVAudioSessionInterruptionTypeBegan)}
                  : @{
                        AVAudioSessionInterruptionTypeKey : @(AVAudioSessionInterruptionTypeEnded),
                        AVAudioSessionInterruptionOptionKey : @(AVAudioSessionInterruptionOptionShouldResume),
                    };
        [NSNotificationCenter.defaultCenter postNotificationName:AVAudioSessionInterruptionNotification
                                                          object:AVAudioSession.sharedInstance
                                                        userInfo:info];
    }
}

void cog_audio_ios_post_old_output_gone(void) {
    @autoreleasepool {
        AVAudioSession *session = AVAudioSession.sharedInstance;
        NSDictionary *info = @{
            AVAudioSessionRouteChangeReasonKey : @(AVAudioSessionRouteChangeReasonOldDeviceUnavailable),
            AVAudioSessionRouteChangePreviousRouteKey : session.currentRoute,
        };
        [NSNotificationCenter.defaultCenter postNotificationName:AVAudioSessionRouteChangeNotification
                                                          object:session
                                                        userInfo:info];
    }
}

void cog_audio_ios_category(char *name, size_t size) {
    @autoreleasepool {
        snprintf(name, size, "%s", AVAudioSession.sharedInstance.category.UTF8String);
    }
}
