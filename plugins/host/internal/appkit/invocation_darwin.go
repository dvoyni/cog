//go:build amd64 || arm64

package appkit

import "unsafe"

// cgPoint, cgSize and cgRect are Core Graphics' CGPoint, CGSize and CGRect,
// NSPoint, NSSize and NSRect to AppKit, of CGFloats, doubles on 64-bit.
type cgPoint struct{ x, y float64 }

type cgSize struct{ width, height float64 }

type cgRect struct {
	origin cgPoint
	size   cgSize
}

// The storage an invocation's arguments are copied from and its result read
// into: package variables, which never move under a call, used one call at a
// time on the main thread.
var (
	rectArgument    cgRect
	floatArgument   float64
	styleArgument   uintptr
	backingArgument uintptr
	deferArgument   byte

	rectResult   cgRect
	floatResult  float64
	objectResult uintptr
)

// invocation is an NSInvocation made once for one selector and reused for
// every message of it with a float argument or result, which SyscallN cannot
// pass: its arguments are set with setArgument:atIndex: and its result read
// with getReturnValue:, words alone.
type invocation uintptr

// newInvocation answers a retained invocation of selector, the instance
// method of class, or 0 where class has no such method.
func newInvocation(class, selector uintptr) invocation {
	return invocationOf(send1(class, selInstanceMethodSignatureForSelector, selector), selector)
}

// invocationOf answers a retained invocation of selector, of the method
// signature signature, or 0 where signature is 0.
func invocationOf(signature, selector uintptr) invocation {
	if signature == 0 {
		return 0
	}
	made := send1(classNSInvocation, selInvocationWithMethodSignature, signature)
	send(made, selRetain)
	send1(made, selSetSelector, selector)
	return invocation(made)
}

// set copies the argument at index, 2 for the first after the receiver and
// the selector, from value, package storage of the argument's type.
func (i invocation) set(index int, value unsafe.Pointer) {
	send2(uintptr(i), selSetArgumentAtIndex, uintptr(value), uintptr(index))
}

// invoke sends target the invocation's message with the arguments set.
func (i invocation) invoke(target uintptr) {
	send1(uintptr(i), selInvokeWithTarget, target)
}

// result copies the result of the last invoke into result, package storage
// of the result's type.
func (i invocation) result(result unsafe.Pointer) {
	send1(uintptr(i), selGetReturnValue, uintptr(result))
}

// rectOf answers what target answers to the invocation's message, of no
// argument and an NSRect result.
func (i invocation) rectOf(target uintptr) cgRect {
	i.invoke(target)
	i.result(unsafe.Pointer(&rectResult))
	return rectResult
}

// floatOf answers what target answers to the invocation's message, of no
// argument and a CGFloat result.
func (i invocation) floatOf(target uintptr) float64 {
	i.invoke(target)
	i.result(unsafe.Pointer(&floatResult))
	return floatResult
}

// setFloat sends target the invocation's message, of one CGFloat argument,
// with value.
func (i invocation) setFloat(target uintptr, value float64) {
	floatArgument = value
	i.set(2, unsafe.Pointer(&floatArgument))
	i.invoke(target)
}
