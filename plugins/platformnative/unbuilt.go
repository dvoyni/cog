//go:build (windows || linux || darwin) && (amd64 || arm64)

package platformnative

import (
	"fmt"

	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
)

// unbuiltWindows stands in for the methods of platform.WindowsSocket a
// system's window system has yet to implement, embedded in it until it
// implements them all: each of them that answers an error answers err, which
// platform logs, and the others report nothing.
type unbuiltWindows struct{ err error }

// newUnbuiltWindows answers the stand-in for the window system of system, a
// name such as "Wayland", which its error names.
func newUnbuiltWindows(system string) unbuiltWindows {
	return unbuiltWindows{err: fmt.Errorf("platformnative: windows on %s are not built yet", system)}
}

func (u unbuiltWindows) Open(platform.Window, platform.WindowEntry) error { return u.err }

func (u unbuiltWindows) Change(platform.Window, platform.WindowEntry, platform.WindowEntry) error {
	return u.err
}

func (u unbuiltWindows) SetCursor(platform.Window, platform.CursorRequest) error { return u.err }

func (unbuiltWindows) EffectiveCursorMode(platform.Window) platform.CursorMode {
	return platform.CursorModeNormal
}

func (unbuiltWindows) MonitorMetrics(platform.Window) (platform.MonitorMetrics, bool) {
	return platform.MonitorMetrics{}, false
}

func (u unbuiltWindows) SetCursorPosition(platform.Window, platform.Point) error { return u.err }

func (u unbuiltWindows) Close(platform.Window) error { return u.err }

func (unbuiltWindows) Pump(changes []platform.WindowChange) []platform.WindowChange {
	return changes
}

// unbuiltInput stands in for the methods of input.KeyboardMouseSocket a
// system's input source has yet to implement, embedded in it until it
// implements them all: it reports nothing, labels no key and ignores the
// text fields edited.
type unbuiltInput struct{}

func (unbuiltInput) AppendChanges(changes []input.Change) []input.Change { return changes }

func (unbuiltInput) Label(input.Key) rune { return 0 }

func (unbuiltInput) SetEdited(platform.Window, bool) {}

func (unbuiltInput) SetEditedArea(platform.Window, platform.Rect, int) {}
