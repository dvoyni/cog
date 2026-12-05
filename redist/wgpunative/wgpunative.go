//go:build windows || linux || darwin

package wgpunative

import "github.com/dvoyni/cog/redist"

// library is wgpu-native, its file for this system and the copy embedded.
var library = redist.Library{Name: "wgpu_native", Version: "29.0.1.1", File: File, Embedded: embedded}

// Find answers the absolute path of wgpu-native's library, File, looking in
// libraryDir first, as redist.Library.Find looks. On Windows, the library
// found needs VCRUNTIME140.dll until the fork's release replaces upstream's
// files, as the package's comment says.
func Find(libraryDir string) (string, error) {
	return library.Find(libraryDir)
}
