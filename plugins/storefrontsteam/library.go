//go:build windows || linux || darwin

package storefrontsteam

import (
	"os"
	"path/filepath"
)

// openSteamLibrary opens steamLibrary from the executable's directory, where a
// Steam depot puts it, and failing that by bare name, as the system searches.
func openSteamLibrary() (uintptr, error) {
	executable, err := os.Executable()
	if err != nil {
		return openLibrary(steamLibrary)
	}
	if resolved, err := filepath.EvalSymlinks(executable); err == nil {
		executable = resolved
	}
	return openSteamLibraryFrom(filepath.Dir(executable))
}

// openSteamLibraryFrom opens steamLibrary from directory, and failing that by
// bare name, as the system searches.
func openSteamLibraryFrom(directory string) (uintptr, error) {
	beside := filepath.Join(directory, steamLibrary)
	if _, err := os.Stat(beside); err == nil {
		return openLibrary(beside)
	}
	return openLibrary(steamLibrary)
}
