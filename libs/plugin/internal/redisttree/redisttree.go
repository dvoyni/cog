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

// AndroidLibraryFolder is the folder of an APK, slash-separated, that cogship
// lays the libraries of every tree in, at its top, where Android's dynamic
// linker finds each by its bare file name. An APK lays out no program.
const AndroidLibraryFolder = "lib/arm64-v8a"

// AndroidAssetFolder is the folder of an APK that cogship lays the res files
// of every tree in, merged, which Android's asset manager reads and host's
// android.AssetFS answers.
const AndroidAssetFolder = "assets"

// AndroidCodeFolder is the folder of an APK, its root, that cogship lays
// the dex files of every tree in, where Android loads an APK's code.
const AndroidCodeFolder = ""

// PlatformFolders answers the platform folders of a redist tree a build for
// goos and goarch takes: <goos>_<goarch>, <goos> and all, in that order.
func PlatformFolders(goos, goarch string) []string {
	return []string{goos + "_" + goarch, goos, "all"}
}

// ShippedFolder answers the folder cogship lays kind's files of every tree
// in for goos, or false when it lays none of them: beside an executable in
// executableFolder, executableFolder itself, or, when it is a .app's
// Contents/MacOS, Contents/Frameworks for lib, Contents/Resources for res and
// Contents/MacOS for bin; on Android, which has no executable folder, the
// APK's AndroidLibraryFolder for lib, its AndroidAssetFolder for res, and
// none for bin.
func ShippedFolder(goos, executableFolder string, kind KindFolder) (string, bool) {
	if goos == "android" {
		switch kind {
		case KindFolderLibrary:
			return AndroidLibraryFolder, true
		case KindFolderResource:
			return AndroidAssetFolder, true
		default:
			return "", false
		}
	}
	contentsFolder := filepath.Dir(executableFolder)
	if filepath.Base(executableFolder) != "MacOS" || filepath.Base(contentsFolder) != "Contents" || filepath.Ext(filepath.Dir(contentsFolder)) != ".app" {
		return executableFolder, true
	}
	switch kind {
	case KindFolderLibrary:
		return filepath.Join(contentsFolder, "Frameworks"), true
	case KindFolderResource:
		return filepath.Join(contentsFolder, "Resources"), true
	default:
		return executableFolder, true
	}
}
