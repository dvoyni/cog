package gogpu_test

import (
	"os"
	"os/exec"
	"runtime"
	"testing"
)

// A game that registers the plugin on the desktop builds for Android. Built
// without cgo, so no NDK is needed; the fork's cgo bootstrap is checked by
// hand.
func TestThePluginBuildsForAndroid(t *testing.T) {
	if runtime.GOOS == "js" {
		t.Skip("the browser runs no process")
	}
	command := exec.Command("go", "build", "github.com/dvoyni/cog/plugins/gogpu/...")
	command.Env = append(os.Environ(), "GOOS=android", "GOARCH=arm64", "CGO_ENABLED=0")
	if output, err := command.CombinedOutput(); err != nil {
		t.Fatalf("building for android/arm64: %v\n%s", err, output)
	}
}
