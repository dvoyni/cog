//go:build linux && !android && (amd64 || arm64)

package host

import (
	"bytes"
	"errors"
	"fmt"
	"image"
	"image/color"
	"image/png"
	"io/fs"
	"os"
	"path/filepath"
	"slices"
	"testing"
)

// writeTestIcon writes a PNG of width by height pixels to path, its pixel
// at x, y of straight red x, green y, blue 7 and alpha 128 plus x.
func writeTestIcon(t *testing.T, path string, width, height int) {
	t.Helper()
	picture := image.NewNRGBA(image.Rect(0, 0, width, height))
	for y := range height {
		for x := range width {
			picture.SetNRGBA(x, y, color.NRGBA{uint8(x), uint8(y), 7, uint8(128 + x)})
		}
	}
	var encoded bytes.Buffer
	if err := png.Encode(&encoded, picture); err != nil {
		t.Fatal(err)
	}
	if err := os.MkdirAll(filepath.Dir(path), 0o755); err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(path, encoded.Bytes(), 0o644); err != nil {
		t.Fatal(err)
	}
}

// makeTestWindowIcon answers the icon of size by size pixels writeTestIcon
// writes.
func makeTestWindowIcon(size int) windowIcon {
	icon := windowIcon{size: size}
	for y := range size {
		for x := range size {
			icon.pixels = append(icon.pixels, uint32(128+x)<<24|uint32(x)<<16|uint32(y)<<8|7)
		}
	}
	return icon
}

func TestTheWindowIconIsReadAtEverySizeFoundThatIsAPNGOfItsSize(t *testing.T) {
	folder := t.TempDir()
	iconPath := func(size int) string {
		return filepath.Join(folder, fmt.Sprintf("icons/hicolor/%dx%d/apps/game.png", size, size))
	}
	writeTestIcon(t, iconPath(16), 16, 16)
	writeTestIcon(t, iconPath(24), 20, 20)
	writeTestIcon(t, iconPath(32), 32, 32)
	if err := os.WriteFile(iconPath(32), []byte("no PNG"), 0o644); err != nil {
		t.Fatal(err)
	}
	writeTestIcon(t, iconPath(64), 64, 64)
	var asked []string
	find := func(path string) (string, error) {
		asked = append(asked, path)
		file := filepath.Join(folder, filepath.FromSlash(path))
		if _, err := os.Stat(file); err != nil {
			return "", errors.Join(fs.ErrNotExist, err)
		}
		return file, nil
	}

	icons := readWindowIcons(find, "game")

	want := []windowIcon{makeTestWindowIcon(16), makeTestWindowIcon(64)}
	if !slices.EqualFunc(icons, want, func(a, b windowIcon) bool { return a.size == b.size && slices.Equal(a.pixels, b.pixels) }) {
		t.Errorf("read %d icons, want the 16 and 64 px ones", len(icons))
	}
	if len(asked) != len(windowIconSizes) || asked[0] != "icons/hicolor/16x16/apps/game.png" {
		t.Errorf("asked for %q, want every size of %v under icons/hicolor", asked, windowIconSizes)
	}
}

func TestTheNetWMIconHoldsTheSmallestIconsThatFitOneRequest(t *testing.T) {
	icons := []windowIcon{makeTestWindowIcon(2), makeTestWindowIcon(3), makeTestWindowIcon(4)}
	fitting := 2 + 4 + 2 + 9

	values := makeNetWMIcon(icons, fitting+2+16-1)

	want := append([]uint32{2, 2}, icons[0].pixels...)
	want = append(append(want, 3, 3), icons[1].pixels...)
	if !slices.Equal(values, want) {
		t.Errorf("_NET_WM_ICON holds %v, want the 2 and 3 px icons, %v", values, want)
	}
	if values := makeNetWMIcon(icons, 2+4-1); values != nil {
		t.Errorf("a request too short for the smallest icon holds %v, want none", values)
	}
}

func TestAWaylandIconsPixelsArePremultipliedARGBInLittleEndian(t *testing.T) {
	pixels := make([]byte, 4)

	writePremultipliedARGB(pixels, []uint32{0x80FF4020})

	if want := []byte{0x10, 0x20, 0x80, 0x80}; !bytes.Equal(pixels, want) {
		t.Errorf("the pixel is written % x, want % x", pixels, want)
	}
}
