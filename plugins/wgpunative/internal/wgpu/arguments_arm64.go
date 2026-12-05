//go:build windows || linux || darwin

package wgpu

import (
	"unsafe"

	"github.com/ebitengine/purego"
)

// integerRegisters is how many integer registers AAPCS64 passes arguments
// in, x0 to x7.
const integerRegisters = 8

// arguments lowers a call's arguments to the words purego.SyscallN passes, by
// AAPCS64, which Linux, Apple and Windows on Arm share for what the binding
// passes: each integer or pointer in a register, a struct of 16 bytes or
// fewer in as many registers as it has words, and a larger one as a pointer
// to a copy the caller makes. No call of webgpu.h or wgpu.h passes more than
// eight words, so none reaches the stack, where Apple packs arguments
// unlike the others.
type arguments struct {
	words [integerRegisters]uintptr
	count int
}

// word passes one integer or pointer.
func (a *arguments) word(w uintptr) {
	if a.count == integerRegisters {
		panic("wgpu: a call passes more words than AAPCS64 has registers for")
	}
	a.words[a.count] = w
	a.count++
}

// value passes the struct of size bytes at p by value.
func (c *Caller) value(p unsafe.Pointer, size uintptr) {
	if size > 16 {
		c.word(c.copyIn(p, size))
		return
	}
	for offset := uintptr(0); offset < size; offset += 8 {
		c.word(*(*uintptr)(unsafe.Add(p, offset)))
	}
}

// call calls fn with the words passed since the last call, and answers what
// it returns in x0.
func (a *arguments) call(fn uintptr) uintptr {
	r, _, _ := purego.SyscallN(fn, a.words[:a.count]...)
	a.count = 0
	return r
}
