package main

import (
	"fmt"
	"math"
	"strconv"
	"strings"
	"unicode"
)

// spec is the part of webgpu.yml the generator reads, in the shape of
// webgpu-headers' schema.json: its constants, enums, bitflags, structs,
// callbacks, free functions and objects with their methods.
type spec struct {
	EnumPrefix uint16      `yaml:"enum_prefix"`
	Constants  []constant  `yaml:"constants"`
	Typedefs   []any       `yaml:"typedefs"`
	Enums      []enum      `yaml:"enums"`
	Bitflags   []bitflag   `yaml:"bitflags"`
	Structs    []structure `yaml:"structs"`
	Callbacks  []callback  `yaml:"callbacks"`
	Functions  []function  `yaml:"functions"`
	Objects    []object    `yaml:"objects"`
}

// base is what every named item of webgpu.yml has. Namespace and Extended are
// set only by the extensions' files, which the generator refuses.
type base struct {
	Name      string `yaml:"name"`
	Doc       string `yaml:"doc"`
	Namespace string `yaml:"namespace"`
	Extended  bool   `yaml:"extended"`
}

type constant struct {
	base  `yaml:",inline"`
	Value string `yaml:"value"`
}

type enum struct {
	base    `yaml:",inline"`
	Entries []*enumEntry `yaml:"entries"`
}

// enumEntry is one value of an enum; a nil entry is a value left unused.
type enumEntry struct {
	base  `yaml:",inline"`
	Value *uint16 `yaml:"value"`
}

type bitflag struct {
	base    `yaml:",inline"`
	Entries []bitflagEntry `yaml:"entries"`
}

type bitflagEntry struct {
	base             `yaml:",inline"`
	Value            string   `yaml:"value"`
	ValueCombination []string `yaml:"value_combination"`
}

// parameter is a struct's member, a function's argument or return, or a
// callback's argument.
type parameter struct {
	Name    string `yaml:"name"`
	Type    string `yaml:"type"`
	Pointer string `yaml:"pointer"`
}

type structure struct {
	base        `yaml:",inline"`
	Type        string      `yaml:"type"`
	FreeMembers bool        `yaml:"free_members"`
	Members     []parameter `yaml:"members"`
}

type callback struct {
	base  `yaml:",inline"`
	Style string      `yaml:"style"`
	Args  []parameter `yaml:"args"`
}

type function struct {
	base     `yaml:",inline"`
	Returns  *parameter  `yaml:"returns"`
	Callback *string     `yaml:"callback"`
	Args     []parameter `yaml:"args"`
}

type object struct {
	base    `yaml:",inline"`
	Methods []function `yaml:"methods"`
}

// enumValue is the value of entry index of e, by webgpu-headers' rule
// (gen/gen.go, EnumValue32) under webgpu.yml's enum prefix, zero: the entry's
// own value if it has one, else its index.
func enumValue(e enum, index int) uint32 {
	if value := e.Entries[index].Value; value != nil {
		return uint32(*value)
	}
	return uint32(index)
}

// bitflagValue is the value of entry index of b, by webgpu-headers' rule
// (gen/gen.go, BitflagValue): its own value, else the OR of the entries it
// combines, else the bit its index gives, the first entry being zero.
func bitflagValue(b bitflag, index int) (uint64, error) {
	entry := b.Entries[index]
	if len(entry.ValueCombination) > 0 {
		var value uint64
		for _, name := range entry.ValueCombination {
			found := false
			for i, other := range b.Entries {
				if other.Name == name {
					v, err := bitflagValue(b, i)
					if err != nil {
						return 0, err
					}
					value |= v
					found = true
				}
			}
			if !found {
				return 0, fmt.Errorf("bitflag %s: %s combines %s, which it does not have", b.Name, entry.Name, name)
			}
		}
		return value, nil
	}
	if entry.Value != "" {
		return strconv.ParseUint(entry.Value, 0, 64)
	}
	if index == 0 {
		return 0, nil
	}
	return 1 << (index - 1), nil
}

// constantValue is a constant's value as Go source and the Go type it has.
func constantValue(c constant) (value, goType string, err error) {
	switch c.Value {
	case "uint32_max":
		return "math.MaxUint32", "uint32", nil
	case "uint64_max":
		return "math.MaxUint64", "uint64", nil
	case "usize_max":
		return "^uintptr(0)", "uintptr", nil
	case "nan":
		return "", "float32", nil
	}
	v, err := strconv.ParseUint(c.Value, 0, 64)
	if err != nil || v > math.MaxUint32 {
		return "", "", fmt.Errorf("constant %s: value %q is not one the generator knows", c.Name, c.Value)
	}
	return c.Value, "uint32", nil
}

// pascal is webgpu-headers' PascalCase: the first character and each after an
// underscore upper-cased, that underscore dropped, so that a doubled one
// leaves one.
func pascal(s string) string {
	var out strings.Builder
	upper := true
	for _, r := range s {
		switch {
		case upper:
			out.WriteRune(unicode.ToUpper(r))
			upper = false
		case r == '_':
			upper = true
		default:
			out.WriteRune(r)
		}
	}
	return out.String()
}

// camel is webgpu-headers' CamelCase, a C member's or argument's name: pascal
// with the first letter as it is.
func camel(s string) string {
	p := pascal(s)
	if p == "" {
		return p
	}
	return s[:1] + p[1:]
}

// singular is webgpu-headers' Singularize, which names an array's count.
func singular(s string) string {
	if s == "entries" {
		return "entry"
	}
	return strings.TrimSuffix(s, "s")
}

// arrayElement answers the element type of an array<…> type, and false for
// any other type.
func arrayElement(typ string) (string, bool) {
	if inner, found := strings.CutPrefix(typ, "array<"); found {
		return strings.TrimSuffix(inner, ">"), true
	}
	return "", false
}

// docLines answers a yml doc as Go comment lines, none for an empty one or a
// TODO.
func docLines(doc string) []string {
	doc = strings.TrimSpace(doc)
	if doc == "" || doc == "TODO" {
		return nil
	}
	return strings.Split(doc, "\n")
}
