//go:build (windows || linux || darwin) && (amd64 || arm64)

package wgpu

import (
	"errors"
	"os"
	"path/filepath"
	"strings"
	"testing"

	"github.com/dvoyni/cog/redist/wgpunative"
)

// mustLoad loads the library the redist module finds, and answers its path.
func mustLoad(t *testing.T) string {
	t.Helper()
	if err := Load(""); err != nil {
		t.Fatalf("Load answered %v", err)
	}
	path, err := wgpunative.Find("")
	if err != nil {
		t.Fatal(err)
	}
	return path
}

func TestLoadLoadsTheLibraryTheRedistModuleFindsOnce(t *testing.T) {
	path := mustLoad(t)
	if err := Load(""); err != nil {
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
	path, err := wgpunative.Find("")
	if err != nil {
		t.Fatal(err)
	}
	err = load(path, Version+1)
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
	path := filepath.Join(t.TempDir(), wgpunative.File)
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
	directory := t.TempDir()
	if err := os.WriteFile(filepath.Join(directory, wgpunative.File), library, 0o755); err != nil {
		t.Fatal(err)
	}
	err = Load(directory)
	if err == nil || !strings.Contains(err.Error(), loadedPath) || !strings.Contains(err.Error(), directory) {
		t.Errorf("Load of another copy answered %v, want an error naming %s and %s", err, loadedPath, directory)
	}
}

func TestVersionStringIsTheTagsFourNumbers(t *testing.T) {
	if got := versionString(Version); got != "29.0.1.1" {
		t.Errorf("versionString(Version) is %q, want 29.0.1.1", got)
	}
}
