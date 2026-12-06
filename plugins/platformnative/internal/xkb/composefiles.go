package xkb

import (
	"fmt"
	"io"
	"os"
	"strings"
)

// composeDefaultLocaleDirectory is libX11's folder of locales, where
// XLOCALEDIR does not name another.
const composeDefaultLocaleDirectory = "/usr/share/X11/locale"

// composeFallbackLocale is the locale whose Compose file stands for C's, and
// for a locale compose.dir does not list.
const composeFallbackLocale = "en_US.UTF-8"

// ComposeLocale answers the locale a Compose table is read for, the first set
// of LC_ALL, LC_CTYPE and LANG, or C, as SDL and GTK choose it.
func ComposeLocale() string {
	for _, name := range []string{"LC_ALL", "LC_CTYPE", "LANG"} {
		if locale := os.Getenv(name); locale != "" {
			return locale
		}
	}
	return "C"
}

// LoadComposeTable reads the Compose table for a locale, from the file
// libxkbcommon's xkb_compose_table_new_from_locale reads: the first that is a
// regular file of $XCOMPOSEFILE, $XDG_CONFIG_HOME/XCompose (or
// $HOME/.config/XCompose where XDG_CONFIG_HOME is unset or relative),
// $HOME/.XCompose and the locale's Compose file. The locale's file is the one
// compose.dir names for it in $XLOCALEDIR, /usr/share/X11/locale by default,
// after locale.alias, C's being en_US.UTF-8's. A file may include others, the
// locale's own as %L. It fails if no file is found, or if the one found fails
// to read: like libxkbcommon, it tries no other then.
//
// One difference: for a locale compose.dir does not list, libxkbcommon takes
// en_US.UTF-8's file only if the C library knows the locale, and fails
// otherwise; this reader cannot ask the C library, and always takes it.
func LoadComposeTable(locale string) (*ComposeTable, error) {
	locale = composeResolveLocale(locale)
	for _, path := range composeFilePaths(locale) {
		source, ok := composeReadRegularFile(path)
		if ok {
			return parseComposeTable(source, path, locale)
		}
	}
	return nil, fmt.Errorf("xkb: no Compose file for locale %q", locale)
}

// composeFilePaths are the files LoadComposeTable tries, in order.
func composeFilePaths(locale string) []string {
	var paths []string
	if path, ok := os.LookupEnv("XCOMPOSEFILE"); ok {
		paths = append(paths, path)
	}
	home, hasHome := os.LookupEnv("HOME")
	if configHome, ok := os.LookupEnv("XDG_CONFIG_HOME"); ok && strings.HasPrefix(configHome, "/") {
		paths = append(paths, configHome+"/XCompose")
	} else if hasHome {
		paths = append(paths, home+"/.config/XCompose")
	}
	if hasHome {
		paths = append(paths, home+"/.XCompose")
	}
	if path, ok := composeLocaleFilePath(locale); ok {
		paths = append(paths, path)
	}
	return paths
}

// composeReadRegularFile reads the file at path if it is a regular file.
func composeReadRegularFile(path string) ([]byte, bool) {
	file, err := os.Open(path)
	if err != nil {
		return nil, false
	}
	defer file.Close()
	info, err := file.Stat()
	if err != nil || !info.Mode().IsRegular() {
		return nil, false
	}
	source, err := io.ReadAll(file)
	return source, err == nil
}

// composeLocaleDirectory is the folder of the locales' Compose files, which
// %S names: $XLOCALEDIR, or /usr/share/X11/locale.
func composeLocaleDirectory() string {
	if directory, ok := os.LookupEnv("XLOCALEDIR"); ok {
		return directory
	}
	return composeDefaultLocaleDirectory
}

// composeResolveLocale answers the locale locale.alias makes of locale, or
// locale where it lists none.
func composeResolveLocale(locale string) string {
	if alias, ok := composeLookUp("locale.alias", locale, false); ok {
		return alias
	}
	return locale
}

// composeLocaleFilePath answers the Compose file of a locale, locale.alias
// already applied, which %L names: the one compose.dir names for it, or for
// en_US.UTF-8 where it names none or the locale is C.
func composeLocaleFilePath(locale string) (string, bool) {
	if locale == "C" {
		locale = composeFallbackLocale
	}
	path, ok := composeLookUp("compose.dir", locale, true)
	if !ok {
		if path, ok = composeLookUp("compose.dir", composeFallbackLocale, true); !ok {
			return "", false
		}
	}
	if strings.HasPrefix(path, "/") {
		return path, true
	}
	return composeLocaleDirectory() + "/" + path, true
}

// composeLookUp looks name up in a file of the locale folder whose lines are
// LEFT: RIGHT, as libxkbcommon's resolve_name does, answering the right of the
// first line whose left is name, or with leftOfRight the left of the first
// whose right is.
func composeLookUp(fileName, name string, leftOfRight bool) (string, bool) {
	source, err := os.ReadFile(composeLocaleDirectory() + "/" + fileName)
	if err != nil {
		return "", false
	}
	s := composeScanner{source: source}
	for !s.atEnd() {
		for composeIsSpace(s.peek()) {
			s.pos++
		}
		if s.take('#') {
			s.skipToEndOfLine()
			continue
		}
		start := s.pos
		for !s.atEnd() && !composeIsSpace(s.peek()) && s.peek() != ':' {
			s.pos++
		}
		left := source[start:s.pos]
		s.take(':')
		for composeIsSpace(s.peek()) {
			s.pos++
		}
		start = s.pos
		for !s.atEnd() && !composeIsSpace(s.peek()) {
			s.pos++
		}
		right := source[start:s.pos]
		s.skipToEndOfLine()
		switch {
		case !leftOfRight && string(left) == name:
			return string(right), true
		case leftOfRight && string(right) == name:
			return string(left), true
		}
	}
	return "", false
}
