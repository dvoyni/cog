package main

import (
	"bytes"
	"image"
	"image/color"
	"image/png"
	"os"
	"path/filepath"
	"slices"
	"strings"
	"testing"

	"golang.org/x/image/draw"
)

func TestEachLauncherIconIsTheFileOfItsSizeElseScaledDownFromTheSmallestLarger(t *testing.T) {
	folder := t.TempDir()
	exact := writeIcon(t, folder, "exact.png", 72, 72)
	small := writeIcon(t, folder, "small.png", 100, 100)
	large := writeIcon(t, folder, "large.png", 512, 512)
	icons, warnings, err := makeLauncherIcons([]string{large, exact, small})
	if err != nil {
		t.Fatal(err)
	}
	if len(warnings) > 0 {
		t.Errorf("warned %q, want no warning", warnings)
	}
	want := []launcherIcon{
		{"mdpi", 48, scaleTestIcon(t, exact, 48)},
		{"hdpi", 72, readTestFile(t, exact)},
		{"xhdpi", 96, scaleTestIcon(t, small, 96)},
		{"xxhdpi", 144, scaleTestIcon(t, large, 144)},
		{"xxxhdpi", 192, scaleTestIcon(t, large, 192)},
	}
	checkLauncherIcons(t, icons, want)
}

func TestLauncherIconsLargerThanEveryFileAreScaledUpFromTheLargestWithAWarning(t *testing.T) {
	folder := t.TempDir()
	smaller := writeIcon(t, folder, "smaller.png", 40, 40)
	largest := writeIcon(t, folder, "largest.png", 100, 100)
	icons, warnings, err := makeLauncherIcons([]string{largest, smaller})
	if err != nil {
		t.Fatal(err)
	}
	want := []launcherIcon{
		{"mdpi", 48, scaleTestIcon(t, largest, 48)},
		{"hdpi", 72, scaleTestIcon(t, largest, 72)},
		{"xhdpi", 96, scaleTestIcon(t, largest, 96)},
		{"xxhdpi", 144, scaleTestIcon(t, largest, 144)},
		{"xxxhdpi", 192, scaleTestIcon(t, largest, 192)},
	}
	checkLauncherIcons(t, icons, want)
	if len(warnings) != 2 {
		t.Fatalf("warned %q, want a warning for 144 px and one for 192 px", warnings)
	}
	for index, size := range []string{"144 px", "192 px"} {
		if !strings.Contains(warnings[index], size) || !strings.Contains(warnings[index], largest) {
			t.Errorf("warned %q, want it to name %s and %s", warnings[index], size, largest)
		}
	}
}

func TestWithoutAPNGTheLauncherIconsAreCogsIconAndAnIcnsIsIgnored(t *testing.T) {
	root := filepath.FromSlash("../../../../cog-icon.png")
	if !bytes.Equal(cogIcon, readTestFile(t, root)) {
		t.Errorf("cogship's cog-icon.png differs from %s", root)
	}
	icns := filepath.Join(t.TempDir(), "Game.ICNS")
	writeFile(t, icns, "no PNG")
	want, _, err := makeLauncherIcons([]string{root})
	if err != nil {
		t.Fatal(err)
	}
	for _, paths := range [][]string{nil, {icns}} {
		icons, warnings, err := makeLauncherIcons(paths)
		if err != nil {
			t.Fatal(err)
		}
		checkLauncherIcons(t, icons, want)
		if len(warnings) > 0 {
			t.Errorf("%q warned %q, want no warning", paths, warnings)
		}
	}
}

func TestAnIconNotSquareNoPNGOrOfAnotherFilesSizeFailsNamingTheFiles(t *testing.T) {
	folder := t.TempDir()
	wide := writeIcon(t, folder, "wide.png", 96, 48)
	first := writeIcon(t, folder, "first.png", 64, 64)
	second := writeIcon(t, folder, "second.png", 64, 64)
	text := filepath.Join(folder, "text.png")
	writeFile(t, text, "no PNG")
	for _, test := range []struct {
		paths     []string
		wantNamed []string
	}{
		{[]string{first, wide}, []string{wide, "not square"}},
		{[]string{text}, []string{text, "no PNG"}},
		{[]string{first, second}, []string{first, second, "64 px"}},
		{[]string{filepath.Join(folder, "missing.png")}, []string{"missing.png"}},
	} {
		_, _, err := makeLauncherIcons(test.paths)
		for _, named := range test.wantNamed {
			if err == nil || !strings.Contains(err.Error(), named) {
				t.Errorf("%q answered %v, want an error naming %s", test.paths, err, named)
			}
		}
	}
}

func TestANonSquareIconFailsAnAPKWithNothingBuilt(t *testing.T) {
	t.Setenv("GOOS", "android")
	t.Setenv("GOARCH", "arm64")
	wide := writeIcon(t, t.TempDir(), "wide.png", 96, 48)
	checkRunFailsNaming(t, []string{"-app", "Game", "-id", "com.example.game", "-icon", wide, "./testdata/game"}, wide, "not square")
}

func TestLauncherIconsAreWrittenAsMipmapsOfEachDensity(t *testing.T) {
	androidResourceFolder := t.TempDir()
	icons := []launcherIcon{{"mdpi", 48, []byte("mdpi")}, {"xxxhdpi", 192, []byte("xxxhdpi")}}
	if err := writeLauncherIcons(androidResourceFolder, icons); err != nil {
		t.Fatal(err)
	}
	for _, icon := range icons {
		written, err := os.ReadFile(filepath.Join(androidResourceFolder, "mipmap-"+icon.density, "ic_launcher.png"))
		if err != nil || !bytes.Equal(written, icon.encoded) {
			t.Errorf("mipmap-%s/ic_launcher.png holds %q (%v), want %q", icon.density, written, err, icon.encoded)
		}
	}
}

// writeIcon writes a PNG of width by height pixels, of colours varying
// across it, as name in folder, and answers its path.
func writeIcon(t *testing.T, folder, name string, width, height int) string {
	t.Helper()
	picture := image.NewNRGBA(image.Rect(0, 0, width, height))
	for y := range height {
		for x := range width {
			picture.SetNRGBA(x, y, color.NRGBA{uint8(x * 255 / width), uint8(y * 255 / height), uint8(width), uint8(128 + x%128)})
		}
	}
	var encoded bytes.Buffer
	if err := png.Encode(&encoded, picture); err != nil {
		t.Fatal(err)
	}
	path := filepath.Join(folder, name)
	writeFile(t, path, encoded.String())
	return path
}

// scaleTestIcon answers the PNG at path scaled to size by size pixels with
// Catmull-Rom, encoded.
func scaleTestIcon(t *testing.T, path string, size int) []byte {
	t.Helper()
	source := decodeTestIcon(t, path, readTestFile(t, path))
	scaled := image.NewNRGBA(image.Rect(0, 0, size, size))
	draw.CatmullRom.Scale(scaled, scaled.Bounds(), source, source.Bounds(), draw.Src, nil)
	var encoded bytes.Buffer
	if err := png.Encode(&encoded, scaled); err != nil {
		t.Fatal(err)
	}
	return encoded.Bytes()
}

// checkLauncherIcons checks that icons are want, in order, each the same
// pixels.
func checkLauncherIcons(t *testing.T, icons, want []launcherIcon) {
	t.Helper()
	if len(icons) != len(want) {
		t.Fatalf("made %d icons, want %d", len(icons), len(want))
	}
	for index, icon := range icons {
		if icon.density != want[index].density || icon.size != want[index].size {
			t.Errorf("icon %d is %s at %d px, want %s at %d px", index, icon.density, icon.size, want[index].density, want[index].size)
		}
		got := decodeTestIcon(t, icon.density, icon.encoded)
		wanted := decodeTestIcon(t, want[index].density, want[index].encoded)
		if got.Bounds() != wanted.Bounds() || !slices.Equal(got.Pix, wanted.Pix) {
			t.Errorf("the %s icon is %v of other pixels than the %v wanted", icon.density, got.Bounds(), wanted.Bounds())
		}
	}
}

// decodeTestIcon answers the PNG encoded, named name, as NRGBA pixels.
func decodeTestIcon(t *testing.T, name string, encoded []byte) *image.NRGBA {
	t.Helper()
	decoded, err := png.Decode(bytes.NewReader(encoded))
	if err != nil {
		t.Fatalf("%s: %v", name, err)
	}
	pixels := image.NewNRGBA(decoded.Bounds())
	draw.Draw(pixels, pixels.Bounds(), decoded, decoded.Bounds().Min, draw.Src)
	return pixels
}

// readTestFile answers the bytes of the file at path.
func readTestFile(t *testing.T, path string) []byte {
	t.Helper()
	read, err := os.ReadFile(path)
	if err != nil {
		t.Fatal(err)
	}
	return read
}
