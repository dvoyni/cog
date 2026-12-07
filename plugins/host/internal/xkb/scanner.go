package xkb

// The character classes and escapes the keymap and Compose scanners share,
// as libxkbcommon's src/utils.h and src/scanner-utils.h have them.

// isSpace is C's isspace in the C locale, src/utils.h's is_space.
func isSpace(c byte) bool { return c == ' ' || (c >= '\t' && c <= '\r') }

// isAlpha is C's isalpha in the C locale.
func isAlpha(c byte) bool { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') }

// isDigit is C's isdigit.
func isDigit(c byte) bool { return c >= '0' && c <= '9' }

// isHexDigit is C's isxdigit.
func isHexDigit(c byte) bool {
	return isDigit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F')
}

// scanOctal reads the octal escape text starts with, up to four digits, as
// src/scanner-utils.h's scanner_oct: a digit that would take the value past a
// byte is read and makes the escape invalid. It answers the value, how many
// bytes it read, and whether the escape is valid.
func scanOctal[T ~string | ~[]byte](text T) (byte, int, bool) {
	var value byte
	n := 0
	for ; n < 4 && n < len(text) && text[n] >= '0' && text[n] <= '7'; n++ {
		if value >= 040 {
			return value, n + 1, false
		}
		value = value*8 + text[n] - '0'
	}
	return value, n, n > 0
}
