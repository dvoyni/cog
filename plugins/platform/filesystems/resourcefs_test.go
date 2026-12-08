//go:build !js && !cogship

package filesystems_test

import (
	"io/fs"
	"runtime"
	"slices"
	"strings"
	"testing"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/libs/plugin/testdata/treeplugin"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platform/filesystems"
)

func TestFromSourceTheResourceFSListsAndReadsThePluginsResFilesAcrossItsPlatformFolders(t *testing.T) {
	switch runtime.GOOS + "_" + runtime.GOARCH {
	case "darwin_amd64", "darwin_arm64", "linux_amd64", "linux_arm64", "windows_amd64", "windows_arm64":
	default:
		t.Skipf("treeplugin's tree has no folder for %s_%s", runtime.GOOS, runtime.GOARCH)
	}
	h := spawn(t, func(c *kernel.Configurator) {
		resources, err := filesystems.NewResourceFS(treeplugin.NewPlugin())
		if err != nil {
			t.Fatal(err)
		}
		c.AttachSocket(platform.ReadMountSocket{FS: resources})
	})
	h.reading(func(filesystem platform.FS, _ *platform.Values) {
		entries, err := fs.ReadDir(filesystem, ".")
		if err != nil {
			t.Fatal(err)
		}
		var names []string
		for _, entry := range entries {
			names = append(names, entry.Name())
		}
		if want := []string{"architecture.txt", "shared", "system.txt", "twice.txt"}; !slices.Equal(names, want) {
			t.Errorf("listed %v, want %v", names, want)
		}
		for name, want := range map[string]string{
			"architecture.txt": runtime.GOOS + "_" + runtime.GOARCH + "/res",
			"system.txt":       runtime.GOOS + "/res",
			"shared/all.txt":   "all/res",
		} {
			if data, err := fs.ReadFile(filesystem, name); err != nil || strings.TrimSpace(string(data)) != want {
				t.Errorf("%s reads %q, %v, want %q", name, data, err, want)
			}
		}
	})
}
