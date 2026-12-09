package main

import (
	"bytes"
	"fmt"
	"os"
	"path/filepath"
	"strings"
	"testing"
)

func TestALinuxExecutableTakesItsDesktopEntryAndIconsFromItsFlags(t *testing.T) {
	t.Setenv("GOOS", "linux")
	t.Setenv("GOARCH", "amd64")
	output := t.TempDir()
	icons := t.TempDir()
	small := writeIcon(t, icons, "small.png", 16, 16)
	large := writeIcon(t, icons, "large.png", 1024, 1024)
	err := run([]string{"-o", output, "-icon", large, "-icon", small, "-version", "1.2 beta", "-category", "Audio", "./testdata/game"})
	if err != nil {
		t.Fatal(err)
	}
	entry, err := os.ReadFile(filepath.Join(output, "game.desktop"))
	if err != nil {
		t.Fatal(err)
	}
	const wantEntry = "[Desktop Entry]\nType=Application\nName=game\nExec=game\nIcon=game\nCategories=AudioVideo;Audio;\nX-Cog-Version=1.2 beta\n"
	if string(entry) != wantEntry {
		t.Errorf("game.desktop holds\n%s\nwant\n%s", entry, wantEntry)
	}
	for _, size := range linuxIconSizes {
		path := fmt.Sprintf("icons/hicolor/%dx%d/apps/game.png", size, size)
		shipped, err := os.ReadFile(filepath.Join(output, filepath.FromSlash(path)))
		if err != nil {
			t.Fatal(err)
		}
		want := scaleTestIcon(t, large, size)
		if size == 16 {
			want, _ = os.ReadFile(small)
		}
		if !bytes.Equal(shipped, want) {
			t.Errorf("%s is not the %d px icon made from %s and %s", path, size, small, large)
		}
	}
}

func TestALinuxExecutableWithoutFlagsCarriesCogsIconInTheGameCategory(t *testing.T) {
	files, err := planLinuxFiles(t.TempDir(), "game", packagingOptions{}, nil)
	if err != nil {
		t.Fatal(err)
	}
	sources, err := readIconSources(nil)
	if err != nil {
		t.Fatal(err)
	}
	const wantEntry = "[Desktop Entry]\nType=Application\nName=game\nExec=game\nIcon=game\nCategories=Game;\n"
	if files[0].path != "game.desktop" || files[0].content != wantEntry {
		t.Errorf("the first file is %s, holding\n%s\nwant game.desktop, holding\n%s", files[0].path, files[0].content, wantEntry)
	}
	for index, size := range linuxIconSizes {
		var warnings []string
		want, err := makeIcon(sources, size, &warnings)
		if err != nil {
			t.Fatal(err)
		}
		if file := files[index+1]; file.content != string(want) {
			t.Errorf("%s is not cog's icon at %d px", file.path, size)
		}
	}
}

func TestADesktopEntryEscapesItsValuesAndQuotesItsExecutable(t *testing.T) {
	entry := makeDesktopEntry(desktopEntryOptions{executable: "my~game%", category: "Video", version: " 1\n2\\3\t"})
	want := "[Desktop Entry]\nType=Application\nName=my~game%\nExec=\"my~game%%\"\nIcon=my~game%\nCategories=AudioVideo;Video;\nX-Cog-Version=\\s1\\n2\\\\3\\t\n"
	if entry != want {
		t.Errorf("the entry is\n%s\nwant\n%s", entry, want)
	}
	if quoted := quoteExecArgument("a$b\\c\"d`e"); quoted != "\"a\\$b\\\\c\\\"d\\`e\"" {
		t.Errorf("the argument is quoted %s", quoted)
	}
}

func TestAFileInThePlaceOfTheDesktopEntryOrAnIconFailsNamingBoth(t *testing.T) {
	folder := t.TempDir()
	for _, test := range []struct{ path, made string }{
		{"game.desktop", "the desktop entry"},
		{"icons/hicolor/48x48/apps/game.png", madeIconSource},
	} {
		resFile := fileCopy{source: "plugin/redist/all/res/" + test.path, folder: folder, path: test.path, mode: 0o644}
		_, err := planLinuxFiles(folder, "game", packagingOptions{}, []fileCopy{resFile})
		for _, named := range []string{resFile.source, test.made} {
			if err == nil || !strings.Contains(err.Error(), named) {
				t.Errorf("a res file at %s answered %v, want an error naming %s", test.path, err, named)
			}
		}
	}
}
