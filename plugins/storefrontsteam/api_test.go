//go:build windows || linux || darwin

package storefrontsteam

import (
	"os"
	"path/filepath"
	"reflect"
	"runtime"
	"strings"
	"testing"
)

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
			exportLists, err := library.readExports(filepath.Join("redist", library.name))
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

func TestTheLibraryOfThisOSLoadsFromBesideTheExecutableAndBinds(t *testing.T) {
	if runtime.GOOS != "darwin" && runtime.GOARCH != "amd64" {
		t.Skipf("redist/ holds no %s library for %s", runtime.GOOS, runtime.GOARCH)
	}
	// Not t.TempDir: Windows cannot remove a library the process holds loaded,
	// so the directory is removed as far as it can be.
	directory, err := os.MkdirTemp("", "storefrontsteam")
	if err != nil {
		t.Fatal(err)
	}
	t.Cleanup(func() { _ = os.RemoveAll(directory) })
	library, err := os.ReadFile(filepath.Join("redist", steamLibrary))
	if err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(filepath.Join(directory, steamLibrary), library, 0o755); err != nil {
		t.Fatal(err)
	}

	handle, err := openSteamLibraryFrom(directory)
	if err != nil {
		t.Fatalf("openSteamLibraryFrom: %v", err)
	}
	steam, err := newAPI(handle)
	if err != nil {
		t.Fatalf("newAPI: %v", err)
	}
	fields := reflect.ValueOf(steam).Elem()
	for i := range fields.NumField() {
		if fields.Field(i).IsNil() {
			t.Errorf("api.%s is not bound", fields.Type().Field(i).Name)
		}
	}
}

func TestALibraryThatDoesNotLoadAnswersAnError(t *testing.T) {
	if _, err := openLibrary(filepath.Join(t.TempDir(), steamLibrary)); err == nil {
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
	steam, err := newAPI(library)
	if err == nil {
		t.Fatal("binding a library that lacks Steam's functions answered no error")
	}
	if steam != nil {
		t.Error("binding a library that lacks Steam's functions answered an api")
	}
	if first := (&api{}).functions()[0].name; !strings.Contains(err.Error(), first) {
		t.Errorf("the error %q does not name the missing %s", err, first)
	}
}
