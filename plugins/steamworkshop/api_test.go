//go:build windows || linux || darwin

package steamworkshop

import (
	"path/filepath"
	"reflect"
	"runtime"
	"strings"
	"testing"
)

func TestEveryFunctionBoundIsExportedByEachRedistributable(t *testing.T) {
	libraries := []struct {
		path        string
		readExports func(path string) ([]exportTable, error)
	}{
		{"redist/windows_amd64/lib/steam_api64.dll", readPEExports},
		{"redist/linux_amd64/lib/libsteam_api.so", readELFExports},
		{"redist/darwin/lib/libsteam_api.dylib", readMachOExports},
	}
	functions := (&api{}).functions()
	for _, library := range libraries {
		t.Run(filepath.Base(library.path), func(t *testing.T) {
			exportLists, err := library.readExports(filepath.FromSlash(library.path))
			if err != nil {
				t.Fatal(err)
			}
			for _, exports := range exportLists {
				for _, function := range functions {
					if _, found := exports.names[function.name]; !found {
						t.Errorf("%s (%s) does not export %s", library.path, exports.architecture, function.name)
					}
				}
			}
		})
	}
}

func TestTheLibraryOfThisSystemLoadsFromThePluginsTreeAndBinds(t *testing.T) {
	if runtime.GOOS != "darwin" && runtime.GOARCH != "amd64" {
		t.Skipf("the plugin's redist tree holds no %s library for %s", runtime.GOOS, runtime.GOARCH)
	}
	handle, err := openSteamLibrary(NewPlugin())
	if err != nil {
		t.Fatalf("openSteamLibrary: %v", err)
	}
	bound, err := newAPI(handle)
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
	if _, err := openLibrary(filepath.Join(t.TempDir(), libraryFile)); err == nil {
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
