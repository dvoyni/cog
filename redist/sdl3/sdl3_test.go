//go:build windows || linux || darwin

package sdl3

import (
	"bytes"
	"compress/gzip"
	"crypto/sha256"
	"debug/elf"
	"encoding/hex"
	"errors"
	"go/build"
	"io"
	"io/fs"
	"os"
	"path/filepath"
	"slices"
	"strconv"
	"strings"
	"testing"

	"github.com/dvoyni/cog/redist"
)

// release is what the package holds of SDL3 3.4.22: each file's path in the
// package, where it came from, the release asset and its SHA-256, as the
// release at github.com/libsdl-org/SDL lists it, or the run of cog's workflow
// that built it, and the file's SHA-256, unzipped, so that a later swap of the
// files is checked against it.
var release = map[string]struct{ source, sha256 string }{
	"windows_amd64/SDL3.dll.gz": {
		"SDL3-3.4.22-win32-x64.zip, SHA-256 274a51d063f1e66dc4a529af80e52e5f9de382be3f045b84f0560d76b277f417",
		"6cffcf8abea2d0368ac7685e1e9bdf02a4f8d02bc33f623801f5898de70c9aa1",
	},
	"windows_arm64/SDL3.dll.gz": {
		"SDL3-3.4.22-win32-arm64.zip, SHA-256 a3daabbd35969c97dc2c684024bf0e21eb1f8692eac59f7032d48607d8b9cb0b",
		"d61b0dcedef1fd8a3fe0765d6a154cd05215a3f75492ce2d0f9285cd20cead36",
	},
	"darwin/SDL3.framework/SDL3.gz": {
		"SDL3-3.4.22.dmg, SHA-256 9f5e89a9280b25ed82fc74f647d56fc75e5aac10da3e79851db43c9725365231",
		"e044f364e4ad7b607fdbf8c020fbdc086ad5208e195f34b9c0c5cf6cc2795385",
	},
	"darwin/SDL3.framework/Resources/Info.plist.gz": {
		"SDL3-3.4.22.dmg, SHA-256 9f5e89a9280b25ed82fc74f647d56fc75e5aac10da3e79851db43c9725365231",
		"f376b1cb7cbfc47d45f7f84c97f621ec22ef7baf87843ed203d42252d33ba244",
	},
	"linux_amd64/libSDL3.so.0.gz": {
		"sdl3-linux's run 47567056194",
		"0dbdfe85bb066a1acdaef76a43392f7cae84a3ae9d0a5a5e5c40e7f0df953f14",
	},
	"linux_arm64/libSDL3.so.0.gz": {
		"sdl3-linux's run 47567056194",
		"56e46eb9fe636e937ef0ecf17c1aa88979ccc6c3054bff2f4a8ce818999dbc57",
	},
}

// systems names the folder of the files each system's build embeds, none for
// a system SDL3 has no library here for.
var systems = map[string]string{
	"windows/amd64": "windows_amd64",
	"windows/arm64": "windows_arm64",
	"linux/amd64":   "linux_amd64",
	"linux/arm64":   "linux_arm64",
	"darwin/amd64":  "darwin",
	"darwin/arm64":  "darwin",
	"windows/386":   "",
}

// packageDir is the package's folder, which holds every system's files.
var packageDir = os.DirFS(".")

// Find answers this system's library, written from the embedded copy with
// every other file of it in place beside it, which is what a test or a go run
// with no library dir and none beside the executable finds; a build that
// embeds none answers ErrNotFound.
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
	folder := strings.TrimSuffix(path, filepath.FromSlash(File))
	err = fs.WalkDir(embedded, ".", func(name string, entry fs.DirEntry, err error) error {
		if err != nil || entry.IsDir() {
			return err
		}
		written := filepath.Join(folder, filepath.FromSlash(strings.TrimSuffix(name, ".gz")))
		found, err := os.ReadFile(written)
		if err != nil {
			return err
		}
		if !bytes.Equal(found, gunzip(t, embedded, name)) {
			t.Errorf("Find wrote %s, which is not the embedded %s", written, name)
		}
		return nil
	})
	if err != nil {
		t.Errorf("Find answered %s without every embedded file beside it: %v", path, err)
	}
}

// Each build embeds its own system's files alone, and none when tagged
// nolibraries, as go/build matches the package's files to a build.
func TestEachBuildEmbedsItsSystemsFilesAloneAndNoneWithNoLibraries(t *testing.T) {
	for system, folder := range systems {
		goos, goarch, _ := strings.Cut(system, "/")
		var files []string
		for file := range release {
			if folder != "" && strings.HasPrefix(file, folder+"/") {
				files = append(files, file)
			}
		}
		slices.Sort(files)
		for tags, want := range map[string]string{"": strings.Join(files, " "), "nolibraries": ""} {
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

// Every file is the one its source gave, by its SHA-256.
func TestEachFileIsItsSourcesBySHA256(t *testing.T) {
	for file, from := range release {
		sum := sha256.Sum256(gunzip(t, packageDir, file))
		if got := hex.EncodeToString(sum[:]); got != from.sha256 {
			t.Errorf("%s has the SHA-256 %s, not that of the file from %s, %s", file, got, from.source, from.sha256)
		}
	}
}

// The Linux libraries need no glibc newer than sniper's 2.31, and load X11
// and Wayland when SDL starts, naming them, rather than linking them, as the
// package's comment says.
func TestTheLinuxLibrariesNeedGlibc231AndLoadX11AndWayland(t *testing.T) {
	for file := range release {
		if !strings.HasPrefix(file, "linux_") {
			continue
		}
		content := gunzip(t, packageDir, file)
		library, err := elf.NewFile(bytes.NewReader(content))
		if err != nil {
			t.Fatal(err)
		}
		needed, err := library.ImportedLibraries()
		if err != nil {
			t.Fatal(err)
		}
		for _, name := range needed {
			if strings.HasPrefix(name, "libX11") || strings.HasPrefix(name, "libwayland") {
				t.Errorf("%s links %s, which SDL should load when it starts", file, name)
			}
		}
		for _, name := range []string{"libX11.so.6", "libwayland-client.so.0"} {
			if !bytes.Contains(content, []byte(name)) {
				t.Errorf("%s does not name %s, so it was built without that video driver", file, name)
			}
		}
		symbols, err := library.ImportedSymbols()
		if err != nil {
			t.Fatal(err)
		}
		for _, symbol := range symbols {
			if newerThanGlibc231(symbol.Version) {
				t.Errorf("%s needs %s of %s, newer than glibc 2.31", file, symbol.Name, symbol.Version)
			}
		}
	}
}

// newerThanGlibc231 reports whether version is glibc's newer than 2.31,
// GLIBC_2.32 and after: every glibc version is 2.N or 2.N.M.
func newerThanGlibc231(version string) bool {
	version, glibc := strings.CutPrefix(version, "GLIBC_2.")
	minor, _, _ := strings.Cut(version, ".")
	n, _ := strconv.Atoi(minor)
	return glibc && n > 31
}

// gunzip answers the gzipped file name of fsys, unzipped.
func gunzip(t *testing.T, fsys fs.FS, name string) []byte {
	t.Helper()
	file, err := fsys.Open(name)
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
