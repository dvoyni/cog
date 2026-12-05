//go:build !nolibraries

package wgpunative

import (
	"embed"
	"io/fs"
)

// files holds the copy of the library a build for this system carries, in
// the folder named for the system.
//
//go:embed darwin_amd64/libwgpu_native.dylib.gz
var files embed.FS

// embedded is that folder. fs.Sub fails on an invalid name alone.
var embedded, _ = fs.Sub(files, "darwin_amd64")
