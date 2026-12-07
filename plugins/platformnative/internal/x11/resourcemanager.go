package x11

import "bytes"

// ResourceInteger answers the integer the resource named name holds in
// database, the value of the root's RESOURCE_MANAGER property, a resource
// database's text, one "name:\tvalue" a line, as xrdb writes it: the
// digits its value starts with, as Xft.dpi's, and false where the database
// holds no such resource or its value starts with none.
func ResourceInteger(database []byte, name string) (int, bool) {
	text, _ := ResourceText(database, name)
	value := 0
	digits := 0
	for ; digits < len(text) && text[digits] >= '0' && text[digits] <= '9'; digits++ {
		value = value*10 + int(text[digits]-'0')
	}
	return value, digits > 0
}

// ResourceText answers the text the resource named name holds in database,
// as ResourceInteger reads it, with no space around it, as Xcursor.theme's,
// and false where the database holds no such resource. The text aliases
// database.
func ResourceText(database []byte, name string) ([]byte, bool) {
	for line := range bytes.Lines(database) {
		line = bytes.TrimLeft(line, " \t")
		rest, found := bytes.CutPrefix(line, []byte(name))
		if !found {
			continue
		}
		rest, found = bytes.CutPrefix(bytes.TrimLeft(rest, " \t"), []byte(":"))
		if !found {
			continue
		}
		return bytes.TrimSpace(rest), true
	}
	return nil, false
}
