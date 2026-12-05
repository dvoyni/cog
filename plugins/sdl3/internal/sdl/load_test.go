//go:build (windows || linux || darwin) && (amd64 || arm64)

package sdl

import (
	"errors"
	"os"
	"path/filepath"
	"strings"
	"testing"

	"github.com/dvoyni/cog/redist/sdl3"
)

// mustLoad loads the library the redist module finds, and answers its path.
func mustLoad(t *testing.T) string {
	t.Helper()
	path, err := sdl3.Find("")
	if err != nil {
		t.Fatal(err)
	}
	if err := Load(path); err != nil {
		t.Fatalf("Load answered %v", err)
	}
	return path
}

func TestLoadLoadsTheLibraryOnceAndResolvesEveryFunction(t *testing.T) {
	path := mustLoad(t)
	if err := Load(path); err != nil {
		t.Errorf("a second Load answered %v, want nil", err)
	}
	for _, symbol := range procSymbols {
		if symbol.address != nil && *symbol.address == 0 {
			t.Errorf("%s is not resolved", symbol.name)
		}
	}
	if sdlGetError == nil || sdlGetWindowDisplayScale == nil {
		t.Error("the functions RegisterFunc makes are not made")
	}
}

func TestLoadRejectsAnOlderVersionNamingTheFileAndBothVersions(t *testing.T) {
	path := mustLoad(t)
	err := load(path, Version+1)
	if got, isVersion := errors.AsType[ErrVersion](err); !isVersion || got != (ErrVersion{File: path, Version: Version, Want: Version + 1}) {
		t.Fatalf("load for a later version answered %v, want ErrVersion{%q, %d, %d}", err, path, Version, Version+1)
	}
	for _, want := range []string{path, "3.4.22", "3.4.23"} {
		if !strings.Contains(err.Error(), want) {
			t.Errorf("the error %q does not name %s", err, want)
		}
	}
}

func TestLoadRejectsAnotherMajorVersion(t *testing.T) {
	path := mustLoad(t)
	err := load(path, 4000000)
	if got, isVersion := errors.AsType[ErrVersion](err); !isVersion || got.Version != Version {
		t.Fatalf("load for SDL 4 answered %v, want an ErrVersion naming %d", err, Version)
	}
	if !strings.Contains(err.Error(), "SDL 4") {
		t.Errorf("the error %q does not name SDL 4", err)
	}
}

func TestLoadNamesAFileThatIsNoLibrary(t *testing.T) {
	path := filepath.Join(t.TempDir(), "SDL3")
	if err := os.WriteFile(path, []byte("no library"), 0o644); err != nil {
		t.Fatal(err)
	}
	if err := load(path, Version); err == nil || !strings.Contains(err.Error(), path) {
		t.Errorf("loading a file that is no library answered %v, want an error naming it", err)
	}
}

func TestLoadRefusesASecondLibraryNamingBoth(t *testing.T) {
	loadedPath := mustLoad(t)
	other := filepath.Join(t.TempDir(), "SDL3")
	err := Load(other)
	if err == nil || !strings.Contains(err.Error(), loadedPath) || !strings.Contains(err.Error(), other) {
		t.Errorf("Load of another path answered %v, want an error naming %s and %s", err, loadedPath, other)
	}
}

func TestVersionStringIsTheThreeNumbers(t *testing.T) {
	if got := versionString(Version); got != "3.4.22" {
		t.Errorf("versionString(Version) is %q, want 3.4.22", got)
	}
}
