//go:build (windows || linux || darwin) && (amd64 || arm64)

package wgpunative_test

import (
	"os"
	"path/filepath"
	"strings"
	"testing"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/wgpunative"
	redist "github.com/dvoyni/cog/redist/wgpunative"
)

func spawn(t *testing.T, config *wgpunative.Config) error {
	t.Helper()
	supervisor := kernel.NewSupervisor(nil)
	t.Cleanup(supervisor.Quit)
	_, err := supervisor.Spawn(map[kernel.PluginName]any{wgpunative.PluginName: config}, 1, wgpunative.NewPlugin())
	return err
}

func TestAKernelWithWgpunativeLoadsTheLibraryTheBuildEmbeds(t *testing.T) {
	if err := spawn(t, &wgpunative.Config{}); err != nil {
		t.Fatalf("Spawn answered %v, want nil", err)
	}
}

func TestALibraryDirHoldingNoWgpuNativeFailsTheSpawnNamingTheFile(t *testing.T) {
	path := filepath.Join(t.TempDir(), redist.File)
	if err := os.WriteFile(path, []byte("no library"), 0o644); err != nil {
		t.Fatal(err)
	}
	err := spawn(t, &wgpunative.Config{LibraryDir: filepath.Dir(path)})
	if err == nil || !strings.Contains(err.Error(), path) {
		t.Errorf("Spawn answered %v, want an error naming %s", err, path)
	}
}
