//go:build amd64 || arm64

package platformnative

import (
	"bytes"
	"encoding/binary"
	"os"
	"path/filepath"
	"strconv"
	"strings"
)

// x11CursorSearchPath is where libXcursor looks for cursor themes where
// XCURSOR_PATH names none, a directory a theme each, "~" the home.
const x11CursorSearchPath = "~/.local/share/icons:~/.icons:/usr/share/icons:/usr/share/pixmaps"

// x11CursorInheritDepth is the most themes deep a theme's Inherits= are
// followed, which stops a theme inheriting itself.
const x11CursorInheritDepth = 8

// The parts of a cursor file, Xcursor's format, every number in it 32 bits,
// little-endian.
const (
	xcursorMagic         = "Xcur"
	xcursorHeaderSize    = 16
	xcursorTOCEntrySize  = 12
	xcursorImageType     = 0xfffd0002
	xcursorImageSize     = 36
	xcursorLargestImage  = 0x7fff
	xcursorLargestFrames = 1024
)

// x11CursorTheme is where the shapes' cursors are read from, as libXcursor
// reads them: the theme's name, the directories it is looked for in, and
// the size its images are picked at, in pixels.
type x11CursorTheme struct {
	name string
	path []string
	size int
}

// makeX11CursorTheme answers the theme libXcursor would read with the
// root's RESOURCE_MANAGER holding resources, on a screen width by height
// pixels: the theme XCURSOR_THEME names, else Xcursor.theme, else
// "default", which names the real one by its Inherits=; looked for in the
// directories of XCURSOR_PATH, else of x11CursorSearchPath; at the size
// XCURSOR_SIZE gives, else Xcursor.size, else Xft.dpi * 16 / 72, else the
// screen's smaller side over 48.
func makeX11CursorTheme(resources []byte, width, height uint16) x11CursorTheme {
	theme := x11CursorTheme{name: os.Getenv("XCURSOR_THEME")}
	if theme.name == "" {
		theme.name = string(readX11Resource(resources, "Xcursor.theme"))
	}
	if theme.name == "" {
		theme.name = "default"
	}
	search := os.Getenv("XCURSOR_PATH")
	if search == "" {
		search = x11CursorSearchPath
	}
	home, _ := os.UserHomeDir()
	for directory := range strings.SplitSeq(search, ":") {
		if rest, found := strings.CutPrefix(directory, "~"); found {
			if home == "" {
				continue
			}
			directory = home + rest
		}
		if directory != "" {
			theme.path = append(theme.path, directory)
		}
	}
	theme.size, _ = strconv.Atoi(os.Getenv("XCURSOR_SIZE"))
	if theme.size <= 0 {
		theme.size, _ = strconv.Atoi(string(readX11Resource(resources, "Xcursor.size")))
	}
	if theme.size <= 0 {
		dpi, _ := strconv.Atoi(string(readX11Resource(resources, "Xft.dpi")))
		theme.size = dpi * 16 / 72
	}
	if theme.size <= 0 {
		theme.size = int(min(width, height)) / 48
	}
	return theme
}

// readFile answers the content of the cursor file named name, as the theme
// holds it, or as a theme it inherits does, followed depth deep at most,
// else as the theme "default" does, and nil where none holds it. It
// allocates, reading the file.
func (t *x11CursorTheme) readFile(name string) []byte {
	if content := t.readThemeFile(t.name, name, 0); content != nil {
		return content
	}
	if t.name == "default" {
		return nil
	}
	return t.readThemeFile("default", name, 0)
}

// readThemeFile answers the content of the cursor file named name in the
// theme named theme, at its directory in the first of the search path's
// that holds it, else in the themes the first index.theme of the theme's
// inherits, followed to x11CursorInheritDepth.
func (t *x11CursorTheme) readThemeFile(theme, name string, depth int) []byte {
	var inherits string
	for _, directory := range t.path {
		if content, err := os.ReadFile(filepath.Join(directory, theme, "cursors", name)); err == nil {
			return content
		}
		if inherits == "" {
			if index, err := os.ReadFile(filepath.Join(directory, theme, "index.theme")); err == nil {
				inherits = readThemeInherits(index)
			}
		}
	}
	if depth == x11CursorInheritDepth {
		return nil
	}
	for inherited := range strings.FieldsFuncSeq(inherits, func(r rune) bool { return strings.ContainsRune(",;: \t", r) }) {
		if content := t.readThemeFile(inherited, name, depth+1); content != nil {
			return content
		}
	}
	return nil
}

// readThemeInherits answers the value of the Inherits= key index, an
// index.theme's text, holds, the themes the theme inherits, "" where it
// holds none.
func readThemeInherits(index []byte) string {
	for line := range bytes.Lines(index) {
		key, value, found := bytes.Cut(line, []byte("="))
		if found && string(bytes.TrimSpace(key)) == "Inherits" {
			return string(bytes.TrimSpace(value))
		}
	}
	return ""
}

// readX11Resource answers the value of the resource named name in
// resources, the root's RESOURCE_MANAGER, a resource database's text, one
// "name:\tvalue" a line, as xrdb writes it, with no space around it, and
// nil where it holds no such resource.
func readX11Resource(resources []byte, name string) []byte {
	for line := range bytes.Lines(resources) {
		rest, found := bytes.CutPrefix(bytes.TrimLeft(line, " \t"), []byte(name))
		if !found {
			continue
		}
		if rest, found = bytes.CutPrefix(bytes.TrimLeft(rest, " \t"), []byte(":")); found {
			return bytes.TrimSpace(rest)
		}
	}
	return nil
}

// xcursorFrame is one image of a cursor file's, a frame of its cursor
// where the file has several of the size picked: its size and its hot spot
// in pixels, how long it shows before the next, in milliseconds, and its
// pixels, a row after another, each premultiplied ARGB in 32 bits,
// little-endian, aliasing the file's content.
type xcursorFrame struct {
	width, height uint16
	hotX, hotY    uint16
	delay         uint32
	pixels        []byte
}

// readXcursorFrames appends to frames the images of the cursor file
// content holds whose nominal size is the nearest to size, the first of
// two as near, in the file's order, as libXcursor picks them, and answers
// them. It appends none where content is no cursor file, and stops at the
// first image cut short or larger than X takes.
func readXcursorFrames(content []byte, size int, frames []xcursorFrame) []xcursorFrame {
	le := binary.LittleEndian
	if len(content) < xcursorHeaderSize || string(content[:4]) != xcursorMagic {
		return frames
	}
	headerSize := int(le.Uint32(content[4:]))
	entries := int(le.Uint32(content[12:]))
	if headerSize < xcursorHeaderSize || headerSize > len(content) || entries > (len(content)-headerSize)/xcursorTOCEntrySize {
		return frames
	}
	table := content[headerSize : headerSize+entries*xcursorTOCEntrySize]
	nearest := -1
	nearestDistance := 0
	for entry := table; len(entry) > 0; entry = entry[xcursorTOCEntrySize:] {
		if le.Uint32(entry) != xcursorImageType {
			continue
		}
		nominal := int(le.Uint32(entry[4:]))
		distance := nominal - size
		if distance < 0 {
			distance = -distance
		}
		if nearest < 0 || distance < nearestDistance {
			nearest = nominal
			nearestDistance = distance
		}
	}
	for entry := table; len(entry) > 0 && len(frames) < xcursorLargestFrames; entry = entry[xcursorTOCEntrySize:] {
		if le.Uint32(entry) != xcursorImageType || int(le.Uint32(entry[4:])) != nearest {
			continue
		}
		position := int(le.Uint32(entry[8:]))
		if position < 0 || position > len(content)-xcursorImageSize {
			return frames
		}
		image := content[position:]
		width := le.Uint32(image[16:])
		height := le.Uint32(image[20:])
		hotX := le.Uint32(image[24:])
		hotY := le.Uint32(image[28:])
		if width == 0 || height == 0 || width > xcursorLargestImage || height > xcursorLargestImage || hotX >= width || hotY >= height ||
			int(width*height*4) > len(image)-xcursorImageSize {
			return frames
		}
		frames = append(frames, xcursorFrame{
			width:  uint16(width),
			height: uint16(height),
			hotX:   uint16(hotX),
			hotY:   uint16(hotY),
			delay:  le.Uint32(image[32:]),
			pixels: image[xcursorImageSize : xcursorImageSize+width*height*4],
		})
	}
	return frames
}
