// What a gfx test's child prints where the device lacks what its test needs, such as a texture compression, or indirect
// buffers, which the iOS Simulator's Metal lacks; and its test's skip on it, once what the child could run is checked.

#pragma once

#include "gfx/builtin/gpu.h"
#include "run.h"
#include "test.h"

#include <stdio.h>
#include <string.h>

// The start of the line the child prints, naming what the device lacks.
static const char lacks[] = "the device lacks ";

// Cuts the child's line naming what the device lacks out of its output into line, of size bytes; "" where it printed
// none.
static inline void cut_lack(struct test_child *child, char *line, size_t size) {
    *line = '\0';
    char *start = strstr(child->output, lacks);
    if (!start) return;
    size_t length = strcspn(start, "\n");
    snprintf(line, size, "%.*s", (int)length, start);
    char *rest = start + length + (start[length] == '\n');
    memmove(start, rest, strlen(rest) + 1);
}

// Checks the child as check_child does, but for the line naming what the device lacks, then skips the test on it.
#define CHECK_CHILD_OR_SKIP(child)                                                                                     \
    do {                                                                                                               \
        char lacking_[256];                                                                                            \
        cut_lack((child), lacking_, sizeof lacking_);                                                                  \
        check_child(child);                                                                                            \
        if (*lacking_) SKIP("%s", lacking_);                                                                           \
    } while (0)

// Whether the device makes buffers of indirect usage, asked of it here rather than of gfx: wgpu makes them only where
// the adapter has its INDIRECT_EXECUTION downlevel flag, as the iOS Simulator's Metal has not. The web's device answers
// later, so there this reads true, as every browser's WebGPU has indirect buffers.
static inline bool device_makes_indirect_buffers(void) {
    WGPUDevice device = cog_gfx_device();
    cog_gfx_answer *answer = cog_gfx_answer_create();
    wgpuDevicePushErrorScope(device, WGPUErrorFilter_Validation);
    WGPUBufferDescriptor desc = {.usage = WGPUBufferUsage_Indirect, .size = 16};
    wgpuBufferRelease(wgpuDeviceCreateBuffer(device, &desc));
    cog_gfx_answer_pop_scopes(answer, device, 1);
    bool lacking = cog_gfx_answered(answer) && answer->message && strstr(answer->message, "INDIRECT_EXECUTION");
    cog_gfx_answer_release(answer);
    return !lacking;
}

// device_makes_indirect_buffers, the child printing so where the device lacks them.
static inline bool makes_indirect_buffers(void) {
    bool makes = device_makes_indirect_buffers();
    if (!makes) printf("%sthe INDIRECT_EXECUTION downlevel flag, which wgpu makes indirect buffers with\n", lacks);
    return makes;
}
