// PROTOTYPE, throwaway: the app's main for the iOS spike of cog#1182. It does
// what SDL_main.h's own main does on iOS, with the Go archive's export as the
// function: SDL_RunApp starts UIKit and calls SpikeMain on the main thread
// once launching finishes.
#include <stddef.h>

typedef int (*SDL_main_func)(int argc, char *argv[]);
extern int SDL_RunApp(int argc, char *argv[], SDL_main_func mainFunction, void *reserved);
extern int SpikeMain(int argc, char **argv); // the Go export, in libspike.a

int main(int argc, char *argv[]) {
	return SDL_RunApp(argc, argv, SpikeMain, NULL);
}
