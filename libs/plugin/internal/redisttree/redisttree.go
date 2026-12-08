// Package redisttree names the folders of a plugin's redist tree and the
// folder each kind is laid in beside an executable, so that cmd/cogship lays
// every file where libs/plugin looks for it.
package redisttree

import (
	"path/filepath"
)

// FolderName is the name of the folder beside a plugin's source that holds its
// redist tree.
const FolderName = "redist"

// KindFolder is a kind folder of a redist tree, lib, res or bin, named as it is
// there.
type KindFolder string

const (
	KindFolderLibrary  KindFolder = "lib"
	KindFolderResource KindFolder = "res"
	KindFolderProgram  KindFolder = "bin"
)

// KindFolders lists every kind folder, lib, res and bin.
var KindFolders = []KindFolder{KindFolderLibrary, KindFolderResource, KindFolderProgram}

// PlatformFolders answers the platform folders of a redist tree a build for
// goos and goarch takes: <goos>_<goarch>, <goos> and all, in that order.
func PlatformFolders(goos, goarch string) []string {
	return []string{goos + "_" + goarch, goos, "all"}
}

// ShippedFolder answers the folder cogship lays kind's files of every tree in
// beside an executable in executableFolder: executableFolder itself, or, when
// it is a .app's Contents/MacOS, Contents/Frameworks for lib,
// Contents/Resources for res and Contents/MacOS for bin.
func ShippedFolder(executableFolder string, kind KindFolder) string {
	contentsFolder := filepath.Dir(executableFolder)
	if filepath.Base(executableFolder) != "MacOS" || filepath.Base(contentsFolder) != "Contents" || filepath.Ext(filepath.Dir(contentsFolder)) != ".app" {
		return executableFolder
	}
	switch kind {
	case KindFolderLibrary:
		return filepath.Join(contentsFolder, "Frameworks")
	case KindFolderResource:
		return filepath.Join(contentsFolder, "Resources")
	default:
		return executableFolder
	}
}
