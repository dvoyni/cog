//go:build amd64 || arm64

package platformnative_test

import (
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platform/platformtest"
)

// unbuiltWindows says why the suite does not run on Windows, empty once
// Windows's windows are built.
const unbuiltWindows = "platformnative opens no window on Windows yet (cog#1284)"

// errUnbuilt is what the driver answers for what it cannot make or read on
// Windows yet.
var errUnbuilt = platformtest.Unsupported(unbuiltWindows)

func (*driver) RequestClose(platform.Window) error { return errUnbuilt }

func (*driver) Focus(platform.Window, bool) error { return errUnbuilt }

func (*driver) Minimize(platform.Window, bool) error { return errUnbuilt }

func (*driver) Key(platform.Window, input.Key, input.Modifiers, bool, bool) error { return errUnbuilt }

func (*driver) Cross(platform.Window, bool) error { return errUnbuilt }

func (*driver) Title(platform.Window) (string, error) { return "", errUnbuilt }

func (*driver) Shown(platform.Window) (bool, error) { return false, errUnbuilt }

func (*driver) ShownCursor() (platform.CursorShape, bool, error) { return 0, false, errUnbuilt }
