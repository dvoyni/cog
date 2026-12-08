package plugin

import (
	"fmt"
	"os"
	"path/filepath"

	"github.com/dvoyni/cog/kernel"
)

// findShipped answers the file at path under the kind folder of the tree of the
// plugin named name, as cogship laid it beside executable, symbolic links
// resolved: in shippedFolder.
func findShipped(name kernel.PluginName, executable string, kind kindFolder, path string) (string, error) {
	folder := shippedFolder(executable, kind)
	file := filepath.Join(folder, filepath.FromSlash(path))
	if info, err := os.Stat(file); err != nil || info.IsDir() {
		return "", fmt.Errorf("plugin: %s's %s %q is not in the folder looked in, %s, where cogship lays it", name, kind, path, folder)
	}
	return file, nil
}

// shippedFolder answers the folder cogship lays the kind folders of every tree
// in: executable's own, or, when it is in a .app's Contents/MacOS,
// Contents/Frameworks for lib, Contents/Resources for res and Contents/MacOS
// for bin.
func shippedFolder(executable string, kind kindFolder) string {
	folder := filepath.Dir(executable)
	contentsFolder := filepath.Dir(folder)
	if filepath.Base(folder) != "MacOS" || filepath.Base(contentsFolder) != "Contents" || filepath.Ext(filepath.Dir(contentsFolder)) != ".app" {
		return folder
	}
	switch kind {
	case kindFolderLibrary:
		return filepath.Join(contentsFolder, "Frameworks")
	case kindFolderResource:
		return filepath.Join(contentsFolder, "Resources")
	default:
		return folder
	}
}
