// Package sdl is sdl3's binding of SDL 3.4.22, called through purego with no
// cgo: the subset of SDL's functions the plugin calls, the types and
// constants they take, and Load, which opens the library and checks its
// version.
//
// It is written by hand against SDL's headers at release-3.4.22, which
// headers/SDL3 holds byte for byte, those that SDL_events.h, SDL_init.h,
// SDL_video.h, SDL_metal.h, SDL_mouse.h, SDL_hints.h, SDL_version.h,
// SDL_properties.h and SDL_error.h include, under SDL's zlib license beside
// them. Its tests compare every struct and constant with what the headers
// compile to.
//
// A call passes its arguments through purego.SyscallN in one slice the
// package reuses, so it allocates nothing. Every pointer it passes is into
// the package's own memory: a variable of the package's, which never moves,
// or its buffer of C strings, pinned. SDL keeps none of them after the call.
// The functions taking or answering a float, those answering a C string,
// which purego copies, and SDL_GetDesktopDisplayMode, answering SDL's own
// SDL_DisplayMode, which the binding copies at once, go through
// purego.RegisterFunc, so Go never turns a uintptr back into a pointer. SDL
// is the process's, and SDL wants every call but Load on the main thread, so
// the package's memory is used from there alone and needs no lock.
//
// Only Windows, Linux and macOS on amd64 and arm64 build it; elsewhere it
// holds this comment alone.
package sdl
