//go:build amd64 || arm64

package sdl3_test

import (
	"testing"

	"github.com/dvoyni/cog/plugins/platform"
)

// onASwitchableLayout skips the test: macOS switches the layout only to an
// input source the user enabled, and reports the switch at the next key
// press, which a test cannot make.
func onASwitchableLayout(t *testing.T) bool {
	t.Helper()
	t.Skip("macOS switches only to the user's own input sources, and reports a switch at the next key press")
	return false
}

// switchToGermanLayout is never called on macOS.
func switchToGermanLayout(*testing.T, platform.NativeHandle) func() { return func() {} }
