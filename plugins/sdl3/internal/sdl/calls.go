//go:build (windows || linux || darwin) && (amd64 || arm64)

package sdl

import (
	"runtime"
	"unsafe"

	"github.com/ebitengine/purego"
)

// maxArguments is the most words a function of the binding takes.
const maxArguments = 4

// words is the argument slice every call passes purego.SyscallN, reused, so
// a call allocates none. Every argument the binding passes is an integer or
// a pointer, which SyscallN passes alike on every target it builds for.
var words [maxArguments]uintptr

// call calls fn with the first n words, and answers what it returns in its
// first integer register.
func call(fn uintptr, n int) uintptr {
	r, _, _ := purego.SyscallN(fn, words[:n]...)
	return r
}

// boolResult answers a C bool r returns: its low byte alone, since nothing
// says what the rest of the register holds.
func boolResult(r uintptr) bool {
	return r&0xFF != 0
}

// boolWord answers b as the word a C bool argument is passed in.
func boolWord(b bool) uintptr {
	if b {
		return 1
	}
	return 0
}

// text holds the C strings the calls pass, copied in, null-terminated. Its
// buffer is pinned, so no address into it moves or dies under a call, and
// each call hands it out from its start again, since SDL copies what it
// keeps of a string.
var text struct {
	buffer []byte
	used   int
	// grown is set when a call outgrew the buffer, and the buffer before is
	// still pinned for the strings that call passed in it.
	grown  bool
	pinner runtime.Pinner
}

// startText hands the buffer out from its start, unpinning the buffers an
// earlier call outgrew.
func startText() {
	if text.grown {
		text.pinner.Unpin()
		text.pinner.Pin(&text.buffer[0])
		text.grown = false
	}
	text.used = 0
}

// cString answers the address of a null-terminated copy of s in the buffer.
func cString(s string) uintptr {
	if text.used+len(s)+1 > len(text.buffer) {
		grown := make([]byte, max(256, 2*len(text.buffer), len(s)+1))
		text.pinner.Pin(&grown[0])
		text.grown = text.buffer != nil
		text.buffer, text.used = grown, 0
	}
	start := text.used
	copy(text.buffer[start:], s)
	text.buffer[start+len(s)] = 0
	text.used += len(s) + 1
	return uintptr(unsafe.Pointer(&text.buffer[start]))
}
