package main

import (
	"bytes"
	"cmp"
	"encoding/xml"
	"errors"
	"fmt"
	"io"
	"regexp"
	"slices"
	"strconv"
	"strings"
)

// infoPlistHeader and infoPlistFooter enclose the entries of an .app's
// Info.plist.
const (
	infoPlistHeader = `<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
`
	infoPlistFooter = `</dict>
</plist>
`
)

// minMacOSVersion is the lowest macOS a Go build runs on, which Go's linker
// writes into every darwin executable, and -macos-min's default, and
// minMacOSMajor its major version.
const (
	minMacOSVersion = "13.0"
	minMacOSMajor   = 13
)

// macOSVersionPattern matches a macOS version, major.minor or
// major.minor.patch, its major version its first group.
var macOSVersionPattern = regexp.MustCompile(`^([0-9]+)\.[0-9]+(\.[0-9]+)?$`)

// defaultAppCategory is the category of an .app that -category names none.
const defaultAppCategory = "games"

// appCategories is every category Apple gives an .app, each without the
// public.app-category. that LSApplicationCategoryType writes before it.
var appCategories = []string{
	"business", "developer-tools", "education", "entertainment", "finance",
	"games", "action-games", "adventure-games", "arcade-games", "board-games",
	"card-games", "casino-games", "dice-games", "educational-games",
	"family-games", "kids-games", "music-games", "puzzle-games",
	"racing-games", "role-playing-games", "simulation-games", "sports-games",
	"strategy-games", "trivia-games", "word-games",
	"graphics-design", "healthcare-fitness", "lifestyle", "medical", "music",
	"news", "photography", "productivity", "reference", "social-networking",
	"sports", "travel", "utilities", "video", "weather",
}

// infoPlistOptions is what an .app's Info.plist says of its game.
type infoPlistOptions struct {
	executable    string // the name of the .app's executable, -app's
	identifier    string // an identifier, whose letters, digits and dots need no escaping
	displayName   string // -name's, else the executable's name
	version       string // empty for none
	buildVersion  int64  // the build time in minutes
	category      string // one of appCategories, empty for defaultAppCategory
	minimumSystem string // a macOS version, empty for minMacOSVersion
	// entries is each -macos-plist, its value a string, or a plist element
	// where it begins with <.
	entries []plistEntry
}

// plistEntry is a key of a plist's dict and its value.
type plistEntry struct {
	key   string
	value string
	// setBy names the flag that sets an entry cogship writes, empty for
	// one it writes alone.
	setBy string
}

// makeInfoPlist answers the Info.plist of the .app options describe: the
// keys cogship writes, then options.entries in their order. A category or a
// minimum version of no form, or below minMacOSVersion, an entry of no key,
// of a key cogship writes or of another entry's, and a value beginning with
// < that is not one element of well-formed XML are each an error naming
// them.
func makeInfoPlist(options infoPlistOptions) ([]byte, error) {
	category := cmp.Or(options.category, defaultAppCategory)
	minimumSystem := cmp.Or(options.minimumSystem, minMacOSVersion)
	var problems []error
	for _, err := range []error{checkCategory(category, appCategories, "macOS"), checkMacOSVersion(minimumSystem)} {
		if err != nil {
			problems = append(problems, err)
		}
	}
	var version string
	if options.version != "" {
		version = plistString(options.version)
	}
	entries := []plistEntry{
		{"CFBundleExecutable", plistString(options.executable), "-app"},
		{"CFBundleIdentifier", plistString(options.identifier), "-id"},
		{"CFBundleName", plistString(options.displayName), "-name"},
		{"CFBundleDisplayName", plistString(options.displayName), "-name"},
		{"CFBundlePackageType", plistString("APPL"), ""},
		{"CFBundleShortVersionString", version, "-version"},
		{"CFBundleVersion", plistString(strconv.FormatInt(options.buildVersion, 10)), ""},
		{"CFBundleInfoDictionaryVersion", plistString("6.0"), ""},
		{"CFBundleIconFile", plistString(appIconName), "-icon"},
		{"LSApplicationCategoryType", plistString("public.app-category." + category), "-category"},
		{"LSMinimumSystemVersion", plistString(minimumSystem), "-macos-min"},
		{"NSHighResolutionCapable", "<true/>", ""},
	}
	given := map[string]bool{}
	for _, entry := range options.entries {
		index := slices.IndexFunc(entries, func(written plistEntry) bool { return written.key == entry.key })
		switch {
		case entry.key == "":
			problems = append(problems, fmt.Errorf("cogship: -macos-plist %q names no key", "="+entry.value))
			continue
		case given[entry.key]:
			problems = append(problems, fmt.Errorf("cogship: -macos-plist gives %s twice", entry.key))
			continue
		case index >= 0:
			setBy := ""
			if entries[index].setBy != "" {
				setBy = " from " + entries[index].setBy
			}
			problems = append(problems, fmt.Errorf("cogship: -macos-plist %s is a key cogship writes%s", entry.key, setBy))
			continue
		}
		given[entry.key] = true
		value := plistString(entry.value)
		if strings.HasPrefix(entry.value, "<") {
			if err := checkPlistElement(entry.value); err != nil {
				problems = append(problems, fmt.Errorf("cogship: -macos-plist %s: %s is no plist element: %w", entry.key, entry.value, err))
				continue
			}
			value = entry.value
		}
		entries = append(entries, plistEntry{key: entry.key, value: value})
	}
	if len(problems) > 0 {
		return nil, errors.Join(problems...)
	}
	var written strings.Builder
	written.WriteString(infoPlistHeader)
	for _, entry := range entries {
		if entry.value != "" {
			fmt.Fprintf(&written, "\t<key>%s</key>\n\t%s\n", escapeXML(entry.key), entry.value)
		}
	}
	written.WriteString(infoPlistFooter)
	return []byte(written.String()), nil
}

// checkMacOSVersion answers an error naming version unless it is
// major.minor or major.minor.patch, minMacOSVersion or later.
func checkMacOSVersion(version string) error {
	match := macOSVersionPattern.FindStringSubmatch(version)
	if match == nil {
		return fmt.Errorf("cogship: -macos-min %q is no macOS version, major.minor or major.minor.patch", version)
	}
	if major, err := strconv.Atoi(match[1]); err != nil || major < minMacOSMajor {
		return fmt.Errorf("cogship: -macos-min %s is below %s, the lowest macOS a Go build runs on", version, minMacOSVersion)
	}
	return nil
}

// plistString answers text as a plist's string element.
func plistString(text string) string {
	return "<string>" + escapeXML(text) + "</string>"
}

// checkPlistElement answers an error unless element is one element of
// well-formed XML, with nothing but white space around it.
func checkPlistElement(element string) error {
	decoder := xml.NewDecoder(strings.NewReader(element))
	depth, elements := 0, 0
	for {
		token, err := decoder.Token()
		if errors.Is(err, io.EOF) {
			break
		}
		if err != nil {
			return err
		}
		switch token := token.(type) {
		case xml.StartElement:
			if depth == 0 {
				elements++
			}
			depth++
		case xml.EndElement:
			depth--
		case xml.CharData:
			if depth == 0 && len(bytes.TrimSpace(token)) > 0 {
				return fmt.Errorf("it holds the text %q beside its element", bytes.TrimSpace(token))
			}
		case xml.ProcInst, xml.Directive:
			if depth == 0 {
				return errors.New("it holds a declaration beside its element")
			}
		}
	}
	if elements != 1 {
		return fmt.Errorf("it holds %d elements, not one", elements)
	}
	return nil
}

// escapeXML answers text escaped as XML's text or an attribute's value.
func escapeXML(text string) string {
	var escaped strings.Builder
	xml.EscapeText(&escaped, []byte(text)) // a strings.Builder fails no write
	return escaped.String()
}
