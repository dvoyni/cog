//go:build amd64 || arm64

package host_test

import (
	"errors"
	"fmt"
	"math"
	"os"
	"os/exec"
	"strings"

	"github.com/dvoyni/cog/plugins/host"
	"github.com/dvoyni/cog/plugins/host/internal/appkit"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platform/platformtest"
)

// newDriver answers the driver, the one of the only window system there.
func newDriver() platformtest.Driver { return &driver{} }

// errBurstAllocates is what MeetsGate answers for the input burst, made
// while a field is edited: the text input system calls the content view's Go
// methods for its key and its text, doCommandBySelector:, hasMarkedText and
// insertText:replacementRange:, which allocate until purego#562 is released.
var errBurstAllocates = platformtest.Unsupported("while a field is edited the text input system calls the content view's Go methods, which allocate until purego#562 is released (cog#1274)")

// errNotOpen is what a method answers for a window not open.
var errNotOpen = errors.New("the window is not open")

// RequestClose clicks the window's close button through performClose:, as
// the user does, which AppKit tells the window's delegate.
func (d *driver) RequestClose(window platform.Window) error {
	native, open := host.Native(d.plugin, window)
	if !open {
		return errNotOpen
	}
	native.PerformClose()
	return nil
}

// releaseMadeKeys forgets the modifier flags the last Key made, so a modifier
// one test held does not ride on the next test's mouse events.
func releaseMadeKeys() { madeFlags.plugin, madeFlags.flags = nil, 0 }

// Focus posts an event that has the window's delegate sent
// windowDidBecomeKey:, or windowDidResignKey: when focused is false, as the
// pump hands it to the application, in order after the events made before
// it, as AppKit tells a change of the key window: AppKit gives the key to no
// window of an application it does not activate, and it may not activate a
// binary started unattended, as from a shell with no terminal in front.
func (d *driver) Focus(window platform.Window, focused bool) error {
	native, open := host.Native(d.plugin, window)
	if !open {
		return errNotOpen
	}
	return native.PostFocus(focused)
}

// Minimize minimizes the window into the Dock with miniaturize:, as its
// title bar's button does, which AppKit may animate, telling the window's
// delegate as the animation ends, at a later pump. Where minimized is false
// it restores the window with orderFront:, as bringing it forward does,
// which shows it at once: a click on its Dock tile, deminiaturize:, waits on
// the Dock, which GitHub's macOS runner never finished in 5s.
func (d *driver) Minimize(window platform.Window, minimized bool) error {
	native, open := host.Native(d.plugin, window)
	if !open {
		return errNotOpen
	}
	if minimized {
		native.Minimize()
	} else {
		native.Restore()
	}
	return nil
}

// Cross posts the pointer entering the window, or leaving it, as the
// window server tells it.
func (d *driver) Cross(window platform.Window, entered bool) error {
	if !host.PostCrossing(d.plugin, window, entered) {
		return errNotOpen
	}
	return nil
}

// Title reads the title of the window's NSWindow.
func (d *driver) Title(window platform.Window) (string, error) {
	native, open := host.Native(d.plugin, window)
	if !open {
		return "", errNotOpen
	}
	return native.Title(), nil
}

// Shown reads whether the window's NSWindow is visible.
func (d *driver) Shown(window platform.Window) (bool, error) {
	native, open := host.Native(d.plugin, window)
	if !open {
		return false, errNotOpen
	}
	return native.Visible(), nil
}

// errUnknownCursor is what ShownCursor answers where the application shows
// a cursor host did not make.
var errUnknownCursor = errors.New("the application shows a cursor host did not make")

// ShownCursor reads the cursor the application shows, NSCursor's current
// one, which tells its shape and whether it is visible.
func (*driver) ShownCursor() (platform.CursorShape, bool, error) {
	shape, visible, known := host.ShownCursor()
	if !known {
		return 0, false, errUnknownCursor
	}
	return shape, visible, nil
}

// Text posts a key going down that types text, of a code no key has, as a
// layout types a character, which the pump hands the text input system
// while a field is edited.
func (d *driver) Text(window platform.Window, text string) error {
	native, err := d.native(window)
	if err != nil {
		return err
	}
	return appkit.PostText(native, text)
}

// errFirstRect is what TextInput answers where the text input client
// answers AppKit another rect than the area set from the cursor on.
var errFirstRect = errors.New("the text input client answers another rect than the edited area from its cursor")

// DeviceKeptAwake reads whether the process holds a
// PreventUserIdleDisplaySleep assertion, among those `pmset -g assertions`
// lists by owning process.
func (*driver) DeviceKeptAwake() (bool, error) {
	listed, err := exec.Command("pmset", "-g", "assertions").Output()
	if err != nil {
		return false, fmt.Errorf("pmset -g assertions: %w", err)
	}
	owner := fmt.Sprintf("pid %d(", os.Getpid())
	for _, line := range strings.Split(string(listed), "\n") {
		if strings.Contains(line, owner) && strings.Contains(line, "PreventUserIdleDisplaySleep") {
			return true, nil
		}
	}
	return false, nil
}

// TextInput reads whether the window's content view, the text input client,
// is its first responder, and the area its field was set, which the client
// answers AppKit from: it answers an error where the rect the client gives
// AppKit, read back into window space, is not that area from the cursor to
// its right edge, to a point.
func (d *driver) TextInput(window platform.Window) (bool, platform.Rect, int, error) {
	native, err := d.native(window)
	if err != nil {
		return false, platform.Rect{}, 0, err
	}
	x, y, width, height, cursor, edited := native.EditedArea()
	if !edited {
		return native.TextInputOn(), platform.Rect{}, 0, nil
	}
	firstX, firstY, firstWidth, firstHeight := native.FirstRect()
	if math.Abs(firstX-(x+cursor)) > 1 || math.Abs(firstY-y) > 1 || math.Abs(firstWidth-max(width-cursor, 0)) > 1 || math.Abs(firstHeight-height) > 1 {
		return false, platform.Rect{}, 0, errFirstRect
	}
	area := platform.Rect{X: float32(x), Y: float32(y), Width: float32(width), Height: float32(height)}
	return native.TextInputOn(), area, int(math.Round(cursor)), nil
}

// MeetsGate answers nil for the idle pump, and errBurstAllocates for the
// input burst.
func (*driver) MeetsGate(gate platformtest.Gate) error {
	if gate == platformtest.GateIdlePump {
		return nil
	}
	return errBurstAllocates
}
