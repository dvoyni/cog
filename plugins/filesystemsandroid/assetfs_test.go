package filesystemsandroid

import (
	"archive/zip"
	"bytes"
	"errors"
	"io"
	"io/fs"
	"maps"
	"path"
	"runtime"
	"slices"
	"testing"
	"testing/fstest"
)

// fakeAssetLibrary opens assets as Android's asset manager does: the APK's,
// and the framework's beside them, which are no part of the APK. It counts
// the assets open, and every open.
type fakeAssetLibrary struct {
	files      map[string]string
	openCount  int
	totalOpens int
}

// newFakeAssets answers an AssetFS over the APK's assets files, read through
// a library that also opens frameworkAssets, and that library.
func newFakeAssets(files map[string]string) (*AssetFS, *fakeAssetLibrary) {
	library := &fakeAssetLibrary{files: maps.Clone(files)}
	maps.Copy(library.files, frameworkAssets)
	sizes := map[string]int64{}
	for name, data := range files {
		sizes[name] = int64(len(data))
	}
	return newAssetFS(library, sizes), library
}

func (l *fakeAssetLibrary) open(name string) (io.ReadSeekCloser, bool) {
	data, found := l.files[name]
	if !found {
		return nil, false
	}
	l.openCount++
	l.totalOpens++
	return &fakeAsset{Reader: bytes.NewReader([]byte(data)), library: l}, true
}

// fakeAsset is an asset of a fakeAssetLibrary, open until closed once.
type fakeAsset struct {
	*bytes.Reader
	library *fakeAssetLibrary
	closed  bool
}

func (a *fakeAsset) Close() error {
	if a.closed {
		return fs.ErrClosed
	}
	a.closed = true
	a.library.openCount--
	return nil
}

// apkAssets is an APK's assets: two files at the root, three in sounds, one
// in sounds/music, and textures holding only a folder.
var apkAssets = map[string]string{
	"hello.txt":               "hello from the APK",
	"config.json":             "{}",
	"sounds/click.ogg":        "click",
	"sounds/step.ogg":         "a step on gravel",
	"sounds/README":           "sounds",
	"sounds/music/theme.ogg":  "theme",
	"textures/stone/wall.png": "wall",
}

// frameworkAssets are assets Android's asset manager opens from the
// framework, beside the APK's.
var frameworkAssets = map[string]string{
	"images/clock_font.png": "a font",
	"sounds/framework.ogg":  "a framework sound",
}

func TestOpenReadsSeeksAndStatsAnAsset(t *testing.T) {
	assets, library := newFakeAssets(apkAssets)
	file, err := assets.Open("sounds/step.ogg")
	if err != nil {
		t.Fatal(err)
	}
	info, err := file.Stat()
	if err != nil {
		t.Fatal(err)
	}
	if info.Name() != "step.ogg" || info.Size() != 16 || info.IsDir() || info.Mode() != 0o444 {
		t.Fatalf("stat = %s, %d bytes, mode %v", info.Name(), info.Size(), info.Mode())
	}
	head := make([]byte, 6)
	if _, err := io.ReadFull(file, head); err != nil || string(head) != "a step" {
		t.Fatalf("first read = %q, %v", head, err)
	}
	seeker, ok := file.(io.Seeker)
	if !ok {
		t.Fatal("an asset opened does not seek")
	}
	if position, err := seeker.Seek(-6, io.SeekEnd); err != nil || position != 10 {
		t.Fatalf("seek = %d, %v", position, err)
	}
	rest, err := io.ReadAll(file)
	if err != nil || string(rest) != "gravel" {
		t.Fatalf("read after the seek = %q, %v", rest, err)
	}
	if err := file.Close(); err != nil {
		t.Fatal(err)
	}
	if library.openCount != 0 {
		t.Fatalf("%d assets left open after Close", library.openCount)
	}
}

func TestReadFileAnswersAnAssetsBytesAtAnyDepth(t *testing.T) {
	assets, library := newFakeAssets(apkAssets)
	for _, name := range []string{"hello.txt", "sounds/music/theme.ogg", "textures/stone/wall.png"} {
		data, err := assets.ReadFile(name)
		if err != nil || string(data) != apkAssets[name] {
			t.Errorf("ReadFile(%q) = %q, %v", name, data, err)
		}
	}
	if data, err := fs.ReadFile(assets, "sounds/click.ogg"); err != nil || string(data) != "click" {
		t.Errorf("fs.ReadFile = %q, %v", data, err)
	}
	if library.openCount != 0 {
		t.Fatalf("%d assets left open", library.openCount)
	}
}

func TestReadDirListsTheFilesAndFoldersDirectlyInAFolderSortedOpeningNone(t *testing.T) {
	assets, library := newFakeAssets(apkAssets)
	entries, err := assets.ReadDir("sounds")
	if err != nil {
		t.Fatal(err)
	}
	var listed []string
	for _, entry := range entries {
		info, err := entry.Info()
		if err != nil {
			t.Fatal(err)
		}
		folder := entry.Name() == "music"
		if entry.IsDir() != folder || info.IsDir() != folder || (entry.Type() == fs.ModeDir) != folder ||
			info.Size() != int64(len(apkAssets["sounds/"+entry.Name()])) {
			t.Errorf("entry %s: folder %v, info's %v, type %v, %d bytes", entry.Name(), entry.IsDir(), info.IsDir(), entry.Type(), info.Size())
		}
		listed = append(listed, entry.Name())
	}
	if want := []string{"README", "click.ogg", "music", "step.ogg"}; !slices.Equal(listed, want) {
		t.Errorf("sounds lists %v, want %v", listed, want)
	}
	var walked []string
	if err := fs.WalkDir(assets, ".", func(name string, _ fs.DirEntry, err error) error {
		walked = append(walked, name)
		return err
	}); err != nil {
		t.Fatal(err)
	}
	want := []string{".", "config.json", "hello.txt", "sounds", "sounds/README", "sounds/click.ogg", "sounds/music",
		"sounds/music/theme.ogg", "sounds/step.ogg", "textures", "textures/stone", "textures/stone/wall.png"}
	if !slices.Equal(walked, want) {
		t.Errorf("a walk from the root reaches %v, want %v", walked, want)
	}
	if library.totalOpens != 0 {
		t.Errorf("listing and walking opened %d assets", library.totalOpens)
	}
}

func TestAListingAnswersACopyOfItsOwn(t *testing.T) {
	assets, _ := newFakeAssets(apkAssets)
	first, err := assets.ReadDir("sounds")
	if err != nil {
		t.Fatal(err)
	}
	first[0] = nil
	second, err := assets.ReadDir("sounds")
	if err != nil || second[0] == nil {
		t.Fatalf("a listing changed by its caller changed the next: %v, %v", second, err)
	}
}

func TestAFolderOpensAndStats(t *testing.T) {
	assets, _ := newFakeAssets(apkAssets)
	for _, name := range []string{".", "sounds", "sounds/music", "textures", "textures/stone"} {
		info, err := assets.Stat(name)
		if err != nil || !info.IsDir() || info.Mode() != fs.ModeDir|0o555 || info.Name() != path.Base(name) {
			t.Errorf("Stat(%q) = %v, %v", name, info, err)
		}
		folder, err := assets.Open(name)
		if err != nil {
			t.Errorf("Open(%q): %v", name, err)
			continue
		}
		if _, err := folder.Read(make([]byte, 1)); err == nil {
			t.Errorf("Open(%q) reads bytes", name)
		}
		if err := folder.Close(); err != nil {
			t.Errorf("closing %q: %v", name, err)
		}
	}
}

func TestAMissingNameIsErrNotExistAndAnInvalidOneErrInvalid(t *testing.T) {
	assets, library := newFakeAssets(apkAssets)
	calls := map[string]func(name string) error{
		"Open":     func(name string) error { _, err := assets.Open(name); return err },
		"Stat":     func(name string) error { _, err := assets.Stat(name); return err },
		"ReadFile": func(name string) error { _, err := assets.ReadFile(name); return err },
		"ReadDir":  func(name string) error { _, err := assets.ReadDir(name); return err },
	}
	for call, run := range calls {
		for _, name := range []string{"missing.txt", "sounds/missing.ogg", "missing/hello.txt"} {
			if err := run(name); !errors.Is(err, fs.ErrNotExist) {
				t.Errorf("%s(%q) = %v, want fs.ErrNotExist", call, name, err)
			}
		}
		for _, name := range []string{"/hello.txt", "./hello.txt", "sounds//click.ogg", "../hello.txt"} {
			if err := run(name); !errors.Is(err, fs.ErrInvalid) {
				t.Errorf("%s(%q) = %v, want fs.ErrInvalid", call, name, err)
			}
		}
	}
	if _, err := assets.ReadFile("sounds"); err == nil || errors.Is(err, fs.ErrNotExist) {
		t.Errorf("ReadFile of a folder = %v, want that it is a folder", err)
	}
	if _, err := assets.ReadDir("hello.txt"); err == nil || errors.Is(err, fs.ErrNotExist) {
		t.Errorf("ReadDir of a file = %v, want that it is no folder", err)
	}
	if library.openCount != 0 {
		t.Fatalf("%d assets left open", library.openCount)
	}
}

func TestTheFrameworksAssetsAreNoneOfTheAPKs(t *testing.T) {
	assets, _ := newFakeAssets(apkAssets)
	for name := range frameworkAssets {
		if _, err := assets.Open(name); !errors.Is(err, fs.ErrNotExist) {
			t.Errorf("Open(%q), the framework's = %v, want fs.ErrNotExist", name, err)
		}
		if _, err := assets.ReadFile(name); !errors.Is(err, fs.ErrNotExist) {
			t.Errorf("ReadFile(%q), the framework's = %v, want fs.ErrNotExist", name, err)
		}
	}
	if _, err := assets.Stat("images"); !errors.Is(err, fs.ErrNotExist) {
		t.Errorf("Stat of the framework's folder = %v, want fs.ErrNotExist", err)
	}
}

func TestTheAssetFSPassesTestFS(t *testing.T) {
	assets, _ := newFakeAssets(apkAssets)
	if err := fstest.TestFS(assets, slices.Collect(maps.Keys(apkAssets))...); err != nil {
		t.Error(err)
	}
}

func TestTheAssetsAreTheAPKsFilesUnderAssetsWithTheirSizes(t *testing.T) {
	var apk bytes.Buffer
	archive := zip.NewWriter(&apk)
	for name, data := range map[string]string{
		"AndroidManifest.xml":           "manifest",
		"lib/arm64-v8a/libgame.so":      "code",
		"assets/hello.txt":              "hello",
		"assets/sounds/music/theme.ogg": "a theme",
		"assets/sounds/":                "",
		"assets/sounds\\click.ogg":      "a name with a backslash",
		"assets//double.txt":            "an invalid name",
	} {
		writer, err := archive.Create(name)
		if err != nil {
			t.Fatal(err)
		}
		if _, err := writer.Write([]byte(data)); err != nil {
			t.Fatal(err)
		}
	}
	if err := archive.Close(); err != nil {
		t.Fatal(err)
	}
	sizes, err := readAPKAssetSizes(bytes.NewReader(apk.Bytes()), int64(apk.Len()))
	if err != nil {
		t.Fatal(err)
	}
	want := map[string]int64{"hello.txt": 5, "sounds/music/theme.ogg": 7, "sounds\\click.ogg": 23}
	if !maps.Equal(sizes, want) {
		t.Errorf("assets = %v, want %v", sizes, want)
	}
	if _, err := readAPKAssetSizes(bytes.NewReader([]byte("no zip")), 6); err == nil {
		t.Error("what is no zip read as an APK")
	}
}

func TestOffAndroidTheConstructorsAnswerErrNotAndroid(t *testing.T) {
	if runtime.GOOS == "android" {
		t.Skip("on Android they reach the activity")
	}
	if _, err := NewAssetFS(); !errors.Is(err, ErrNotAndroid) {
		t.Errorf("NewAssetFS = %v, want ErrNotAndroid", err)
	}
	if _, err := InternalDataPath(); !errors.Is(err, ErrNotAndroid) {
		t.Errorf("InternalDataPath = %v, want ErrNotAndroid", err)
	}
}
