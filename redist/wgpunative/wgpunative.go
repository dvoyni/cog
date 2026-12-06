//go:build windows || linux || darwin

package wgpunative

import "github.com/dvoyni/cog/redist"

// library is wgpu-native, its file for this system and the copy embedded.
// Its version names the fork's release the files are from, so its cache
// folder says which build it holds.
var library = redist.Library{Name: "wgpu_native", Version: "29.0.1.1-cog.2", File: File, Embedded: embedded}

// Find answers the absolute path of wgpu-native's library, File, looking in
// libraryDir first, as redist.Library.Find looks.
func Find(libraryDir string) (string, error) {
	return library.Find(libraryDir)
}
