//go:build (windows || linux || darwin) && (amd64 || arm64)

package host_test

import (
	"go/build"
	"runtime"
	"slices"
	"strings"
	"testing"
)

// Each system builds its own name file alone: Go builds _linux files for
// Android and _darwin files for iOS, which the name files' constraints keep
// out, so Android never answers Linux nor iOS macOS. iOS has none of its own
// yet, and its build fails on the name missing rather than answer macOS.
func TestEachSystemBuildsItsOwnOperatingSystemNameFileAlone(t *testing.T) {
	if runtime.GOOS == "android" {
		t.Skip("a phone has no package source to read the build constraints of")
	}
	for system, want := range map[string][]string{
		"windows": {"operatingsystem_windows.go"},
		"darwin":  {"operatingsystem_darwin.go"},
		"ios":     nil,
		"linux":   {"operatingsystem_linux.go"},
		"android": {"operatingsystem_android.go"},
	} {
		context := build.Default
		context.GOOS = system
		context.GOARCH = "arm64"
		context.CgoEnabled = true
		listed, err := context.ImportDir(".", 0)
		if err != nil {
			t.Fatalf("reading the package for %s/arm64: %v", system, err)
		}
		var nameFiles []string
		for _, file := range slices.Concat(listed.GoFiles, listed.CgoFiles) {
			if strings.HasPrefix(file, "operatingsystem_") {
				nameFiles = append(nameFiles, file)
			}
		}
		if !slices.Equal(nameFiles, want) {
			t.Errorf("for %s the package builds %v, want %v", system, nameFiles, want)
		}
	}
}
