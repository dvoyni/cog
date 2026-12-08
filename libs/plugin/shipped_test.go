package plugin

import (
	"io/fs"
	"os"
	"path/filepath"
	"strings"
	"testing"

	"github.com/dvoyni/cog/libs/plugin/internal/redisttree"
)

func TestBesideAnExecutableInAnAppALibraryIsFoundInItsFrameworks(t *testing.T) {
	contents := filepath.Join(t.TempDir(), "My Game.app", "Contents")
	want := filepath.Join(contents, "Frameworks", "libgame.dylib")
	if err := os.MkdirAll(filepath.Dir(want), 0o755); err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(want, nil, 0o644); err != nil {
		t.Fatal(err)
	}
	executable := filepath.Join(contents, "MacOS", "mygame")
	if got, err := findShipped("treeplugin", filepath.Dir(executable), redisttree.KindFolderLibrary, "libgame.dylib"); err != nil || got != want {
		t.Errorf("answered %s (%v), want %s", got, err, want)
	}
}

func TestAShippedFileIsAnsweredAndAMissingOneNamesItsFolder(t *testing.T) {
	folder := t.TempDir()
	executable := filepath.Join(folder, "mygame.exe")
	if err := os.MkdirAll(filepath.Join(folder, "licenses"), 0o755); err != nil {
		t.Fatal(err)
	}
	want := filepath.Join(folder, "licenses", "notice.txt")
	if err := os.WriteFile(want, nil, 0o644); err != nil {
		t.Fatal(err)
	}
	if got, err := findShipped("treeplugin", filepath.Dir(executable), redisttree.KindFolderResource, "licenses/notice.txt"); err != nil || got != want {
		t.Errorf("answered %s (%v), want %s", got, err, want)
	}
	_, err := findShipped("treeplugin", filepath.Dir(executable), redisttree.KindFolderResource, "missing.txt")
	if err == nil {
		t.Fatal("a missing file answered no error")
	}
	for _, part := range []string{"treeplugin", "res", "missing.txt", folder} {
		if !strings.Contains(err.Error(), part) {
			t.Errorf("%q does not name %s", err, part)
		}
	}
}

func TestTheShippedResourceFSReadsTheResFolderBesideTheExecutable(t *testing.T) {
	folder := t.TempDir()
	contents := filepath.Join(folder, "My Game.app", "Contents")
	for executable, resFolder := range map[string]string{
		filepath.Join(folder, "mygame.exe"):        folder,
		filepath.Join(contents, "MacOS", "mygame"): filepath.Join(contents, "Resources"),
	} {
		if err := os.MkdirAll(filepath.Join(resFolder, "licenses"), 0o755); err != nil {
			t.Fatal(err)
		}
		if err := os.WriteFile(filepath.Join(resFolder, "licenses", "notice.txt"), []byte(resFolder), 0o644); err != nil {
			t.Fatal(err)
		}
		content, err := fs.ReadFile(makeShippedResourceFS(filepath.Dir(executable)), "licenses/notice.txt")
		if err != nil || string(content) != resFolder {
			t.Errorf("beside %s: read %q (%v), want the file in %s", executable, content, err, resFolder)
		}
	}
}
