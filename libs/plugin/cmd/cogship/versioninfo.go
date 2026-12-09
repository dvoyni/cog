package main

import (
	"encoding/binary"
	"fmt"
	"regexp"
	"strconv"
	"unicode/utf16"
)

// The values of a Windows executable's version resource, a VS_VERSIONINFO,
// that cogship writes the same for every game: the fixed part's signature
// and structure version, the flags it defines, its system, Windows NT's, and
// its kind, an application; and the code page its strings are in, Unicode,
// as its translation gives it beside their language, and its string table's
// key, their language and code page.
const (
	versionInfoSignature        = 0xFEEF04BD
	versionInfoStructureVersion = 0x00010000
	versionInfoFlagsMask        = 0x3F
	versionInfoSystem           = 0x00040004
	versionInfoApplication      = 1
	versionInfoCodePage         = 1200
	versionInfoStringTableKey   = "040904B0"
)

// versionNumbersPattern matches the dot-separated numbers a version begins
// with, up to four, each its own group, and matches an empty start where it
// begins with none.
var versionNumbersPattern = regexp.MustCompile(`^(?:([0-9]+)(?:\.([0-9]+))?(?:\.([0-9]+))?(?:\.([0-9]+))?)?`)

// versionInfoNode is a block of a version resource: its key, its value,
// UTF-16 ended by a zero where it is text, and the blocks it holds.
type versionInfoNode struct {
	key      string
	value    []byte
	isText   bool
	children []versionInfoNode
}

// makeVersionInfo answers a Windows executable's version resource for
// version: its FileVersion and ProductVersion strings version as it is
// given, and its fixed file and product versions the numbers it begins
// with, up to four, the rest 0, so that 1.2.3-beta gives 1.2.3.0, or an
// error naming a number over 65535, which none of the four holds.
func makeVersionInfo(version string) ([]byte, error) {
	var numbers [4]uint16
	for index, number := range versionNumbersPattern.FindStringSubmatch(version)[1:] {
		if number == "" {
			continue
		}
		parsed, err := strconv.ParseUint(number, 10, 16)
		if err != nil {
			return nil, fmt.Errorf("cogship: -version %q has %s, over 65535, the most each of a Windows version's four numbers holds", version, number)
		}
		numbers[index] = uint16(parsed)
	}
	mostSignificant := uint32(numbers[0])<<16 | uint32(numbers[1])
	leastSignificant := uint32(numbers[2])<<16 | uint32(numbers[3])
	fixedInfo, err := binary.Append(nil, binary.LittleEndian, []uint32{
		versionInfoSignature, versionInfoStructureVersion,
		mostSignificant, leastSignificant, // the file's version
		mostSignificant, leastSignificant, // the product's version
		versionInfoFlagsMask, 0, versionInfoSystem, versionInfoApplication,
		0, 0, 0, // its subtype and date
	})
	if err != nil {
		return nil, fmt.Errorf("cogship: %w", err)
	}
	translation := binary.LittleEndian.AppendUint16(binary.LittleEndian.AppendUint16(nil, usEnglishLanguage), versionInfoCodePage)
	return encodeVersionInfoNode(versionInfoNode{key: "VS_VERSION_INFO", value: fixedInfo, children: []versionInfoNode{
		{key: "StringFileInfo", isText: true, children: []versionInfoNode{
			{key: versionInfoStringTableKey, isText: true, children: []versionInfoNode{
				{key: "FileVersion", value: appendUTF16(nil, version), isText: true},
				{key: "ProductVersion", value: appendUTF16(nil, version), isText: true},
			}},
		}},
		{key: "VarFileInfo", isText: true, children: []versionInfoNode{
			{key: "Translation", value: translation},
		}},
	}}), nil
}

// encodeVersionInfoNode answers node as a version resource writes a block:
// its length, its value's length, in characters for text and in bytes
// otherwise, whether its value is text, and its key, then its value and
// each block it holds, each starting on four bytes.
func encodeVersionInfoNode(node versionInfoNode) []byte {
	encoded := appendUTF16(make([]byte, 6), node.key)
	encoded = append(padTo(encoded, 4), node.value...)
	for _, child := range node.children {
		encoded = append(padTo(encoded, 4), encodeVersionInfoNode(child)...)
	}
	valueLength := len(node.value)
	isText := uint16(0)
	if node.isText {
		valueLength /= 2
		isText = 1
	}
	binary.LittleEndian.PutUint16(encoded, uint16(len(encoded)))
	binary.LittleEndian.PutUint16(encoded[2:], uint16(valueLength))
	binary.LittleEndian.PutUint16(encoded[4:], isText)
	return encoded
}

// appendUTF16 answers encoded with text added as little-endian UTF-16 ended
// by a zero.
func appendUTF16(encoded []byte, text string) []byte {
	for _, character := range append(utf16.Encode([]rune(text)), 0) {
		encoded = binary.LittleEndian.AppendUint16(encoded, character)
	}
	return encoded
}
