// Calls into Java from threads of cog's own, for both of Android's clients (architecture.md, Each system's client;
// Platform code). They reach the system's public classes alone, which a thread of cog's own finds by their names.

#ifndef COG_NETWORK_ANDROID_JAVA_H
#define COG_NETWORK_ANDROID_JAVA_H

#include <jni.h>
#include <stddef.h>

// Attaches the calling thread, one of cog's own, to the process's Java VM until it detaches, which it does before it
// ends. NULL, with *out_reason saying why, where it cannot.
JNIEnv *cog_java_attach(const char **out_reason);
void cog_java_detach(void);

// class_name's method, each named as JNI names it, such as "java/io/InputStream", "read" and "([B)I". The class is the
// public one that declares it, since an object's own may be hidden from apps. NULL while an exception is pending.
jmethodID cog_java_get_method(JNIEnv *env, const char *class_name, const char *name, const char *signature);

// Each makes an object of class_name's, by its constructor with that signature, calls its static method, or calls that
// method on object. While an exception is pending they do nothing and give NULL or 0, so a run of them is checked once,
// at its end.
jobject cog_java_make_object(JNIEnv *env, const char *class_name, const char *signature, ...);
jobject cog_java_call_static_object(JNIEnv *env, const char *class_name, const char *name, const char *signature, ...);
jobject cog_java_call_object(JNIEnv *env, jobject object, const char *class_name, const char *name,
                             const char *signature, ...);
jint cog_java_call_int(JNIEnv *env, jobject object, const char *class_name, const char *name, const char *signature,
                       ...);
void cog_java_call_void(JNIEnv *env, jobject object, const char *class_name, const char *name, const char *signature,
                        ...);

// Copies a Java string into text, cut to size: "" for NULL, or while an exception is pending.
void cog_java_copy_text(JNIEnv *env, jstring string, char *text, size_t size);

// Whether an exception is pending: if so, clears it and writes what it says of itself, its class first, into reason.
bool cog_java_take_exception(JNIEnv *env, char *reason, size_t size);

#endif // COG_NETWORK_ANDROID_JAVA_H
