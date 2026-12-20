// The device's answers about objects made inside error scopes, through webgpu.h on every system (gpu.h, The device's
// answers): natively wgpu-native answers as each scope is popped, and on the web cog.js delivers each answer from
// wgpuInstanceProcessEvents, at a later frame's acquire, with the module's compilation info besides.

#include "core/core.h"
#include "gfx/gpu.h"
#include "core/api.h"

#include <string.h>

// The answers not freed yet, the main thread's.
static uint32_t unread_answer_count;

uint32_t cog_gfx_unread_answer_count(void) {
    return unread_answer_count;
}

cog_gfx_answer *cog_gfx_answer_create(void) {
    unread_answer_count++;
    cog_gfx_answer *answer = core_api->alloc_zero(sizeof *answer);
    answer->error = WGPUErrorType_NoError;
    return answer;
}

static void free_answer(cog_gfx_answer *answer) {
    unread_answer_count--;
    core_api->free(answer->message);
    core_api->free(answer->compilation_message);
    core_api->free(answer);
}

// One part of answer has come: the last of a released one frees it.
static void part_came(cog_gfx_answer *answer) {
    if (--answer->awaited == 0 && answer->released) free_answer(answer);
}

void cog_gfx_answer_release(cog_gfx_answer *answer) {
    if (!answer) return;
    if (cog_gfx_answered(answer))
        free_answer(answer);
    else
        answer->released = true;
}

// A copy of text, NUL-terminated, "" for none.
static char *copy_text(WGPUStringView text) {
    size_t length = !text.data ? 0 : text.length == WGPU_STRLEN ? strlen(text.data) : text.length;
    char *copy = core_api->alloc(length + 1);
    if (length) memcpy(copy, text.data, length);
    copy[length] = '\0';
    return copy;
}

// Keeps the first error the scopes caught. A pop finding no scope to pop is no error of the objects made.
static void scope_popped(WGPUPopErrorScopeStatus status, WGPUErrorType type, WGPUStringView message, void *payload,
                         void *) {
    cog_gfx_answer *answer = payload;
    if (status == WGPUPopErrorScopeStatus_Success && type != WGPUErrorType_NoError &&
        answer->error == WGPUErrorType_NoError) {
        answer->error = type;
        answer->message = copy_text(message);
    }
    part_came(answer);
}

void cog_gfx_answer_pop_scopes(cog_gfx_answer *answer, WGPUDevice device, uint32_t count) {
    // Counted before each pop, which natively answers before it returns.
    for (uint32_t i = 0; i < count; i++) {
        answer->awaited++;
        wgpuDevicePopErrorScope(device, (WGPUPopErrorScopeCallbackInfo){.mode = WGPUCallbackMode_AllowSpontaneous,
                                                                         .callback = scope_popped,
                                                                         .userdata1 = answer});
    }
}

#if defined(__wasm__)

// Keeps the first error message of the module's compilation info, and where it points.
static void compilation_given(WGPUCompilationInfoRequestStatus status, const WGPUCompilationInfo *info,
                              void *payload, void *) {
    cog_gfx_answer *answer = payload;
    for (size_t i = 0; status == WGPUCompilationInfoRequestStatus_Success && i < info->messageCount; i++) {
        const WGPUCompilationMessage *m = &info->messages[i];
        if (m->type != WGPUCompilationMessageType_Error) continue;
        answer->compilation_message = copy_text(m->message);
        answer->line = (uint32_t)m->lineNum;
        answer->column = (uint32_t)m->linePos;
        break;
    }
    part_came(answer);
}

void cog_gfx_answer_request_compilation(cog_gfx_answer *answer, WGPUShaderModule module) {
    answer->awaited++;
    wgpuShaderModuleGetCompilationInfo(module, (WGPUCompilationInfoCallbackInfo){
                                                   .mode = WGPUCallbackMode_AllowProcessEvents,
                                                   .callback = compilation_given,
                                                   .userdata1 = answer,
                                               });
}

#endif

const char *cog_gfx_error_name(WGPUErrorType type) {
    switch (type) {
    case WGPUErrorType_Validation: return "validation";
    case WGPUErrorType_OutOfMemory: return "out of memory";
    case WGPUErrorType_Internal: return "internal";
    default: return "unknown";
    }
}
