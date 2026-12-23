// Apple's systems' requests (network.h), each a task of the one NSURLSession, on its queue (session.h).

#import "network/builtin/apple/session.h"

#include "core/api.h"
#include "network/builtin/network.h"

// ---- a request the session sends

// The delegate of its own task, which holds it until the task ends.
@interface CogTransfer : NSObject <NSURLSessionDataDelegate> {
@public
    cog_network_request *_request;
    NSURLSessionTask *_task;
    const char *_reason; // why cog gave it up; NULL where it has not, or where the game closed it
}
- (void)giveUpFor:(const char *)reason;
@end

static NSMutableSet<CogTransfer *> *transfers_under_way; // the queue's own

static bool has_scheme(NSURL *url, NSString *scheme) {
    return [url.scheme caseInsensitiveCompare:scheme] == NSOrderedSame;
}

static int get_port(NSURL *url) {
    return url.port ? url.port.intValue : has_scheme(url, @"https") ? 443 : 80;
}

// Whether both are of one server, under one scheme.
static bool is_same_origin(NSURL *a, NSURL *b) {
    return has_scheme(a, b.scheme) && get_port(a) == get_port(b) &&
           [a.host caseInsensitiveCompare:b.host] == NSOrderedSame;
}

@implementation CogTransfer

// Ends the task, and the request with it once the session says that it has ended.
- (void)giveUpFor:(const char *)reason {
    if (!_reason) _reason = reason;
    [_task cancel];
}

// The session's own redirect, but from https:// to https:// alone, with HEAD still a HEAD after a 303, which older
// systems make a GET, and with the Authorization the session leaves out, where it goes to the server it was meant for.
- (void)URLSession:(NSURLSession *)session
                          task:(NSURLSessionTask *)task
    willPerformHTTPRedirection:(NSHTTPURLResponse *)response
                    newRequest:(NSURLRequest *)redirected
             completionHandler:(void (^)(NSURLRequest *))follow {
    bool is_plain = has_scheme(redirected.URL, @"http");
    if (!has_scheme(redirected.URL, @"https") && (!is_plain || has_scheme(response.URL, @"https"))) {
        [self giveUpFor:is_plain ? "redirected from https:// to http://" : "redirected to neither https:// nor http://"];
        follow(nil);
        return;
    }
    NSMutableURLRequest *next = [redirected mutableCopy];
    NSURLRequest *original = task.originalRequest;
    if ([original.HTTPMethod isEqualToString:@"HEAD"]) next.HTTPMethod = @"HEAD";
    if (is_same_origin(original.URL, next.URL))
        [next setValue:[original valueForHTTPHeaderField:@"Authorization"] forHTTPHeaderField:@"Authorization"];
    follow(next);
}

// The answer's body, unpacked, as it comes.
- (void)URLSession:(NSURLSession *)session dataTask:(NSURLSessionDataTask *)task didReceiveData:(NSData *)data {
    [data enumerateByteRangesUsingBlock:^(const void *bytes, NSRange range, BOOL *stop) {
      *stop = !cog_network_request_add_answer(self->_request, bytes, range.length);
      if (*stop) [task cancel];
    }];
}

- (void)URLSession:(NSURLSession *)session task:(NSURLSessionTask *)task didCompleteWithError:(NSError *)error {
    if (_reason) cog_network_request_fail(_request, "%s", _reason);
    else if (error) cog_network_request_fail(_request, "%s", cog_network_builtin_describe_error(error));
    else cog_network_request_finish(_request, (int)((NSHTTPURLResponse *)task.response).statusCode);
    [transfers_under_way removeObject:self];
}

@end

// ---- sending

static NSURLRequest *make_url_request(const cog_request_desc *desc) {
    NSURL *url = [NSURL URLWithString:@(desc->url)];
    if (!url) return nil;
    NSMutableURLRequest *made = [NSMutableURLRequest requestWithURL:url];
    made.HTTPMethod = @(desc->method);
    made.timeoutInterval = desc->timeout; // without progress, else 60 s
    for (uint32_t i = 0; i < desc->header_count; i++)
        [made addValue:@(desc->headers[i].value) forHTTPHeaderField:@(desc->headers[i].name)];
    // A copy, which the session may hold for longer than the request lives.
    if (desc->body.size) made.HTTPBody = [NSData dataWithBytes:desc->body.ptr length:desc->body.size];
    return made;
}

static void start_transfer(cog_network_request *request) {
    NSURLRequest *url_request = make_url_request(&request->desc);
    if (!url_request) {
        cog_network_request_fail(request, "NSURL takes no such url");
        return;
    }
    CogTransfer *transfer = [CogTransfer new];
    transfer->_request = request;
    transfer->_task = [cog_network_builtin_get_session() dataTaskWithRequest:url_request];
    transfer->_task.delegate = transfer;
    if (!transfers_under_way) transfers_under_way = [NSMutableSet new];
    [transfers_under_way addObject:transfer];
    [transfer->_task resume];

    // The session's own limit on the whole of a request is one for all of them.
    double left = request->desc.timeout - (core_api->get_time() - request->sent_at);
    __weak CogTransfer *timed = transfer;
    cog_network_builtin_run_after(left, ^{
      [timed giveUpFor:"timed out"];
    });
}

// ---- the game's side

void cog_network_builtin_send_request(cog_network_request *request) {
    dispatch_async(cog_network_builtin_get_queue(), ^{
      start_transfer(request);
    });
}

// is_closed, which is set, tells the queue which.
void cog_network_builtin_cancel_request(cog_network_request *) {
    dispatch_async(cog_network_builtin_get_queue(), ^{
      for (CogTransfer *transfer in transfers_under_way)
          if (__atomic_load_n(&transfer->_request->is_closed, __ATOMIC_ACQUIRE)) [transfer->_task cancel];
    });
}
