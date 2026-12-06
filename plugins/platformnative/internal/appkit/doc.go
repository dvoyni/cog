// Package appkit is platformnative's binding of macOS's AppKit, reached
// through the Objective-C runtime with purego and no cgo: the application,
// run without [NSApp run], its pump, windows hosting a CAMetalLayer the
// binding makes, titled, sized, shown, hidden, toggled into fullscreen and
// minimized, which tell their resizes, scale, minimize, focus and screen,
// their cursors, the mouse's events read as the pump dequeues them, the
// application's delegate, which keeps a quit as a notice and cancels it,
// holding a session end's until EndSession, and the mouse's events, ⌘Q and
// a logout made for platformnative's tests.
//
// Every message goes through purego.SyscallN over objc_msgSend, its
// selectors and classes looked up once by Load and kept in package
// variables, its words in one package-level argument array reused by every
// call. A message with a float argument or result goes through an
// NSInvocation made once per selector, its arguments set and its result read
// through package storage. The Go methods AppKit calls are registered once
// per process, and write what they receive into the package's notices, which
// the plugin's pump drains. None of it allocates once loaded, but the Go
// methods, through purego's callbacks, and the warp, through a typed
// function taking a CGPoint.
//
// Its memory is used from the main thread alone, with no lock: every call
// but Load is made there. Elsewhere than on macOS the package holds this
// comment.
package appkit
