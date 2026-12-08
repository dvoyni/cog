//go:build windows || linux || darwin

package steamworkshop

import (
	"runtime"

	"github.com/dvoyni/cog/libs/plugin"
)

// libraryFile is Steam's library for this system, SDK 1.65's, under the lib
// folder of the plugin's redist tree: steam_api64.dll in windows_amd64,
// libsteam_api.so in linux_amd64 and libsteam_api.dylib in darwin, Valve's
// file unchanged, of which macOS on Apple silicon loads the arm64 slice.
var libraryFile = map[string]string{
	"windows": "steam_api64.dll",
	"linux":   "libsteam_api.so",
	"darwin":  "libsteam_api.dylib",
}[runtime.GOOS]

// openSteamLibrary opens Steam's library by the absolute path plugin.Library
// answers for p, never by name.
func openSteamLibrary(p *Plugin) (uintptr, error) {
	path, err := plugin.Library(p, libraryFile)
	if err != nil {
		return 0, err
	}
	return openLibrary(path)
}
