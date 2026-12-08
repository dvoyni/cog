// Package plugin finds the files a plugin carries in its redist tree:
// plugins/<plugin>/redist/, in all/ for every system, <GOOS>/ for one system
// and <GOOS>_<GOARCH>/ for one system and architecture, each holding lib/ for
// libraries, res/ for any other file and bin/ for programs.
//
// Where it looks is fixed by how the game was built. A build tagged cogship,
// which cmd/cogship makes with every plugin's tree laid beside the executable,
// looks there, or in a .app's Contents/Frameworks, Contents/Resources or
// Contents/MacOS by kind; on Android, whose APK holds the files, a library is
// answered by its bare file name, and a resource file or a program is an
// error. Any other build, go run, go test, the debugger or a
// plain go build, reads the tree where it is, in the folder of the plugin's
// source.
//
// Nothing here logs, prints or panics: every failure is an error.
package plugin

import (
	"fmt"
	"io/fs"
	"os"
	"path/filepath"
	"runtime"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/libs/plugin/internal/redisttree"
)

// Library answers the absolute path of the library at path under the lib
// folder of p's redist tree, "wgpu_native.dll", or an error naming the
// plugin, the kind, the path and every folder looked in. path is
// slash-separated and stays under the folder, as an fs.FS path does.
//
// In a build tagged cogship for Android, it answers path itself, a bare file
// name such as "libwgpu_native.so", which Android's dynamic linker finds in
// the APK, and Resource and Program answer an error pointing at platform's
// filesystems.NewResourceFS.
//
// In a build not tagged cogship, the tree is read in the folder of the source
// file p's methods were compiled from, and a path held by two of its platform
// folders is an error. Such a build made with -trimpath, or run where that
// folder is not, answers an error saying so: a game is shipped through
// cogship.
func Library(p kernel.Plugin, path string) (string, error) {
	return find(p, redisttree.KindFolderLibrary, path)
}

// Resource answers the absolute path of the file at path under the res folder
// of p's redist tree, "licenses/wgpu-native.txt", as Library answers a
// library's.
func Resource(p kernel.Plugin, path string) (string, error) {
	return find(p, redisttree.KindFolderResource, path)
}

// Program answers the absolute path of the program at path under the bin
// folder of p's redist tree, as Library answers a library's. In a build not
// tagged cogship, the program in the tree may not be executable, as in the
// module cache, so Program copies it once to
// os.UserCacheDir()/cog/bin-<hash>/<path>, the hash the first 12 hex digits
// of the SHA-256 of its bytes, marks the copy executable and answers it.
// The copy stands alone, with no other carried file beside it, so a
// program finds nothing by its own folder: its caller runs it in the
// working directory it needs.
func Program(p kernel.Plugin, path string) (string, error) {
	file, err := find(p, redisttree.KindFolderProgram, path)
	if err != nil || builtByCogship {
		return file, err
	}
	return copyProgram(p.Name(), file, path, os.UserCacheDir)
}

// find answers the file at path under the kind folder of p's tree, beside the
// executable in a build tagged cogship and in p's source folder in any other.
func find(p kernel.Plugin, kind redisttree.KindFolder, path string) (string, error) {
	if p == nil {
		return "", errNoPlugin
	}
	if !fs.ValidPath(path) || path == "." {
		return "", fmt.Errorf("plugin: %s's %s %q is not a slash-separated path under the %s folder", p.Name(), kind, path, kind)
	}
	if !builtByCogship {
		file, ok := methodSourceFile(p)
		if !ok {
			return "", fmt.Errorf("plugin: no method of %s's %T was compiled from a source file of its package, to find its %s %q beside", p.Name(), p, kind, path)
		}
		return findInSource(p.Name(), file, kind, path)
	}
	executable, err := os.Executable()
	if err == nil {
		executable, err = filepath.EvalSymlinks(executable)
	}
	if err != nil {
		return "", fmt.Errorf("plugin: no executable to find %s's %s %q beside: %w", p.Name(), kind, path, err)
	}
	return findShipped(p.Name(), runtime.GOOS, executable, kind, path)
}
