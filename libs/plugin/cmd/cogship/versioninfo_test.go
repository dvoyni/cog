package main

import (
	"encoding/binary"
	"fmt"
	"strings"
	"testing"
	"unicode/utf16"
)

func TestTheVersionResourceHoldsTheVersionAsGivenAndTheNumbersItBeginsWith(t *testing.T) {
	// The fixed part's signature and structure version, and its flags'
	// mask, flags, system, kind, subtype and date, little-endian.
	const fixedStart = "bd04effe" + "00000100"
	const fixedEnd = "3f000000" + "00000000" + "04000400" + "01000000" + "00000000" + "00000000" + "00000000"
	for _, test := range []struct {
		version string
		numbers string // a version's two words, little-endian, the file's and then the product's
	}{
		{"1.2.3", "02000100" + "00000300"},
		{"1.2.3-beta", "02000100" + "00000300"},
		{"10.20.30.40.50", "14000a00" + "28001e00"},
		{"65535.0.1", "0000ffff" + "00000100"},
		{"v2", "00000000" + "00000000"},
		{"Ünïcode 1", "00000000" + "00000000"},
	} {
		t.Run(test.version, func(t *testing.T) {
			encoded, err := makeVersionInfo(test.version)
			if err != nil {
				t.Fatal(err)
			}
			got := describeVersionInfoNode(t, encoded)
			fixed := fixedStart + test.numbers + test.numbers + fixedEnd
			want := fmt.Sprintf("VS_VERSION_INFO binary %s {StringFileInfo text \"\" {040904B0 text \"\" {FileVersion text %q {} ProductVersion text %q {} } } VarFileInfo text \"\" {Translation binary 0904b004 {} } }",
				fixed, test.version, test.version)
			if got != want {
				t.Errorf("the version resource is\n%s\nwant\n%s", got, want)
			}
		})
	}
}

func TestAVersionNumberOver65535FailsNamingIt(t *testing.T) {
	_, err := makeVersionInfo("1.70000.2")
	if err == nil || !strings.Contains(err.Error(), "70000") {
		t.Errorf("answered %v, want an error naming 70000", err)
	}
}

// describeVersionInfoNode answers the block of a version resource encoded
// begins with, written as its key, whether its value is text or binary, its
// value and each block it holds, after checking that its lengths are its
// own and its value and blocks each start on four bytes.
func describeVersionInfoNode(t *testing.T, encoded []byte) string {
	t.Helper()
	if len(encoded) < 6 {
		t.Fatalf("a block of %d bytes, no block's header", len(encoded))
	}
	length := int(binary.LittleEndian.Uint16(encoded))
	valueLength := int(binary.LittleEndian.Uint16(encoded[2:]))
	isText := binary.LittleEndian.Uint16(encoded[4:])
	if length > len(encoded) {
		t.Fatalf("a block giving %d bytes, of %d left", length, len(encoded))
	}
	block := encoded[:length]
	var key []uint16
	offset := 6
	for ; ; offset += 2 {
		character := binary.LittleEndian.Uint16(block[offset:])
		if character == 0 {
			break
		}
		key = append(key, character)
	}
	offset = (offset + 2 + 3) &^ 3
	description := string(utf16.Decode(key))
	switch isText {
	case 0:
		description += fmt.Sprintf(" binary %x", block[offset:offset+valueLength])
		offset += valueLength
	case 1:
		var text []uint16
		for index := range valueLength {
			text = append(text, binary.LittleEndian.Uint16(block[offset+2*index:]))
		}
		if valueLength > 0 {
			if text[valueLength-1] != 0 {
				t.Errorf("%s's text %q ends in no zero", description, utf16.Decode(text))
			}
			text = text[:valueLength-1]
		}
		description += fmt.Sprintf(" text %q", string(utf16.Decode(text)))
		offset += 2 * valueLength
	default:
		t.Fatalf("%s's type is %d, neither text nor binary", description, isText)
	}
	description += " {"
	for offset = (offset + 3) &^ 3; offset < length; offset = (offset + 3) &^ 3 {
		description += describeVersionInfoNode(t, block[offset:]) + " "
		offset += int(binary.LittleEndian.Uint16(block[offset:]))
	}
	return description + "}"
}
