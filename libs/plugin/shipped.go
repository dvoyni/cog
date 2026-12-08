package plugin

import (
	"fmt"
	"os"
	"path/filepath"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/libs/plugin/internal/redisttree"
)

// findShipped answers the file at path under the kind folder of the tree of
// the plugin named name, as cogship laid it for goos beside executable,
// symbolic links resolved: in redisttree.ShippedFolder, which cogship lays it
// by. On Android, whose APK holds the files, a library is its bare file name,
// which the dynamic linker finds among the APK's libraries, and a resource
// file or a program, which no folder holds, is an error.
func findShipped(name kernel.PluginName, goos, executable string, kind redisttree.KindFolder, path string) (string, error) {
	folder, shipped := redisttree.ShippedFolder(goos, filepath.Dir(executable), kind)
	switch {
	case !shipped:
		return "", fmt.Errorf("plugin: %s's %s %q has no path on %s, whose package holds the game's files: a resource file is read through platform's filesystems.NewResourceFS", name, kind, path, goos)
	case goos == "android":
		return path, nil
	}
	file := filepath.Join(folder, filepath.FromSlash(path))
	if info, err := os.Stat(file); err != nil || info.IsDir() {
		return "", fmt.Errorf("plugin: %s's %s %q is not in the folder looked in, %s, where cogship lays it", name, kind, path, folder)
	}
	return file, nil
}
