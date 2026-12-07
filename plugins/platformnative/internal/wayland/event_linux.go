//go:build amd64 || arm64

package wayland

import "unsafe"

// maxEventArguments is the most arguments an event the package buffers
// carries: wl_output.geometry's 8.
const maxEventArguments = 8

// Event is one event libwayland dispatched, as the dispatcher buffered it.
type Event struct {
	// Tag is what its proxy was given to Listen with, and Proxy the proxy.
	Tag   uintptr
	Proxy Proxy
	// Opcode is the event's, as its interface numbers it.
	Opcode uint32
	// arguments are its arguments in order: an integer as libwayland gave
	// it, or for a string or an array where its bytes begin in the buffer,
	// in the high half, and how many there are.
	arguments [maxEventArguments]uint64
}

// Uint answers argument index, a uint, a file descriptor or an enum.
func (e *Event) Uint(index int) uint32 { return uint32(e.arguments[index]) }

// Object answers argument index, an object, as the proxy libwayland gave
// it: 0 for none, or for one the client destroyed since.
func (e *Event) Object(index int) Proxy { return Proxy(e.arguments[index]) }

// Int answers argument index, an int or a fixed-point number's bits.
func (e *Event) Int(index int) int32 { return int32(uint32(e.arguments[index])) }

// Bytes answers argument index, a string without its null or an array. It
// aliases the package's buffer, valid until ClearEvents.
func (e *Event) Bytes(index int) []byte {
	start := e.arguments[index] >> 32
	length := e.arguments[index] & 0xFFFFFFFF
	return eventBuffer.bytes[start : start+length]
}

// eventBuffer is what the dispatcher has buffered since the last
// ClearEvents: the events, and the bytes of their strings and arrays. Their
// capacity is kept, so that the dispatcher allocates nothing once they have
// grown to a pump's events.
var eventBuffer struct {
	events []Event
	bytes  []byte
}

// Events answers the events dispatched since the last ClearEvents, by
// libwayland in Read and Roundtrip or fed to Dispatch, in the order
// dispatched. They are valid until ClearEvents.
func Events() []Event { return eventBuffer.events }

// ClearEvents empties the buffer, keeping its capacity, once its owner has
// read the events.
func ClearEvents() {
	eventBuffer.events = eventBuffer.events[:0]
	eventBuffer.bytes = eventBuffer.bytes[:0]
}

// dispatcher is Dispatch made a C function, once, by Load.
var dispatcher uintptr

// Dispatch is the dispatcher libwayland calls for every event of a proxy
// Listen was given: implementation is the proxy's tag, proxy the proxy,
// opcode the event's, msg the address of the wl_message describing it, and
// args the address of its wl_argument array. It buffers the event, copying
// its strings and arrays, which libwayland frees as it returns, and answers
// 0. A test feeds it events shaped as libwayland's, through the address of
// the message Interface.Event answers.
func Dispatch(implementation, proxy, opcode, msg, args uintptr) uintptr {
	event := Event{Tag: implementation, Proxy: Proxy(proxy), Opcode: uint32(opcode)}
	signature := *castPointer[uintptr](msg + unsafe.Offsetof(message{}.signature))
	index := 0
	for character := signature; index < maxEventArguments; character++ {
		kind := *castPointer[byte](character)
		if kind == 0 {
			break
		}
		if kind == '?' || kind >= '0' && kind <= '9' {
			continue
		}
		word := *castPointer[uint64](args + uintptr(index)*8)
		switch {
		case kind == 's' && word != 0:
			word = bufferBytes(unsafe.Slice(castPointer[byte](uintptr(word)), measureCString(uintptr(word))))
		case kind == 'a' && word != 0:
			array := castPointer[cArray](uintptr(word))
			word = bufferBytes(unsafe.Slice(castPointer[byte](array.data), array.size))
		}
		event.arguments[index] = word
		index++
	}
	eventBuffer.events = append(eventBuffer.events, event)
	return 0
}

// cArray is C's struct wl_array.
type cArray struct {
	size, alloc, data uintptr
}

// bufferBytes appends bytes to the buffer, and answers the argument that
// says where they are.
func bufferBytes(bytes []byte) uint64 {
	start := len(eventBuffer.bytes)
	eventBuffer.bytes = append(eventBuffer.bytes, bytes...)
	return uint64(start)<<32 | uint64(len(bytes))
}

// measureCString answers the length of the null-terminated C string at
// address, without its null.
func measureCString(address uintptr) int {
	length := 0
	for *castPointer[byte](address + uintptr(length)) != 0 {
		length++
	}
	return length
}

// castPointer answers address, C memory held as a uintptr, as a *T.
func castPointer[T any](address uintptr) *T {
	return (*T)(*(*unsafe.Pointer)(unsafe.Pointer(&address)))
}
