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

// release is what the package holds of wgpu-native's release v29.0.1.1-cog.2
// at github.com/dvoyni/wgpu-native, our fork's: each file's path in the
// package, the release asset it was taken from and its SHA-256, as the release
// lists it, and the file's SHA-256, unzipped, so that a later swap of the
// files is checked against it.
var release = map[string]struct{ asset, assetSHA256, sha256 string }{
	"windows_amd64/wgpu_native.dll.gz": {
		"wgpu-windows-x86_64-msvc-release.zip", "6d3a3bb19aa5e3e1fbcc8bc2d836304a9bee4aa149fab05e05f20b896ac18ef0",
		"2786f1d1d408e6e6a68e86f8fd68fa3b66853a91c6e28f81f8bca3de7fc280df",
	},
	"windows_arm64/wgpu_native.dll.gz": {
		"wgpu-windows-aarch64-msvc-release.zip", "39f811bbdba11be9573b5779e43d1c971df3a545a1e8b3e152577c5569a89f14",
		"77cc5f54c9ed370a6a88526510db7d5ccb26ed6bd7fcd52b5cfc7023e349580d",
	},
	"linux_amd64/libwgpu_native.so.gz": {
		"wgpu-linux-x86_64-release.zip", "7bca510dd8ba35f3290ee18de188032aa8a498cef3e4d5bd43fd39a1b0bf7fc6",
		"4e055485267ecb844c9f755ad1532c88615b13e1cf4fcb48b9f4c4346a8aa107",
	},
	"linux_arm64/libwgpu_native.so.gz": {
		"wgpu-linux-aarch64-release.zip", "02caa4e65143b560beddfd6906a63b681a223d2ca55b9c0afcb7c7eecc2988bd",
		"45a66b193136e747bc5d45a007087bae53a3c7670ac82a673fde39e56ccb4064",
	},
	"darwin/libwgpu_native.dylib.gz": {
		"wgpu-macos-universal-release.zip", "f48f779c1a4add7a725e11b24f1de3fdf1c07b1ec61daca97bd89c21719c0e3a",
		"c5f7f130bdad0971c1b95f0f801fea11cb4eb4811b6cff177fd532214999fb2d",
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
