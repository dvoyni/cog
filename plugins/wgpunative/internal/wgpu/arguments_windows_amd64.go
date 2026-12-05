package wgpu

import (
	"unsafe"

	"github.com/ebitengine/purego"
)

// arguments lowers a call's arguments to the words purego.SyscallN passes, by
// the Windows x64 convention: every argument in one slot, the first four in
// registers and the rest on the stack, which syscall.SyscallN lays out, and a
// struct of other than 1, 2, 4 or 8 bytes as a pointer to a copy the caller
// makes.
type arguments struct {
	words [maxArguments]uintptr
	count int
}

// word passes one integer or pointer.
func (a *arguments) word(w uintptr) {
	a.words[a.count] = w
	a.count++
}

// value passes the struct of size bytes at p by value.
func (c *Caller) value(p unsafe.Pointer, size uintptr) {
	switch size {
	case 1:
		c.word(uintptr(*(*uint8)(p)))
	case 2:
		c.word(uintptr(*(*uint16)(p)))
	case 4:
		c.word(uintptr(*(*uint32)(p)))
	case 8:
		c.word(*(*uintptr)(p))
	default:
		c.word(c.copyIn(p, size))
	}
}

// call calls fn with the words passed since the last call, and answers what
// it returns in rax.
func (a *arguments) call(fn uintptr) uintptr {
	r, _, _ := purego.SyscallN(fn, a.words[:a.count]...)
	a.count = 0
	return r
}
