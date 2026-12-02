package capability

import "encoding"

// TextValued is implemented by a type of a request or response that crosses
// to the agent as a string, whatever its Go kind: a named integer that marshals
// as a name, say. The broker renders it as a string of the values it accepts,
// so a mistyped value is refused before the capability is called; without it,
// the schema would follow the Go kind and describe nothing the capability
// accepts. It is found wherever it is nested, in a field, a pointer, a slice,
// an array or a map's values.
//
// Saying which strings a type accepts is a fact about the type, not the
// protocol's vocabulary, so it is stated here, and the broker learns of it
// without knowing what the type means.
type TextValued interface {
	encoding.TextMarshaler
	encoding.TextUnmarshaler
	// TextValues answers the strings the type accepts, and otherPattern, when
	// not empty, a regular expression admitting strings outside them, for a
	// type that may hold a value the list does not name. It is called through
	// a pointer to a new zero value.
	TextValues() (values []string, otherPattern string)
}
