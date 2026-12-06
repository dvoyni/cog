// Package win32 is platformnative's binding of the Win32 calls it makes,
// through syscall.SyscallN over procedures resolved once by Load, never
// LazyProc.Call, which allocates. Every pointer it hands Windows is into this
// package's own storage, since a window procedure called back during a call
// can grow the calling goroutine's stack and move it under Windows; so every
// call is made on the one thread that runs the windows, with no lock.
//
// It builds on Windows alone, on amd64 and arm64; elsewhere it holds this
// comment.
package win32
