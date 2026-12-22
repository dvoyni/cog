// macOS's answers to the device calls (api.md, Device; architecture.md, Platform info and device; platform.h):
// keep-awake as IOKit's PreventUserIdleDisplaySleep assertion, as SDL and the Go engine hold it. A Mac does not
// vibrate. URLs open through AppKit, in url.m.

#include "platform/builtin/platform.h"
#include "cog.h"
#include "core/api.h"

#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/pwr_mgt/IOPMLib.h>
#include <stdlib.h>
#include <unistd.h>

// The assertion held, or kIOPMNullAssertionID.
static IOPMAssertionID assertion = kIOPMNullAssertionID;

void cog_system_keep_awake(bool awake) {
    if (awake == (assertion != kIOPMNullAssertionID)) return;
    if (!awake) {
        IOPMAssertionRelease(assertion);
        assertion = kIOPMNullAssertionID;
        return;
    }
    // Named as `pmset -g assertions` shows it: the process, and what it does.
    CFStringRef name = CFStringCreateWithFormat(nullptr, nullptr, CFSTR("%s playing a game"), getprogname());
    IOReturn taken = IOPMAssertionCreateWithName(kIOPMAssertPreventUserIdleDisplaySleep, kIOPMAssertionLevelOn,
                                                 name, &assertion);
    CFRelease(name);
    if (taken != kIOReturnSuccess) {
        assertion = kIOPMNullAssertionID;
        core_api->log(COG_LOG_WARN, "keep-awake: IOKit refused the display assertion, so the screen may sleep");
    }
}

void cog_system_vibrate(float, float) {}

// The memory-pressure warning comes unasked, from a dispatch source while cog_run runs, in run.m.
void cog_system_poll_low_memory(void) {}

bool cog_macos_display_kept_awake(void) {
    CFDictionaryRef by_process = nullptr;
    if (IOPMCopyAssertionsByProcess(&by_process) != kIOReturnSuccess) return false;
    int pid = getpid();
    CFNumberRef key = CFNumberCreate(nullptr, kCFNumberIntType, &pid);
    CFArrayRef held = CFDictionaryGetValue(by_process, key);
    bool found = false;
    for (CFIndex i = 0; held && !found && i < CFArrayGetCount(held); i++) {
        CFTypeRef type = CFDictionaryGetValue(CFArrayGetValueAtIndex(held, i), kIOPMAssertionTypeKey);
        found = type && CFEqual(type, kIOPMAssertPreventUserIdleDisplaySleep);
    }
    CFRelease(key);
    CFRelease(by_process);
    return found;
}
