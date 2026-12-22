// What Android's requests do of their own (architecture.md, Each system's client and Requests): 8 at once and the rest
// waiting, nothing sent twice, a body with no type, redirects to and from https://, which cog follows itself, and a
// process with no Java VM. The rest is every system's, in request_tests.c.

#include "server.h"

#if defined(__ANDROID__)

// Checks that the server got count requests under name.
static void check_arrivals(const char *name, const char *count) {
    char path[64];
    snprintf(path, sizeof path, "/arrivals/%s", name);
    cog_request request = get_from_server(path);
    cog_bytes body = network_api->request_get_body(request);
    CHECK(body.size == strlen(count) && memcmp(body.ptr, count, body.size) == 0);
    network_api->request_close(request);
}

// ---- 8 at once

// Each is answered once all 8 have arrived.
TEST_WITH_SERVER(eight_requests_run_at_once_on_android) {
    cog_request_desc desc = {.url = format_server_url("http", "/gather/8/eight")};
    cog_request requests[8];
    for (int i = 0; i < 8; i++) requests[i] = network_api->request_send(&desc);
    for (int i = 0; i < 8; i++) {
        CHECK_EQ_INT(COG_REQUEST_READY, wait_for_request(requests[i]));
        network_api->request_close(requests[i]);
    }
}

TEST_WITH_SERVER(a_ninth_request_waits_on_android_its_timeout_counting) {
    cog_request_desc held = {.url = format_server_url("http", "/hold/held")};
    cog_request requests[8];
    for (int i = 0; i < 8; i++) requests[i] = network_api->request_send(&held);
    cog_request_desc closed = {.url = format_server_url("http", "/status/200?closed")};
    network_api->request_close(network_api->request_send(&closed));
    cog_request ninth =
        send_and_wait((cog_request_desc){.url = format_server_url("http", "/hold/ninth"), .timeout = 0.25f});
    CHECK_EQ_INT(COG_REQUEST_FAILED, network_api->request_get_state(ninth));
    CHECK(strstr(warnings.last, "it took longer than its timeout, 0.25 seconds"));
    CHECK_EQ_INT(1, warnings.count);
    for (int i = 0; i < 8; i++) CHECK_EQ_INT(COG_REQUEST_PENDING, network_api->request_get_state(requests[i]));
    // Once some are closed, others get their turn.
    cog_request tenth = network_api->request_send(&(cog_request_desc){.url = format_server_url("http", "/status/200")});
    for (int i = 0; i < 8; i++) network_api->request_close(requests[i]);
    CHECK_EQ_INT(COG_REQUEST_READY, wait_for_request(tenth));
    check_arrivals("ninth", "0");
}

// ---- nothing sent twice

// On a connection kept from the request before, which Java's client takes to have been closed meanwhile, so that by
// itself it sends the request again over a new one.
TEST_WITH_SERVER(a_request_android_lost_the_connection_of_is_not_sent_again) {
    static const struct { const char *method, *name; cog_bytes body; } sends[] = {
        {"POST", "post", {"score", 5}},
        {"PUT", "put", {"score", 5}},
        {"PATCH", "patch", {"score", 5}},
        {"DELETE", "delete", {"score", 5}},
        {"POST", "empty-post", {}},
        {"PATCH", "empty-patch", {}},
    };
    for (size_t i = 0; i < sizeof sends / sizeof *sends; i++) {
        network_api->request_close(get_from_server("/status/200"));
        char path[64];
        snprintf(path, sizeof path, "/drop/%s", sends[i].name);
        cog_request request = send_and_wait((cog_request_desc){
            .url = format_server_url("http", path), .method = sends[i].method, .body = sends[i].body});
        CHECK_EQ_INT(COG_REQUEST_FAILED, network_api->request_get_state(request));
        check_arrivals(sends[i].name, "1");
    }
}

// ---- a body

// What request, which /echo answered, says the server received, as text.
static const char *read_echo(cog_request request) {
    static char text[1024];
    cog_bytes body = network_api->request_get_body(request);
    snprintf(text, sizeof text, "%.*s", (int)body.size, body.size ? (const char *)body.ptr : "");
    network_api->request_close(request);
    return text;
}

TEST_WITH_SERVER(a_body_with_no_type_of_the_games_is_no_form_on_android) {
    const char *echo = read_echo(send_and_wait((cog_request_desc){
        .url = format_server_url("http", "/echo"), .method = "POST", .body = {"score", 5}}));
    CHECK(strstr(echo, "\ncontent-type: application/octet-stream\n"));
}

// ---- redirects to and from https://, the server's certificate trusted

static const char certificate_file[] = {
#embed "certificate.pem"
    , 0};

static jclass find_class(const char *name) {
    return (*java_env)->FindClass(java_env, name);
}

static jmethodID find_method(const char *class_name, const char *name, const char *signature) {
    return (*java_env)->GetMethodID(java_env, find_class(class_name), name, signature);
}

// class_name's static getInstance(type).
static jobject get_instance(const char *class_name, const char *signature, const char *type) {
    jclass class = find_class(class_name);
    jmethodID get = (*java_env)->GetStaticMethodID(java_env, class, "getInstance", signature);
    return (*java_env)->CallStaticObjectMethod(java_env, class, get, (*java_env)->NewStringUTF(java_env, type));
}

// Has Java trust the server's certificate, and no other, for the connections it makes from then on: a key store that
// holds it alone, whose trust managers a TLS context takes, whose sockets become the default.
static void trust_server(void) {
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
    jobject sockets = (*env)->CallObjectMethod(
        env, context, find_method(tls_context, "getSocketFactory", "()Ljavax/net/ssl/SSLSocketFactory;"));
    jclass connection = find_class("javax/net/ssl/HttpsURLConnection");
    (*env)->CallStaticVoidMethod(env, connection,
                                 (*env)->GetStaticMethodID(env, connection, "setDefaultSSLSocketFactory",
                                                           "(Ljavax/net/ssl/SSLSocketFactory;)V"),
                                 sockets);
}

// The url, over from, that answers with a redirect to path over to, each "http" or "https".
static const char *format_leading_url(int status, const char *from, const char *to, const char *path) {
    char lead[256];
    snprintf(lead, sizeof lead, "/lead/%d/%s%%3A%%2F%%2F127.0.0.1%%3A%s%%2F%s", status, to, get_server_port(), path);
    return format_server_url(from, lead);
}

// The Authorization is for the server the game named, which another scheme's is not, so it is left out there, as a
// browser leaves it, and a GET made of a POST has no more of its body's headers.
TEST_WITH_SERVER(a_redirect_from_http_to_https_is_followed_on_android_without_the_authorization) {
    trust_server();
    cog_request_header headers[] = {{"Authorization", "Bearer 1"}, {"Content-Type", "text/x-game"}, {"X-Score", "12"}};
    cog_request_desc desc = {.url = format_leading_url(307, "http", "https", "echo"), .method = "POST",
                             .headers = headers, .header_count = 3, .body = {"score", 5}};
    const char *echo = read_echo(send_and_wait(desc));
    CHECK_EQ_STR("", warnings.last);
    CHECK(strncmp(echo, "POST /echo\n", 11) == 0);
    CHECK(strstr(echo, "\nx-score: 12\n") && strstr(echo, "\ncontent-type: text/x-game\n"));
    CHECK(strstr(echo, "\n\nscore"));
    CHECK(!strstr(echo, "\nauthorization:"));

    desc.url = format_leading_url(302, "http", "https", "echo");
    echo = read_echo(send_and_wait(desc));
    CHECK(strncmp(echo, "GET /echo\n", 10) == 0);
    CHECK(strstr(echo, "\nx-score: 12\n") && !strstr(echo, "\ncontent-type:") && !strstr(echo, "score\n\nscore"));

    // To the same server it stays.
    desc.url = format_leading_url(307, "https", "https", "echo");
    CHECK(strstr(read_echo(send_and_wait(desc)), "\nauthorization: Bearer 1\n"));
}

TEST_WITH_SERVER(a_redirect_from_https_to_http_fails_on_android) {
    trust_server();
    cog_request request = send_and_wait((cog_request_desc){.url = format_leading_url(302, "https", "http", "echo")});
    CHECK_EQ_INT(COG_REQUEST_FAILED, network_api->request_get_state(request));
    CHECK(strstr(warnings.last, ": it was redirected from https:// to http://"));
}

// ---- no Java VM

TEST_CHILD(sends_without_a_java_vm) {
    cog_core_builtin_register();
    cog_network_builtin_register();
    test_get_apis();
    cog_request request = network_api->request_send(&(cog_request_desc){.url = "http://127.0.0.1:1/"});
    while (network_api->request_get_state(request) == COG_REQUEST_PENDING) {}
    CHECK_EQ_INT(COG_REQUEST_FAILED, network_api->request_get_state(request));
    network_api->request_close(request);
}

TEST(a_request_fails_in_a_process_with_no_java_vm_and_says_why) {
    struct test_child child;
    SPAWN(sends_without_a_java_vm, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK(strstr(child.output, "network: GET http://127.0.0.1:1/: the process has no Java VM"));
}

#endif
