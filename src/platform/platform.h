// platform's private header: what platform offers the other modules.

#ifndef COG_PLATFORM_H
#define COG_PLATFORM_H

#include <stdint.h>

// ---- Files (architecture.md, Files)

// The writes and removes the file space has started that their file systems have not completed, those the game
// closed while pending included: suspending waits until none is left.
uint32_t cog_file_writes_in_flight(void);

#endif // COG_PLATFORM_H
