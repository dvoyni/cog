// Apple's systems' WebSockets (network.h), each an NSURLSessionWebSocketTask of the one session, on its queue
// (session.h).

#import "network/builtin/apple/session.h"

#include "core/api.h"
#include "network/builtin/network.h"

// The bytes a second that a link still taking what was sent is held to have at the least, since the task tells nothing
// of a message until it is gone.
constexpr double slowest_rate = 16 * 1024;

// Guards each WebSocket's client, which a hook reads on the game's threads.
static uint32_t lock;

// What a cog_network_websocket's client points to, and holds until the task ends.
@interface CogSocket : NSObject <NSURLSessionWebSocketDelegate> {
@public
    cog_network_websocket *_websocket; // NULL once it is ended
    NSURLSessionWebSocketTask *_task;
    bool _is_open;
    bool _has_timed_out;
    cog_network_message *_sent_message; // the one the task has not taken yet
    size_t _leaving_size; // the bytes of it and of the one before, which the task may be sending still
    int _close_code;      // 0 until the game closed it
    uint32_t _step; // counts what went out since the game closed it
}
@end

@implementation CogSocket

// ---- what the server sends

- (void)receive {
    [_task receiveMessageWithCompletionHandler:^(NSURLSessionWebSocketMessage *message, NSError *error) {
      if (error || !self->_websocket) return; // the task says why as it ends
      bool is_text = message.type == NSURLSessionWebSocketMessageTypeString;
      NSData *data = is_text ? [message.string dataUsingEncoding:NSUTF8StringEncoding] : message.data;
      if (cog_network_websocket_add_received(self->_websocket, data.bytes, data.length, is_text, true)) [self receive];
      else [self->_task cancelWithCloseCode:NSURLSessionWebSocketCloseCodeMessageTooBig reason:nil];
    }];
}

// ---- what the game sends

// Has the task send the oldest message once it has taken the one before, and close once there is none, where the game
// closed the WebSocket.
- (void)send {
    if (!_websocket || !_is_open || _sent_message) return;
    _sent_message = cog_network_websocket_take_unsent(_websocket);
    if (!_sent_message) {
        if (_close_code) [self sendLastPing];
        return;
    }
    _leaving_size += _sent_message->size;
    [self limitStep];
    const void *bytes = _sent_message->bytes;
    size_t size = _sent_message->size;
    NSURLSessionWebSocketMessage *message = [NSURLSessionWebSocketMessage alloc];
    if (_sent_message->is_text) {
        NSString *text = [[NSString alloc] initWithBytes:bytes length:size encoding:NSUTF8StringEncoding];
        message = [message initWithString:text];
    } else {
        message = [message initWithData:[NSData dataWithBytes:bytes length:size]];
    }
    [_task sendMessage:message
        completionHandler:^(NSError *error) {
          if (error || !self->_websocket) return;
          self->_leaving_size = self->_sent_message->size;
          [self finishSentMessage];
          [self send];
        }];
}

- (void)finishSentMessage {
    if (_sent_message) cog_network_websocket_finish_unsent(_websocket, _sent_message);
    _sent_message = nullptr;
}

// Closing the task drops what it has taken and not sent yet, and nothing tells how much that is. So a ping goes last,
// and the server's answer to it says that all before it has arrived.
- (void)sendLastPing {
    [self limitStep];
    [_task sendPingWithPongReceiveHandler:^(NSError *error) {
      if (!error) [self close];
    }];
}

// The task sends the close and ends, waiting for no answer.
- (void)close {
    [_task cancelWithCloseCode:(NSURLSessionWebSocketCloseCode)_close_code reason:nil];
}

// Once the game closed the WebSocket, and it is open, closes the task where nothing more goes out for too long.
- (void)limitStep {
    if (!_close_code || !_is_open) return;
    uint32_t step = ++_step;
    double seconds = cog_network_close_limit + (double)_leaving_size / slowest_rate;
    __weak CogSocket *limited = self;
    cog_network_builtin_run_after(seconds, ^{
      CogSocket *socket = limited;
      if (socket && socket->_step == step) [socket close];
    });
}

- (void)closeWithCode:(int)code {
    _close_code = code;
    // The message that is leaving has its limit from here.
    [self limitStep];
    [self send];
}

// ---- its opening and its end

- (void)URLSession:(NSURLSession *)session
          webSocketTask:(NSURLSessionWebSocketTask *)task
    didOpenWithProtocol:(NSString *)protocol {
    _is_open = true;
    cog_network_websocket_set_open(_websocket);
    [self receive];
    [self send];
}

// None is followed, as a browser follows none.
- (void)URLSession:(NSURLSession *)session
                          task:(NSURLSessionTask *)task
    willPerformHTTPRedirection:(NSHTTPURLResponse *)response
                    newRequest:(NSURLRequest *)redirected
             completionHandler:(void (^)(NSURLRequest *))follow {
    follow(nil);
}

- (void)URLSession:(NSURLSession *)session task:(NSURLSessionTask *)task didCompleteWithError:(NSError *)error {
    int code = _is_open ? (int)_task.closeCode : 0;
    // Once open, the newer loader calls every end a lost connection, over what it was, such as a message too large.
    if (_is_open) error = error.userInfo[NSUnderlyingErrorKey] ?: error;
    const char *reason = _has_timed_out ? "timed out" : cog_network_builtin_describe_error(error);
    if (code) reason = [[NSString alloc] initWithData:_task.closeReason encoding:NSUTF8StringEncoding].UTF8String;
    [self endWithCode:code ?: 1006 reason:reason];
}

- (void)endWithCode:(int)code reason:(const char *)reason {
    [self finishSentMessage];
    cog_network_lock(&lock);
    CFTypeRef client = _websocket->client;
    _websocket->client = nullptr;
    cog_network_unlock(&lock);
    cog_network_websocket_end(_websocket, code, "%s", reason ?: "");
    _websocket = nullptr;
    CFRelease(client);
}

- (void)open {
    const cog_websocket_desc *desc = &_websocket->desc;
    NSURL *url = [NSURL URLWithString:@(desc->url)];
    if (!url) {
        [self endWithCode:1006 reason:"NSURL takes no such url"];
        return;
    }
    NSMutableURLRequest *request = [NSMutableURLRequest requestWithURL:url];
    request.timeoutInterval = desc->timeout; // else 60 s
    _task = [cog_network_builtin_get_session() webSocketTaskWithRequest:request];
    _task.maximumMessageSize = desc->max_unread < NSIntegerMax ? (NSInteger)desc->max_unread : NSIntegerMax;
    _task.delegate = self;
    [_task resume];

    __weak CogSocket *timed = self;
    cog_network_builtin_run_after(desc->timeout - (core_api->get_time() - _websocket->called_at), ^{
      CogSocket *socket = timed;
      if (!socket || socket->_is_open) return;
      socket->_has_timed_out = true;
      [socket->_task cancel];
    });
}

@end

// ---- the game's side

void cog_network_builtin_open_websocket(cog_network_websocket *websocket) {
    CogSocket *socket = [CogSocket new];
    socket->_websocket = websocket;
    websocket->client = (void *)CFBridgingRetain(socket);
    dispatch_async(cog_network_builtin_get_queue(), ^{
      [socket open];
    });
}

// The websocket's client, or nil once it is ending.
static CogSocket *get_socket(const cog_network_websocket *websocket) {
    cog_network_lock(&lock);
    CogSocket *socket = (__bridge CogSocket *)websocket->client;
    cog_network_unlock(&lock);
    return socket;
}

void cog_network_builtin_send_websocket(cog_network_websocket *websocket) {
    CogSocket *socket = get_socket(websocket);
    dispatch_async(cog_network_builtin_get_queue(), ^{
      [socket send];
    });
}

void cog_network_builtin_close_websocket(cog_network_websocket *websocket, int code) {
    CogSocket *socket = get_socket(websocket);
    dispatch_async(cog_network_builtin_get_queue(), ^{
      [socket closeWithCode:code];
    });
}
