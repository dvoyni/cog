package main

import (
	"cmp"
	"errors"
	"fmt"
	"os"
	"slices"
	"strings"

	"github.com/dvoyni/cog/libs/plugin/internal/redisttree"
)

// defaultDesktopCategory is the main category of a Linux executable's desktop
// entry that -category names none of.
const defaultDesktopCategory = "Game"

// desktopCategories is every main category the Desktop Menu Specification
// gives an application.
var desktopCategories = []string{"AudioVideo", "Audio", "Video", "Development", "Education", "Game", "Graphics", "Network", "Office", "Science", "Settings", "System", "Utility"}

// linuxIconSizes is each size, in pixels, smallest first, a Linux
// executable's icon is made at, as icons/hicolor/<size>x<size>/apps/, which
// host reads its windows' icons from.
var linuxIconSizes = []int{16, 24, 32, 48, 64, 128, 256, 512}

// desktopEntryOptions is what a Linux executable's desktop entry says.
type desktopEntryOptions struct {
	// executable is the executable's file name, which also names the icon.
	executable string
	category   string // one of desktopCategories
	version    string // empty for none
}

// planLinuxFiles answers the files cogship makes beside the Linux executable
// named executable in executableFolder, as packaging says: its desktop
// entry, <executable>.desktop, and its icon at each of linuxIconSizes, as
// icons/hicolor/<size>x<size>/apps/<executable>.png, each made as makeIcon
// makes it from packaging's icons, or from cog's icon where they name no
// PNG. It prints a warning for each size of the icon scaled up. A category
// that is none of desktopCategories, an icon that cannot be made, and a file
// needing the place of one of copies are each an error.
func planLinuxFiles(executableFolder, executable string, packaging packagingOptions, copies []fileCopy) ([]fileCopy, error) {
	category := cmp.Or(packaging.category, defaultDesktopCategory)
	categoryErr := checkCategory(category, desktopCategories, "the Desktop Menu Specification")
	sources, iconErr := readIconSources(packaging.icons)
	if err := errors.Join(categoryErr, iconErr); err != nil {
		return nil, err
	}
	entry := makeDesktopEntry(desktopEntryOptions{executable: executable, category: category, version: packaging.version})
	files := []fileCopy{{source: "the desktop entry", content: entry, folder: executableFolder, path: executable + ".desktop", mode: 0o644}}
	resourceFolder, _ := redisttree.ShippedFolder("linux", executableFolder, redisttree.KindFolderResource)
	var warnings []string
	for _, size := range linuxIconSizes {
		encoded, err := makeIcon(sources, size, &warnings)
		if err != nil {
			return nil, err
		}
		path := fmt.Sprintf("icons/hicolor/%dx%d/apps/%s.png", size, size, executable)
		files = append(files, fileCopy{source: madeIconSource, content: string(encoded), folder: resourceFolder, path: path, mode: 0o644})
	}
	if problems := checkPlaces(append(slices.Clip(copies), files...)); len(problems) > 0 {
		return nil, errors.Join(problems...)
	}
	for _, warning := range warnings {
		fmt.Fprintln(os.Stderr, warning)
	}
	return files, nil
}

// makeDesktopEntry answers the desktop entry options say, as the Desktop
// Entry Specification writes it: an application named, run and drawn by the
// executable's name, in the category, AudioVideo before Audio and Video as
// the Desktop Menu Specification asks, and with the version, where there
// is one, as X-Cog-Version, the specification having no key of an
// application's version.
func makeDesktopEntry(options desktopEntryOptions) string {
	categories := options.category + ";"
	if options.category == "Audio" || options.category == "Video" {
		categories = "AudioVideo;" + categories
	}
	var entry strings.Builder
	entry.WriteString("[Desktop Entry]\nType=Application\n")
	name := escapeDesktopValue(options.executable)
	fmt.Fprintf(&entry, "Name=%s\n", name)
	fmt.Fprintf(&entry, "Exec=%s\n", escapeDesktopValue(quoteExecArgument(options.executable)))
	fmt.Fprintf(&entry, "Icon=%s\n", name)
	fmt.Fprintf(&entry, "Categories=%s\n", categories)
	if options.version != "" {
		fmt.Fprintf(&entry, "X-Cog-Version=%s\n", escapeDesktopValue(options.version))
	}
	return entry.String()
}

// escapeDesktopValue answers value as a desktop entry's string value holds
// it: a backslash, a newline, a tab and a carriage return escaped, and a
// leading space written \s.
func escapeDesktopValue(value string) string {
	escaped := strings.NewReplacer(`\`, `\\`, "\n", `\n`, "\t", `\t`, "\r", `\r`).Replace(value)
	if strings.HasPrefix(escaped, " ") {
		escaped = `\s` + escaped[1:]
	}
	return escaped
}

// quoteExecArgument answers argument as an Exec key's argument, before the
// value is escaped: a percent sign doubled, and an argument holding a
// reserved character quoted, its quote, backtick, dollar sign and backslash
// escaped with a backslash.
func quoteExecArgument(argument string) string {
	argument = strings.ReplaceAll(argument, "%", "%%")
	if !strings.ContainsAny(argument, " \t\n\"'\\><~|&;$*?#()`") {
		return argument
	}
	return `"` + strings.NewReplacer(`"`, `\"`, "`", "\\`", `$`, `\$`, `\`, `\\`).Replace(argument) + `"`
}
