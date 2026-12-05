package filesystemsandroid

import (
	"os"
	"os/exec"
	"runtime"
	"testing"
)

// The package builds for Android without cgo, where NewAssetFS answers
// ErrNotAndroid, so no NDK is needed; the cgo build that reads the assets
// is checked by hand, as AGENTS.md says.
func TestThePackageBuildsForAndroid(t *testing.T) {
	if runtime.GOOS == "js" {
		t.Skip("the browser runs no process")
	}
	command := exec.Command("go", "build", "github.com/dvoyni/cog/plugins/filesystemsandroid")
	command.Env = append(os.Environ(), "GOOS=android", "GOARCH=arm64", "CGO_ENABLED=0")
	if output, err := command.CombinedOutput(); err != nil {
		t.Fatalf("building for android/arm64: %v\n%s", err, output)
	}
}
