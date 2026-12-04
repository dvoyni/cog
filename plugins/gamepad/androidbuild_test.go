package gamepad

import (
	"os"
	"os/exec"
	"runtime"
	"testing"
)

// A game that registers the plugin on desktop builds unchanged for Android,
// where the plugin finds no gamepads. Built without cgo, which the plugin does
// not use, so no NDK is needed.
func TestThePluginBuildsForAndroid(t *testing.T) {
	if runtime.GOOS == "js" {
		t.Skip("the browser runs no process")
	}
	command := exec.Command("go", "build", "github.com/dvoyni/cog/plugins/gamepad")
	command.Env = append(os.Environ(), "GOOS=android", "GOARCH=arm64", "CGO_ENABLED=0")
	if output, err := command.CombinedOutput(); err != nil {
		t.Fatalf("building for android/arm64: %v\n%s", err, output)
	}
}
