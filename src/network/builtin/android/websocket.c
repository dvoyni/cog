// Android's WebSockets (network.h): base's framing (base.h, The framing) over an SSLSocket of Java's, or a plain Socket
// for ws://, whose calls all block. Each has threads of cog's own: one holds it from its opening to its end, keeping
// its time, one connects and then reads, and once it is connected one writes. Closing the plain socket, which the TLS
// is over, ends what holds the last two in Java. The SSLSocket's own close would wait as they do, to send its goodbye.

#include "core/builtin/core.h"
#include "network/builtin/android/java.h"
#include "network/builtin/network.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// How much passes between C and Java at a time.
constexpr size_t piece_size = 16 * 1024;

static const char socket_class[] = "java/net/Socket";
static const char secure_socket_class[] = "javax/net/ssl/SSLSocket";
static const char socket_factory_class[] = "javax/net/ssl/SSLSocketFactory";

// A WebSocket's client, what cog_network_websocket's client points to. Its last thread frees it.
typedef struct connection {
    // The holder's, which ends both, and those of the threads that move the stream until then.
    cog_network_websocket *websocket;
    cog_network_framing *framing;
    uint32_t wakes; // changed, and woken on, to have the holder and the writer look again
    // Where to and until when, for the reader, which Java may hold in its connecting after the WebSocket has ended.
    double deadline; // by core_api->get_time
    bool is_secure;
    int port;
    // Under the lock.
    uint32_t thread_count;
    bool is_connected;  // the stream's threads touch the framing, so it ends once they have
    bool is_over;       // the reader is done, so nothing more comes
    bool is_ending;     // atomic too: the holder ends the WebSocket, and nobody starts on the framing or a socket
    // Global references, for the holder to close, NULL for none: the plain one, and the SSLSocket over it.
    jobject socket, secure_socket;
    char error[256];    // why the stream ended
    char host[];        // with no brackets
} connection;

static uint32_t lock; // cog_network_lock's: guards each connection's fields that say so and each WebSocket's client

static void wake_threads(connection *woken) {
    __atomic_add_fetch(&woken->wakes, 1, __ATOMIC_RELEASE);
    cog_wake_all(&woken->wakes);
}

// Says why the stream ended, Java's pending exception or else reason, unless it is said or the holder ended it.
static void fail_stream(JNIEnv *env, connection *failing, const char *reason) {
    char thrown[sizeof failing->error];
    if (env && cog_java_take_exception(env, thrown, sizeof thrown)) reason = thrown;
    cog_network_lock(&lock);
    if (!failing->is_ending && !failing->error[0]) snprintf(failing->error, sizeof failing->error, "%s", reason);
    cog_network_unlock(&lock);
}

// The calling thread's last touch of leaving. The others are woken under the lock, since the last of them frees it.
static void leave_connection(JNIEnv *env, connection *leaving) {
    cog_network_lock(&lock);
    bool is_last = --leaving->thread_count == 0;
    if (!is_last) wake_threads(leaving);
    cog_network_unlock(&lock);
    if (!is_last) return;
    if (leaving->socket) (*env)->DeleteGlobalRef(env, leaving->socket);
    if (leaving->secure_socket) (*env)->DeleteGlobalRef(env, leaving->secure_socket);
    core_api->free(leaving);
}

// ---- the connecting, on the reader's thread

// Keeps socket in *kept, one of keeping's, in place of the one before, for the holder to close; false where the
// WebSocket is ending, or Java threw.
static bool keep_socket(JNIEnv *env, connection *keeping, jobject *kept, jobject socket) {
    if ((*env)->ExceptionCheck(env)) return false;
    jobject reference = (*env)->NewGlobalRef(env, socket);
    cog_network_lock(&lock);
    bool is_kept = !keeping->is_ending;
    jobject unused = is_kept ? *kept : reference;
    if (is_kept) *kept = reference;
    cog_network_unlock(&lock);
    if (unused) (*env)->DeleteGlobalRef(env, unused);
    return is_kept;
}

// Connects to one of the server's addresses, in an even share of the time left for the address_count still to try.
static bool connect_to_address(JNIEnv *env, connection *connecting, jobject address, int address_count) {
    jobject socket = cog_java_make_object(env, socket_class, "()V");
    if (!keep_socket(env, connecting, &connecting->socket, socket)) return false;
    double left = (connecting->deadline - core_api->get_time()) * 1000 / address_count;
    jobject where = cog_java_make_object(env, "java/net/InetSocketAddress", "(Ljava/net/InetAddress;I)V", address,
                                         connecting->port);
    cog_java_call_void(env, socket, socket_class, "connect", "(Ljava/net/SocketAddress;I)V", where,
                       left > 1 ? (jint)left : 1);
    cog_java_call_void(env, socket, socket_class, "setTcpNoDelay", "(Z)V", true);
    return !(*env)->ExceptionCheck(env);
}

// Puts TLS over the connected socket, for a server whose certificate the system trusts and which names host.
static bool secure_socket(JNIEnv *env, connection *securing, jstring host) {
    jobject factory =
        cog_java_call_static_object(env, socket_factory_class, "getDefault", "()Ljavax/net/SocketFactory;");
    jobject socket = cog_java_call_object(env, factory, socket_factory_class, "createSocket",
                                          "(Ljava/net/Socket;Ljava/lang/String;IZ)Ljava/net/Socket;", securing->socket,
                                          host, securing->port, true);
    jobject parameters = cog_java_call_object(env, socket, secure_socket_class, "getSSLParameters",
                                              "()Ljavax/net/ssl/SSLParameters;");
    jstring algorithm = (*env)->ExceptionCheck(env) ? nullptr : (*env)->NewStringUTF(env, "HTTPS");
    // Without it an SSLSocket takes a certificate of any name.
    cog_java_call_void(env, parameters, "javax/net/ssl/SSLParameters", "setEndpointIdentificationAlgorithm",
                       "(Ljava/lang/String;)V", algorithm);
    cog_java_call_void(env, socket, secure_socket_class, "setSSLParameters", "(Ljavax/net/ssl/SSLParameters;)V",
                       parameters);
    if (!keep_socket(env, securing, &securing->secure_socket, socket)) return false;
    cog_java_call_void(env, socket, secure_socket_class, "startHandshake", "()V");
    return !(*env)->ExceptionCheck(env);
}

// Connects to the first of the server's addresses that answers, TLS and all, and gives whether it has; else Java threw,
// or the WebSocket is ending.
static bool connect_to_server(JNIEnv *env, connection *connecting) {
    jstring host = (*env)->NewStringUTF(env, connecting->host);
    jobjectArray addresses = cog_java_call_static_object(env, "java/net/InetAddress", "getAllByName",
                                                         "(Ljava/lang/String;)[Ljava/net/InetAddress;", host);
    int count = addresses ? (*env)->GetArrayLength(env, addresses) : 0;
    for (int i = 0; i < count; i++) {
        (*env)->ExceptionClear(env); // the address before did not answer
        jobject address = (*env)->GetObjectArrayElement(env, addresses, i);
        if (connect_to_address(env, connecting, address, count - i))
            return !connecting->is_secure || secure_socket(env, connecting, host);
    }
    return false;
}

// ---- the stream, moved until it ends or the holder closes the socket

static jobject get_stream_socket(const connection *moving) {
    return moving->is_secure ? moving->secure_socket : moving->socket;
}

// Hands the framing what comes, on past its end, for the holder to look at.
static void read_stream(JNIEnv *env, connection *reading) {
    jobject stream = cog_java_call_object(env, get_stream_socket(reading), socket_class, "getInputStream",
                                          "()Ljava/io/InputStream;");
    jmethodID read = cog_java_get_method(env, "java/io/InputStream", "read", "([B)I");
    jbyteArray piece = read ? (*env)->NewByteArray(env, (jsize)piece_size) : nullptr;
    while (piece) {
        jint count = (*env)->CallIntMethod(env, stream, read, piece);
        if ((*env)->ExceptionCheck(env) || count < 0) break;
        jbyte bytes[piece_size];
        (*env)->GetByteArrayRegion(env, piece, 0, count, bytes);
        cog_network_framing_receive(reading->framing, bytes, (size_t)count);
        wake_threads(reading);
    }
    fail_stream(env, reading, "the server ended the connection with no close");
}

// Writes what the framing has as it comes. Where a write fails, what the server sent before it went, a close among it,
// is still there to be read, so the reader's end is the stream's.
static void write_stream(JNIEnv *env, connection *writing) {
    jobject stream = cog_java_call_object(env, get_stream_socket(writing), socket_class, "getOutputStream",
                                          "()Ljava/io/OutputStream;");
    jmethodID write = cog_java_get_method(env, "java/io/OutputStream", "write", "([BII)V");
    jbyteArray piece = write ? (*env)->NewByteArray(env, (jsize)piece_size) : nullptr;
    while (piece) {
        // Before what it woke the thread for is looked at, so that a wake after that look wakes it again.
        uint32_t wakes = __atomic_load_n(&writing->wakes, __ATOMIC_ACQUIRE);
        if (__atomic_load_n(&writing->is_ending, __ATOMIC_ACQUIRE)) return;
        cog_bytes output = cog_network_framing_get_output(writing->framing);
        if (!output.size) {
            cog_wait(&writing->wakes, wakes);
            continue;
        }
        jsize count = (jsize)(output.size < piece_size ? output.size : piece_size);
        (*env)->SetByteArrayRegion(env, piece, 0, count, output.ptr);
        (*env)->CallVoidMethod(env, stream, write, piece, 0, count);
        if ((*env)->ExceptionCheck(env)) break;
        cog_network_framing_advance_output(writing->framing, (size_t)count);
        wake_threads(writing);
    }
    fail_stream(env, writing, "Java gives no room to write from");
}

// ---- the threads

static void run_writer(void *payload) {
    connection *writing = payload;
    const char *why_not;
    JNIEnv *env = cog_java_attach(&why_not);
    if (env) write_stream(env, writing);
    else fail_stream(nullptr, writing, why_not);
    leave_connection(env, writing);
    if (env) cog_java_detach();
}

// Starts the writer, from which on both it and the reader may touch the framing; false where the WebSocket is ending,
// or the system gives no thread.
static bool start_writer(connection *starting) {
    cog_network_lock(&lock);
    starting->is_connected = !starting->is_ending && cog_thread_start("cog websocket", run_writer, starting);
    if (starting->is_connected) starting->thread_count++;
    cog_network_unlock(&lock);
    return starting->is_connected;
}

static void run_reader(void *payload) {
    connection *reading = payload;
    const char *why_not;
    JNIEnv *env = cog_java_attach(&why_not);
    if (!env) fail_stream(nullptr, reading, why_not);
    else if (!connect_to_server(env, reading)) fail_stream(env, reading, "Java's client opens no connection for it");
    else if (!start_writer(reading)) fail_stream(env, reading, "the system gives no thread to write it on");
    else read_stream(env, reading);
    cog_network_lock(&lock);
    reading->is_over = true;
    cog_network_unlock(&lock);
    leave_connection(env, reading);
    if (env) cog_java_detach();
}

// Whether holding's WebSocket is to end; else waits, until something changes or its time runs out.
static bool wait_for_end(connection *holding) {
    uint32_t wakes = __atomic_load_n(&holding->wakes, __ATOMIC_ACQUIRE);
    int milliseconds_left = cog_network_framing_get_milliseconds_left(holding->framing);
    cog_network_lock(&lock);
    bool is_over = holding->is_over;
    cog_network_unlock(&lock);
    if (is_over || !milliseconds_left) return true;
    if (milliseconds_left < 0) cog_wait(&holding->wakes, wakes);
    else cog_wait_for(&holding->wakes, wakes, (uint32_t)milliseconds_left);
    return false;
}

// Waits until the stream's threads have left the framing, their socket closed. A reader still connecting never touches
// it, and is not waited for: Java may hold it long, as it looks for the host.
static void wait_for_stream(connection *ending) {
    for (;;) {
        uint32_t wakes = __atomic_load_n(&ending->wakes, __ATOMIC_ACQUIRE);
        cog_network_lock(&lock);
        bool is_left = !ending->is_connected || ending->thread_count == 1;
        cog_network_unlock(&lock);
        if (is_left) return;
        cog_wait(&ending->wakes, wakes);
    }
}

static void close_socket(JNIEnv *env, jobject socket) {
    if (!socket) return;
    cog_java_call_void(env, socket, socket_class, "close", "()V");
    (*env)->ExceptionClear(env);
}

// Ends its WebSocket. The hooks touch the framing under the lock alone, and find none from here on.
static void end_connection(JNIEnv *env, connection *ending) {
    cog_network_lock(&lock);
    ending->websocket->client = nullptr;
    __atomic_store_n(&ending->is_ending, true, __ATOMIC_RELEASE);
    wake_threads(ending);
    cog_network_unlock(&lock);
    // None takes the place of either now.
    close_socket(env, ending->socket);
    close_socket(env, ending->secure_socket);
    wait_for_stream(ending);
    cog_network_framing_end(ending->framing, "%s", ending->error);
}

static bool start_reader(connection *starting) {
    starting->thread_count++; // before it runs, since it may leave at once
    if (cog_thread_start("cog websocket", run_reader, starting)) return true;
    starting->thread_count--;
    return false;
}

static void run_holder(void *payload) {
    connection *holding = payload;
    const char *why_not = nullptr;
    JNIEnv *env = cog_java_attach(&why_not);
    if (env && !start_reader(holding)) why_not = "the system gives no thread to connect it on";
    if (why_not) fail_stream(nullptr, holding, why_not);
    else while (!wait_for_end(holding)) {}
    end_connection(env, holding);
    leave_connection(env, holding);
    if (env) cog_java_detach();
}

// ---- the game's side

// A connection for websocket, to the host and the port its url names, as "[::1]:8080" or "game.example".
static connection *make_connection(cog_network_websocket *websocket) {
    const char *host = strstr(websocket->desc.url, "://") + 3;
    bool is_bracketed = *host == '[';
    if (is_bracketed) host++;
    size_t length = strcspn(host, is_bracketed ? "]" : ":/?");
    const char *port = host + length + is_bracketed;
    bool is_secure = websocket->desc.url[2] != ':'; // wss:// or ws://, in any case
    connection *making = core_api->alloc(sizeof *making + length + 1);
    *making = (connection){
        .websocket = websocket,
        .framing = cog_network_framing_make(websocket),
        .deadline = websocket->called_at + (double)websocket->desc.timeout,
        .is_secure = is_secure,
        .port = *port == ':' ? atoi(port + 1) : is_secure ? 443 : 80,
        .thread_count = 1,
    };
    memcpy(making->host, host, length);
    making->host[length] = 0;
    return making;
}

void cog_network_builtin_open_websocket(cog_network_websocket *websocket) {
    connection *opening = make_connection(websocket);
    websocket->client = opening;
    if (cog_thread_start("cog websocket", run_holder, opening)) return;
    websocket->client = nullptr;
    cog_network_framing_end(opening->framing, "the system gives no thread to hold it on");
    core_api->free(opening);
}

void cog_network_builtin_send_websocket(cog_network_websocket *websocket) {
    cog_network_lock(&lock);
    if (websocket->client) wake_threads(websocket->client);
    cog_network_unlock(&lock);
}

void cog_network_builtin_close_websocket(cog_network_websocket *websocket, int code) {
    cog_network_lock(&lock);
    connection *closing = websocket->client;
    if (closing) {
        cog_network_framing_close(closing->framing, code);
        wake_threads(closing);
    }
    cog_network_unlock(&lock);
}
