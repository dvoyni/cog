//go:build amd64 || arm64

package win32

import (
	"runtime"
	"testing"
	"unsafe"
)

// scaledSize is where AnswerDPIScaledSize writes in the test, as Windows
// hands it a SIZE.
var scaledSize [2]int32

// TestTheDPIScaledSizeKeepsTheClientAreaInWindowSpace answers
// MessageGetDPIScaledSize for a window of 320x240 at its own DPI, which must
// be its size as it is, and at twice its DPI, which must hold a client area
// of twice its own within a frame no thinner.
func TestTheDPIScaledSizeKeepsTheClientAreaInWindowSpace(t *testing.T) {
	runtime.LockOSThread()
	defer runtime.UnlockOSThread()
	if err := Load(); err != nil {
		t.Fatal(err)
	}
	SetPerMonitorDPIAwareness()
	if err := RegisterWindowClass(DefaultWindowProcedure); err != nil {
		t.Fatal(err)
	}
	defer func() { _ = UnregisterWindowClass() }()
	window, err := CreateWindow(t.Name())
	if err != nil {
		t.Fatal(err)
	}
	defer func() { _ = DestroyWindow(window) }()
	if err := SetClientSize(window, 320, 240); err != nil {
		t.Fatal(err)
	}
	dpi := DPI(window)
	rect := windowRect(window)
	frameWidth, frameHeight := rect.right-rect.left-320, rect.bottom-rect.top-240

	if answered := AnswerDPIScaledSize(window, uintptr(dpi), uintptr(unsafe.Pointer(&scaledSize))); answered != 1 || scaledSize != [2]int32{320 + frameWidth, 240 + frameHeight} {
		t.Errorf("at the window's own DPI, %d, the answer is %d with %v, want 1 with its size as it is, %v", dpi, answered, scaledSize, [2]int32{320 + frameWidth, 240 + frameHeight})
	}
	if answered := AnswerDPIScaledSize(window, uintptr(2*dpi), uintptr(unsafe.Pointer(&scaledSize))); answered != 1 || scaledSize[0] < 640+frameWidth || scaledSize[1] < 480+frameHeight {
		t.Errorf("at twice the window's DPI the answer is %d with %v, want 1 with a client area of 640x480 within a frame no thinner than %dx%d", answered, scaledSize, frameWidth, frameHeight)
	}
}
