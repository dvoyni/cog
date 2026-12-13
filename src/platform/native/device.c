// Platform info and the device calls on the native systems whose own answers come with their tickets: Linux's with
// #1611, iOS's with #1647 and Android's with #1662. Until then they tell nothing and do nothing.

#include "platform/platform.h"

void cog_system_read_info(cog_system_info *) {}
uint64_t cog_system_ram_available(void) { return 0; }
void cog_system_open_url(const char *) {}
void cog_system_keep_awake(bool) {}
void cog_system_vibrate(float, float) {}
void cog_system_poll_low_memory(void) {}
