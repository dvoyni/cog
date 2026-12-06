package xkb

import (
	"os"
	"path/filepath"
	"runtime"
	"testing"
)

// Keysyms the tests' Compose files use.
const (
	testKeysymA         = 0x61
	testKeysymB         = 0x62
	testKeysymMultiKey  = 0xff20
	testKeysymDeadAcute = 0xfe51
	testKeysymE         = 0x65
)

// composeText feeds keysyms and answers the text they composed, or "" where
// they composed none.
func composeText(table *ComposeTable, keysyms ...Keysym) string {
	state := NewComposeState(table)
	for _, keysym := range keysyms {
		state.Feed(keysym)
	}
	if state.Status() != ComposeComposed {
		return ""
	}
	return state.Text()
}

func writeComposeFile(t *testing.T, path, contents string) {
	t.Helper()
	if err := os.MkdirAll(filepath.Dir(path), 0o755); err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(path, []byte(contents), 0o644); err != nil {
		t.Fatal(err)
	}
}

// composeDirTakesWholePaths is whether a test's compose.dir can name a file
// by its whole path: not on Windows, whose drive letter's colon is the one
// that ends compose.dir's path.
var composeDirTakesWholePaths = runtime.GOOS != "windows"

// composeLine is a Compose file of one line, Multi_key a composing text.
func composeLine(text string) string {
	return "<Multi_key> <a> : \"" + text + "\"\n"
}

// unsetComposeEnvironment unsets every variable that finding a Compose file
// reads, for the test alone, and points XLOCALEDIR at a folder of the test's.
func unsetComposeEnvironment(t *testing.T) (root string) {
	t.Helper()
	root = t.TempDir()
	for _, name := range []string{"XCOMPOSEFILE", "XDG_CONFIG_HOME", "HOME", "LC_ALL", "LC_CTYPE", "LANG"} {
		t.Setenv(name, "")
		os.Unsetenv(name)
	}
	t.Setenv("XLOCALEDIR", filepath.Join(root, "locale"))
	composeDir := "# compose.dir\nen_US.UTF-8/Compose:\t\ten_US.UTF-8\nde_DE.UTF-8/Compose:\tde_DE.UTF-8\n"
	if composeDirTakesWholePaths {
		composeDir += filepath.Join(root, "elsewhere", "Compose") + ": xx_XX.UTF-8\n"
	}
	writeComposeFile(t, filepath.Join(root, "locale", "compose.dir"), composeDir)
	writeComposeFile(t, filepath.Join(root, "locale", "locale.alias"),
		"# locale.alias\nPOSIX:\t\tC\nde_DE\t\tde_DE.UTF-8\n")
	return root
}

func loadComposeText(t *testing.T, locale string) string {
	t.Helper()
	table, err := LoadComposeTable(locale)
	if err != nil {
		t.Fatal(err)
	}
	return composeText(table, testKeysymMultiKey, testKeysymA)
}

// The locale is LC_ALL's, else LC_CTYPE's, else LANG's, else C, an empty
// variable counting as unset.
func TestComposeLocaleIsTheFirstOfLCAllLCCTypeAndLang(t *testing.T) {
	unsetComposeEnvironment(t)
	if got := ComposeLocale(); got != "C" {
		t.Errorf("with none set: got %q, want C", got)
	}
	t.Setenv("LANG", "fr_FR.UTF-8")
	if got := ComposeLocale(); got != "fr_FR.UTF-8" {
		t.Errorf("with LANG: got %q", got)
	}
	t.Setenv("LC_CTYPE", "de_DE.UTF-8")
	if got := ComposeLocale(); got != "de_DE.UTF-8" {
		t.Errorf("with LC_CTYPE: got %q", got)
	}
	t.Setenv("LC_ALL", "ja_JP.UTF-8")
	if got := ComposeLocale(); got != "ja_JP.UTF-8" {
		t.Errorf("with LC_ALL: got %q", got)
	}
	t.Setenv("LC_ALL", "")
	if got := ComposeLocale(); got != "de_DE.UTF-8" {
		t.Errorf("with LC_ALL empty: got %q", got)
	}
}

// The file read is the first that is a regular file of $XCOMPOSEFILE,
// $XDG_CONFIG_HOME/XCompose (or ~/.config/XCompose where XDG_CONFIG_HOME is
// unset or relative), ~/.XCompose and the locale's file, as libxkbcommon
// looks.
func TestTheComposeFileReadIsTheFirstFoundInLibxkbcommonsOrder(t *testing.T) {
	root := unsetComposeEnvironment(t)
	home := filepath.Join(root, "home")
	writeComposeFile(t, filepath.Join(root, "locale", "en_US.UTF-8", "Compose"), composeLine("locale"))
	if got := loadComposeText(t, "en_US.UTF-8"); got != "locale" {
		t.Fatalf("with the locale's file alone: got %q", got)
	}

	t.Setenv("HOME", home)
	writeComposeFile(t, filepath.Join(home, ".XCompose"), composeLine("home"))
	if got := loadComposeText(t, "en_US.UTF-8"); got != "home" {
		t.Fatalf("with ~/.XCompose: got %q", got)
	}

	writeComposeFile(t, filepath.Join(home, ".config", "XCompose"), composeLine("config"))
	if got := loadComposeText(t, "en_US.UTF-8"); got != "config" {
		t.Fatalf("with ~/.config/XCompose: got %q", got)
	}
	t.Setenv("XDG_CONFIG_HOME", "relative")
	writeComposeFile(t, filepath.Join(root, "relative", "XCompose"), composeLine("relative"))
	if got := loadComposeText(t, "en_US.UTF-8"); got != "config" {
		t.Fatalf("with XDG_CONFIG_HOME relative: got %q", got)
	}
	t.Setenv("XDG_CONFIG_HOME", filepath.Join(root, "xdg"))
	writeComposeFile(t, filepath.Join(root, "xdg", "XCompose"), composeLine("xdg"))
	if got := loadComposeText(t, "en_US.UTF-8"); got != "xdg" {
		t.Fatalf("with XDG_CONFIG_HOME: got %q", got)
	}

	t.Setenv("XCOMPOSEFILE", root)
	if got := loadComposeText(t, "en_US.UTF-8"); got != "xdg" {
		t.Fatalf("with XCOMPOSEFILE a folder: got %q", got)
	}
	t.Setenv("XCOMPOSEFILE", filepath.Join(root, "Chosen"))
	writeComposeFile(t, filepath.Join(root, "Chosen"), composeLine("chosen"))
	if got := loadComposeText(t, "en_US.UTF-8"); got != "chosen" {
		t.Fatalf("with XCOMPOSEFILE: got %q", got)
	}

	writeComposeFile(t, filepath.Join(root, "Chosen"), "\x00<\x00a")
	if _, err := LoadComposeTable("en_US.UTF-8"); err == nil {
		t.Fatal("the first file found failed to read, and another was read in its place")
	}
}

// The locale's Compose file is the one compose.dir names for the locale after
// locale.alias, C's being en_US.UTF-8's, as is that of a locale compose.dir
// does not list; a path compose.dir gives whole is taken as it is.
func TestTheLocalesComposeFileFollowsLocaleAliasAndComposeDir(t *testing.T) {
	root := unsetComposeEnvironment(t)
	writeComposeFile(t, filepath.Join(root, "locale", "en_US.UTF-8", "Compose"), composeLine("english"))
	writeComposeFile(t, filepath.Join(root, "locale", "de_DE.UTF-8", "Compose"), composeLine("german"))
	writeComposeFile(t, filepath.Join(root, "elsewhere", "Compose"), composeLine("elsewhere"))
	for locale, want := range map[string]string{
		"de_DE.UTF-8": "german",
		"de_DE":       "german",
		"C":           "english",
		"POSIX":       "english",
		"xx_XX.UTF-8": "elsewhere",
		"zz_ZZ.UTF-8": "english",
	} {
		if locale == "xx_XX.UTF-8" && !composeDirTakesWholePaths {
			continue
		}
		if got := loadComposeText(t, locale); got != want {
			t.Errorf("%s: got %q, want %q", locale, got, want)
		}
	}
}

// With no Compose file at all, there is no table.
func TestNoComposeFileIsAnError(t *testing.T) {
	unsetComposeEnvironment(t)
	if table, err := LoadComposeTable("en_US.UTF-8"); err == nil {
		t.Fatalf("read %v with no file", table)
	}
}

// An include expands %H to $HOME, %L to the locale's Compose file, %S to the
// folder of the locales and %% to %. One of %H with HOME unset is a line in
// error, which libxkbcommon leaves out and reads on.
func TestIncludesExpandHomeLocaleAndSystemFolder(t *testing.T) {
	root := unsetComposeEnvironment(t)
	t.Setenv("HOME", filepath.Join(root, "home"))
	writeComposeFile(t, filepath.Join(root, "locale", "de_DE.UTF-8", "Compose"), "<dead_acute> <e> : \"locale\"\n")
	writeComposeFile(t, filepath.Join(root, "home", "Mine"), "<Multi_key> <a> : \"home\"\n")
	writeComposeFile(t, filepath.Join(root, "locale", "Shared%"), "<Multi_key> <b> : \"system\"\n")
	table, err := ParseComposeTable([]byte(
		"include \"%L\"\ninclude \"%H/Mine\"  # a comment\ninclude \"%S/Shared%%\"\n"), "de_DE")
	if err != nil {
		t.Fatal(err)
	}
	for _, check := range []struct {
		keysyms []Keysym
		want    string
	}{
		{[]Keysym{testKeysymDeadAcute, testKeysymE}, "locale"},
		{[]Keysym{testKeysymMultiKey, testKeysymA}, "home"},
		{[]Keysym{testKeysymMultiKey, testKeysymB}, "system"},
	} {
		if got := composeText(table, check.keysyms...); got != check.want {
			t.Errorf("%#x: got %q, want %q", check.keysyms, got, check.want)
		}
	}

	os.Unsetenv("HOME")
	table, err = ParseComposeTable([]byte("include \"%H/Mine\"\n"+composeLine("after")), "de_DE")
	if err != nil {
		t.Fatalf("%%H with HOME unset failed the table: %v", err)
	}
	if got := composeText(table, testKeysymMultiKey, testKeysymA); got != "after" {
		t.Errorf("after an include of %%H with HOME unset: got %q, want the next line's", got)
	}
}
