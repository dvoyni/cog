//go:build (windows || linux || darwin) && (amd64 || arm64)

package wgpu

import (
	"strings"
	"testing"
	"unsafe"
)

// inBlock says whether the address p is inside one of c's chunks.
func inBlock(c *Caller, p uintptr) bool {
	for _, chunk := range c.block.chunks {
		start := uintptr(unsafe.Pointer(&chunk[0]))
		if p >= start && p < start+uintptr(len(chunk))*8 {
			return true
		}
	}
	return false
}

func TestTheBlockHandsOutZeroedAlignedMemoryAndGrowsPastAChunk(t *testing.T) {
	c := &Caller{}
	defer c.Free()
	first := New[BufferDescriptor](c)
	first.Size = 7
	label := c.String("a label")
	if label.String() != "a label" || !inBlock(c, label.Data) {
		t.Errorf("String answered %q, in the block %v; want a copy of %q in it", label.String(), inBlock(c, label.Data), "a label")
	}
	if data := c.Bytes([]byte("some bytes")); !inBlock(c, uintptr(data)) || string(unsafe.Slice((*byte)(data), 10)) != "some bytes" {
		t.Errorf("Bytes answered %p, in the block %v; want a copy of %q in it", data, inBlock(c, uintptr(data)), "some bytes")
	}
	if none := c.Bytes(nil); none != nil {
		t.Errorf("Bytes(nil) answered %p, want nil", none)
	}
	if empty := c.String(""); empty != (StringView{}) {
		t.Errorf("String(\"\") answered %+v, want the empty view", empty)
	}
	entries := Slice[BindGroupEntry](c, 3)
	if uintptr(unsafe.Pointer(&entries[0]))%8 != 0 || !inBlock(c, uintptr(unsafe.Pointer(&entries[0]))) {
		t.Error("Slice answered entries unaligned or outside the block")
	}
	if Slice[BindGroupEntry](c, 0) != nil {
		t.Error("Slice of none answered memory")
	}
	big := Slice[uint64](c, 4*chunkWords)
	if len(c.block.chunks) < 2 || !inBlock(c, uintptr(unsafe.Pointer(&big[0]))) {
		t.Errorf("a slice past a chunk left %d chunks, in the block %v", len(c.block.chunks), inBlock(c, uintptr(unsafe.Pointer(&big[0]))))
	}
	if first.Size != 7 {
		t.Error("growing the block moved what it handed out before")
	}
	chunks := len(c.block.chunks)
	c.Reset()
	again := New[BufferDescriptor](c)
	if unsafe.Pointer(again) != unsafe.Pointer(first) || again.Size != 0 {
		t.Errorf("after Reset, New answered %p holding %d, want %p zeroed", again, again.Size, first)
	}
	Slice[uint64](c, 4*chunkWords)
	if len(c.block.chunks) != chunks {
		t.Errorf("after Reset, the same allocations made %d chunks, want the %d made before", len(c.block.chunks), chunks)
	}
}

func TestStringViewReadsANullTerminatedString(t *testing.T) {
	c := &Caller{}
	defer c.Free()
	text := uintptr(c.Bytes([]byte("terminated\x00ignored")))
	view := StringView{Data: text, Length: Strlen}
	if got := view.String(); got != "terminated" {
		t.Errorf("a view of Strlen read %q, want %q", got, "terminated")
	}
	if got := (StringView{Length: Strlen}).String(); got != "" {
		t.Errorf("the null view read %q, want \"\"", got)
	}
	sized := StringView{Data: text, Length: 4}
	if got := sized.String(); got != "term" || strings.Contains(got, "\x00") {
		t.Errorf("a view of 4 bytes read %q, want %q", got, "term")
	}
}

// TestNothingFollowsAnAddressOfNothing reads what wgpu-native answers for an
// empty string or array, Rust's placeholder address and a length of zero,
// which points at nothing.
func TestNothingFollowsAnAddressOfNothing(t *testing.T) {
	if got := (StringView{Data: 1, Length: 0}).String(); got != "" {
		t.Errorf("an empty view at 0x1 read %q, want \"\"", got)
	}
	if got := View[FeatureName](4, 0); got != nil {
		t.Errorf("an empty array at 0x4 answered %v, want nil", got)
	}
}
