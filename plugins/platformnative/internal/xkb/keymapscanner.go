package xkb

import (
	"fmt"
	"strconv"
	"strings"
)

// keymapTokenKind is what a keymapToken is.
type keymapTokenKind uint8

const (
	// tokenEnd ends the text.
	tokenEnd keymapTokenKind = iota
	// tokenIdent is an identifier, keywords included: its text.
	tokenIdent
	// tokenNumber is an integer, hexadecimal or decimal, or a float, of which
	// only the integer part is kept: its value.
	tokenNumber
	// tokenString is a string, its escapes applied: its text.
	tokenString
	// tokenKeyName is a key's name between < and >: its text, without them.
	tokenKeyName
	// tokenPunct is a punctuation mark: its text.
	tokenPunct
)

// keymapToken is a token of a keymap's text.
type keymapToken struct {
	// text is a substring of the keymap's text, but for a string with escapes.
	text  string
	value int64
	line  int32
	kind  keymapTokenKind
	// digit is whether a tokenNumber is a single decimal digit, which as a
	// keysym names the digit's character.
	digit bool
}

// leftToRightMark and rightToLeftMark are U+200E and U+200F, which the
// scanner skips as white space, as marks a keymap's author may put to set the
// text's direction.
const (
	leftToRightMark = "‎"
	rightToLeftMark = "‏"
)

// scanKeymap splits text into tokens, as libxkbcommon's scanner does: comments
// start with // or #, and text after a NUL byte is ignored, since a
// compositor's keymap may end with one.
func scanKeymap(keymap []byte) ([]keymapToken, error) {
	text := string(keymap)
	if end := strings.IndexByte(text, 0); end >= 0 {
		text = text[:end]
	}
	// A dump holds about one token in four bytes.
	tokens := make([]keymapToken, 0, len(text)/4)
	line := int32(1)
	for i := 0; ; {
		for i < len(text) && isSpace(text[i]) {
			if text[i] == '\n' {
				line++
			}
			i++
		}
		if i == len(text) {
			return append(tokens, keymapToken{kind: tokenEnd, line: line}), nil
		}
		switch c := text[i]; {
		case c == '#' || strings.HasPrefix(text[i:], "//"):
			if end := strings.IndexByte(text[i:], '\n'); end >= 0 {
				i += end
			} else {
				i = len(text)
			}
		case c == '"':
			s, n, err := scanKeymapString(text[i:])
			if err != nil {
				return nil, fmt.Errorf("line %d: %w", line, err)
			}
			tokens = append(tokens, keymapToken{kind: tokenString, text: s, line: line})
			i += n
		case c == '<':
			end := i + 1
			for end < len(text) && text[end] > ' ' && text[end] < 0x7f && text[end] != '>' {
				end++
			}
			if end == len(text) || text[end] != '>' {
				return nil, fmt.Errorf("line %d: unterminated key name", line)
			}
			tokens = append(tokens, keymapToken{kind: tokenKeyName, text: text[i+1 : end], line: line})
			i = end + 1
		case isKeymapPunct(c):
			tokens = append(tokens, keymapToken{kind: tokenPunct, text: text[i : i+1], line: line})
			i++
		case isAlpha(c) || c == '_':
			end := i + 1
			for end < len(text) && (isAlpha(text[end]) || isDigit(text[end]) || text[end] == '_') {
				end++
			}
			tokens = append(tokens, keymapToken{kind: tokenIdent, text: text[i:end], line: line})
			i = end
		case isDigit(c):
			token, n, err := scanKeymapNumber(text[i:])
			if err != nil {
				return nil, fmt.Errorf("line %d: %w", line, err)
			}
			token.line = line
			tokens = append(tokens, token)
			i += n
		case strings.HasPrefix(text[i:], leftToRightMark), strings.HasPrefix(text[i:], rightToLeftMark):
			i += len(leftToRightMark)
		default:
			return nil, fmt.Errorf("line %d: unexpected %q", line, c)
		}
	}
}

// isKeymapPunct answers whether c is a punctuation mark of the keymap's text.
func isKeymapPunct(c byte) bool {
	switch c {
	case ';', '{', '}', '=', '[', ']', '(', ')', '.', ',', '+', '-', '*', '/', '!', '~':
		return true
	}
	return false
}

// scanKeymapNumber scans the number text starts with, answering it and its
// length.
func scanKeymapNumber(text string) (keymapToken, int, error) {
	if len(text) > 2 && text[0] == '0' && text[1] == 'x' && isHexDigit(text[2]) {
		end := 2
		for end < len(text) && isHexDigit(text[end]) {
			end++
		}
		value, err := strconv.ParseInt(text[2:end], 16, 64)
		if err != nil {
			return keymapToken{}, 0, err
		}
		return keymapToken{kind: tokenNumber, value: value}, end, nil
	}
	end := 0
	for end < len(text) && isDigit(text[end]) {
		end++
	}
	value, err := strconv.ParseInt(text[:end], 10, 64)
	if err != nil {
		return keymapToken{}, 0, err
	}
	token := keymapToken{kind: tokenNumber, value: value, digit: end == 1}
	if end < len(text) && text[end] == '.' {
		end++
		for end < len(text) && isDigit(text[end]) {
			end++
		}
		token.digit = false
	}
	return token, end, nil
}

// scanKeymapString scans the string text starts with, its escapes applied,
// answering it and its length with the quotes. An escape it does not know
// leaves its backslash out, as libxkbcommon's scanner does.
func scanKeymapString(text string) (string, int, error) {
	end := 1
	for end < len(text) && text[end] != '"' && text[end] != '\n' && text[end] != '\\' {
		end++
	}
	if end < len(text) && text[end] == '"' {
		// No escape: the string is a substring, cloned so that a layout's name
		// keeps no keymap's text alive.
		return strings.Clone(text[1:end]), end + 1, nil
	}
	var b strings.Builder
	i := 1
	for i < len(text) && text[i] != '"' && text[i] != '\n' {
		if text[i] != '\\' || i+1 == len(text) {
			b.WriteByte(text[i])
			i++
			continue
		}
		i++
		if e, ok := keymapEscapes[text[i]]; ok {
			b.WriteByte(e)
			i++
			continue
		}
		value, n, ok := scanOctal(text[i:])
		if ok && value != 0 {
			b.WriteByte(value)
		}
		i += n
	}
	if i == len(text) || text[i] != '"' {
		return "", 0, fmt.Errorf("unterminated string")
	}
	return b.String(), i + 1, nil
}

// keymapEscapes are the characters of a string's escapes but the octal
// ones, by the letter after the backslash.
var keymapEscapes = map[byte]byte{
	'\\': '\\', '"': '"', 'n': '\n', 't': '\t', 'r': '\r', 'b': '\b', 'f': '\f', 'v': '\v', 'e': 0x1b,
}
