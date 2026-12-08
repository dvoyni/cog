package plugin

import (
	"fmt"
	"os"
	"path/filepath"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/libs/plugin/internal/redisttree"
)

// findShipped answers the file at path under the kind folder of the tree of the
// plugin named name, as cogship laid it beside executable, symbolic links
// resolved: in redisttree.ShippedFolder, which cogship lays it by.
func findShipped(name kernel.PluginName, executable string, kind redisttree.KindFolder, path string) (string, error) {
	folder := redisttree.ShippedFolder(filepath.Dir(executable), kind)
	file := filepath.Join(folder, filepath.FromSlash(path))
	if info, err := os.Stat(file); err != nil || info.IsDir() {
		return "", fmt.Errorf("plugin: %s's %s %q is not in the folder looked in, %s, where cogship lays it", name, kind, path, folder)
	}
	return file, nil
}
