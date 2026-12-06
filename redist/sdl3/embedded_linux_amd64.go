//go:build !nolibraries

package sdl3

import (
	"embed"
	"io/fs"
)

// files holds the copy of the library a build for this system carries, in
// the folder named for the system.
//
//go:embed linux_amd64/libSDL3.so.0.gz
var files embed.FS

// embedded is that folder. fs.Sub fails on an invalid name alone.
var embedded, _ = fs.Sub(files, "linux_amd64")
