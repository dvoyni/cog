// How a test on Android has Java trust the tests' server's certificate, which no system does, through JNI, for what
// goes over TLS to it. Android's tests alone include it.

#pragma once

#include "network/server.h"

static const char certificate_file[] = {
#embed "certificate.pem"
    , 0};

static inline jclass find_class(const char *name) {
    return (*java_env)->FindClass(java_env, name);
}

static inline jmethodID find_method(const char *class_name, const char *name, const char *signature) {
    return (*java_env)->GetMethodID(java_env, find_class(class_name), name, signature);
}

// class_name's static getInstance(type).
static inline jobject get_instance(const char *class_name, const char *signature, const char *type) {
    jclass class = find_class(class_name);
    jmethodID get = (*java_env)->GetStaticMethodID(java_env, class, "getInstance", signature);
    return (*java_env)->CallStaticObjectMethod(java_env, class, get, (*java_env)->NewStringUTF(java_env, type));
}

// Has Java trust the server's certificate, and no other, for every connection of the process, before its first over
// TLS: a key store that holds it alone, whose trust managers a TLS context takes, which becomes the default.
static inline void trust_server(void) {
    JNIEnv *env = java_env;
    const char *pem = strstr(certificate_file, "-----BEGIN CERTIFICATE-----");
    jsize size = (jsize)strlen(pem);
    jbyteArray bytes = (*env)->NewByteArray(env, size);
    (*env)->SetByteArrayRegion(env, bytes, 0, size, (const jbyte *)pem);
    jobject stream = (*env)->NewObject(env, find_class("java/io/ByteArrayInputStream"),
                                       find_method("java/io/ByteArrayInputStream", "<init>", "([B)V"), bytes);
    static const char certificate_factory[] = "java/security/cert/CertificateFactory";
    jobject factory = get_instance(certificate_factory, "(Ljava/lang/String;)Ljava/security/cert/CertificateFactory;",
                                   "X.509");
    jobject certificate = (*env)->CallObjectMethod(
        env, factory,
        find_method(certificate_factory, "generateCertificate",
                    "(Ljava/io/InputStream;)Ljava/security/cert/Certificate;"),
        stream);
    static const char key_store[] = "java/security/KeyStore";
    jobject store = get_instance(key_store, "(Ljava/lang/String;)Ljava/security/KeyStore;", "BKS");
    (*env)->CallVoidMethod(env, store, find_method(key_store, "load", "(Ljava/io/InputStream;[C)V"), nullptr, nullptr);
    (*env)->CallVoidMethod(
        env, store,
        find_method(key_store, "setCertificateEntry", "(Ljava/lang/String;Ljava/security/cert/Certificate;)V"),
        (*env)->NewStringUTF(env, "server"), certificate);
    static const char trust_factory[] = "javax/net/ssl/TrustManagerFactory";
    jobject trust = get_instance(trust_factory, "(Ljava/lang/String;)Ljavax/net/ssl/TrustManagerFactory;", "PKIX");
    (*env)->CallVoidMethod(env, trust, find_method(trust_factory, "init", "(Ljava/security/KeyStore;)V"), store);
    jobject managers = (*env)->CallObjectMethod(
        env, trust, find_method(trust_factory, "getTrustManagers", "()[Ljavax/net/ssl/TrustManager;"));
    static const char tls_context[] = "javax/net/ssl/SSLContext";
    jobject context = get_instance(tls_context, "(Ljava/lang/String;)Ljavax/net/ssl/SSLContext;", "TLS");
    (*env)->CallVoidMethod(
        env, context,
        find_method(tls_context, "init",
                    "([Ljavax/net/ssl/KeyManager;[Ljavax/net/ssl/TrustManager;Ljava/security/SecureRandom;)V"),
        nullptr, managers, nullptr);
    jclass class = find_class(tls_context);
    jmethodID set_default = (*env)->GetStaticMethodID(env, class, "setDefault", "(Ljavax/net/ssl/SSLContext;)V");
    (*env)->CallStaticVoidMethod(env, class, set_default, context);
}
