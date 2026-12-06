//go:build windows || linux || darwin

package storefrontsteam

import (
	"compress/gzip"
	"errors"
	"io"
	"os"
	"path/filepath"
	"reflect"
	"runtime"
	"strings"
	"testing"

	"github.com/dvoyni/cog/redist"
	"github.com/dvoyni/cog/redist/steam"
)

// redistSteam is the folder of redist's steam package in this repository,
// which holds every system's library, gzipped: a build embeds its own alone.
var redistSteam = filepath.Join("..", "..", "redist", "steam")

// gunzipRedistributable writes the redistributable name of redistSteam,
// unzipped, into directory, and answers its path there.
func gunzipRedistributable(t *testing.T, name, directory string) string {
	t.Helper()
	gzipped, err := os.Open(filepath.Join(redistSteam, name+".gz"))
	if err != nil {
		t.Fatal(err)
	}
	defer gzipped.Close()
	unzipped, err := gzip.NewReader(gzipped)
	if err != nil {
		t.Fatal(err)
	}
	library, err := io.ReadAll(unzipped)
	if err != nil {
		t.Fatal(err)
	}
	path := filepath.Join(directory, name)
	if err := os.WriteFile(path, library, 0o755); err != nil {
		t.Fatal(err)
	}
	return path
}

func TestEveryFunctionBoundIsExportedByEachRedistributable(t *testing.T) {
	libraries := []struct {
		name        string
		readExports func(path string) ([]exportTable, error)
	}{
		{"steam_api64.dll", readPEExports},
		{"libsteam_api.so", readELFExports},
		{"libsteam_api.dylib", readMachOExports},
	}
	functions := (&api{}).functions()
	for _, library := range libraries {
		t.Run(library.name, func(t *testing.T) {
			exportLists, err := library.readExports(gunzipRedistributable(t, library.name, t.TempDir()))
			if err != nil {
				t.Fatal(err)
			}
			for _, exports := range exportLists {
				for _, function := range functions {
					if _, found := exports.names[function.name]; !found {
						t.Errorf("%s (%s) does not export %s", library.name, exports.architecture, function.name)
					}
				}
			}
		})
	}
}

func TestTheLibraryOfThisOSLoadsFromTheLibraryDirAndBinds(t *testing.T) {
	if runtime.GOOS != "darwin" && runtime.GOARCH != "amd64" {
		t.Skipf("redist holds no %s library for %s", runtime.GOOS, runtime.GOARCH)
	}
	// Not t.TempDir: Windows cannot remove a library the process holds loaded,
	// so the directory is removed as far as it can be.
	directory, err := os.MkdirTemp("", "storefrontsteam")
	if err != nil {
		t.Fatal(err)
	}
	t.Cleanup(func() { _ = os.RemoveAll(directory) })
	gunzipRedistributable(t, steam.File, directory)

	handle, err := openSteamLibrary(directory)
	if err != nil {
		t.Fatalf("openSteamLibrary: %v", err)
	}
	requireEveryFunctionBound(t, handle)
}

func TestWithNoLibraryDirTheEmbeddedLibraryLoadsAndBinds(t *testing.T) {
	handle, err := openSteamLibrary("")
	if _, notFound := errors.AsType[redist.ErrNotFound](err); notFound {
		t.Skipf("this build embeds no Steam library: %v", err)
	}
	if err != nil {
		t.Fatalf("openSteamLibrary: %v", err)
	}
	requireEveryFunctionBound(t, handle)
}

// requireEveryFunctionBound binds api from library and fails the test unless
// every function is bound.
func requireEveryFunctionBound(t *testing.T, library uintptr) {
	t.Helper()
	bound, err := newAPI(library)
	if err != nil {
		t.Fatalf("newAPI: %v", err)
	}
	fields := reflect.ValueOf(bound).Elem()
	for i := range fields.NumField() {
		if fields.Field(i).IsNil() {
			t.Errorf("api.%s is not bound", fields.Type().Field(i).Name)
		}
	}
}

func TestALibraryThatDoesNotLoadAnswersAnError(t *testing.T) {
	if _, err := openLibrary(filepath.Join(t.TempDir(), steam.File)); err == nil {
		t.Fatal("opening a library that is not there answered no error")
	}
}

func TestALibraryThatLacksAFunctionAnswersAnError(t *testing.T) {
	systemLibraries := map[string]string{
		"darwin":  "/usr/lib/libSystem.B.dylib",
		"linux":   "libc.so.6",
		"windows": "kernel32.dll",
	}
	library, err := openLibrary(systemLibraries[runtime.GOOS])
	if err != nil {
		t.Fatal(err)
	}
	bound, err := newAPI(library)
	if err == nil {
		t.Fatal("binding a library that lacks Steam's functions answered no error")
	}
	if bound != nil {
		t.Error("binding a library that lacks Steam's functions answered an api")
	}
	if first := (&api{}).functions()[0].name; !strings.Contains(err.Error(), first) {
		t.Errorf("the error %q does not name the missing %s", err, first)
	}
}
