//go:build amd64 || arm64

package win32

import (
	"structs"
	"syscall"
	"unsafe"

	"golang.org/x/sys/windows"
)

// The messages of the characters a window types, and the wParam of the one
// asking whether a window takes UTF-32, as Win32 gives them.
const (
	// MessageCharacter is WM_CHAR, posted by TranslateMessage for a key that
	// types a character, a dead key's composed one, and an input method's
	// commit, a character at a time, its wParam one UTF-16 unit: a
	// character past the Basic Multilingual Plane is two, its surrogates.
	MessageCharacter = 0x0102
	// MessageUnicodeCharacter is WM_UNICHAR, sent by another program with a
	// character in UTF-32, its wParam, or UnicodeNoCharacter to ask whether
	// the window takes it.
	MessageUnicodeCharacter = 0x0109
	// UnicodeNoCharacter is UNICODE_NOCHAR, MessageUnicodeCharacter's
	// wParam asking whether the window takes it, which a window answers 1.
	UnicodeNoCharacter = 0xFFFF
)

// ImmAssociateContextEx's flag restoring a window's default input context,
// ImmNotifyIME's actions and their indexes cancelling the composition and
// closing the candidates, and the styles of a composition window and a
// candidate window: placed where the system chooses, in a rect, and kept
// clear of a rect, as Win32 gives them.
const (
	associateDefault        = 0x0010
	notifyComposition       = 0x0015
	cancelComposition       = 0x0004
	notifyCloseCandidates   = 0x0011
	placeDefault            = 0x0000
	placeInRectangle        = 0x0001
	placeExcludingRectangle = 0x0080
)

// compositionForm is a COMPOSITIONFORM: where an input method draws the text
// it composes, in a window's client pixels.
type compositionForm struct {
	_         structs.HostLayout
	style     uint32
	current   point
	rectangle rectangle
}

// candidateForm is a CANDIDATEFORM: where an input method shows its
// candidates, in a window's client pixels.
type candidateForm struct {
	_         structs.HostLayout
	index     uint32
	style     uint32
	current   point
	rectangle rectangle
}

// logicalFont is a LOGFONTW, read for its height alone: the font an input
// method composes in.
type logicalFont struct {
	_           structs.HostLayout
	height      int32
	otherFields [88]byte
}

// imm32 is the input method's system library.
var imm32 = windows.NewLazySystemDLL("imm32.dll")

var (
	immAssociateContextEx   = newProcedure(imm32, "ImmAssociateContextEx")
	immGetCandidateWindow   = newProcedure(imm32, "ImmGetCandidateWindow")
	immGetCompositionFont   = newProcedure(imm32, "ImmGetCompositionFontW")
	immGetCompositionWindow = newProcedure(imm32, "ImmGetCompositionWindow")
	immGetContext           = newProcedure(imm32, "ImmGetContext")
	immNotifyIME            = newProcedure(imm32, "ImmNotifyIME")
	immReleaseContext       = newProcedure(imm32, "ImmReleaseContext")
	immSetCandidateWindow   = newProcedure(imm32, "ImmSetCandidateWindow")
	immSetCompositionWindow = newProcedure(imm32, "ImmSetCompositionWindow")
)

// The forms and the font Windows writes and reads for the input method,
// kept here since Windows reaches them through pointers.
var (
	compositionWindow compositionForm
	candidateWindow   candidateForm
	compositionFont   logicalFont
)

// EnableInputMethod associates window with its thread's default input
// context, so that the input method takes its keys, and has the input
// method place its composition and candidates where the system chooses
// until PlaceInputMethod places them: the context is the thread's, shared
// with its other windows, and may hold another window's place.
func EnableInputMethod(window Window) {
	_, _, _ = syscall.SyscallN(immAssociateContextEx.address, uintptr(window), 0, associateDefault)
	context := getInputContext(window)
	if context == 0 {
		return
	}
	compositionWindow = compositionForm{style: placeDefault}
	_, _, _ = syscall.SyscallN(immSetCompositionWindow.address, context, uintptr(unsafe.Pointer(&compositionWindow)))
	candidateWindow = candidateForm{style: placeDefault}
	_, _, _ = syscall.SyscallN(immSetCandidateWindow.address, context, uintptr(unsafe.Pointer(&candidateWindow)))
	releaseInputContext(window, context)
}

// DisableInputMethod cancels what the input method composes in window and
// closes its candidates, then associates window with no input context, so
// that its keys reach it as keys alone and no input method takes them.
func DisableInputMethod(window Window) {
	if context := getInputContext(window); context != 0 {
		_, _, _ = syscall.SyscallN(immNotifyIME.address, context, notifyComposition, cancelComposition, 0)
		_, _, _ = syscall.SyscallN(immNotifyIME.address, context, notifyCloseCandidates, 0, 0)
		releaseInputContext(window, context)
	}
	_, _, _ = syscall.SyscallN(immAssociateContextEx.address, uintptr(window), 0, 0)
}

// InputMethodPlace is where an input method works in a window, in its
// client pixels: the rect it composes in, or keeps its candidates clear of,
// and the x of the text's cursor there.
type InputMethodPlace struct {
	Area    Rectangle
	CursorX int32
}

// PlaceInputMethod has the input method of window, where it has one, compose
// in place's area from its cursor, and show its candidates beside the area,
// clear of it, as SDL places them: the area is grown about its middle to the
// height of the font the input method composes in where that is taller,
// since the composition is clipped to it, and the composition is centred in
// its height.
func PlaceInputMethod(window Window, place InputMethodPlace) {
	context := getInputContext(window)
	if context == 0 {
		return
	}
	field := place.Area
	height := field.Bottom - field.Top
	fontHeight := height
	if found, _, _ := syscall.SyscallN(immGetCompositionFont.address, context, uintptr(unsafe.Pointer(&compositionFont))); found != 0 && compositionFont.height != 0 {
		fontHeight = max(compositionFont.height, -compositionFont.height)
	}
	top := field.Top
	if fontHeight > height {
		top -= (fontHeight - height) / 2
		height = fontHeight
	}
	area := rectangle{left: field.Left, top: top, right: field.Right, bottom: top + height}
	compositionWindow = compositionForm{style: placeInRectangle, current: point{x: place.CursorX, y: top + (height-fontHeight)/2}, rectangle: area}
	_, _, _ = syscall.SyscallN(immSetCompositionWindow.address, context, uintptr(unsafe.Pointer(&compositionWindow)))
	candidateWindow = candidateForm{style: placeExcludingRectangle, current: point{x: place.CursorX, y: top}, rectangle: area}
	_, _, _ = syscall.SyscallN(immSetCandidateWindow.address, context, uintptr(unsafe.Pointer(&candidateWindow)))
	releaseInputContext(window, context)
}

// ReadInputMethodPlace answers whether window has an input context, where
// its input method composes, and where it keeps its candidates clear of:
// the zero InputMethodPlace for one placed where the system chooses.
func ReadInputMethodPlace(window Window) (enabled bool, composed, excluded InputMethodPlace) {
	context := getInputContext(window)
	if context == 0 {
		return false, InputMethodPlace{}, InputMethodPlace{}
	}
	compositionWindow = compositionForm{}
	if read, _, _ := syscall.SyscallN(immGetCompositionWindow.address, context, uintptr(unsafe.Pointer(&compositionWindow))); read != 0 && compositionWindow.style == placeInRectangle {
		composed = InputMethodPlace{Area: Rectangle{Left: compositionWindow.rectangle.left, Top: compositionWindow.rectangle.top, Right: compositionWindow.rectangle.right, Bottom: compositionWindow.rectangle.bottom}, CursorX: compositionWindow.current.x}
	}
	candidateWindow = candidateForm{}
	if read, _, _ := syscall.SyscallN(immGetCandidateWindow.address, context, 0, uintptr(unsafe.Pointer(&candidateWindow))); read != 0 && candidateWindow.style == placeExcludingRectangle {
		excluded = InputMethodPlace{Area: Rectangle{Left: candidateWindow.rectangle.left, Top: candidateWindow.rectangle.top, Right: candidateWindow.rectangle.right, Bottom: candidateWindow.rectangle.bottom}, CursorX: candidateWindow.current.x}
	}
	releaseInputContext(window, context)
	return true, composed, excluded
}

// getInputContext answers the input context associated with window, its
// HIMC, which releaseInputContext releases, or 0 for none.
func getInputContext(window Window) uintptr {
	context, _, _ := syscall.SyscallN(immGetContext.address, uintptr(window))
	return context
}

// releaseInputContext releases context, which getInputContext answered for
// window.
func releaseInputContext(window Window, context uintptr) {
	_, _, _ = syscall.SyscallN(immReleaseContext.address, uintptr(window), context)
}
