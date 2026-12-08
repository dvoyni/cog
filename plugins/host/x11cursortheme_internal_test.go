//go:build linux && !android && (amd64 || arm64)

package host

import (
	"encoding/binary"
	"os"
	"path/filepath"
	"slices"
	"testing"
)

// xcursorImage is an image a cursor file the tests write holds: its
// nominal size, its size and hot spot, its delay, and the one ARGB value
// every pixel has.
type xcursorImage struct {
	nominal, width, height, hotX, hotY, delay uint32
	pixel                                     uint32
}

// makeXcursorFile answers a cursor file holding images, in order, as
// libXcursor writes one: its header, its table, and each image's chunk.
func makeXcursorFile(images ...xcursorImage) []byte {
	le := binary.LittleEndian
	file := []byte(xcursorMagic)
	file = le.AppendUint32(file, xcursorHeaderSize)
	file = le.AppendUint32(file, 0x10000) // the version
	file = le.AppendUint32(file, uint32(len(images)))
	position := uint32(xcursorHeaderSize + xcursorTOCEntrySize*len(images))
	for _, image := range images {
		file = le.AppendUint32(file, xcursorImageType)
		file = le.AppendUint32(file, image.nominal)
		file = le.AppendUint32(file, position)
		position += xcursorImageSize + 4*image.width*image.height
	}
	for _, image := range images {
		for _, value := range [...]uint32{xcursorImageSize, xcursorImageType, image.nominal, 1, image.width, image.height, image.hotX, image.hotY, image.delay} {
			file = le.AppendUint32(file, value)
		}
		for range image.width * image.height {
			file = le.AppendUint32(file, image.pixel)
		}
	}
	return file
}

// writeCursorTheme writes into directory the theme named theme, its cursor
// files by name and its index.theme holding index, where index is not "".
func writeCursorTheme(t *testing.T, directory, theme, index string, files map[string][]byte) {
	t.Helper()
	cursors := filepath.Join(directory, theme, "cursors")
	if err := os.MkdirAll(cursors, 0o755); err != nil {
		t.Fatal(err)
	}
	if index != "" {
		if err := os.WriteFile(filepath.Join(directory, theme, "index.theme"), []byte(index), 0o644); err != nil {
			t.Fatal(err)
		}
	}
	for name, content := range files {
		if err := os.WriteFile(filepath.Join(cursors, name), content, 0o644); err != nil {
			t.Fatal(err)
		}
	}
}

func TestACursorFileGivesTheFramesOfTheNominalSizeNearestTheOneAskedInItsOrder(t *testing.T) {
	file := makeXcursorFile(
		xcursorImage{nominal: 24, width: 3, height: 2, hotX: 1, hotY: 1, delay: 50, pixel: 0xff000001},
		xcursorImage{nominal: 32, width: 4, height: 4, hotX: 2, hotY: 3, pixel: 0xff000002},
		xcursorImage{nominal: 24, width: 3, height: 2, delay: 70, pixel: 0xff000003},
	)
	for _, tc := range []struct {
		size    int
		nominal []uint32
	}{
		{size: 24, nominal: []uint32{1, 3}},
		{size: 27, nominal: []uint32{1, 3}},
		{size: 28, nominal: []uint32{1, 3}}, // as near, the first wins
		{size: 30, nominal: []uint32{2}},
		{size: 64, nominal: []uint32{2}},
	} {
		frames := readXcursorFrames(file, tc.size, nil)
		var pixels []uint32
		for _, frame := range frames {
			pixels = append(pixels, binary.LittleEndian.Uint32(frame.pixels)&0xff)
			if len(frame.pixels) != 4*int(frame.width)*int(frame.height) {
				t.Errorf("size %d: a frame of %dx%d holds %d bytes", tc.size, frame.width, frame.height, len(frame.pixels))
			}
		}
		if !slices.Equal(pixels, tc.nominal) {
			t.Errorf("size %d gave the frames %v, want %v", tc.size, pixels, tc.nominal)
		}
	}
	frames := readXcursorFrames(file, 24, nil)
	if want := (xcursorFrame{width: 3, height: 2, hotX: 1, hotY: 1, delay: 50}); frames[0].width != want.width || frames[0].height != want.height ||
		frames[0].hotX != want.hotX || frames[0].hotY != want.hotY || frames[0].delay != want.delay || frames[1].delay != 70 {
		t.Errorf("the frames are %+v, want the first %+v and the second's delay 70", frames, want)
	}
}

func TestWhatIsNoCursorFileOrIsCutShortGivesNoFrame(t *testing.T) {
	file := makeXcursorFile(xcursorImage{nominal: 24, width: 8, height: 8, pixel: 1})
	hotOutside := makeXcursorFile(xcursorImage{nominal: 24, width: 8, height: 8, hotX: 8, pixel: 1})
	for name, content := range map[string][]byte{
		"empty":              nil,
		"a PNG":              []byte("\x89PNG\r\n\x1a\n\x00\x00\x00\x00\x00\x00\x00\x00"),
		"cut in its table":   file[:xcursorHeaderSize+4],
		"cut in its pixels":  file[:len(file)-1],
		"its hot spot out":   hotOutside,
		"cut in its chunk's": file[:xcursorHeaderSize+xcursorTOCEntrySize+8],
	} {
		if frames := readXcursorFrames(content, 24, nil); len(frames) != 0 {
			t.Errorf("%s gave %d frames, want none", name, len(frames))
		}
	}
}

func TestACursorIsReadFromTheThemeTheThemesItInheritsAndTheDefaultTheme(t *testing.T) {
	first := t.TempDir()
	second := t.TempDir()
	file := func(pixel uint32) []byte {
		return makeXcursorFile(xcursorImage{nominal: 24, width: 1, height: 1, pixel: pixel})
	}
	writeCursorTheme(t, first, "game", "[Icon Theme]\nName=Game\nInherits=missing, base\n", map[string][]byte{"pointer": file(1)})
	writeCursorTheme(t, second, "game", "", map[string][]byte{"text": file(2)})
	writeCursorTheme(t, second, "base", "[Icon Theme]\nInherits=game\n", map[string][]byte{"text": file(3), "move": file(4)})
	writeCursorTheme(t, first, "default", "", map[string][]byte{"wait": file(5), "move": file(6)})
	theme := x11CursorTheme{name: "game", path: []string{first, second}, size: 24}

	for name, want := range map[string]uint32{
		"pointer":   1, // the theme's, in the first directory
		"text":      2, // the theme's, in the second, before what it inherits
		"move":      4, // inherited, before the default theme's
		"wait":      5, // the default theme's
		"crosshair": 0, // none's, though base and game inherit each other
	} {
		pixel := uint32(0)
		if content := theme.readFile(name); content != nil {
			pixel = binary.LittleEndian.Uint32(readXcursorFrames(content, 24, nil)[0].pixels)
		}
		if pixel != want {
			t.Errorf("%s was read from the file of pixel %d, want %d", name, pixel, want)
		}
	}
}

func TestTheCursorThemeAndItsSizeAreTakenAsLibXcursorTakesThem(t *testing.T) {
	home := t.TempDir()
	t.Setenv("HOME", home)
	resources := []byte("Xft.dpi:\t144\nXcursor.theme:\tBreeze\nXcursor.size:\t40\n")
	for _, tc := range []struct {
		name                         string
		theme, size, path, resources string
		want                         x11CursorTheme
	}{
		{
			name: "the environment first", theme: "Adwaita", size: "48", path: "/a:~/b::/c", resources: string(resources),
			want: x11CursorTheme{name: "Adwaita", size: 48, path: []string{"/a", home + "/b", "/c"}},
		},
		{
			name: "then the resources", resources: string(resources),
			want: x11CursorTheme{name: "Breeze", size: 40},
		},
		{
			name: "then Xft.dpi", resources: "Xft.dpi: 96\n",
			want: x11CursorTheme{name: "default", size: 21},
		},
		{
			name: "then the screen",
			want: x11CursorTheme{name: "default", size: 768 / 48},
		},
	} {
		t.Run(tc.name, func(t *testing.T) {
			t.Setenv("XCURSOR_THEME", tc.theme)
			t.Setenv("XCURSOR_SIZE", tc.size)
			t.Setenv("XCURSOR_PATH", tc.path)
			theme := makeX11CursorTheme([]byte(tc.resources), 1024, 768)
			want := tc.want
			if want.path == nil {
				want.path = []string{home + "/.local/share/icons", home + "/.icons", "/usr/share/icons", "/usr/share/pixmaps"}
			}
			if theme.name != want.name || theme.size != want.size || !slices.Equal(theme.path, want.path) {
				t.Errorf("the theme is %+v, want %+v", theme, want)
			}
		})
	}
}
