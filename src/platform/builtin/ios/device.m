// iOS's answers to the device calls (api.md, Device; architecture.md, Platform info and device; platform.h). URLs open
// through UIApplication, keep-awake is its idle timer disabled, and a vibration is one continuous Core Haptics event. A
// plain executable, as xcrun simctl spawn runs, has no UIApplication: its URLs are logged and opened nowhere, and
// keep-awake does nothing.

#import <CoreHaptics/CoreHaptics.h>
#import <UIKit/UIKit.h>

#include "core/api.h"
#include "platform/builtin/platform.h"

void cog_system_open_url(const char *url) {
    NSString *text = [NSString stringWithUTF8String:url];
    NSURL *parsed = text ? [NSURL URLWithString:text] : nil;
    if (!parsed)
        core_api->fail_later("%s: not a URL", url);
    else if (!UIApplication.sharedApplication)
        core_api->fail_later("%s: no app runs to open it from", url);
    else // the handler comes on the main thread
        [UIApplication.sharedApplication openURL:parsed
                                         options:@{}
                               completionHandler:^(BOOL opened) {
                                 if (!opened) core_api->fail_later("%s: no app opens it", text.UTF8String);
                               }];
}

void cog_system_keep_awake(bool awake) {
    UIApplication.sharedApplication.idleTimerDisabled = awake;
}

// The haptic engine, made at the first vibration.
static CHHapticEngine *engine;

// One continuous event, at strength's intensity, for the seconds given, on the engine made and started where it is not.
// Without haptics, as in the Simulator, nothing.
void cog_system_vibrate(float strength, float seconds) {
    if (seconds == 0 || !CHHapticEngine.capabilitiesForHardware.supportsHaptics) return;
    NSError *error = nil;
    if (!engine) {
        engine = [[CHHapticEngine alloc] initAndReturnError:&error];
        // Haptics alone, so the engine leaves the audio session to audio; and the hardware stopped while idle.
        engine.playsHapticsOnly = YES;
        engine.autoShutdownEnabled = YES;
    }
    CHHapticEventParameter *intensity =
        [[CHHapticEventParameter alloc] initWithParameterID:CHHapticEventParameterIDHapticIntensity value:strength];
    CHHapticEvent *event = [[CHHapticEvent alloc] initWithEventType:CHHapticEventTypeHapticContinuous
                                                         parameters:@[ intensity ]
                                                       relativeTime:0
                                                           duration:seconds];
    CHHapticPattern *pattern = [[CHHapticPattern alloc] initWithEvents:@[ event ] parameters:@[] error:&error];
    // Starting a running engine does nothing, and restarts one the system stopped, as it does when the app is
    // suspended or the audio session interrupted, or reset.
    id<CHHapticPatternPlayer> player = engine && pattern && [engine startAndReturnError:&error]
                                           ? [engine createPlayerWithPattern:pattern error:&error]
                                           : nil;
    if (!player || ![player startAtTime:CHHapticTimeImmediate error:&error])
        core_api->fail_later("platform_api->vibrate: Core Haptics could not vibrate: %s",
                       error.localizedDescription.UTF8String ?: "no reason given");
}

// The memory warning comes unasked, from UIKit.
void cog_system_poll_low_memory(void) {}
