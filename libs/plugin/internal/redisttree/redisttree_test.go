package redisttree

import (
	"path/filepath"
	"testing"
)

func TestBesideAnExecutableInAFolderEveryKindIsItsFolder(t *testing.T) {
	folder := filepath.Join(string(filepath.Separator)+"games", "mygame")
	for _, kind := range KindFolders {
		if got, shipped := ShippedFolder("linux", folder, kind); got != folder || !shipped {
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
		if got, shipped := ShippedFolder("darwin", filepath.Join(contents, "MacOS"), kind); got != want || !shipped {
			t.Errorf("%s: %s, want %s", kind, got, want)
		}
	}
}

func TestAMacOSFolderOutsideAnAppIsAFolder(t *testing.T) {
	folder := filepath.Join(string(filepath.Separator)+"games", "Contents", "MacOS")
	if got, shipped := ShippedFolder("darwin", folder, KindFolderLibrary); got != folder || !shipped {
		t.Errorf("%s, want %s", got, folder)
	}
}

func TestOnAndroidLibrariesAloneAreInTheAPKsLibraryFolder(t *testing.T) {
	for kind, wantShipped := range map[KindFolder]bool{KindFolderLibrary: true, KindFolderResource: false, KindFolderProgram: false} {
		folder, shipped := ShippedFolder("android", "", kind)
		if shipped != wantShipped || shipped && folder != AndroidLibraryFolder {
			t.Errorf("%s: %s, %v, want shipped %v in %s", kind, folder, shipped, wantShipped, AndroidLibraryFolder)
		}
	}
}
