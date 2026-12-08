package plugin

import (
	"fmt"
	"io/fs"
	"os"
	"path/filepath"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/libs/plugin/internal/redisttree"
)

// findShipped answers the file at path under the kind folder of the tree of
// the plugin named name, as cogship laid it for goos beside an executable in
// executableFolder: in redisttree.ShippedFolder, which cogship lays it by. On
// Android, whose APK holds the files, a library is its bare file name, which
// the dynamic linker finds among the APK's libraries, and a resource file,
// which the APK's assets hold and no folder, or a program, is an error.
func findShipped(name kernel.PluginName, goos, executableFolder string, kind redisttree.KindFolder, path string) (string, error) {
	folder, shipped := redisttree.ShippedFolder(goos, executableFolder, kind)
	switch {
	case !shipped || goos == "android" && kind != redisttree.KindFolderLibrary:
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

// makeShippedResourceFS answers the res files of every plugin's tree, as
// cogship laid them for goos beside an executable in executableFolder: the
// folder redisttree.ShippedFolder gives for res. On Android, whose APK's
// assets hold them, no folder does, and it answers an error pointing at
// platform's filesystems.NewResourceFS.
func makeShippedResourceFS(goos, executableFolder string) (fs.FS, error) {
	if goos == "android" {
		return nil, fmt.Errorf("plugin: the res files have no folder on %s, whose package holds the game's files: they are read through platform's filesystems.NewResourceFS", goos)
	}
	folder, _ := redisttree.ShippedFolder(goos, executableFolder, redisttree.KindFolderResource)
	return os.DirFS(folder), nil
}
