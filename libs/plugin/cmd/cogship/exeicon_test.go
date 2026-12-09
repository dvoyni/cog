package main

import (
	"bytes"
	"encoding/binary"
	"path/filepath"
	"strings"
	"testing"
)

func TestAnExeIconHoldsEachSizeTheFileOfItsSizeElseScaledDownOrUpWithAWarning(t *testing.T) {
	folder := t.TempDir()
	exact := writeIcon(t, folder, "exact.png", 24, 24)
	middle := writeIcon(t, folder, "middle.png", 50, 50)
	largest := writeIcon(t, folder, "largest.png", 100, 100)
	images, warnings, err := makeExeIcon([]string{largest, exact, middle, filepath.Join(folder, "game.icns")})
	if err != nil {
		t.Fatal(err)
	}
	checkExeIconImages(t, images, map[int][]byte{
		16:  scaleTestIcon(t, exact, 16),
		20:  scaleTestIcon(t, exact, 20),
		24:  readTestFile(t, exact),
		32:  scaleTestIcon(t, middle, 32),
		40:  scaleTestIcon(t, middle, 40),
		48:  scaleTestIcon(t, middle, 48),
		64:  scaleTestIcon(t, largest, 64),
		256: scaleTestIcon(t, largest, 256),
	})
	if len(warnings) != 1 || !strings.Contains(warnings[0], "256 px") || !strings.Contains(warnings[0], largest) {
		t.Errorf("warned %q, want one warning naming 256 px and %s", warnings, largest)
	}
}

func TestWithoutAPNGTheExeIconIsCogsIconWithNoWarning(t *testing.T) {
	images, warnings, err := makeExeIcon(nil)
	if err != nil {
		t.Fatal(err)
	}
	if len(warnings) > 0 {
		t.Errorf("warned %q, want cog's icon large enough for every size", warnings)
	}
	root := filepath.FromSlash("../../../../cog-icon.png")
	want := map[int][]byte{}
	for _, size := range exeIconSizes {
		want[size] = scaleTestIcon(t, root, size)
	}
	checkExeIconImages(t, images, want)
}

func TestAnIcoGivenIsTheExeIconAsItIsThePNGsBesideItIgnored(t *testing.T) {
	folder := t.TempDir()
	given := filepath.Join(folder, "Game.ICO")
	ico := makeTestIco([]byte("small image"), []byte("large image"))
	writeFile(t, given, string(ico))
	text := filepath.Join(folder, "text.png")
	writeFile(t, text, "no PNG")
	images, warnings, err := makeExeIcon([]string{text, given})
	if err != nil {
		t.Fatal(err)
	}
	if len(images) != 2 || len(warnings) > 0 {
		t.Fatalf("answered %d images warning %q, want the .ico's two and no warning", len(images), warnings)
	}
	for index, data := range []string{"small image", "large image"} {
		entry := ico[icoHeaderSize+index*icoEntrySize:][:12]
		if string(images[index].data) != data || !bytes.Equal(images[index].entry[:], entry) {
			t.Errorf("image %d is %q with the entry %v, want %q with the .ico's entry %v", index, images[index].data, images[index].entry, data, entry)
		}
	}
}

func TestTwoIcoAndAnIcoThatIsNoneFailNamingThem(t *testing.T) {
	folder := t.TempDir()
	good := filepath.Join(folder, "good.ico")
	writeFile(t, good, string(makeTestIco([]byte("image"))))
	truncated := makeTestIco([]byte("image"))
	for _, test := range []struct {
		name, content, wantNamed string
	}{
		{"other.ico", string(makeTestIco([]byte("image"))), "two .ico"},
		{"text.ico", "no icon", "an icon's header"},
		{"empty.ico", string(makeTestIco()), "no image"},
		{"truncated.ico", string(truncated[:len(truncated)-1]), "ends past"},
	} {
		path := filepath.Join(folder, test.name)
		writeFile(t, path, test.content)
		paths := []string{path}
		if test.name == "other.ico" {
			paths = append(paths, good)
		}
		_, _, err := makeExeIcon(paths)
		for _, named := range []string{path, test.wantNamed} {
			if err == nil || !strings.Contains(err.Error(), named) {
				t.Errorf("%s answered %v, want an error naming %s", test.name, err, named)
			}
		}
	}
}

// makeTestIco answers an .ico holding images, each 16 px with 32 bits per
// pixel.
func makeTestIco(images ...[]byte) []byte {
	ico := binary.LittleEndian.AppendUint16(nil, 0)
	ico = binary.LittleEndian.AppendUint16(ico, 1)
	ico = binary.LittleEndian.AppendUint16(ico, uint16(len(images)))
	offset := icoHeaderSize + len(images)*icoEntrySize
	for _, image := range images {
		ico = append(ico, 16, 16, 0, 0)
		ico = binary.LittleEndian.AppendUint16(ico, 1)
		ico = binary.LittleEndian.AppendUint16(ico, 32)
		ico = binary.LittleEndian.AppendUint32(ico, uint32(len(image)))
		ico = binary.LittleEndian.AppendUint32(ico, uint32(offset))
		offset += len(image)
	}
	for _, image := range images {
		ico = append(ico, image...)
	}
	return ico
}

// checkExeIconImages checks that images are one of each of exeIconSizes, in
// order, each a PNG of the same pixels as want's of its size, with the entry
// of a 32-bit image of its size and length.
func checkExeIconImages(t *testing.T, images []exeIconImage, want map[int][]byte) {
	t.Helper()
	if len(images) != len(exeIconSizes) {
		t.Fatalf("answered %d images, want %d", len(images), len(exeIconSizes))
	}
	for index, size := range exeIconSizes {
		image := images[index]
		wantEntry := [12]byte{byte(size), byte(size), 0, 0, 1, 0, 32}
		binary.LittleEndian.PutUint32(wantEntry[8:], uint32(len(image.data)))
		if image.entry != wantEntry {
			t.Errorf("the %d px image's entry is %v, want %v", size, image.entry, wantEntry)
		}
		got := decodeTestIcon(t, "the image", image.data)
		wanted := decodeTestIcon(t, "the image wanted", want[size])
		if got.Bounds() != wanted.Bounds() || !bytes.Equal(got.Pix, wanted.Pix) {
			t.Errorf("the %d px image is %v of other pixels than the %v wanted", size, got.Bounds(), wanted.Bounds())
		}
	}
}
