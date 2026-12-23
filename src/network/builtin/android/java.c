// Calls into Java from threads of cog's own (java.h).

#include "network/builtin/android/java.h"

#include "core/builtin/core.h"

#include <stdarg.h>
#include <stdio.h>

JNIEnv *cog_java_attach(const char **out_reason) {
    JavaVM *vm = cog_android_java_vm_get();
    if (!vm) {
        *out_reason = "the process has no Java VM, whose client it needs";
        return nullptr;
    }
    JNIEnv *env;
    JavaVMAttachArgs attach = {.version = JNI_VERSION_1_6, .name = "cog network"};
    if ((*vm)->AttachCurrentThread(vm, &env, &attach) == JNI_OK) return env;
    *out_reason = "a thread cannot attach to the Java VM, whose client it needs";
    return nullptr;
}

void cog_java_detach(void) {
    JavaVM *vm = cog_android_java_vm_get();
    (*vm)->DetachCurrentThread(vm);
}

jmethodID cog_java_get_method(JNIEnv *env, const char *class_name, const char *name, const char *signature) {
    if ((*env)->ExceptionCheck(env)) return nullptr;
    jclass class = (*env)->FindClass(env, class_name);
    if (!class) return nullptr;
    jmethodID method = (*env)->GetMethodID(env, class, name, signature);
    (*env)->DeleteLocalRef(env, class);
    return method;
}

jobject cog_java_make_object(JNIEnv *env, const char *class_name, const char *signature, ...) {
    jmethodID constructor = cog_java_get_method(env, class_name, "<init>", signature);
    jclass class = constructor ? (*env)->FindClass(env, class_name) : nullptr;
    if (!class) return nullptr;
    va_list args;
    va_start(args, signature);
    jobject made = (*env)->NewObjectV(env, class, constructor, args);
    va_end(args);
    (*env)->DeleteLocalRef(env, class);
    return made;
}

jobject cog_java_call_static_object(JNIEnv *env, const char *class_name, const char *name, const char *signature, ...) {
    jclass class = (*env)->ExceptionCheck(env) ? nullptr : (*env)->FindClass(env, class_name);
    jmethodID method = class ? (*env)->GetStaticMethodID(env, class, name, signature) : nullptr;
    if (!method) return nullptr;
    va_list args;
    va_start(args, signature);
    jobject result = (*env)->CallStaticObjectMethodV(env, class, method, args);
    va_end(args);
    (*env)->DeleteLocalRef(env, class);
    return (*env)->ExceptionCheck(env) ? nullptr : result;
}

jobject cog_java_call_object(JNIEnv *env, jobject object, const char *class_name, const char *name,
                             const char *signature, ...) {
    jmethodID method = cog_java_get_method(env, class_name, name, signature);
    if (!method) return nullptr;
    va_list args;
    va_start(args, signature);
    jobject result = (*env)->CallObjectMethodV(env, object, method, args);
    va_end(args);
    return (*env)->ExceptionCheck(env) ? nullptr : result;
}

jint cog_java_call_int(JNIEnv *env, jobject object, const char *class_name, const char *name, const char *signature,
                       ...) {
    jmethodID method = cog_java_get_method(env, class_name, name, signature);
    if (!method) return 0;
    va_list args;
    va_start(args, signature);
    jint result = (*env)->CallIntMethodV(env, object, method, args);
    va_end(args);
    return (*env)->ExceptionCheck(env) ? 0 : result;
}

void cog_java_call_void(JNIEnv *env, jobject object, const char *class_name, const char *name, const char *signature,
                        ...) {
    jmethodID method = cog_java_get_method(env, class_name, name, signature);
    if (!method) return;
    va_list args;
    va_start(args, signature);
    (*env)->CallVoidMethodV(env, object, method, args);
    va_end(args);
}

void cog_java_copy_text(JNIEnv *env, jstring string, char *text, size_t size) {
    const char *chars = nullptr;
    if (string && !(*env)->ExceptionCheck(env)) chars = (*env)->GetStringUTFChars(env, string, nullptr);
    snprintf(text, size, "%s", chars ? chars : "");
    if (chars) (*env)->ReleaseStringUTFChars(env, string, chars);
}

bool cog_java_take_exception(JNIEnv *env, char *reason, size_t size) {
    jthrowable thrown = (*env)->ExceptionOccurred(env);
    if (!thrown) return false;
    (*env)->ExceptionClear(env);
    jstring text = cog_java_call_object(env, thrown, "java/lang/Throwable", "toString", "()Ljava/lang/String;");
    cog_java_copy_text(env, text, reason, size);
    (*env)->ExceptionClear(env); // one that saying it threw
    if (text) (*env)->DeleteLocalRef(env, text);
    (*env)->DeleteLocalRef(env, thrown);
    return true;
}
