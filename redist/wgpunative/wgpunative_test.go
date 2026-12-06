//go:build windows || linux || darwin

package wgpunative

import (
	"bytes"
	"compress/gzip"
	"crypto/sha256"
	"debug/pe"
	"encoding/hex"
	"errors"
	"go/build"
	"io"
	"io/fs"
	"maps"
	"os"
	"slices"
	"strings"
	"testing"

	"github.com/dvoyni/cog/redist"
)

// release is what the package holds of wgpu-native's release v29.0.1.1-cog.3
// at github.com/dvoyni/wgpu-native, our fork's: each file's path in the
// package, the release asset it was taken from and its SHA-256, as the release
// lists it, and the file's SHA-256, unzipped, so that a later swap of the
// files is checked against it.
var release = map[string]struct{ asset, assetSHA256, sha256 string }{
	"windows_amd64/wgpu_native.dll.gz": {
		"wgpu-windows-x86_64-msvc-release.zip", "778ed0d6ecb59d98a1871b0eeb740c839d935946e4a2a466874162c89d771ba0",
		"881b55fe75091b8180b26d4bd935718702819ea378852532a38012dd41ca56a1",
	},
	"windows_arm64/wgpu_native.dll.gz": {
		"wgpu-windows-aarch64-msvc-release.zip", "8d42d389a7e73c11546b9d0b0310a8346955927697d7de85ad9f555c415d09a0",
		"e0bf3591923334dac47fb2e55b7de79f3a6651ff39a9f6152ddfdcd1cdc5ac47",
	},
	"linux_amd64/libwgpu_native.so.gz": {
		"wgpu-linux-x86_64-release.zip", "8761cccff5e5c5ffb122ecccec6089c8f3487cfd850472aa6de8fbb176f66079",
		"e874402212bbf5354e3438423aa47ae7ee8983c28b3443aa85ed68540eda7c82",
	},
	"linux_arm64/libwgpu_native.so.gz": {
		"wgpu-linux-aarch64-release.zip", "1141895980e74e3250e84106dc110e2faab75b87004324b1dbca26f08436b4b2",
		"fdf101b0f6e22d3a1e4a59275e7878339ef2a45a201883463f946224162639ce",
	},
	"darwin/libwgpu_native.dylib.gz": {
		"wgpu-macos-universal-release.zip", "5fab062e575a4dc58e82a80266228989228dc0b32c18d75f28dcd91c9c922942",
		"6e942af086b0955e985d0cc037af1500a1bface73d1fb7d75d139870fb1f7d23",
	},
}

// systems names the file each system's build embeds, none for a system
// wgpu-native has no library here for: macOS's one file is for both
// architectures.
var systems = map[string]string{
	"windows/amd64": "windows_amd64/wgpu_native.dll.gz",
	"windows/arm64": "windows_arm64/wgpu_native.dll.gz",
	"linux/amd64":   "linux_amd64/libwgpu_native.so.gz",
	"linux/arm64":   "linux_arm64/libwgpu_native.so.gz",
	"darwin/amd64":  "darwin/libwgpu_native.dylib.gz",
	"darwin/arm64":  "darwin/libwgpu_native.dylib.gz",
	"windows/386":   "",
}

// packageDir is the package's folder, which holds every system's file.
var packageDir = os.DirFS(".")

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
	if want := gunzip(t, embedded, File+".gz"); !bytes.Equal(found, want) {
		t.Errorf("Find answered %s, which is not the embedded %s", path, File)
	}
}

// Each build embeds its own system's library alone, and none when tagged
// nolibraries, as go/build matches the package's files to a build.
func TestEachBuildEmbedsItsSystemsLibraryAloneAndNoneWithNoLibraries(t *testing.T) {
	for system, file := range systems {
		goos, goarch, _ := strings.Cut(system, "/")
		for tags, want := range map[string]string{"": file, "nolibraries": ""} {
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

// Every file is the one in its release asset, by its SHA-256.
func TestEachFileIsTheReleasesBySHA256(t *testing.T) {
	for file, from := range release {
		sum := sha256.Sum256(gunzip(t, packageDir, file))
		if got := hex.EncodeToString(sum[:]); got != from.sha256 {
			t.Errorf("%s has the SHA-256 %s, not that of the file in %s (SHA-256 %s), %s",
				file, got, from.asset, from.assetSHA256, from.sha256)
		}
	}
}

// The fork's MSVC builds for Windows are linked with the static C runtime, as
// the package's comment says, so they import no library of the Visual C++
// runtime, nor of the Universal C runtime it rests on.
func TestTheWindowsDLLsNeedNoVisualCPlusPlusRuntime(t *testing.T) {
	for file := range release {
		if !strings.HasSuffix(file, ".dll.gz") {
			continue
		}
		dll, err := pe.NewFile(bytes.NewReader(gunzip(t, packageDir, file)))
		if err != nil {
			t.Fatal(err)
		}
		// debug/pe's ImportedLibraries answers none: each imported symbol
		// names its library after a colon.
		symbols, err := dll.ImportedSymbols()
		if err != nil {
			t.Fatal(err)
		}
		if len(symbols) == 0 {
			t.Fatalf("%s imports nothing: debug/pe read no imports", file)
		}
		runtimes := map[string]bool{}
		for _, symbol := range symbols {
			_, library, _ := strings.Cut(symbol, ":")
			library = strings.ToLower(library)
			for _, prefix := range []string{"vcruntime", "msvcp", "ucrtbase", "api-ms-win-crt-"} {
				if strings.HasPrefix(library, prefix) {
					runtimes[library] = true
				}
			}
		}
		if len(runtimes) > 0 {
			t.Errorf("%s imports the C runtime's %v: say so in the package's comment", file, slices.Sorted(maps.Keys(runtimes)))
		}
	}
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
