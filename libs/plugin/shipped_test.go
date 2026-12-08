package plugin

import (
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
	if got, err := findShipped("treeplugin", "windows", executable, redisttree.KindFolderLibrary, "libgame.dylib"); err != nil || got != want {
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
	if got, err := findShipped("treeplugin", "windows", executable, redisttree.KindFolderResource, "licenses/notice.txt"); err != nil || got != want {
		t.Errorf("answered %s (%v), want %s", got, err, want)
	}
	_, err := findShipped("treeplugin", "windows", executable, redisttree.KindFolderResource, "missing.txt")
	if err == nil {
		t.Fatal("a missing file answered no error")
	}
	for _, part := range []string{"treeplugin", "res", "missing.txt", folder} {
		if !strings.Contains(err.Error(), part) {
			t.Errorf("%q does not name %s", err, part)
		}
	}
}

func TestInAnAPKALibraryIsItsBareNameAndAResourceOrProgramPointsAtTheResourceFilesystem(t *testing.T) {
	executable := "/system/bin/app_process64"
	if got, err := findShipped("treeplugin", "android", executable, redisttree.KindFolderLibrary, "libwgpu_native.so"); err != nil || got != "libwgpu_native.so" {
		t.Errorf("a library answered %s (%v), want libwgpu_native.so", got, err)
	}
	for _, kind := range []redisttree.KindFolder{redisttree.KindFolderResource, redisttree.KindFolderProgram} {
		_, err := findShipped("treeplugin", "android", executable, kind, "licenses/notice.txt")
		if err == nil {
			t.Errorf("%s answered no error", kind)
			continue
		}
		for _, part := range []string{"treeplugin", string(kind), "licenses/notice.txt", "NewResourceFS"} {
			if !strings.Contains(err.Error(), part) {
				t.Errorf("%q does not name %s", err, part)
			}
		}
	}
}
