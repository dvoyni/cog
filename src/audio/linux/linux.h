// audio's Linux code that miniaudio.c reaches.

#ifndef COG_AUDIO_LINUX_H
#define COG_AUDIO_LINUX_H

// Frees what a system library allocated with libc's malloc, such as ALSA's device hints: libc's free.
void cog_audio_free_from_system(void *ptr);

#endif // COG_AUDIO_LINUX_H
