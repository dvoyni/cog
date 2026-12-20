// macOS's answers to platform info and the device calls (api.md, Platform info, Device; architecture.md, Platform info
// and device; platform.h): beside what iOS reads alike, in apple/device.c, the OS version and the model from sysctl,
// the RAM available from Mach's VM statistics, and keep-awake as IOKit's PreventUserIdleDisplaySleep assertion, as
// SDL and the Go engine hold it. A Mac does not vibrate. URLs open through AppKit, in url.m.

#include "core/core.h"
#include "platform/platform.h"
#include "cog.h"
#include "core/api.h"

#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/pwr_mgt/IOPMLib.h>
#include <mach/mach.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

void cog_system_read_info(cog_system_info *info) {
    cog_apple_read_info(info);
    snprintf(info->os_name, sizeof info->os_name, "macOS");
    cog_apple_read_sysctl("kern.osproductversion", info->os_version, sizeof info->os_version);
    cog_apple_read_sysctl("hw.model", info->device_name, sizeof info->device_name);
}

// The pages free and inactive, which the system hands out without compressing or swapping others.
uint64_t cog_system_ram_available(void) {
    vm_statistics64_data_t stats;
    mach_msg_type_number_t count = HOST_VM_INFO64_COUNT;
    mach_port_t host = mach_host_self();
    kern_return_t read = host_statistics64(host, HOST_VM_INFO64, (host_info64_t)&stats, &count);
    mach_port_deallocate(mach_task_self(), host);
    if (read != KERN_SUCCESS) return 0;
    return ((uint64_t)stats.free_count + stats.inactive_count) * vm_kernel_page_size;
}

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
