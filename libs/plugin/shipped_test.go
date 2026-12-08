package plugin

import (
	"os"
	"path/filepath"
	"strings"
	"testing"
)

func TestBesideAnExecutableInAFolderEveryKindIsItsFolder(t *testing.T) {
	folder := filepath.Join(string(filepath.Separator)+"games", "mygame")
	for _, kind := range []kindFolder{kindFolderLibrary, kindFolderResource, kindFolderProgram} {
		if got := shippedFolder(filepath.Join(folder, "mygame.exe"), kind); got != folder {
			t.Errorf("%s: %s, want %s", kind, got, folder)
		}
	}
}

func TestInAnAppEachKindHasItsFolderOfContents(t *testing.T) {
	contents := filepath.Join(string(filepath.Separator)+"Applications", "My Game.app", "Contents")
	executable := filepath.Join(contents, "MacOS", "mygame")
	for kind, want := range map[kindFolder]string{
		kindFolderLibrary:  filepath.Join(contents, "Frameworks"),
		kindFolderResource: filepath.Join(contents, "Resources"),
		kindFolderProgram:  filepath.Join(contents, "MacOS"),
	} {
		if got := shippedFolder(executable, kind); got != want {
			t.Errorf("%s: %s, want %s", kind, got, want)
		}
	}
}

func TestAMacOSFolderOutsideAnAppIsAFolder(t *testing.T) {
	folder := filepath.Join(string(filepath.Separator)+"games", "Contents", "MacOS")
	if got := shippedFolder(filepath.Join(folder, "mygame"), kindFolderLibrary); got != folder {
		t.Errorf("%s, want %s", got, folder)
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
	if got, err := findShipped("treeplugin", executable, kindFolderResource, "licenses/notice.txt"); err != nil || got != want {
		t.Errorf("answered %s (%v), want %s", got, err, want)
	}
	_, err := findShipped("treeplugin", executable, kindFolderResource, "missing.txt")
	if err == nil {
		t.Fatal("a missing file answered no error")
	}
	for _, part := range []string{"treeplugin", "res", "missing.txt", folder} {
		if !strings.Contains(err.Error(), part) {
			t.Errorf("%q does not name %s", err, part)
		}
	}
}
