// The NSURLSession of Apple's requests and WebSockets, and its queue (session.h).

#import "network/builtin/apple/session.h"

dispatch_queue_t cog_network_builtin_get_queue(void) {
    static dispatch_queue_t queue;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
      queue = dispatch_queue_create("cog network", dispatch_queue_attr_make_with_autorelease_frequency(
                                                       DISPATCH_QUEUE_SERIAL, DISPATCH_AUTORELEASE_FREQUENCY_WORK_ITEM));
    });
    return queue;
}

void cog_network_builtin_run_after(double seconds, dispatch_block_t block) {
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(seconds * NSEC_PER_SEC)), cog_network_builtin_get_queue(),
                   block);
}

NSURLSession *cog_network_builtin_get_session(void) {
    static NSURLSession *session;
    if (session) return session;
    NSURLSessionConfiguration *configuration = NSURLSessionConfiguration.ephemeralSessionConfiguration;
    configuration.HTTPCookieStorage = nil;
    configuration.URLCache = nil;
    configuration.URLCredentialStorage = nil;
    // Else 6 at once, or 4, and the others wait. With more than an int holds, iOS 15 sends none.
    configuration.HTTPMaximumConnectionsPerHost = INT32_MAX;
    // Else 7 days, after which the older loader ends an open WebSocket too.
    configuration.timeoutIntervalForResource = INT32_MAX;
    // The older loader, still the default, takes an answer in chunks that is cut between two of them for a whole one.
    if (@available(macOS 15.4, iOS 18.4, *)) configuration.usesClassicLoadingMode = NO;
    NSOperationQueue *operations = [NSOperationQueue new];
    operations.underlyingQueue = cog_network_builtin_get_queue();
    session = [NSURLSession sessionWithConfiguration:configuration delegate:nil delegateQueue:operations];
    return session;
}

const char *cog_network_builtin_describe_error(NSError *error) {
    // The code first, since the words are in the user's language, and may be cut.
    return [NSString stringWithFormat:@"%@ %ld: %@", error.domain, (long)error.code, error.localizedDescription]
        .UTF8String;
}
