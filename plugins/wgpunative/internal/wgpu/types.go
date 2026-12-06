//go:build (windows || linux || darwin) && (amd64 || arm64)

package wgpu

import (
	"structs"
	"unsafe"
)

// The types webgpu.h declares itself rather than from webgpu.yml.

// Bool is WGPUBool, a uint32 that is 0 or 1.
type Bool uint32

// StringView is WGPUStringView: Length bytes at Data, or, for a Length of
// Strlen, the null-terminated string at Data. A zero Data is the null view
// when Length is Strlen and the empty one when it is 0.
//
// Data is an address, not a pointer: wgpu-native passes an empty string as
// Rust's placeholder, 0x1, which the runtime aborts on where a pointer is
// declared. String follows it only when Length says it holds text.
type StringView struct {
	_      structs.HostLayout
	Data   uintptr
	Length uintptr
}

// String answers a copy of the text v views: "" for the null and the empty
// view, whatever Data is then.
func (v StringView) String() string {
	if v.Data == 0 || v.Length == 0 {
		return ""
	}
	length := v.Length
	if length == Strlen {
		data := *(*unsafe.Pointer)(unsafe.Pointer(&v.Data))
		length = 0
		for *(*byte)(unsafe.Add(data, length)) != 0 {
			length++
		}
	}
	return string(View[byte](v.Data, length))
}

// View answers the count Ts at data, memory wgpu-native holds, not copied:
// a mapped range, or an array it allocated into a struct it filled. A count
// of zero answers nil whatever data is, since wgpu-native then may answer
// an address that points at nothing, such as Rust's placeholder for an
// empty slice.
func View[T any](data, count uintptr) []T {
	if count == 0 {
		return nil
	}
	return unsafe.Slice((*T)(*(*unsafe.Pointer)(unsafe.Pointer(&data))), count)
}

// ChainedStruct is WGPUChainedStruct, the head of every struct a chain
// extends another with.
type ChainedStruct struct {
	_     structs.HostLayout
	Next  *ChainedStruct
	SType SType
}
