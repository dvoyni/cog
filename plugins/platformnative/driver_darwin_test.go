//go:build amd64 || arm64

package platformnative_test

import (
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platform/platformtest"
)

// unbuiltWindows says why the suite does not run on macOS, empty once
// macOS's windows are built.
const unbuiltWindows = "platformnative opens no window on macOS yet (cog#1292)"

// unbuiltSuiteTests names none of the suite's tests: the suite is skipped
// whole on macOS while unbuiltWindows says why.
var unbuiltSuiteTests map[string]string

// errUnbuilt is what the driver answers for what it cannot make or read on
// macOS yet.
var errUnbuilt = platformtest.Unsupported(unbuiltWindows)

func (*driver) RequestClose(platform.Window) error { return errUnbuilt }

func (*driver) Focus(platform.Window, bool) error { return errUnbuilt }

func (*driver) Minimize(platform.Window, bool) error { return errUnbuilt }

func (*driver) Key(platform.Window, input.Key, input.Modifiers, bool, bool) error { return errUnbuilt }

func (*driver) Cross(platform.Window, bool) error { return errUnbuilt }

func (*driver) Title(platform.Window) (string, error) { return "", errUnbuilt }

func (*driver) Shown(platform.Window) (bool, error) { return false, errUnbuilt }

func (*driver) ShownCursor() (platform.CursorShape, bool, error) { return 0, false, errUnbuilt }

func (*driver) Motion(platform.Window, platform.Point, platform.Point) error { return errUnbuilt }

func (*driver) Button(platform.Window, input.Key, bool, platform.Point) error { return errUnbuilt }

func (*driver) Wheel(platform.Window, platform.Point, platform.Point) error { return errUnbuilt }

func (*driver) Text(platform.Window, string) error { return errUnbuilt }

func (*driver) SwitchLayout(platform.Window, bool) error { return errUnbuilt }

func (*driver) TextInput(platform.Window) (bool, platform.Rect, int, error) {
	return false, platform.Rect{}, 0, errUnbuilt
}

func (*driver) MeetsGate(platformtest.Gate) error { return errUnbuilt }
