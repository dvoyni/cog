// The process's Java VM (core.h).

#include "core/builtin/core.h"

#include <dlfcn.h>

static JavaVM *kept_vm;

void cog_android_java_vm_keep(JavaVM *vm) {
    kept_vm = vm;
}

JavaVM *cog_android_java_vm_get(void) {
    if (kept_vm) return kept_vm;
    void *library = dlopen("libnativehelper.so", RTLD_NOW);
    typeof(JNI_GetCreatedJavaVMs) *get_created = library ? dlsym(library, "JNI_GetCreatedJavaVMs") : nullptr;
    JavaVM *vm = nullptr;
    jsize count = 0;
    return get_created && get_created(&vm, 1, &count) == JNI_OK && count > 0 ? vm : nullptr;
}
