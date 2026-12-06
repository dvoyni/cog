//go:build (windows || linux || darwin) && (amd64 || arm64)

package wgpu

import (
	"fmt"
	"sync"

	"github.com/dvoyni/cog/redist/wgpunative"
	"github.com/ebitengine/purego"
)

// Version is the wgpu-native the binding is written for, v29.0.1.1, as
// wgpuGetVersion packs a release tag's four numbers into a uint32, a byte
// each. Load takes no other.
const Version uint32 = 0x1D000101

// ErrVersion is the error Load answers when the library it found is another
// wgpu-native than Version.
type ErrVersion struct {
	// File is the library's absolute path.
	File string
	// Version is what its wgpuGetVersion answered, and Want the version Load
	// takes alone, Version.
	Version, Want uint32
}

func (e ErrVersion) Error() string {
	return fmt.Sprintf("wgpu: %s is wgpu-native %s, and this build calls %s alone", e.File, versionString(e.Version), versionString(e.Want))
}

// versionString answers a version wgpuGetVersion packs as its tag's numbers,
// "29.0.1.1".
func versionString(v uint32) string {
	return fmt.Sprintf("%d.%d.%d.%d", v>>24, v>>16&0xFF, v>>8&0xFF, v&0xFF)
}

// procSymbol is one function Load resolves: into address, or, for one that
// takes or answers a float, into function through purego.RegisterFunc.
type procSymbol struct {
	name     string
	address  *uintptr
	function any
}

// loaded is the path of the library Load loaded, "" until one loads, under
// its mutex.
var loaded struct {
	sync.Mutex
	path string
}

// Load loads wgpu-native once for the process: it finds the library as the
// redist module's wgpunative.Find does, in libraryDir if it is not empty,
// beside the executable or in a .app's Contents/Frameworks, and else the copy
// the build embeds; it opens that file by its absolute path, checks its
// wgpuGetVersion is Version, and resolves every function the binding calls.
// It answers an error naming the file when the file cannot be found or
// opened, when it is another version, an ErrVersion, or when it lacks a
// function, and the binding stays unloaded.
//
// Once a library has loaded, a later Load that finds the same file does
// nothing, and one that finds another answers an error naming both: a process
// holds one wgpu-native. No call of the binding is made before a Load has
// answered nil.
func Load(libraryDir string) error {
	path, err := wgpunative.Find(libraryDir)
	if err != nil {
		return fmt.Errorf("wgpu: %w", err)
	}
	loaded.Lock()
	defer loaded.Unlock()
	if loaded.path != "" {
		if loaded.path != path {
			return fmt.Errorf("wgpu: wgpu-native is loaded from %s, and %s cannot load beside it", loaded.path, path)
		}
		return nil
	}
	if err := load(path, Version); err != nil {
		return err
	}
	loaded.path = path
	return nil
}

// load opens the library at path, checks its version is want, and resolves
// every function of procSymbols and nativeProcSymbols, writing none of them
// unless all resolve.
func load(path string, want uint32) error {
	library, err := openLibrary(path)
	if err != nil {
		return fmt.Errorf("wgpu: opening %s: %w", path, err)
	}
	getVersion, err := findSymbol(library, "wgpuGetVersion")
	if err != nil {
		closeLibrary(library)
		return fmt.Errorf("wgpu: %s is no wgpu-native: %w", path, err)
	}
	if version, _, _ := purego.SyscallN(getVersion); uint32(version) != want {
		closeLibrary(library)
		return ErrVersion{File: path, Version: uint32(version), Want: want}
	}
	symbols := append(append([]procSymbol(nil), procSymbols...), nativeProcSymbols...)
	addresses := make([]uintptr, len(symbols))
	for i, symbol := range symbols {
		if addresses[i], err = findSymbol(library, symbol.name); err != nil {
			closeLibrary(library)
			return fmt.Errorf("wgpu: %s lacks %s: %w", path, symbol.name, err)
		}
	}
	for i, symbol := range symbols {
		if symbol.address != nil {
			*symbol.address = addresses[i]
		} else {
			purego.RegisterFunc(symbol.function, addresses[i])
		}
	}
	return nil
}
