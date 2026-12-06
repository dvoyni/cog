//go:build (windows || linux || darwin) && (amd64 || arm64)

package wgpu

import (
	"sync"
	"testing"
	"unsafe"
)

// danglingView is the WGPUStringView wgpu-native passes for an empty
// message: Rust's placeholder address for an empty slice, 0x1, and a length
// of zero. Its words are written out, not a StringView, so that what the
// test passes does not depend on how the binding declares one.
var danglingView = [2]uintptr{1, 0}

// growStack recurses through depth frames of a kilobyte each, so the
// goroutine's stack is copied to a larger one on the way down.
//
//go:noinline
func growStack(depth int) byte {
	var frame [1024]byte
	frame[depth%len(frame)] = byte(depth)
	if depth == 0 {
		return frame[0]
	}
	return frame[depth%len(frame)] + growStack(depth-1)
}

// trampolineMessages records what the test's trampolines handed their
// handlers, the C functions made once for the test binary, since a process
// can make few.
var trampolineMessages struct {
	bufferMap, log           string
	bufferMapCalls, logCalls int
}

var testTrampolines = sync.OnceValue(func() [2]uintptr {
	m := &trampolineMessages
	return [2]uintptr{
		NewBufferMapCallback(func(_ MapAsyncStatus, message StringView, _, _ uintptr) {
			growStack(256)
			m.bufferMap, m.bufferMapCalls = message.String(), m.bufferMapCalls+1
		}),
		NewLogCallback(func(_ LogLevel, message StringView, _ uintptr) {
			growStack(256)
			m.log, m.logCalls = message.String(), m.logCalls+1
		}),
	}
})

// callOnAFreshStack calls fn, a C function, through c as wgpu-native would,
// passing words before and after danglingView by value, on a new goroutine,
// whose stack starts small enough that the callback's recursion copies it.
func callOnAFreshStack(c *Caller, fn uintptr, before, after []uintptr) {
	done := make(chan struct{})
	go func() {
		defer close(done)
		c.Reset()
		for _, w := range before {
			c.word(w)
		}
		view := danglingView
		c.value(unsafe.Pointer(&view), unsafe.Sizeof(view))
		for _, w := range after {
			c.word(w)
		}
		c.call(fn)
	}()
	<-done
}

// TestATrampolineTakesAnEmptyMessageWgpuNativePointsAtNothing calls the
// buffer map's generated trampoline and the log's hand-written one with the
// empty message wgpu-native passes, its data 0x1, while the handler grows
// the stack: the runtime aborts the process with "invalid pointer found on
// stack" if 0x1 sits anywhere a pointer is declared, as it did on Windows
// inside wgpuQueueSubmit.
func TestATrampolineTakesAnEmptyMessageWgpuNativePointsAtNothing(t *testing.T) {
	trampolines := testTrampolines()
	c := &Caller{}
	defer c.Free()
	m := &trampolineMessages
	m.bufferMap, m.log = "unset", "unset"
	callOnAFreshStack(c, trampolines[0], []uintptr{uintptr(MapAsyncStatusSuccess)}, []uintptr{7, 0})
	callOnAFreshStack(c, trampolines[1], []uintptr{uintptr(LogLevelWarn)}, []uintptr{7})
	if m.bufferMapCalls != 1 || m.bufferMap != "" {
		t.Errorf("the buffer map's handler ran %d times and read %q, want once and \"\"", m.bufferMapCalls, m.bufferMap)
	}
	if m.logCalls != 1 || m.log != "" {
		t.Errorf("the log's handler ran %d times and read %q, want once and \"\"", m.logCalls, m.log)
	}
}
