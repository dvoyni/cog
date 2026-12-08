package android

import (
	"archive/zip"
	"bytes"
	"errors"
	"io"
	"io/fs"
	"slices"
	"testing"
	"testing/fstest"
)

func TestTheAssetFSListsWalksAndReadsTheAPKsAssetsAlone(t *testing.T) {
	assets := newTestAssetFS(t, []string{
		"AndroidManifest.xml",
		"lib/arm64-v8a/libgame.so",
		"assets/readme.txt",
		"assets/pictures/arrow.png",
		"assets/pictures/icons/close.png",
		"assets/pictures/icons/open.png",
		"assets/sounds/click.ogg",
	})
	if err := fstest.TestFS(assets, "readme.txt", "pictures/arrow.png", "pictures/icons/close.png", "pictures/icons/open.png", "sounds/click.ogg"); err != nil {
		t.Fatal(err)
	}
	var walked []string
	err := fs.WalkDir(assets, ".", func(name string, _ fs.DirEntry, err error) error {
		walked = append(walked, name)
		return err
	})
	if err != nil {
		t.Fatal(err)
	}
	want := []string{".", "pictures", "pictures/arrow.png", "pictures/icons", "pictures/icons/close.png", "pictures/icons/open.png", "readme.txt", "sounds", "sounds/click.ogg"}
	if !slices.Equal(walked, want) {
		t.Errorf("walked %v, want %v", walked, want)
	}
	if data, err := fs.ReadFile(assets, "pictures/icons/open.png"); err != nil || string(data) != "assets/pictures/icons/open.png" {
		t.Errorf("pictures/icons/open.png reads %q, %v", data, err)
	}
	if info, err := fs.Stat(assets, "pictures/arrow.png"); err != nil || info.Size() != int64(len("assets/pictures/arrow.png")) || info.Name() != "arrow.png" {
		t.Errorf("pictures/arrow.png stats as %v, %v", info, err)
	}
}

func TestTheAssetFSAnswersNotExistOutsideTheAssetsAndInvalidForAnInvalidPath(t *testing.T) {
	assets := newTestAssetFS(t, []string{"AndroidManifest.xml", "assets/readme.txt"})
	for name, want := range map[string]error{
		"AndroidManifest.xml": fs.ErrNotExist,
		"assets/readme.txt":   fs.ErrNotExist,
		"pictures":            fs.ErrNotExist,
		"../readme.txt":       fs.ErrInvalid,
		"/readme.txt":         fs.ErrInvalid,
	} {
		if _, err := assets.Open(name); !errors.Is(err, want) {
			t.Errorf("opening %s answered %v, want %v", name, err, want)
		}
	}
}

func TestAnAssetTheBytesCannotBeOpenedOfFailsToOpenNamingIt(t *testing.T) {
	unopened := errors.New("unopened")
	assets := newAssetFS(newTestAPK(t, []string{"assets/readme.txt"}).File, func(string) (io.ReadSeekCloser, error) { return nil, unopened })
	if _, err := assets.Open("readme.txt"); !errors.Is(err, unopened) {
		t.Errorf("answered %v, want %v", err, unopened)
	}
}

// newTestAssetFS answers the assetFS over an APK of the files names, each
// holding its own name, its bytes read from the APK.
func newTestAssetFS(t *testing.T, names []string) *assetFS {
	apk := newTestAPK(t, names)
	return newAssetFS(apk.File, func(name string) (io.ReadSeekCloser, error) {
		data, err := fs.ReadFile(apk, assetFolder+"/"+name)
		if err != nil {
			return nil, err
		}
		return bytesAsset{bytes.NewReader(data)}, nil
	})
}

// newTestAPK answers a zip of the files names, each stored and holding its
// own name.
func newTestAPK(t *testing.T, names []string) *zip.Reader {
	var written bytes.Buffer
	writer := zip.NewWriter(&written)
	for _, name := range names {
		entry, err := writer.CreateHeader(&zip.FileHeader{Name: name, Method: zip.Store})
		if err != nil {
			t.Fatal(err)
		}
		if _, err := entry.Write([]byte(name)); err != nil {
			t.Fatal(err)
		}
	}
	if err := writer.Close(); err != nil {
		t.Fatal(err)
	}
	reader, err := zip.NewReader(bytes.NewReader(written.Bytes()), int64(written.Len()))
	if err != nil {
		t.Fatal(err)
	}
	return reader
}

// bytesAsset is an asset's bytes read from memory.
type bytesAsset struct{ *bytes.Reader }

// Close does nothing.
func (bytesAsset) Close() error { return nil }
