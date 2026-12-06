//go:build amd64 || arm64

package appkit

import (
	"fmt"
	"runtime"
	"unsafe"

	"github.com/ebitengine/purego"
)

// The system's libraries the binding loads: the Objective-C runtime,
// Foundation and AppKit, and QuartzCore for CAMetalLayer.
const (
	libObjCPath    = "/usr/lib/libobjc.A.dylib"
	foundationPath = "/System/Library/Frameworks/Foundation.framework/Foundation"
	appKitPath     = "/System/Library/Frameworks/AppKit.framework/AppKit"
	quartzCorePath = "/System/Library/Frameworks/QuartzCore.framework/QuartzCore"
)

// maxWords is the most words a call of the binding passes: a message's
// receiver and selector, and its arguments.
const maxWords = 7

// words is the argument slice every call passes purego.SyscallN, reused, so
// a call allocates none. A Go method AppKit calls inside a call may use it
// again, since SyscallN has read it by then.
var words [maxWords]uintptr

// The runtime's functions, found by Load.
var (
	msgSend, autoreleasePoolPush, autoreleasePoolPop uintptr
	objectGetIvar, objectSetIvar                     uintptr
)

// library opens the library at path, or answers why not.
func library(path string) (uintptr, error) {
	handle, err := purego.Dlopen(path, purego.RTLD_NOW|purego.RTLD_GLOBAL)
	if err != nil {
		return 0, fmt.Errorf("appkit: loading %s: %w", path, err)
	}
	return handle, nil
}

// symbol answers the address of the function or data symbol name in
// library, or why it is missing.
func symbol(library uintptr, name string) (uintptr, error) {
	address, err := purego.Dlsym(library, name)
	if err != nil {
		return 0, fmt.Errorf("appkit: finding %s: %w", name, err)
	}
	return address, nil
}

// call calls fn with the first n words, and answers its first integer
// register.
func call(fn uintptr, n int) uintptr {
	r, _, _ := purego.SyscallN(fn, words[:n]...)
	return r
}

// send sends object the message selector, of no argument.
func send(object, selector uintptr) uintptr {
	words[0], words[1] = object, selector
	return call(msgSend, 2)
}

// send1 sends object the message selector with a.
func send1(object, selector, a uintptr) uintptr {
	words[0], words[1], words[2] = object, selector, a
	return call(msgSend, 3)
}

// send2 sends object the message selector with a and b.
func send2(object, selector, a, b uintptr) uintptr {
	words[0], words[1], words[2], words[3] = object, selector, a, b
	return call(msgSend, 4)
}

// send3 sends object the message selector with a, b and c.
func send3(object, selector, a, b, c uintptr) uintptr {
	words[0], words[1], words[2], words[3], words[4] = object, selector, a, b, c
	return call(msgSend, 5)
}

// send4 sends object the message selector with a, b, c and d.
func send4(object, selector, a, b, c, d uintptr) uintptr {
	words[0], words[1], words[2], words[3], words[4], words[5] = object, selector, a, b, c, d
	return call(msgSend, 6)
}

// boolResult answers the BOOL r returns: its low byte alone, since nothing
// says what the rest of the register holds.
func boolResult(r uintptr) bool { return r&0xFF != 0 }

// PushPool pushes an autorelease pool, which PopPool pops, releasing what
// was autoreleased meanwhile.
func PushPool() uintptr {
	return call(autoreleasePoolPush, 0)
}

// PopPool pops pool, which PushPool answered.
func PopPool(pool uintptr) {
	words[0] = pool
	call(autoreleasePoolPop, 1)
}

// Release releases object, an Objective-C object the caller owns.
func Release(object uintptr) {
	send(object, selRelease)
}

// text holds the C strings the calls pass, copied in, null-terminated. Its
// buffer is pinned, so no address into it moves or dies under a call, and
// each call hands it out from its start again, since what takes a string
// copies what it keeps of it.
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

// reserveText hands out the next n bytes of the buffer, n at least 1, for a
// call to pass or to copy into.
func reserveText(n int) []byte {
	if text.used+n > len(text.buffer) {
		grown := make([]byte, max(256, 2*len(text.buffer), n))
		text.pinner.Pin(&grown[0])
		text.grown = text.buffer != nil
		text.buffer, text.used = grown, 0
	}
	start := text.used
	text.used += n
	return text.buffer[start:text.used:text.used]
}

// cString answers the address of a null-terminated copy of s in the buffer.
func cString(s string) uintptr {
	reserved := reserveText(len(s) + 1)
	reserved[copy(reserved, s)] = 0
	return uintptr(unsafe.Pointer(&reserved[0]))
}

// nsString answers an autoreleased NSString of s, made through the text
// buffer, which a pool the caller pushed releases.
func nsString(s string) uintptr {
	return send1(classNSString, selStringWithUTF8String, cString(s))
}
