//go:build windows || linux || darwin

package storefrontsteam

import "github.com/dvoyni/cog/redist/steam"

// openSteamLibrary opens Steam's library by the absolute path steam.Find
// answers, looking in libraryDir first, never by name.
func openSteamLibrary(libraryDir string) (uintptr, error) {
	path, err := steam.Find(libraryDir)
	if err != nil {
		return 0, err
	}
	return openLibrary(path)
}
