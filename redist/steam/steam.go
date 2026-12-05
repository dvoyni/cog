//go:build windows || linux || darwin

package steam

import "github.com/dvoyni/cog/redist"

// library is Steam's library, its file for this system and the copy embedded.
var library = redist.Library{Name: "steam_api", Version: "1.65", File: File, Embedded: embedded}

// Find answers the absolute path of Steam's library, File, looking in
// libraryDir first, as redist.Library.Find looks.
func Find(libraryDir string) (string, error) {
	return library.Find(libraryDir)
}
