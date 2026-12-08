package main

import (
	"bytes"
	"io/fs"
	"maps"
	"os"
	"os/exec"
	"path/filepath"
	"runtime"
	"strings"
	"testing"
)

// shippedFile is a file cogship lays beside the test game: the file of a
// test plugin's tree it copies, and the mode it gives it.
type shippedFile struct {
	source string
	mode   fs.FileMode
}

func TestAGameIsBuiltForEachSystemWithEveryFileInItsPlaceAndMode(t *testing.T) {
	everySystem := map[string]shippedFile{
		"licenses/first.txt": {"firstplugin/redist/all/res/licenses/first.txt", 0o644},
		"secondtool":         {"secondplugin/redist/all/bin/secondtool", 0o755},
	}
	for _, target := range []struct {
		goos, goarch, executable, library string
		files                             map[string]shippedFile
	}{
		{"windows", "amd64", "game.exe", "first.dll", map[string]shippedFile{
			"first.dll":           {"firstplugin/redist/windows/lib/first.dll", 0o644},
			"second/platform.txt": {"secondplugin/redist/windows_amd64/res/second/platform.txt", 0o644},
		}},
		{"linux", "amd64", "game", "libfirst.so", map[string]shippedFile{
			"libfirst.so":         {"firstplugin/redist/linux/lib/libfirst.so", 0o644},
			"second/platform.txt": {"secondplugin/redist/linux_amd64/res/second/platform.txt", 0o644},
		}},
		{"darwin", "arm64", "game", "libfirst.dylib", map[string]shippedFile{
			"libfirst.dylib":      {"firstplugin/redist/darwin/lib/libfirst.dylib", 0o644},
			"second/platform.txt": {"secondplugin/redist/darwin_arm64/res/second/platform.txt", 0o644},
		}},
	} {
		t.Run(target.goos+"_"+target.goarch, func(t *testing.T) {
			t.Setenv("GOOS", target.goos)
			t.Setenv("GOARCH", target.goarch)
			output := t.TempDir()
			err := run([]string{"-o", output, "./testdata/game", "--", "-tags=extra", "-ldflags=-X main.linkedValue=linked"})
			if err != nil {
				t.Fatal(err)
			}
			want := maps.Clone(everySystem)
			maps.Copy(want, target.files)
			checkShippedFiles(t, output, target.executable, want)
			if target.goos != runtime.GOOS || target.goarch != runtime.GOARCH {
				return
			}
			printed, err := exec.Command(filepath.Join(output, target.executable)).Output()
			if err != nil {
				t.Fatalf("running the game: %v", err)
			}
			folder, err := filepath.EvalSymlinks(output)
			if err != nil {
				t.Fatal(err)
			}
			wantPrinted := strings.Join([]string{
				filepath.Join(folder, "licenses", "first.txt"),
				filepath.Join(folder, target.library),
				filepath.Join(folder, "secondtool"),
				filepath.Join(folder, "second", "platform.txt"),
				"true",
				"linked",
			}, "\n")
			if got := strings.TrimSpace(strings.ReplaceAll(string(printed), "\r\n", "\n")); got != wantPrinted {
				t.Errorf("the game printed\n%s\nwant\n%s", got, wantPrinted)
			}
		})
	}
}

func TestWithoutAFolderOrAPackageItAnswersItsUsage(t *testing.T) {
	for _, arguments := range [][]string{
		{"./testdata/game"},
		{"-o", t.TempDir()},
		{"-o", t.TempDir(), "./testdata/game", "-trimpath"},
	} {
		if err := run(arguments); err == nil || !strings.Contains(err.Error(), usage) {
			t.Errorf("%q answered %v, want the usage", arguments, err)
		}
	}
}

// checkShippedFiles checks that output holds the executable and the files of
// want alone, each a copy of its source under testdata, at its mode where
// this system shows modes.
func checkShippedFiles(t *testing.T, output, executable string, want map[string]shippedFile) {
	t.Helper()
	got := map[string]fs.FileMode{}
	err := filepath.WalkDir(output, func(file string, entry fs.DirEntry, err error) error {
		if err != nil || entry.IsDir() {
			return err
		}
		info, err := entry.Info()
		if err != nil {
			return err
		}
		relative, err := filepath.Rel(output, file)
		got[filepath.ToSlash(relative)] = info.Mode()
		return err
	})
	if err != nil {
		t.Fatal(err)
	}
	if _, ok := got[executable]; !ok {
		t.Errorf("no executable %s in %s", executable, output)
	}
	delete(got, executable)
	for path, file := range want {
		mode, ok := got[path]
		if !ok {
			t.Errorf("no %s in %s", path, output)
			continue
		}
		delete(got, path)
		copied, err := os.ReadFile(filepath.Join(output, filepath.FromSlash(path)))
		if err != nil {
			t.Fatal(err)
		}
		source, err := os.ReadFile(filepath.Join("testdata", filepath.FromSlash(file.source)))
		if err != nil {
			t.Fatal(err)
		}
		if !bytes.Equal(copied, source) {
			t.Errorf("%s holds %q, want a copy of %s, %q", path, copied, file.source, source)
		}
		// Windows shows only whether a file is read-only, not its mode.
		if runtime.GOOS != "windows" && mode.Perm() != file.mode {
			t.Errorf("%s has mode %v, want %v", path, mode.Perm(), file.mode)
		}
	}
	for path := range got {
		t.Errorf("%s in %s, which the build takes from no tree", path, output)
	}
}
