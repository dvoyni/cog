package redisttree

import (
	"path/filepath"
	"testing"
)

func TestBesideAnExecutableInAFolderEveryKindIsItsFolder(t *testing.T) {
	folder := filepath.Join(string(filepath.Separator)+"games", "mygame")
	for _, kind := range KindFolders {
		if got := ShippedFolder(folder, kind); got != folder {
			t.Errorf("%s: %s, want %s", kind, got, folder)
		}
	}
}

func TestInAnAppEachKindHasItsFolderOfContents(t *testing.T) {
	contents := filepath.Join(string(filepath.Separator)+"Applications", "My Game.app", "Contents")
	for kind, want := range map[KindFolder]string{
		KindFolderLibrary:  filepath.Join(contents, "Frameworks"),
		KindFolderResource: filepath.Join(contents, "Resources"),
		KindFolderProgram:  filepath.Join(contents, "MacOS"),
	} {
		if got := ShippedFolder(filepath.Join(contents, "MacOS"), kind); got != want {
			t.Errorf("%s: %s, want %s", kind, got, want)
		}
	}
}

func TestAMacOSFolderOutsideAnAppIsAFolder(t *testing.T) {
	folder := filepath.Join(string(filepath.Separator)+"games", "Contents", "MacOS")
	if got := ShippedFolder(folder, KindFolderLibrary); got != folder {
		t.Errorf("%s, want %s", got, folder)
	}
}
