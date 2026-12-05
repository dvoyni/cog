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
// Strlen, the null-terminated string at Data. A nil Data is the null view
// when Length is Strlen and the empty one when it is 0.
type StringView struct {
	_      structs.HostLayout
	Data   unsafe.Pointer
	Length uintptr
}

// String answers a copy of the text v views: "" for the null and the empty
// view.
func (v StringView) String() string {
	if v.Data == nil {
		return ""
	}
	length := v.Length
	if length == Strlen {
		length = 0
		for *(*byte)(unsafe.Add(v.Data, length)) != 0 {
			length++
		}
	}
	return string(unsafe.Slice((*byte)(v.Data), length))
}

// ChainedStruct is WGPUChainedStruct, the head of every struct a chain
// extends another with.
type ChainedStruct struct {
	_     structs.HostLayout
	Next  *ChainedStruct
	SType SType
}
