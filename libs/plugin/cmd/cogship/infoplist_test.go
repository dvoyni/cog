package main

import (
	"strings"
	"testing"
)

func TestTheInfoPlistHoldsEachKeyFromItsOptionsThenEachEntryGiven(t *testing.T) {
	written, err := makeInfoPlist(infoPlistOptions{
		executable:    "Game & Co",
		identifier:    "com.example.gameandco",
		displayName:   "Game & Co: Deluxe",
		version:       "1.2 <beta>",
		buildVersion:  29945543,
		category:      "puzzle-games",
		minimumSystem: "14.2.1",
		entries: []plistEntry{
			{key: "NSHumanReadableCopyright", value: "© You & Me"},
			{key: "LSArchitecturePriority", value: "<array><string>arm64</string></array>"},
			{key: "Spaced", value: " <true/>"},
		},
	})
	if err != nil {
		t.Fatal(err)
	}
	want := `<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
	<key>CFBundleExecutable</key>
	<string>Game &amp; Co</string>
	<key>CFBundleIdentifier</key>
	<string>com.example.gameandco</string>
	<key>CFBundleName</key>
	<string>Game &amp; Co: Deluxe</string>
	<key>CFBundleDisplayName</key>
	<string>Game &amp; Co: Deluxe</string>
	<key>CFBundlePackageType</key>
	<string>APPL</string>
	<key>CFBundleShortVersionString</key>
	<string>1.2 &lt;beta&gt;</string>
	<key>CFBundleVersion</key>
	<string>29945543</string>
	<key>CFBundleInfoDictionaryVersion</key>
	<string>6.0</string>
	<key>CFBundleIconFile</key>
	<string>AppIcon</string>
	<key>LSApplicationCategoryType</key>
	<string>public.app-category.puzzle-games</string>
	<key>LSMinimumSystemVersion</key>
	<string>14.2.1</string>
	<key>NSHighResolutionCapable</key>
	<true/>
	<key>NSHumanReadableCopyright</key>
	<string>© You &amp; Me</string>
	<key>LSArchitecturePriority</key>
	<array><string>arm64</string></array>
	<key>Spaced</key>
	<string> &lt;true/&gt;</string>
</dict>
</plist>
`
	if string(written) != want {
		t.Errorf("Info.plist holds\n%s\nwant\n%s", written, want)
	}
}

func TestWithoutAVersionCategoryOrMinimumTheInfoPlistHasNoShortVersionAndTheDefaults(t *testing.T) {
	written, err := makeInfoPlist(infoPlistOptions{executable: "Game", identifier: "com.example.game", displayName: "Game", buildVersion: 1})
	if err != nil {
		t.Fatal(err)
	}
	for _, want := range []string{
		"<key>LSApplicationCategoryType</key>\n\t<string>public.app-category.games</string>",
		"<key>LSMinimumSystemVersion</key>\n\t<string>13.0</string>",
		"<key>CFBundleVersion</key>\n\t<string>1</string>",
	} {
		if !strings.Contains(string(written), want) {
			t.Errorf("Info.plist holds\n%s\nwant it to hold %s", written, want)
		}
	}
	if strings.Contains(string(written), "CFBundleShortVersionString") {
		t.Errorf("Info.plist holds\n%s\nwant no CFBundleShortVersionString", written)
	}
}

func TestAMinimumOfMajorMinorOrPatchFrom13IsTaken(t *testing.T) {
	for _, version := range []string{"13.0", "13.4.1", "26.0", "013.0"} {
		if err := checkMacOSVersion(version); err != nil {
			t.Errorf("%s answered %v, want it taken", version, err)
		}
	}
}

func TestAnInfoPlistOfABadCategoryMinimumOrEntryFailsNamingIt(t *testing.T) {
	for _, test := range []struct {
		name      string
		options   infoPlistOptions
		wantNamed []string
	}{
		{"an Android category", infoPlistOptions{category: "game"}, []string{`-category "game"`, "puzzle-games"}},
		{"a minimum of no minor version", infoPlistOptions{minimumSystem: "14"}, []string{`-macos-min "14"`}},
		{"a minimum of four parts", infoPlistOptions{minimumSystem: "14.1.2.3"}, []string{`"14.1.2.3"`}},
		{"a minimum of no number", infoPlistOptions{minimumSystem: "Sonoma"}, []string{`"Sonoma"`}},
		{"a minimum below 13", infoPlistOptions{minimumSystem: "12.7"}, []string{"-macos-min 12.7", "13.0"}},
		{"an entry of no key", infoPlistOptions{entries: []plistEntry{{value: "value"}}}, []string{`"=value"`, "no key"}},
		{"a key twice", infoPlistOptions{entries: []plistEntry{{key: "Key", value: "a"}, {key: "Key", value: "b"}}}, []string{"Key twice"}},
		{"a key a flag sets", infoPlistOptions{entries: []plistEntry{{key: "CFBundleShortVersionString", value: "1"}}}, []string{"CFBundleShortVersionString", "-version"}},
		{"a key cogship sets alone", infoPlistOptions{entries: []plistEntry{{key: "CFBundlePackageType", value: "APPL"}}}, []string{"CFBundlePackageType", "cogship writes"}},
		{"an element left open", infoPlistOptions{entries: []plistEntry{{key: "Key", value: "<array>"}}}, []string{"Key", "<array>"}},
		{"two elements", infoPlistOptions{entries: []plistEntry{{key: "Key", value: "<true/><false/>"}}}, []string{"Key", "2 elements"}},
		{"text after the element", infoPlistOptions{entries: []plistEntry{{key: "Key", value: "<true/> yes"}}}, []string{"Key", `"yes"`}},
		{"a declaration", infoPlistOptions{entries: []plistEntry{{key: "Key", value: "<?xml version=\"1.0\"?><true/>"}}}, []string{"Key", "declaration"}},
	} {
		t.Run(test.name, func(t *testing.T) {
			test.options.executable, test.options.identifier, test.options.displayName = "Game", "com.example.game", "Game"
			_, err := makeInfoPlist(test.options)
			for _, named := range test.wantNamed {
				if err == nil || !strings.Contains(err.Error(), named) {
					t.Errorf("answered %v, want an error naming %s", err, named)
				}
			}
		})
	}
}
