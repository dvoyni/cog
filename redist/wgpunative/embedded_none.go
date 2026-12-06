//go:build nolibraries || !(darwin || ((windows || linux) && (amd64 || arm64)))

package wgpunative

import (
	"embed"
	"io/fs"
)

// embedded is empty: the build is tagged nolibraries, or wgpu-native has no
// library here for its system.
var embedded fs.FS = embed.FS{}
