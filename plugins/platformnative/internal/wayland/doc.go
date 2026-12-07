// Package wayland is platformnative's binding of the system's
// libwayland-client, through purego with no cgo and no variadic call, with
// the extension protocols' tables in Go.
//
// Load opens libwayland-client.so.0 once per process, and LoadCursorLibrary
// libwayland-cursor.so.0, which draws a cursor theme's images, where the
// compositor shows no cursor by its shape. Requests go through
// libwayland 1.10's array call, wl_proxy_marshal_array_constructor_versioned,
// from one reused wl_argument array, so that a request allocates nothing and
// runs on every libwayland a player has, the Steam Runtime's 1.18 among
// them. Events go through one dispatcher, a purego callback made once,
// which every proxy is given with Listen and a tag of its owner's choosing:
// it copies each event, strings and arrays included, into a buffer the
// package reuses, and returns, and its owner reads them with Events once
// libwayland has dispatched. The core interfaces are libwayland's own
// exported tables; xdg-shell's are package variables built in Go, which
// libwayland may keep the addresses of, since Go moves no package variable.
//
// LoadLibdecor opens the system's libdecor-0.so.0, which makes a toplevel
// with decorations where the compositor draws none, through the plugin it
// loads, GTK's or Cairo's. Its callbacks, made once, buffer a frame's
// configure and close as the dispatcher buffers an event, with the tag the
// frame was made with, and its configure callback acknowledges the
// configure too, which libdecor frees as the callback returns.
//
// The package's memory is used from one goroutine, the main thread, with no
// lock: every call is made there, and libwayland dispatches the default
// queue, where every proxy of the package's and libdecor's stays, only from
// Read, Roundtrip and LibdecorContext.Dispatch, on the thread that calls
// them. NewLibdecorContextOffMainThread alone makes its call on another OS
// thread, while the calling one waits.
//
// The package builds for Linux on amd64 and arm64 alone; elsewhere it holds
// this comment.
package wayland
