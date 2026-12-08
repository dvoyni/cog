//go:build (windows || linux || darwin) && (amd64 || arm64)

package wgpunative_test

import (
	"crypto/sha256"
	"debug/pe"
	"encoding/hex"
	"maps"
	"os"
	"path/filepath"
	"slices"
	"strings"
	"testing"
)

// release is what the plugin's redist tree holds of wgpu-native's release
// v29.0.1.1-cog.3 at github.com/dvoyni/wgpu-native, our fork's: each
// library's path in the tree, the release asset it was taken from and its
// SHA-256, as the release lists it, and the library's own SHA-256, so that a
// later swap of the files is checked against it. The macOS library is the
// arm64 slice of the asset's universal file, taken with lipo -thin arm64, as
// cog runs on Apple silicon alone.
var release = map[string]struct{ asset, assetSHA256, sha256 string }{
	"windows_amd64/lib/wgpu_native.dll": {
		"wgpu-windows-x86_64-msvc-release.zip", "778ed0d6ecb59d98a1871b0eeb740c839d935946e4a2a466874162c89d771ba0",
		"881b55fe75091b8180b26d4bd935718702819ea378852532a38012dd41ca56a1",
	},
	"windows_arm64/lib/wgpu_native.dll": {
		"wgpu-windows-aarch64-msvc-release.zip", "8d42d389a7e73c11546b9d0b0310a8346955927697d7de85ad9f555c415d09a0",
		"e0bf3591923334dac47fb2e55b7de79f3a6651ff39a9f6152ddfdcd1cdc5ac47",
	},
	"linux_amd64/lib/libwgpu_native.so": {
		"wgpu-linux-x86_64-release.zip", "8761cccff5e5c5ffb122ecccec6089c8f3487cfd850472aa6de8fbb176f66079",
		"e874402212bbf5354e3438423aa47ae7ee8983c28b3443aa85ed68540eda7c82",
	},
	"linux_arm64/lib/libwgpu_native.so": {
		"wgpu-linux-aarch64-release.zip", "1141895980e74e3250e84106dc110e2faab75b87004324b1dbca26f08436b4b2",
		"fdf101b0f6e22d3a1e4a59275e7878339ef2a45a201883463f946224162639ce",
	},
	"android_arm64/lib/libwgpu_native.so": {
		"wgpu-android-aarch64-release.zip", "740a28732e6d77d506eb14469fab67c54df53545071f4906bad3879521580943",
		"2baea33fba4cab9038139478aa76c93e1ce09728cf81a7fb8cd856989a0108b9",
	},
	"darwin_arm64/lib/libwgpu_native.dylib": {
		"wgpu-macos-universal-release.zip", "5fab062e575a4dc58e82a80266228989228dc0b32c18d75f28dcd91c9c922942",
		"b4bc4c4c8e061774d8f7ed13d8160fca4b17fa6d8fc55b40aff7706fd7bc2619",
	},
}

// Every library in the redist tree is the one in its release asset, by its
// SHA-256.
func TestEachLibraryIsTheReleasesBySHA256(t *testing.T) {
	for file, from := range release {
		library, err := os.ReadFile(filepath.Join("redist", filepath.FromSlash(file)))
		if err != nil {
			t.Fatal(err)
		}
		sum := sha256.Sum256(library)
		if got := hex.EncodeToString(sum[:]); got != from.sha256 {
			t.Errorf("redist/%s has the SHA-256 %s, not that of the file in %s (SHA-256 %s), %s",
				file, got, from.asset, from.assetSHA256, from.sha256)
		}
	}
}

// The fork's MSVC builds for Windows are linked with the static C runtime, as
// the guide says, so they import no library of the Visual C++ runtime, nor of
// the Universal C runtime it rests on.
func TestTheWindowsDLLsNeedNoVisualCPlusPlusRuntime(t *testing.T) {
	for file := range release {
		if !strings.HasSuffix(file, ".dll") {
			continue
		}
		dll, err := pe.Open(filepath.Join("redist", filepath.FromSlash(file)))
		if err != nil {
			t.Fatal(err)
		}
		defer dll.Close()
		// debug/pe's ImportedLibraries answers none: each imported symbol
		// names its library after a colon.
		symbols, err := dll.ImportedSymbols()
		if err != nil {
			t.Fatal(err)
		}
		if len(symbols) == 0 {
			t.Fatalf("redist/%s imports nothing: debug/pe read no imports", file)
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
			t.Errorf("redist/%s imports the C runtime's %v: say so in the guide", file, slices.Sorted(maps.Keys(runtimes)))
		}
	}
}
