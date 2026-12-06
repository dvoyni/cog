//go:build (windows || linux || darwin) && (amd64 || arm64)

package sdl

import (
	"fmt"
	"sync"

	"github.com/ebitengine/purego"
)

// Version is the SDL the binding is written for, 3.4.22, as SDL_VERSION
// packs it: its major version times a million, its minor version times a
// thousand and its micro version. Load takes SDL 3 at this version or later.
const Version = 3004022

// ErrVersion is the error Load answers when the library it opens is an SDL
// other than 3, or older than Version.
type ErrVersion struct {
	// File is the library's path.
	File string
	// Version is what its SDL_GetVersion answered, and Want the oldest
	// version Load takes, Version.
	Version, Want int32
}

func (e ErrVersion) Error() string {
	return fmt.Sprintf("sdl: %s is SDL %s, and this build calls SDL %d at %s or later", e.File, versionString(e.Version), e.Want/1000000, versionString(e.Want))
}

// versionString answers a version SDL_VERSION packs as its three numbers,
// "3.4.22".
func versionString(v int32) string {
	return fmt.Sprintf("%d.%d.%d", v/1000000, v/1000%1000, v%1000)
}

// procSymbol is one function Load resolves: into address, or, for one that
// takes or answers a float, or answers a string or a pointer to a struct of
// SDL's, into function through purego.RegisterFunc.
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

// Load loads SDL once for the process from path, the absolute path of its
// library: it opens the file, checks that its SDL_GetVersion is SDL 3 at
// Version or later, and resolves every function the binding calls. It
// answers an error naming the file when the file cannot be opened, when it
// is another version, an ErrVersion, or when it lacks a function, and the
// binding stays unloaded.
//
// Once a library has loaded, a later Load of the same path does nothing, and
// one of another answers an error naming both: a process holds one SDL. No
// call of the binding is made before a Load has answered nil. Load alone may
// be called from any goroutine.
func Load(path string) error {
	loaded.Lock()
	defer loaded.Unlock()
	if loaded.path != "" {
		if loaded.path != path {
			return fmt.Errorf("sdl: SDL is loaded from %s, and %s cannot load beside it", loaded.path, path)
		}
		return nil
	}
	if err := load(path, Version); err != nil {
		return err
	}
	loaded.path = path
	return nil
}

// load opens the library at path, checks it is SDL 3 at want or later, and
// resolves every function of procSymbols, writing none of them unless all
// resolve.
func load(path string, want int32) error {
	library, err := openLibrary(path)
	if err != nil {
		return fmt.Errorf("sdl: opening %s: %w", path, err)
	}
	getVersion, err := findSymbol(library, "SDL_GetVersion")
	if err != nil {
		closeLibrary(library)
		return fmt.Errorf("sdl: %s is no SDL 3: %w", path, err)
	}
	r, _, _ := purego.SyscallN(getVersion)
	if version := int32(r); version/1000000 != want/1000000 || version < want {
		closeLibrary(library)
		return ErrVersion{File: path, Version: version, Want: want}
	}
	addresses := make([]uintptr, len(procSymbols))
	for i, symbol := range procSymbols {
		if addresses[i], err = findSymbol(library, symbol.name); err != nil {
			closeLibrary(library)
			return fmt.Errorf("sdl: %s lacks %s: %w", path, symbol.name, err)
		}
	}
	for i, symbol := range procSymbols {
		if symbol.address != nil {
			*symbol.address = addresses[i]
		} else {
			purego.RegisterFunc(symbol.function, addresses[i])
		}
	}
	return nil
}
