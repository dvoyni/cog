//go:build !js && cogship

package filesystems_test

import (
	"io/fs"
	"os"
	"path/filepath"
	"testing"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/libs/plugin/testdata/treeplugin"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platform/filesystems"
)

func TestInAShippedGameTheResourceFSReadsTheFolderBesideTheExecutable(t *testing.T) {
	executable, err := os.Executable()
	if err == nil {
		executable, err = filepath.EvalSymlinks(executable)
	}
	if err != nil {
		t.Fatal(err)
	}
	shipped := filepath.Join(filepath.Dir(executable), "shipped-resource.txt")
	if err := os.WriteFile(shipped, []byte("beside"), 0o644); err != nil {
		t.Fatal(err)
	}
	t.Cleanup(func() { os.Remove(shipped) })
	h := spawn(t, func(c *kernel.Configurator) {
		resources, err := filesystems.NewResourceFS(treeplugin.NewPlugin())
		if err != nil {
			t.Fatal(err)
		}
		c.AttachSocket(platform.ReadMountSocket{FS: resources})
	})
	h.reading(func(filesystem platform.FS, _ *platform.Values) {
		if data, err := fs.ReadFile(filesystem, "shipped-resource.txt"); err != nil || string(data) != "beside" {
			t.Errorf("the file beside the executable reads %q, %v, want %q", data, err, "beside")
		}
		if _, err := fs.ReadFile(filesystem, "shared/all.txt"); err == nil {
			t.Error("a file of treeplugin's tree in its source folder was read, want only the folder beside the executable")
		}
	})
}
