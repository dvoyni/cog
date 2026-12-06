//go:build (windows || linux || darwin) && (amd64 || arm64)

package wgpu

import (
	"crypto/sha256"
	"encoding/hex"
	"os"
	"path/filepath"
	"testing"
)

// releaseFiles are the SHA-256 of the headers as gfx-rs/wgpu-native's
// v29.0.1.1 release ships them, include/webgpu/webgpu.h, include/webgpu/wgpu.h
// and wgpu-native-meta/webgpu.yml of wgpu-macos-aarch64-release.zip, the same
// as webgpu-headers' at 673658bc and wgpu-native's ffi/wgpu.h at the tag.
var releaseFiles = map[string]string{
	"webgpu.yml": "f9e2ef6f1b5f91ad1c077c15c6fba5f55e6f52935af2adef40bc5597b06bb5ca",
	"webgpu.h":   "a483031c3fed05ea5dd1c74082a71676c46c5b2b820ccca10da515c033efc997",
	"wgpu.h":     "7bd23656d394f620a804b1f174444ea17082b6d330a2fca0c0e6b1121ec4b284",
}

func TestTheHeadersAreTheReleasesOwn(t *testing.T) {
	for name, want := range releaseFiles {
		contents, err := os.ReadFile(filepath.Join("headers", name))
		if err != nil {
			t.Fatal(err)
		}
		if sum := sha256.Sum256(contents); hex.EncodeToString(sum[:]) != want {
			t.Errorf("headers/%s is not the release's: its SHA-256 is %x, want %s", name, sum, want)
		}
	}
}
