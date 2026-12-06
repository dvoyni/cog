//go:build windows || linux || darwin

package sdl3

import "github.com/dvoyni/cog/redist"

// library is SDL3, its file for this system and the copy embedded.
var library = redist.Library{Name: "SDL3", Version: "3.4.22", File: File, Embedded: embedded}

// Find answers the absolute path of SDL3's library, File, looking in
// libraryDir first, as redist.Library.Find looks. On macOS it is the library
// in SDL3.framework, which a shipped game carries whole in its .app's
// Contents/Frameworks.
func Find(libraryDir string) (string, error) {
	return library.Find(libraryDir)
}
