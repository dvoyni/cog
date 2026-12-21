// iOS's answers to platform info and the device calls (api.md, Platform info, Device; architecture.md, Platform info
// and device; platform.h). Beside what macOS reads alike, in apple/device.c: the version from NSProcessInfo, which in
// the Simulator gives its runtime's where sysctl gives the Mac's; the model identifier from sysctl's hw.machine, or in
// the Simulator from its environment; and the RAM available as what the app may still use before iOS ends it,
// os_proc_available_memory, which is 0 in the Simulator, where no limit is set. URLs open through UIApplication,
// keep-awake is its idle timer disabled, and a vibration is one continuous Core Haptics event. A plain executable, as
// xcrun simctl spawn runs, has no UIApplication: its URLs are logged and opened nowhere, and keep-awake does nothing.

#import <CoreHaptics/CoreHaptics.h>
#import <UIKit/UIKit.h>

#include "core/api.h"
#include "platform/builtin/platform.h"

#include <os/proc.h>
#include <stdio.h>
#include <stdlib.h>

void cog_system_read_info(cog_system_info *info) {
    cog_apple_read_info(info);
    snprintf(info->os_name, sizeof info->os_name, "iOS");
    NSOperatingSystemVersion version;
    @autoreleasepool {
        version = NSProcessInfo.processInfo.operatingSystemVersion;
    }
    // iOS's own form, as Settings shows it: "27.2", "18.1.1".
    snprintf(info->os_version, sizeof info->os_version, version.patchVersion ? "%ld.%ld.%ld" : "%ld.%ld",
             (long)version.majorVersion, (long)version.minorVersion, (long)version.patchVersion);
#if TARGET_OS_SIMULATOR
    const char *model = getenv("SIMULATOR_MODEL_IDENTIFIER");
    snprintf(info->device_name, sizeof info->device_name, "%s", model ? model : "");
#else
    cog_apple_read_sysctl("hw.machine", info->device_name, sizeof info->device_name);
#endif
}

uint64_t cog_system_ram_available(void) {
    return os_proc_available_memory();
}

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
