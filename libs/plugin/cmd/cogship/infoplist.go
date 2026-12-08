package main

import (
	"encoding/xml"
	"fmt"
	"os"
	"strings"
)

// infoPlistFormat is the minimal Info.plist of an .app, which macOS opens it
// by: %[1]s is the app's name, XML-escaped, which names its executable too,
// and %[2]s its identifier.
const infoPlistFormat = `<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
	<key>CFBundleExecutable</key>
	<string>%[1]s</string>
	<key>CFBundleIdentifier</key>
	<string>%[2]s</string>
	<key>CFBundleName</key>
	<string>%[1]s</string>
	<key>CFBundlePackageType</key>
	<string>APPL</string>
	<key>CFBundleInfoDictionaryVersion</key>
	<string>6.0</string>
	<key>NSHighResolutionCapable</key>
	<true/>
</dict>
</plist>
`

// writeInfoPlist writes file, the Info.plist of the .app named appName, whose
// executable is named appName too, identified by identifier, whose letters,
// digits and dots need no escaping.
func writeInfoPlist(file, appName, identifier string) error {
	return os.WriteFile(file, fmt.Appendf(nil, infoPlistFormat, escapeXML(appName), identifier), 0o644)
}

// escapeXML answers text escaped as XML's text or an attribute's value.
func escapeXML(text string) string {
	var escaped strings.Builder
	xml.EscapeText(&escaped, []byte(text)) // a strings.Builder fails no write
	return escaped.String()
}
