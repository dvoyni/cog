package xkb

import (
	"bytes"
	"fmt"
	"os"
	"unicode/utf8"
)

// The limits of libxkbcommon's Compose reader, src/compose/constants.h and
// table.h at 1.13.2, which the reader keeps so that it reads what libxkbcommon
// reads.
const (
	// composeMaxSequence is the most keysyms a sequence may have.
	composeMaxSequence = 10
	// composeMaxIncludeDepth is how deep includes may nest.
	composeMaxIncludeDepth = 5
	// composeMaxText is the longest text a sequence may compose, in bytes.
	composeMaxText = 255
	// composeMaxToken is the longest token, in bytes: the scanner's buffer of
	// 1,024 bytes keeps at most 1,023, and a token takes the last for its NUL.
	composeMaxToken = 1022
	// composeMaxNodes is the most nodes a table may have; lines past it are
	// left out.
	composeMaxNodes = 1 << 23
	// composeMaxErrors is how many lines in error a file may have before it
	// fails as a whole.
	composeMaxErrors = 10
)

// composeToken is a token of a Compose file, src/compose/parser.c's enum
// rules_token.
type composeToken uint8

const (
	composeEndOfFile composeToken = iota
	composeEndOfLine
	composeInclude
	composeIncludeString
	composeLeftKeysym
	composeColon
	composeBang
	composeTilde
	composeString
	composeIdentifier
	composeError
)

// composeOutcome is what became of a line.
type composeOutcome uint8

const (
	// composeAdded: the line was read, its sequence added where it had one.
	composeAdded composeOutcome = iota
	// composeSkipped: the line was left out, as libxkbcommon does with a
	// warning.
	composeSkipped
	// composeFailed: the line was left out as an error, which counts towards
	// composeMaxErrors.
	composeFailed
)

// composeProduction is a line's sequence and what it composes.
type composeProduction struct {
	sequence [composeMaxSequence]uint32
	length   int
	// keysym is the keysym the line composes, 0 where it gives none.
	keysym     uint32
	text       [composeMaxText]byte
	textLength int
	hasText    bool
}

// composeScanner reads one Compose file, src/scanner-utils.h's struct scanner.
type composeScanner struct {
	source []byte
	pos    int
	name   string
	// token holds the last string, keysym name, identifier or include path
	// read, its escapes and expansions applied.
	token []byte
}

// composeReader builds a table from a Compose file and the files it includes.
type composeReader struct {
	nodes []composeNode
	text  []byte
	// locale is the table's locale, locale.alias applied, which %L names the
	// Compose file of.
	locale string
}

// ParseComposeTable reads a Compose table from the contents of a Compose file,
// as libxkbcommon's xkb_compose_table_new_from_buffer does. The locale, read
// through locale.alias, is the one an include of %L names the Compose file
// of. A file read relative to the working directory is how libxkbcommon reads
// an include too.
func ParseComposeTable(source []byte, locale string) (*ComposeTable, error) {
	return parseComposeTable(source, "(input string)", composeResolveLocale(locale))
}

// parseComposeTable reads the file source, named name in errors, into a table
// for the locale, locale.alias already applied.
func parseComposeTable(source []byte, name, locale string) (*ComposeTable, error) {
	reader := composeReader{
		// nodes[0] stands for no sequence: a leaf with no text and no keysym.
		nodes:  []composeNode{{leaf: true}},
		locale: locale,
	}
	if err := reader.parse(source, name, 0); err != nil {
		return nil, err
	}
	return &ComposeTable{nodes: reader.nodes, text: string(reader.text)}, nil
}

// parse reads one file, include depth deep, src/compose/parser.c's parse.
func (r *composeReader) parse(source []byte, name string, depth int) error {
	s := &composeScanner{source: source, name: name}
	if !s.encodingIsSupported() {
		return s.errorf("not ASCII or UTF-8")
	}
	errors := 0
	for {
		token := s.lex()
		var outcome composeOutcome
		switch token {
		case composeEndOfLine:
			continue
		case composeEndOfFile:
			return nil
		case composeInclude:
			var err error
			outcome, token, err = r.include(s, depth)
			if err != nil {
				return err
			}
		default:
			outcome, token = r.production(s, token)
		}
		if outcome == composeAdded {
			continue
		}
		if outcome == composeFailed {
			errors++
			if errors > composeMaxErrors {
				return s.errorf("too many errors")
			}
		}
		for token != composeEndOfLine && token != composeEndOfFile {
			token = s.lex()
		}
	}
}

// include reads an include line after its keyword and the file it names,
// failing the whole table if that file cannot be read.
func (r *composeReader) include(s *composeScanner, depth int) (composeOutcome, composeToken, error) {
	token := s.lexIncludeString(r.locale)
	if token != composeIncludeString {
		return composeFailed, token, nil
	}
	path := string(s.token)
	if token = s.lex(); token != composeEndOfLine {
		return composeFailed, token, nil
	}
	if depth >= composeMaxIncludeDepth {
		return composeFailed, token, s.errorf("includes nest deeper than %d", composeMaxIncludeDepth)
	}
	source, err := os.ReadFile(path)
	if err != nil {
		return composeFailed, token, s.errorf("include: %v", err)
	}
	if err := r.parse(source, path, depth+1); err != nil {
		return composeFailed, token, err
	}
	return composeAdded, token, nil
}

// production reads a sequence line from its first token, and adds it.
func (r *composeReader) production(s *composeScanner, token composeToken) (composeOutcome, composeToken) {
	var production composeProduction
	// The left-hand side: events, each a keysym after modifiers, which
	// libxkbcommon reads and then ignores.
	const (
		event = iota
		modifiers
		keysym
	)
	state := event
leftHandSide:
	for {
		switch state {
		case event:
			switch {
			case token == composeColon:
				if production.length == 0 {
					return composeSkipped, token
				}
				break leftHandSide
			case token == composeIdentifier && string(s.token) == "None":
				token = s.lex()
				state = keysym
			case token == composeIdentifier, token == composeTilde:
				state = modifiers
			case token == composeBang:
				token = s.lex()
				state = modifiers
			default:
				state = keysym
			}
		case modifiers:
			if token != composeTilde && token != composeIdentifier {
				state = keysym
				continue
			}
			if token == composeTilde {
				if token = s.lex(); token != composeIdentifier {
					return composeFailed, token
				}
			}
			if !composeIsModifierName(string(s.token)) {
				return composeFailed, token
			}
			token = s.lex()
		case keysym:
			if token != composeLeftKeysym {
				return composeFailed, token
			}
			sym := composeKeysymFromName(string(s.token))
			if sym == 0 {
				return composeFailed, token
			}
			if production.length == composeMaxSequence {
				return composeSkipped, token
			}
			production.sequence[production.length] = sym
			production.length++
			token = s.lex()
			state = event
		}
	}

	// The right-hand side: a string, a keysym, or a string and then a keysym.
	for {
		switch token = s.lex(); token {
		case composeString:
			if production.hasText || len(s.token) > composeMaxText {
				return composeSkipped, token
			}
			production.textLength = copy(production.text[:], s.token)
			production.hasText = true
		case composeIdentifier:
			sym := composeKeysymFromName(string(s.token))
			if sym == 0 {
				return composeFailed, token
			}
			production.keysym = sym
			// libxkbcommon adds the line at its keysym, before reading what
			// follows, so whatever does is read as the start of a line.
			r.add(&production)
			return composeAdded, token
		case composeEndOfLine:
			// A keysym has added the line already, so it has only a string
			// or nothing.
			if !production.hasText {
				return composeSkipped, token
			}
			r.add(&production)
			return composeAdded, token
		default:
			return composeFailed, token
		}
	}
}

// composeIsModifierName reports whether name is a modifier a sequence's event
// may name, src/compose/parser.c's resolve_modifier.
func composeIsModifierName(name string) bool {
	switch name {
	case "Shift", "Ctrl", "Alt", "Meta", "Lock", "Caps":
		return true
	}
	return false
}

// add inserts a sequence into the tree, src/compose/parser.c's add_production:
// a later line overrides an earlier one with the same sequence, a sequence
// overrides one it begins with, and one that another begins with overrides
// that other.
func (r *composeReader) add(production *composeProduction) {
	if len(r.nodes)+production.length >= composeMaxNodes {
		return
	}
	// libxkbcommon keeps the text as a C string, so a NUL ends it.
	text := production.text[:production.textLength]
	if end := bytes.IndexByte(text, 0); end >= 0 {
		text = text[:end]
	}
	var current uint32
	if len(r.nodes) > 1 {
		current = 1
	}
	var parent *uint32
	position := 0
	for {
		sym := production.sequence[position]
		last := position+1 == production.length
		if current == 0 {
			current = uint32(len(r.nodes))
			if parent != nil {
				*parent = current
				parent = nil
			}
			r.nodes = append(r.nodes, composeNode{keysym: sym})
		}
		node := &r.nodes[current]
		switch {
		case sym < node.keysym:
			parent, current = &node.lokid, node.lokid
		case sym > node.keysym:
			parent, current = &node.hikid, node.hikid
		case !last:
			if node.leaf {
				*node = composeNode{keysym: node.keysym, lokid: node.lokid, hikid: node.hikid}
			}
			position++
			parent, current = &node.eqkid, node.eqkid
		default:
			if node.leaf {
				sameText := node.hasText == production.hasText &&
					(!node.hasText || bytes.Equal(r.text[node.textStart:node.textEnd], text))
				sameKeysym := node.result == production.keysym
				if sameText && sameKeysym {
					return
				}
			}
			*node = composeNode{keysym: node.keysym, lokid: node.lokid, hikid: node.hikid, leaf: true}
			if production.hasText {
				node.textStart = uint32(len(r.text))
				r.text = append(r.text, text...)
				node.textEnd = uint32(len(r.text))
				node.hasText = true
			}
			node.result = production.keysym
			return
		}
	}
}

// errorf makes an error at the scanner's line.
func (s *composeScanner) errorf(format string, args ...any) error {
	line := 1 + bytes.Count(s.source[:s.pos], []byte{'\n'})
	return fmt.Errorf("xkb: Compose file %s:%d: %s", s.name, line, fmt.Sprintf(format, args...))
}

// encodingIsSupported skips a UTF-8 byte order mark, and refuses a file whose
// first bytes are not ASCII, src/scanner-utils.h's
// scanner_check_supported_char_encoding.
func (s *composeScanner) encodingIsSupported() bool {
	if bytes.HasPrefix(s.source, []byte("\xef\xbb\xbf")) {
		s.pos = 3
		return true
	}
	if len(s.source) < 2 {
		return true
	}
	return s.source[0] != 0 && s.source[1] != 0 && s.source[0] < 0x80
}

func (s *composeScanner) peek() byte {
	if s.pos >= len(s.source) {
		return 0
	}
	return s.source[s.pos]
}

func (s *composeScanner) atEnd() bool { return s.pos >= len(s.source) }

func (s *composeScanner) atEndOfLine() bool { return s.peek() == '\n' }

func (s *composeScanner) next() byte {
	if s.atEnd() {
		return 0
	}
	s.pos++
	return s.source[s.pos-1]
}

func (s *composeScanner) take(c byte) bool {
	if s.peek() != c {
		return false
	}
	s.pos++
	return true
}

func (s *composeScanner) skipToEndOfLine() {
	if end := bytes.IndexByte(s.source[s.pos:], '\n'); end >= 0 {
		s.pos += end
	} else {
		s.pos = len(s.source)
	}
}

// composeIsSpace is C's isspace in the C locale, src/utils.h's is_space.
func composeIsSpace(c byte) bool { return c == ' ' || (c >= '\t' && c <= '\r') }

func composeIsAlpha(c byte) bool { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') }

func composeIsDigit(c byte) bool { return c >= '0' && c <= '9' }

func composeIsHexDigit(c byte) bool {
	return composeIsDigit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F')
}

// lex reads the next token, src/compose/parser.c's lex.
func (s *composeScanner) lex() composeToken {
	for {
		for composeIsSpace(s.peek()) {
			if s.next() == '\n' {
				return composeEndOfLine
			}
		}
		if !s.take('#') {
			break
		}
		s.skipToEndOfLine()
	}
	if s.atEnd() {
		return composeEndOfFile
	}
	s.token = s.token[:0]

	if s.take('<') {
		for s.peek() != '>' && !s.atEndOfLine() && !s.atEnd() {
			s.token = append(s.token, s.next())
		}
		if !s.take('>') || len(s.token) > composeMaxToken {
			return composeError
		}
		return composeLeftKeysym
	}
	switch {
	case s.take(':'):
		return composeColon
	case s.take('!'):
		return composeBang
	case s.take('~'):
		return composeTilde
	case s.take('"'):
		return s.lexString()
	}
	if c := s.peek(); composeIsAlpha(c) || c == '_' {
		for c := s.peek(); composeIsAlpha(c) || composeIsDigit(c) || c == '_'; c = s.peek() {
			s.token = append(s.token, s.next())
		}
		if len(s.token) > composeMaxToken {
			return composeError
		}
		if string(s.token) == "include" {
			return composeInclude
		}
		return composeIdentifier
	}
	s.skipToEndOfLine()
	return composeError
}

// lexString reads a string after its opening quote, its escapes applied as
// libxkbcommon applies them: \\, \", \x and one or two hex digits, and a
// backslash and one to three octal digits, an escape of NUL or one out of
// range dropped, and an unknown escape's backslash dropped alone.
func (s *composeScanner) lexString() composeToken {
	for !s.atEnd() && !s.atEndOfLine() && s.peek() != '"' {
		if !s.take('\\') {
			s.token = append(s.token, s.next())
			continue
		}
		switch {
		case s.take('\\'):
			s.token = append(s.token, '\\')
		case s.take('"'):
			s.token = append(s.token, '"')
		case s.take('x'), s.take('X'):
			if value, ok := s.hexEscape(); ok && value != 0 {
				s.token = append(s.token, value)
			}
		default:
			// With no octal digit, the escape is unknown: its backslash is
			// dropped and the character after it read as any other.
			if value, ok := s.octalEscape(); ok && value != 0 {
				s.token = append(s.token, value)
			}
		}
	}
	if !s.take('"') || len(s.token) > composeMaxToken || !utf8.Valid(s.token) {
		return composeError
	}
	return composeString
}

// hexEscape reads one or two hex digits, src/scanner-utils.h's scanner_hex.
func (s *composeScanner) hexEscape() (byte, bool) {
	var value byte
	digits := 0
	for ; digits < 2 && composeIsHexDigit(s.peek()); digits++ {
		c := s.next()
		switch {
		case composeIsDigit(c):
			value = value*16 + c - '0'
		case c >= 'a':
			value = value*16 + c - 'a' + 10
		default:
			value = value*16 + c - 'A' + 10
		}
	}
	return value, digits > 0
}

// octalEscape reads up to three octal digits, src/scanner-utils.h's
// scanner_oct: a fourth digit, or a third that takes the value past a byte, is
// read and makes the escape invalid.
func (s *composeScanner) octalEscape() (byte, bool) {
	var value byte
	digits := 0
	for ; digits < 4 && s.peek() >= '0' && s.peek() <= '7'; digits++ {
		if value >= 040 {
			s.next()
			return value, false
		}
		value = value*8 + s.next() - '0'
	}
	return value, digits > 0
}

// lexIncludeString reads the path after include, its expansions applied: %%
// for %, %H for $HOME, %L for the locale's Compose file and %S for the folder
// of the locales' Compose files, src/compose/parser.c's lex_include_string.
func (s *composeScanner) lexIncludeString(locale string) composeToken {
	for composeIsSpace(s.peek()) {
		if s.next() == '\n' {
			return composeEndOfLine
		}
	}
	s.token = s.token[:0]
	if !s.take('"') {
		return composeError
	}
	for !s.atEnd() && !s.atEndOfLine() && s.peek() != '"' {
		if !s.take('%') {
			s.token = append(s.token, s.next())
			continue
		}
		switch {
		case s.take('%'):
			s.token = append(s.token, '%')
		case s.take('H'):
			home, ok := os.LookupEnv("HOME")
			if !ok {
				return composeError
			}
			s.token = append(s.token, home...)
		case s.take('L'):
			path, ok := composeLocaleFilePath(locale)
			if !ok {
				return composeError
			}
			s.token = append(s.token, path...)
		case s.take('S'):
			s.token = append(s.token, composeLocaleDirectory()...)
		default:
			return composeError
		}
	}
	if !s.take('"') || len(s.token) > composeMaxToken {
		return composeError
	}
	return composeIncludeString
}
