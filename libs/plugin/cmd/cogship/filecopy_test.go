package main

import (
	"errors"
	"io/fs"
	"os"
	"path/filepath"
	"strings"
	"testing"
)

func TestEachFileOfBinIsPlannedAtMode0755AndEveryOtherAt0644(t *testing.T) {
	var packages []listedPackage
	for _, name := range []string{"firstplugin", "secondplugin"} {
		folder, err := filepath.Abs(filepath.Join("testdata", name))
		if err != nil {
			t.Fatal(err)
		}
		packages = append(packages, listedPackage{ImportPath: name, Dir: folder})
	}
	output := t.TempDir()
	copies, err := planCopies(packages, "linux", "amd64", output)
	if err != nil {
		t.Fatal(err)
	}
	want := map[string]fs.FileMode{
		"licenses/first.txt":  0o644,
		"libfirst.so":         0o644,
		"secondtool":          0o755,
		"second/platform.txt": 0o644,
	}
	for _, plannedCopy := range copies {
		if plannedCopy.folder != output {
			t.Errorf("%s is laid in %s, want %s", plannedCopy.path, plannedCopy.folder, output)
		}
		if mode, ok := want[plannedCopy.path]; !ok || plannedCopy.mode != mode {
			t.Errorf("%s is planned at %v, want %v", plannedCopy.path, plannedCopy.mode, mode)
		}
		delete(want, plannedCopy.path)
	}
	for path := range want {
		t.Errorf("%s is not planned", path)
	}
}

func TestTreesThatCannotBeLaidFailNamingTheirFilesWithNothingBuiltOrCopied(t *testing.T) {
	for _, test := range []struct {
		name  string
		files []string
	}{
		{"two plugins' files for one place", []string{"first/redist/all/res/same.txt", "second/redist/all/res/same.txt"}},
		{"two platform folders' files for one place", []string{"first/redist/all/lib/same.so", "first/redist/linux/lib/same.so"}},
		{"two kinds' files for one place", []string{"first/redist/all/lib/same.txt", "second/redist/linux_amd64/res/same.txt"}},
		{"a file where another needs a folder", []string{"first/redist/all/res/same", "second/redist/all/res/same/inner.txt"}},
		{"two files differing only in case", []string{"first/redist/all/res/Notice.txt", "second/redist/all/res/notice.txt"}},
		{"two folders differing only in case", []string{"first/redist/all/res/Licenses/first.txt", "second/redist/all/res/licenses/second.txt"}},
	} {
		t.Run(test.name, func(t *testing.T) {
			module := writeTestModule(t)
			for _, file := range test.files {
				writeFile(t, filepath.Join(module, filepath.FromSlash(file)), test.name)
			}
			checkShipFailsNaming(t, module, test.files)
		})
	}
}

func TestASymbolicLinkFailsNamingItWithNothingBuiltOrCopied(t *testing.T) {
	module := writeTestModule(t)
	target := filepath.Join(module, "first", "notice.txt")
	writeFile(t, target, "a notice")
	link := filepath.Join(module, "first", "redist", "all", "res", "notice.txt")
	if err := os.MkdirAll(filepath.Dir(link), 0o755); err != nil {
		t.Fatal(err)
	}
	if err := os.Symlink(target, link); err != nil {
		t.Skipf("this system makes no symbolic link here: %v", err)
	}
	checkShipFailsNaming(t, module, []string{"first/redist/all/res/notice.txt"})
}

// writeTestModule writes a module in a temporary folder, a command game
// importing the packages first and second, and makes it the test's working
// folder, with the target linux on amd64.
func writeTestModule(t *testing.T) string {
	t.Helper()
	module := t.TempDir()
	writeFile(t, filepath.Join(module, "go.mod"), "module example.com/shipped\n\ngo 1.27\n")
	writeFile(t, filepath.Join(module, "game", "main.go"),
		"package main\n\nimport (\n\t_ \"example.com/shipped/first\"\n\t_ \"example.com/shipped/second\"\n)\n\nfunc main() {}\n")
	writeFile(t, filepath.Join(module, "first", "first.go"), "package first\n")
	writeFile(t, filepath.Join(module, "second", "second.go"), "package second\n")
	t.Chdir(module)
	t.Setenv("GOWORK", "off")
	t.Setenv("GOOS", "linux")
	t.Setenv("GOARCH", "amd64")
	return module
}

// checkShipFailsNaming checks that shipping module's game fails with an
// error naming each of files, slash-separated paths under module, and
// leaves its output folder unmade.
func checkShipFailsNaming(t *testing.T, module string, files []string) {
	t.Helper()
	output := filepath.Join(t.TempDir(), "dist")
	err := run([]string{"-o", output, "./game"})
	if err == nil {
		t.Fatal("answered no error")
	}
	for _, file := range files {
		if path := filepath.Join(module, filepath.FromSlash(file)); !strings.Contains(err.Error(), path) {
			t.Errorf("%q does not name %s", err, path)
		}
	}
	if _, statErr := os.Stat(output); !errors.Is(statErr, fs.ErrNotExist) {
		t.Errorf("the output folder %s was made (%v), want nothing built or copied", output, statErr)
	}
}

// writeFile writes content to file, making its folders.
func writeFile(t *testing.T, file, content string) {
	t.Helper()
	if err := os.MkdirAll(filepath.Dir(file), 0o755); err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(file, []byte(content), 0o644); err != nil {
		t.Fatal(err)
	}
}
