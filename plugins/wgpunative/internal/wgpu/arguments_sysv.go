//go:build (linux || darwin) && amd64

package wgpu

import (
	"unsafe"

	"github.com/ebitengine/purego"
)

// integerRegisters is how many integer registers System V passes arguments
// in: rdi, rsi, rdx, rcx, r8 and r9.
const integerRegisters = 6

// arguments lowers a call's arguments to the words purego.SyscallN passes, by
// the System V AMD64 ABI that Linux and macOS share: each integer or pointer
// in the next free register, else on the stack; a struct of 16 bytes or
// fewer, all of whose words are integers, in as many registers if that many
// are free, else wholly on the stack; and a larger struct copied onto the
// stack, the arguments after it still taking the registers left. SyscallN
// passes its first six words in registers and the rest on the stack, so the
// registers' words are words[:6] and the stack's follow, and call zeroes the
// registers left when the stack is used.
type arguments struct {
	words                    [maxArguments]uintptr
	registerCount, stackSize int
}

// word passes one integer or pointer.
func (a *arguments) word(w uintptr) {
	if a.registerCount < integerRegisters {
		a.words[a.registerCount] = w
		a.registerCount++
		return
	}
	a.push(w)
}

// push passes one word on the stack.
func (a *arguments) push(w uintptr) {
	a.words[integerRegisters+a.stackSize] = w
	a.stackSize++
}

// value passes the struct of size bytes at p by value; the binding passes
// none holding a float, which System V would pass in a float register.
func (c *Caller) value(p unsafe.Pointer, size uintptr) {
	words := int((size + 7) / 8)
	inRegisters := size <= 16 && c.registerCount+words <= integerRegisters
	for i := range words {
		w := *(*uintptr)(unsafe.Add(p, i*8))
		if inRegisters {
			c.word(w)
		} else {
			c.push(w)
		}
	}
}

// call calls fn with the words passed since the last call, and answers what
// it returns in rax.
func (a *arguments) call(fn uintptr) uintptr {
	n := a.registerCount
	if a.stackSize > 0 {
		clear(a.words[a.registerCount:integerRegisters])
		n = integerRegisters + a.stackSize
	}
	r, _, _ := purego.SyscallN(fn, a.words[:n]...)
	a.registerCount, a.stackSize = 0, 0
	return r
}
