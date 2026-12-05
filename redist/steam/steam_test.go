//go:build windows || linux || darwin

package steam

import (
	"bytes"
	"compress/gzip"
	"errors"
	"go/build"
	"io"
	"io/fs"
	"os"
	"strings"
	"testing"

	"github.com/dvoyni/cog/redist"
)

// Find answers this system's library, written from the embedded copy, which
// is what a test or a go run with no library dir and none beside the
// executable finds; a build that embeds none answers ErrNotFound.
func TestFindAnswersTheEmbeddedLibraryOfThisSystem(t *testing.T) {
	path, err := Find("")
	if _, statErr := fs.Stat(embedded, File+".gz"); statErr != nil {
		if _, notFound := errors.AsType[redist.ErrNotFound](err); !notFound {
			t.Fatalf("with no copy embedded, Find answered %q, %v, want an ErrNotFound", path, err)
		}
		return
	}
	if err != nil {
		t.Fatalf("Find: %v", err)
	}
	found, err := os.ReadFile(path)
	if err != nil {
		t.Fatal(err)
	}
	if want := gunzipEmbedded(t, File+".gz"); !bytes.Equal(found, want) {
		t.Errorf("Find answered %s, which is not the embedded %s", path, File)
	}
}

// Each build embeds its own system's library alone, and none when tagged
// nolibraries, as go/build matches the package's files to a build.
func TestEachBuildEmbedsItsSystemsLibraryAloneAndNoneWithNoLibraries(t *testing.T) {
	embeddedFiles := map[string]string{
		"windows/amd64": "steam_api64.dll.gz",
		"windows/arm64": "",
		"linux/amd64":   "libsteam_api.so.gz",
		"linux/arm64":   "",
		"darwin/amd64":  "libsteam_api.dylib.gz",
		"darwin/arm64":  "libsteam_api.dylib.gz",
	}
	for system, want := range embeddedFiles {
		goos, goarch, _ := strings.Cut(system, "/")
		for tags, want := range map[string]string{"": want, "nolibraries": ""} {
			context := build.Default
			context.GOOS, context.GOARCH, context.BuildTags = goos, goarch, strings.Fields(tags)
			pkg, err := context.ImportDir(".", 0)
			if err != nil {
				t.Fatalf("matching the package's files to a build for %s: %v", system, err)
			}
			if embeds := strings.Join(pkg.EmbedPatterns, " "); embeds != want {
				t.Errorf("a build for %s tagged %q embeds %q, want %q", system, tags, embeds, want)
			}
		}
	}
}

// gunzipEmbedded answers the content of the embedded gzipped file name.
func gunzipEmbedded(t *testing.T, name string) []byte {
	t.Helper()
	file, err := embedded.Open(name)
	if err != nil {
		t.Fatal(err)
	}
	defer file.Close()
	unzipped, err := gzip.NewReader(file)
	if err != nil {
		t.Fatal(err)
	}
	content, err := io.ReadAll(unzipped)
	if err != nil {
		t.Fatal(err)
	}
	return content
}
