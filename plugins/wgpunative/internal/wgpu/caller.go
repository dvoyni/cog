//go:build (windows || linux || darwin) && (amd64 || arm64)

package wgpu

import (
	"runtime"
	"unsafe"
)

// chunkWords is the size of a Caller's first chunk of memory, in words: room
// for a render pipeline's descriptor tree several times over.
const chunkWords = 1024

// maxArguments is the most words purego.SyscallN passes, its maxArgs on
// every target the binding builds for.
const maxArguments = 32

// A Caller calls wgpu-native: every function of the binding is a method of
// it. It reuses the slice of words it passes purego.SyscallN, so a call
// allocates nothing, and it holds the block descriptors are written into,
// memory allocated once and pinned once, so that no Go address a call passes
// moves or dies under it.
//
// Every pointer a call passes, and every pointer written into a descriptor,
// points into the Caller's block, through New, Slice, String and Bytes, or
// into memory wgpu-native allocated: never at a Go variable, whose stack may
// move before the C call, nor at other Go memory, which nothing pins. wgpu-native
// keeps no descriptor pointer after the call, so Reset may hand the block out
// again once the call returns.
//
// The zero Caller is ready to use. One goroutine uses a Caller at a time,
// and it is never copied. Free unpins its block; a Caller garbage collected
// unfreed makes the runtime panic.
type Caller struct {
	arguments
	block block
}

// Reset hands the block out from its start again. Whatever New, Slice,
// String and Bytes answered before is overwritten by what they answer after. The copy
// of a struct a call passes by value as a pointer takes block memory too, so
// a Caller is Reset before each descriptor it builds.
func (c *Caller) Reset() {
	c.block.chunk, c.block.used = 0, 0
}

// Free unpins the block. The Caller is not used again.
func (c *Caller) Free() {
	c.block.pinner.Unpin()
	c.block = block{}
}

// New answers a zeroed T in c's block.
func New[T any](c *Caller) *T {
	var zero T
	return (*T)(c.block.alloc(unsafe.Sizeof(zero), unsafe.Alignof(zero)))
}

// Slice answers n zeroed Ts in c's block; nil for none.
func Slice[T any](c *Caller, n int) []T {
	if n == 0 {
		return nil
	}
	var zero T
	return unsafe.Slice((*T)(c.block.alloc(unsafe.Sizeof(zero)*uintptr(n), unsafe.Alignof(zero))), n)
}

// String answers a view of s copied into c's block, which is pinned, so its
// address may be held as an integer; the empty view for "".
func (c *Caller) String(s string) StringView {
	if s == "" {
		return StringView{}
	}
	data := c.block.alloc(uintptr(len(s)), 1)
	copy(unsafe.Slice((*byte)(data), len(s)), s)
	return StringView{Data: uintptr(data), Length: uintptr(len(s))}
}

// Bytes answers the address of data copied into c's block, for a call that
// passes bytes, such as a write; nil for no data. The block grows to hold the
// largest copies and keeps what it grew to.
func (c *Caller) Bytes(data []byte) unsafe.Pointer {
	if len(data) == 0 {
		return nil
	}
	copied := c.block.alloc(uintptr(len(data)), 1)
	copy(unsafe.Slice((*byte)(copied), len(data)), data)
	return copied
}

// copyIn copies size bytes at p into c's block, for a struct a call passes by
// value as a pointer to a copy, and answers the copy's address.
func (c *Caller) copyIn(p unsafe.Pointer, size uintptr) uintptr {
	data := c.block.alloc(size, 8)
	copy(unsafe.Slice((*byte)(data), size), unsafe.Slice((*byte)(p), size))
	return uintptr(data)
}

// block is a Caller's memory: chunks of words, each allocated once and pinned
// once, handed out in order from the first after each Reset. A chunk holds no
// pointer the garbage collector reads, so what is written into it points only
// into the block or at C memory, which keeps alive what it points at.
type block struct {
	chunks [][]uint64
	// chunk is the index of the chunk being handed out, and used how many of
	// its words are.
	chunk, used int
	pinner      runtime.Pinner
}

// alloc answers size zeroed bytes aligned to align, which is at most 8.
func (b *block) alloc(size, align uintptr) unsafe.Pointer {
	if align > 8 {
		panic("wgpu: a block holds nothing aligned past 8 bytes")
	}
	words := max(1, int((size+7)/8))
	if len(b.chunks) == 0 {
		b.grow(max(words, chunkWords))
	}
	for len(b.chunks[b.chunk])-b.used < words {
		if b.chunk+1 == len(b.chunks) {
			b.grow(max(words, 2*len(b.chunks[b.chunk])))
		}
		b.chunk, b.used = b.chunk+1, 0
	}
	taken := b.chunks[b.chunk][b.used : b.used+words]
	b.used += words
	clear(taken)
	return unsafe.Pointer(&taken[0])
}

// grow adds a chunk of words, pinned.
func (b *block) grow(words int) {
	chunk := make([]uint64, words)
	b.pinner.Pin(&chunk[0])
	b.chunks = append(b.chunks, chunk)
}

// boolWord is a WGPUBool as a call passes it.
func boolWord(b bool) uintptr {
	if b {
		return 1
	}
	return 0
}
