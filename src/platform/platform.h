// platform's private header: what platform offers the other modules and each system's driver of the main loop.

#ifndef COG_PLATFORM_H
#define COG_PLATFORM_H

#include "cog.h"

#include <stddef.h>
#include <stdint.h>

// The main loop (architecture.md, Main loop and Threading). Each system's driver runs cog_loop_frame on the main
// thread, once per display frame: cog_run's own loop while windowless, the display link, requestAnimationFrame,
// cog_test_step. A frame runs the four steps:
//
// 1. cog_hooks.begin_frame: pending window changes, the window made if needed, events processed and input recorded.
// 2. The work queued with cog_loop_queue, in order; then, where there are no workers, background items within the
//    budget, by cog_hooks.clock.
// 3. Unless an update is running: the target from cog_hooks.acquire, the render callback given it, then
//    cog_hooks.present. With no target, as when windowless or minimised, nothing renders.
// 4. Unless an update is running: the updates due by cog_hooks.clock, in one job on a worker, or inline where there
//    are no workers, each followed by the high-priority items it left.
//
// Update k falls due at k steps of 1/rate seconds after the loop started, counted from there rather than from summed
// sleeps, so late frames and slow updates are caught up; beyond max_lag's worth of updates, those owed are dropped.

// The hooks a frame calls. The system's window, events, input and surface code fills them before the loop starts,
// and tests put a fake clock and surface in their place. NULL does nothing, and acquire's NULL renders nothing.
typedef struct cog_loop_hooks {
    double (*clock)(void);              // the loop's time, in seconds: cog_get_time unless replaced
    void (*begin_frame)(void);          // step 1
    cog_gfx_texture (*acquire)(void);   // step 3: this frame's target, or 0 to render nothing this frame
    void (*present)(void);              // step 3, after the render callback: submits and presents
} cog_loop_hooks;

extern cog_loop_hooks cog_hooks;

// Starts the loop: logs cog's version, and counts updates from cog_hooks.clock's time. Called once, before the first
// frame, by cog_run.
void cog_loop_start(void);

// Runs one frame on the main thread. False once the engine has quit, when it runs nothing.
bool cog_loop_frame(void);

// Waits for the running update job, if any, to finish: for tests' steps, and for cog_run as it ends.
void cog_loop_wait_for_update(void);

// For a driver without a display to pace it: when the next frame has something to do, by cog_hooks.clock, and the
// word that moves when that changes sooner, as when an update ends or the game quits. A driver reads the word, then
// the time, and sleeps until either changes.
double cog_loop_next_frame_time(void);
extern volatile uint32_t cog_loop_signal;

// Queues fn to run on the main thread at step 2 of the next frame, after the work queued before it, with a copy of
// size bytes from data, aligned for any C type; the copy lives until fn returns. From any thread: resource uploads
// and their updates, and whatever else belongs on the main thread. Work queued before cog_run is applied in its first
// frame, before the first update and render.
void cog_loop_queue(void (*fn)(void *data), const void *data, size_t size);

// ---- Files (architecture.md, Files)

// The writes and removes the file space has started that their file systems have not completed, those the game
// closed while pending included: suspending waits until none is left.
uint32_t cog_file_writes_in_flight(void);

// The disk file systems' folders (architecture.md, Files: Disk roots), each system's own, from cog_alloc and without a
// trailing slash: the folder the game's files ship in, and the OS's per-user data folder, which the apps' folders sit
// in. NULL when the system cannot tell, failing call with why.
char *cog_disk_files_folder(const char *call);
char *cog_disk_user_folder(const char *call);

// POSIX's: the folder under, such as "Library/Application Support", in the user's home, HOME or else the user
// database's, from cog_alloc and without a trailing slash; NULL when neither gives a home, failing call.
char *cog_disk_home_folder(const char *call, const char *under);

// Whether every name of full past its first from bytes, those the game gave, matches the one on disk exactly. A name
// the system cannot look up, such as a missing one, leaves the operation to find out. Each system's own.
bool cog_disk_same_case(char *full, size_t from);

// Apple's: the folder an executable at path ships its files in, from cog_alloc. A macOS bundle's Contents/Resources
// when path lies in its Contents/MacOS, else path's folder, as an iOS bundle has it.
char *cog_disk_files_folder_of(const char *executable);

#endif // COG_PLATFORM_H
