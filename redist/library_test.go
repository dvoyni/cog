package redist

import (
	"bytes"
	"compress/gzip"
	"errors"
	"io/fs"
	"os"
	"path/filepath"
	"slices"
	"strings"
	"testing"
	"testing/fstest"
)

// places is a layout of every place Find looks in, each a folder of its own
// under one test's temporary folder.
type places struct {
	libraryDir, executable, cache string
}

// newPlaces lays out an executable in its folder, beside a library folder and
// a cache folder, neither made yet. inApp puts the executable in a .app's
// Contents/MacOS.
func newPlaces(t *testing.T, inApp bool) places {
	t.Helper()
	// Resolved, as find resolves the executable's path: macOS's temporary
	// folder is under a symlink.
	root, err := filepath.EvalSymlinks(t.TempDir())
	if err != nil {
		t.Fatal(err)
	}
	executableDir := filepath.Join(root, "game")
	if inApp {
		executableDir = filepath.Join(root, "Game.app", "Contents", "MacOS")
	}
	p := places{
		libraryDir: filepath.Join(root, "libraries"),
		executable: filepath.Join(executableDir, "game"),
		cache:      filepath.Join(root, "cache"),
	}
	writeFile(t, p.executable, "executable")
	return p
}

// find is Library.find over p.
func (p places) find(l Library) (string, error) {
	return l.find(p.libraryDir, p.executable, func() (string, error) { return p.cache, nil })
}

// cached is where l's file is written in p's cache.
func (p places) cached(t *testing.T, l Library) string {
	t.Helper()
	hash, err := embeddedHash(l.Embedded)
	if err != nil {
		t.Fatal(err)
	}
	return filepath.Join(p.cache, "cog", l.Name+"-"+l.Version+"-"+hash, filepath.FromSlash(l.File))
}

// writeFile writes content to path, making its folder.
func writeFile(t *testing.T, path, content string) {
	t.Helper()
	if err := os.MkdirAll(filepath.Dir(path), 0o755); err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(path, []byte(content), 0o644); err != nil {
		t.Fatal(err)
	}
}

// readFile answers the content of path.
func readFile(t *testing.T, path string) string {
	t.Helper()
	content, err := os.ReadFile(path)
	if err != nil {
		t.Fatal(err)
	}
	return string(content)
}

// gzipped answers a file of an embedded copy holding content gzipped.
func gzipped(t *testing.T, content string) *fstest.MapFile {
	t.Helper()
	var buffer bytes.Buffer
	writer := gzip.NewWriter(&buffer)
	if _, err := writer.Write([]byte(content)); err != nil {
		t.Fatal(err)
	}
	if err := writer.Close(); err != nil {
		t.Fatal(err)
	}
	return &fstest.MapFile{Data: buffer.Bytes()}
}

// testLibrary is a library of one file, its embedded copy holding "embedded".
func testLibrary(t *testing.T) Library {
	return Library{
		Name:     "test",
		Version:  "1.2.3",
		File:     "libtest.so",
		Embedded: fstest.MapFS{"libtest.so.gz": gzipped(t, "embedded")},
	}
}

// findAt answers what p.find answers, failing the test on an error.
func findAt(t *testing.T, p places, l Library) string {
	t.Helper()
	path, err := p.find(l)
	if err != nil {
		t.Fatalf("find: %v", err)
	}
	return path
}

func TestTheLibraryDirIsLookedInFirst(t *testing.T) {
	p := newPlaces(t, false)
	l := testLibrary(t)
	inLibraryDir := filepath.Join(p.libraryDir, l.File)
	writeFile(t, inLibraryDir, "library dir")
	writeFile(t, filepath.Join(filepath.Dir(p.executable), l.File), "beside")

	if path := findAt(t, p, l); path != inLibraryDir {
		t.Errorf("find answered %s, want the library dir's %s", path, inLibraryDir)
	}
	if _, err := os.Stat(p.cached(t, l)); err == nil {
		t.Error("the embedded copy was written although the library dir holds the library")
	}
}

func TestBesideTheExecutableIsLookedInSecond(t *testing.T) {
	p := newPlaces(t, false)
	l := testLibrary(t)
	beside := filepath.Join(filepath.Dir(p.executable), l.File)
	writeFile(t, beside, "beside")

	if path := findAt(t, p, l); path != beside {
		t.Errorf("find answered %s, want %s beside the executable", path, beside)
	}
}

func TestBesideTheExecutableIsFoundThroughASymlinkToIt(t *testing.T) {
	p := newPlaces(t, false)
	l := testLibrary(t)
	beside := filepath.Join(filepath.Dir(p.executable), l.File)
	writeFile(t, beside, "beside")
	link := filepath.Join(t.TempDir(), "game")
	if err := os.Symlink(p.executable, link); err != nil {
		t.Skipf("no symlink here: %v", err)
	}
	p.executable = link

	if path := findAt(t, p, l); path != beside {
		t.Errorf("find answered %s, want %s beside the executable the link points at", path, beside)
	}
}

func TestInAnAppContentsFrameworksIsLookedInInsteadOfBesideTheExecutable(t *testing.T) {
	p := newPlaces(t, true)
	l := testLibrary(t)
	frameworks := filepath.Join(filepath.Dir(filepath.Dir(p.executable)), "Frameworks", l.File)
	writeFile(t, frameworks, "frameworks")
	writeFile(t, filepath.Join(filepath.Dir(p.executable), l.File), "beside")

	if path := findAt(t, p, l); path != frameworks {
		t.Errorf("find answered %s, want %s in the .app's Contents/Frameworks", path, frameworks)
	}
}

func TestTheEmbeddedCopyIsLookedInLastAndWrittenToTheCache(t *testing.T) {
	p := newPlaces(t, false)
	l := testLibrary(t)

	path := findAt(t, p, l)
	if want := p.cached(t, l); path != want {
		t.Errorf("find answered %s, want %s in the cache", path, want)
	}
	if content := readFile(t, path); content != "embedded" {
		t.Errorf("the cached copy holds %q, want the embedded copy unzipped, %q", content, "embedded")
	}
}

func TestTheEmbeddedCopyIsWrittenOnce(t *testing.T) {
	p := newPlaces(t, false)
	l := testLibrary(t)
	first := findAt(t, p, l)
	writeFile(t, first, "written before")

	if second := findAt(t, p, l); second != first {
		t.Errorf("the second find answered %s, the first %s", second, first)
	}
	if content := readFile(t, first); content != "written before" {
		t.Errorf("the second find wrote the cached copy again: it holds %q", content)
	}
	entries, err := os.ReadDir(filepath.Dir(first))
	if err != nil {
		t.Fatal(err)
	}
	if len(entries) != 1 {
		t.Errorf("the cache folder holds %d files, want the library alone", len(entries))
	}
}

func TestEveryFileOfTheEmbeddedCopyIsWritten(t *testing.T) {
	p := newPlaces(t, false)
	l := Library{
		Name:    "framework",
		Version: "1.0",
		File:    "Library.framework/Library",
		Embedded: fstest.MapFS{
			"Library.framework/Library.gz":              gzipped(t, "library"),
			"Library.framework/Resources/Info.plist.gz": gzipped(t, "plist"),
		},
	}

	path := findAt(t, p, l)
	if content := readFile(t, path); content != "library" {
		t.Errorf("the cached library holds %q", content)
	}
	plist := filepath.Join(filepath.Dir(path), "Resources", "Info.plist")
	if content := readFile(t, plist); content != "plist" {
		t.Errorf("the cached Info.plist holds %q", content)
	}
}

func TestWithNoEmbeddedCopyAMissingLibraryIsAnErrorNamingEveryPlace(t *testing.T) {
	p := newPlaces(t, false)
	for name, embedded := range map[string]fs.FS{
		"nil":                        nil,
		"empty, as with nolibraries": fstest.MapFS{},
	} {
		t.Run(name, func(t *testing.T) {
			l := testLibrary(t)
			l.Embedded = embedded

			_, err := p.find(l)
			notFound, ok := errors.AsType[ErrNotFound](err)
			if !ok {
				t.Fatalf("find answered %v, want an ErrNotFound", err)
			}
			want := []string{p.libraryDir, filepath.Dir(p.executable)}
			if notFound.File != l.File || !slices.Equal(notFound.Places, want) {
				t.Errorf("find answered %+v, want the file %s and the places %v", notFound, l.File, want)
			}
			for _, named := range append(want, l.File) {
				if !strings.Contains(err.Error(), named) {
					t.Errorf("the error %q does not name %s", err, named)
				}
			}
		})
	}
}

func TestARelativeLibraryDirIsAnsweredAsAnAbsolutePath(t *testing.T) {
	p := newPlaces(t, false)
	l := testLibrary(t)
	writeFile(t, filepath.Join(p.libraryDir, l.File), "library dir")
	t.Chdir(filepath.Dir(p.libraryDir))
	p.libraryDir = filepath.Base(p.libraryDir)

	if path := findAt(t, p, l); !filepath.IsAbs(path) {
		t.Errorf("find answered %s, not an absolute path", path)
	}
}

func TestTheCacheFolderIsNamedByTheVersionAndTheEmbeddedCopysHash(t *testing.T) {
	p := newPlaces(t, false)
	l := testLibrary(t)

	folder := filepath.Base(filepath.Dir(findAt(t, p, l)))
	hash, found := strings.CutPrefix(folder, "test-1.2.3-")
	if !found || len(hash) != 12 || strings.Trim(hash, "0123456789abcdef") != "" {
		t.Errorf("the cache folder is %s, want test-1.2.3- and 12 hex digits", folder)
	}
}

func TestAnotherCopyOfTheSameVersionIsWrittenToAFolderOfItsOwn(t *testing.T) {
	p := newPlaces(t, false)
	arm64 := testLibrary(t)
	amd64 := testLibrary(t)
	amd64.Embedded = fstest.MapFS{"libtest.so.gz": gzipped(t, "another architecture")}

	first := findAt(t, p, arm64)
	second := findAt(t, p, amd64)
	if first == second {
		t.Fatalf("both copies were answered at %s", first)
	}
	if content := readFile(t, second); content != "another architecture" {
		t.Errorf("the second copy's file holds %q, the first copy's", content)
	}
	if again := findAt(t, p, arm64); again != first {
		t.Errorf("the first copy is answered at %s, before at %s", again, first)
	}
}
