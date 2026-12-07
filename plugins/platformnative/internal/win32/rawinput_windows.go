//go:build amd64 || arm64

package win32

import (
	"structs"
	"syscall"
	"unsafe"
)

// RawMouse is a RAWINPUT of the mouse: a RAWINPUTHEADER and a RAWMOUSE, what
// a WM_INPUT of a mouse carries.
type RawMouse struct {
	_ structs.HostLayout
	// The RAWINPUTHEADER: the device's kind, the input's size, the device and
	// the WM_INPUT's wParam.
	kind   uint32
	size   uint32
	device uintptr
	wParam uintptr
	// The RAWMOUSE: its flags, its buttons, and its motion since the last.
	flags       uint16
	_           uint16
	buttonFlags uint16
	buttonData  uint16
	rawButtons  uint32
	lastX       int32
	lastY       int32
	extra       uint32
}

// rawDevice is a RAWINPUTDEVICE: a device whose raw input the process takes.
type rawDevice struct {
	_         structs.HostLayout
	usagePage uint16
	usage     uint16
	flags     uint32
	target    Window
}

// The raw input's kinds, flags and commands, and the generic desktop page's
// mouse, as Win32 gives them.
const (
	rawInputMouse            = 0
	rawInputCommand          = 0x10000003
	rawMouseAbsolute         = 0x0001
	rawDeviceRemove          = 0x00000001
	genericDesktopUsagePage  = 0x01
	genericDesktopMouseUsage = 0x02
)

// The raw input GetRawInputData writes and the device RegisterRawInputDevices
// reads, kept here since Windows reaches them through pointers, and the size
// GetRawInputData reads and writes.
var (
	rawMouse     RawMouse
	rawMouseSize uint32
	rawMouseUse  rawDevice
)

var (
	getRawInputData         = newProcedure(user32, "GetRawInputData")
	registerRawInputDevices = newProcedure(user32, "RegisterRawInputDevices")
)

// RegisterRawMouse sends the mouse's raw input to window, as WM_INPUT, while
// it is the foreground window, and answers why Windows could not.
func RegisterRawMouse(window Window) error {
	rawMouseUse = rawDevice{usagePage: genericDesktopUsagePage, usage: genericDesktopMouseUsage, target: window}
	return registerRawDevice()
}

// UnregisterRawMouse sends the mouse's raw input to no window, and answers
// why Windows could not.
func UnregisterRawMouse() error {
	rawMouseUse = rawDevice{usagePage: genericDesktopUsagePage, usage: genericDesktopMouseUsage, flags: rawDeviceRemove}
	return registerRawDevice()
}

// registerRawDevice registers rawMouseUse, and answers why Windows could not.
func registerRawDevice() error {
	if registered, _, err := syscall.SyscallN(registerRawInputDevices.address, uintptr(unsafe.Pointer(&rawMouseUse)), 1, unsafe.Sizeof(rawMouseUse)); registered == 0 {
		return err
	}
	return nil
}

// ReadRawMouse reads the raw input whose handle is a WM_INPUT's lParam, which
// lasts as long as the message, into the package's storage, and answers it,
// or nil where it is no mouse's. The next read overwrites it.
func ReadRawMouse(input uintptr) *RawMouse {
	rawMouseSize = uint32(unsafe.Sizeof(rawMouse))
	read, _, _ := syscall.SyscallN(getRawInputData.address, input, rawInputCommand, uintptr(unsafe.Pointer(&rawMouse)), uintptr(unsafe.Pointer(&rawMouseSize)), unsafe.Offsetof(rawMouse.flags))
	if int32(read) <= 0 || rawMouse.kind != rawInputMouse {
		return nil
	}
	return &rawMouse
}

// Motion answers the mouse's motion raw, x to the right and y down, in the
// mouse's own counts, and false where the mouse reports where it is rather
// than how it moved, as a tablet or a remote desktop does.
func (raw *RawMouse) Motion() (x, y int32, relative bool) {
	return raw.lastX, raw.lastY, raw.flags&rawMouseAbsolute == 0
}

// SetMotion makes raw a mouse's raw input moving by x and y, as a mouse
// reports a motion, for a test to hand where WM_INPUT's would go.
func (raw *RawMouse) SetMotion(x, y int32) {
	*raw = RawMouse{kind: rawInputMouse, size: uint32(unsafe.Sizeof(*raw)), lastX: x, lastY: y}
}
