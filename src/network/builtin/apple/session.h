// What Apple's requests and WebSockets share (network.h): the one NSURLSession, whose tasks both are, and the queue it
// answers on.

#ifndef COG_NETWORK_APPLE_SESSION_H
#define COG_NETWORK_APPLE_SESSION_H

#import <Foundation/Foundation.h>

// A serial queue of cog's, where the session answers and all that follows runs, so what the tasks share needs no lock.
dispatch_queue_t cog_network_builtin_get_queue(void);

// Runs block on the queue once seconds have passed.
void cog_network_builtin_run_after(double seconds, dispatch_block_t block);

// The session, which the first call makes and which keeps no cookie, cache or credential, in memory either. The queue's.
NSURLSession *cog_network_builtin_get_session(void);

// Why error came, for the log.
const char *cog_network_builtin_describe_error(NSError *error);

#endif // COG_NETWORK_APPLE_SESSION_H
