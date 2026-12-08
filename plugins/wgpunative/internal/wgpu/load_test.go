//go:build (windows || linux || darwin) && (amd64 || arm64)

package wgpu

import (
	"errors"
	"os"
	"path/filepath"
	"runtime"
	"strings"
	"testing"
)

// libraryPath answers this system's LibraryFile in the plugin's redist tree,
// two folders up, as a fixture: the binding's tests cannot import the plugin
// to ask plugin.Library.
func libraryPath(t *testing.T) string {
	t.Helper()
	for _, platform := range []string{runtime.GOOS + "_" + runtime.GOARCH, runtime.GOOS} {
		path, err := filepath.Abs(filepath.Join("..", "..", "redist", platform, "lib", LibraryFile))
		if err != nil {
			t.Fatal(err)
		}
		if _, err := os.Stat(path); err == nil {
			return path
		}
	}
	t.Fatalf("the plugin's redist tree holds no %s for %s/%s", LibraryFile, runtime.GOOS, runtime.GOARCH)
	return ""
}

// mustLoad loads the library in the plugin's redist tree, and answers its
// path.
func mustLoad(t *testing.T) string {
	t.Helper()
	path := libraryPath(t)
	if err := Load(path); err != nil {
		t.Fatalf("Load answered %v", err)
	}
	return path
}

func TestLoadLoadsTheLibraryOnce(t *testing.T) {
	path := mustLoad(t)
	if err := Load(path); err != nil {
		t.Errorf("a second Load answered %v, want nil", err)
	}
	loaded.Lock()
	defer loaded.Unlock()
	if loaded.path != path {
		t.Errorf("Load loaded %q, want %q", loaded.path, path)
	}
	for _, symbol := range procSymbols {
		if symbol.address != nil && *symbol.address == 0 {
			t.Errorf("%s is not resolved", symbol.name)
		}
	}
}

func TestLoadRejectsAnotherVersionNamingTheFileAndBothVersions(t *testing.T) {
	path := libraryPath(t)
	err := load(path, Version+1)
	if got, isVersion := errors.AsType[ErrVersion](err); !isVersion || got != (ErrVersion{File: path, Version: Version, Want: Version + 1}) {
		t.Fatalf("load for another version answered %v, want ErrVersion{%q, %#x}", err, path, Version)
	}
	for _, want := range []string{path, "29.0.1.1", "29.0.1.2"} {
		if !strings.Contains(err.Error(), want) {
			t.Errorf("the error %q does not name %s", err, want)
		}
	}
}

func TestLoadNamesAFileThatIsNoLibrary(t *testing.T) {
	path := filepath.Join(t.TempDir(), LibraryFile)
	if err := os.WriteFile(path, []byte("no library"), 0o644); err != nil {
		t.Fatal(err)
	}
	if err := load(path, Version); err == nil || !strings.Contains(err.Error(), path) {
		t.Errorf("loading a file that is no library answered %v, want an error naming it", err)
	}
}

func TestLoadRefusesASecondLibraryNamingBoth(t *testing.T) {
	loadedPath := mustLoad(t)
	library, err := os.ReadFile(loadedPath)
	if err != nil {
		t.Fatal(err)
	}
	path := filepath.Join(t.TempDir(), LibraryFile)
	if err := os.WriteFile(path, library, 0o755); err != nil {
		t.Fatal(err)
	}
	err = Load(path)
	if err == nil || !strings.Contains(err.Error(), loadedPath) || !strings.Contains(err.Error(), path) {
		t.Errorf("Load of another copy answered %v, want an error naming %s and %s", err, loadedPath, path)
	}
}

func TestVersionStringIsTheTagsFourNumbers(t *testing.T) {
	if got := versionString(Version); got != "29.0.1.1" {
		t.Errorf("versionString(Version) is %q, want 29.0.1.1", got)
	}
}
