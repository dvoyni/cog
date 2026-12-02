package render

import (
	"fmt"
	"strconv"
	"strings"
)

// inspectionText is the text Inspection.String writes, a line at a time, in
// sections set off by blank lines: a line equal to the one before it in its
// section is not written again but counted, and written once with its count
// after it, as "draw vertex count 3 ×4".
type inspectionText struct {
	text strings.Builder
	// line is the last line given, not yet written, and count how many
	// times in a row it was given, zero before the first.
	line  string
	count int
	// sectionBegun says a section was begun and its first line is yet to
	// come, after the blank line that sets it off.
	sectionBegun bool
}

// writeLine gives text the line format and arguments make, as fmt.Sprintf
// does.
func (t *inspectionText) writeLine(format string, arguments ...any) {
	line := fmt.Sprintf(format, arguments...)
	if t.count > 0 && line == t.line && !t.sectionBegun {
		t.count++
		return
	}
	t.writeCounted()
	if t.sectionBegun {
		t.text.WriteByte('\n')
		t.sectionBegun = false
	}
	t.line = line
	t.count = 1
}

// beginSection begins a section, set off from the line before it by a blank
// line, written with its first line, so a section left empty writes none.
func (t *inspectionText) beginSection() {
	t.sectionBegun = true
}

// finish answers the text, its last line written.
func (t *inspectionText) finish() string {
	t.writeCounted()
	return t.text.String()
}

// writeCounted writes the line given last, its count after it when it was
// given more than once in a row.
func (t *inspectionText) writeCounted() {
	if t.count == 0 {
		return
	}
	t.text.WriteString(t.line)
	if t.count > 1 {
		fmt.Fprintf(&t.text, " ×%d", t.count)
	}
	t.text.WriteByte('\n')
	t.count = 0
}

// describeEnum answers names[value], the name of value of an enum, or
// value's number where names has none for it.
func describeEnum[T ~uint8 | ~uint32](names []string, value T) string {
	if uint64(value) < uint64(len(names)) && names[value] != "" {
		return names[value]
	}
	return strconv.FormatUint(uint64(value), 10)
}
