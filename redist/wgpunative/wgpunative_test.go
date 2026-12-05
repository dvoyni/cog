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
	"os"
	"slices"
	"strings"
	"testing"

	"github.com/dvoyni/cog/redist"
)

// release is what the package holds of wgpu-native's release v29.0.1.1 at
// github.com/gfx-rs/wgpu-native, for each system: the release asset the file
// was taken from and its SHA-256, as the release lists it, the file's path in
// the package, and the file's SHA-256, unzipped, so that a later swap of the
// files is checked against it.
var release = map[string]struct{ asset, assetSHA256, file, sha256 string }{
	"windows/amd64": {
		"wgpu-windows-x86_64-msvc-release.zip", "7e67d7445c42aeb85e30f88930fd8d7d83ee769e3390aeb1ada75ebf3cf78132",
		"windows_amd64/wgpu_native.dll.gz", "5e26249c40dcdac43f5adca3195fcf40e4ec6c67472b38510165f411fcc198e7",
	},
	"windows/arm64": {
		"wgpu-windows-aarch64-msvc-release.zip", "4a876421a8c1e5fe72f849b3722214280fe485cb1c56f77f8b0c82414be5b29f",
		"windows_arm64/wgpu_native.dll.gz", "511b4494a0104c6cba25d7974b9bd31879169377dd68c732a885153952071330",
	},
	"linux/amd64": {
		"wgpu-linux-x86_64-release.zip", "95a4d90c071005a98d03eab348beaa6b07e16eb00d1dcdb9f8348f75eb97ec5a",
		"linux_amd64/libwgpu_native.so.gz", "be0d8270dd9d78e1039eeb413ee21be8a89776a752e56d6b0f57eefbbc2d749c",
	},
	"linux/arm64": {
		"wgpu-linux-aarch64-release.zip", "015fcdf1dbae82e614a783cc38017e5399ae0927a889fe9b69c9b664bc61b47a",
		"linux_arm64/libwgpu_native.so.gz", "51d8a711c9a687f824712c42a206800b69f14eff8667a88f2f86936cdef0ebd0",
	},
	"darwin/amd64": {
		"wgpu-macos-x86_64-release.zip", "8e2f7378548ddd0e2cf21e7d864dda46e953f0af724855a33778b85ead206d41",
		"darwin_amd64/libwgpu_native.dylib.gz", "d5175b3c0675e7f66b677a7c28537ff260a698c82fff96179247cd9c9dec6c8d",
	},
	"darwin/arm64": {
		"wgpu-macos-aarch64-release.zip", "a5797a37b1adf720bcd5dcffb291edbbd5b7b14be0a3874c28e6393a655a7a3e",
		"darwin_arm64/libwgpu_native.dylib.gz", "e72e8f1777dd0315bfee91c6b7e7b105234d5c1cc1621db4cf92ffee2ac2ae32",
	},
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
	for system, file := range release {
		goos, goarch, _ := strings.Cut(system, "/")
		for tags, want := range map[string]string{"": file.file, "nolibraries": ""} {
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

// Every system's file is the one in its release asset, by its SHA-256.
func TestEachFileIsTheReleasesBySHA256(t *testing.T) {
	for system, file := range release {
		sum := sha256.Sum256(gunzip(t, packageDir, file.file))
		if got := hex.EncodeToString(sum[:]); got != file.sha256 {
			t.Errorf("%s's %s has the SHA-256 %s, not that of the file in %s (SHA-256 %s), %s",
				system, file.file, got, file.asset, file.assetSHA256, file.sha256)
		}
	}
}

// Upstream's MSVC builds for Windows need the Visual C++ runtime, as the
// package's comment says, until the fork's, linked with the static C runtime,
// replace them.
func TestTheWindowsDLLsNeedTheVisualCPlusPlusRuntime(t *testing.T) {
	for _, system := range []string{"windows/amd64", "windows/arm64"} {
		file := release[system].file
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
		if !slices.ContainsFunc(symbols, func(symbol string) bool {
			_, library, _ := strings.Cut(symbol, ":")
			return strings.EqualFold(library, "VCRUNTIME140.dll")
		}) {
			t.Errorf("%s's %s does not import VCRUNTIME140.dll: say so in the package's comment", system, file)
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
