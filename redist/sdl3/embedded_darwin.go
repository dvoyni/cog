//go:build !nolibraries

package sdl3

import (
	"embed"
	"io/fs"
)

// files holds the copy of the framework a build for macOS carries, one for
// both architectures, in the folder named for the system: the library and
// the Info.plist its signature binds.
//
//go:embed darwin/SDL3.framework/SDL3.gz darwin/SDL3.framework/Resources/Info.plist.gz
var files embed.FS

// embedded is that folder. fs.Sub fails on an invalid name alone.
var embedded, _ = fs.Sub(files, "darwin")
