package kernel

import (
	"fmt"
	"reflect"
	"strings"
)

// TypeName names t the way an agent greps for it, as the kernel's
// description names every type. It is reflect.Type.String() with one rule
// added.
//
// A named type declared in a package whose import path has an internal
// segment is named under its enclosing package, the path segment before the
// last internal. The package name alone would be the internal package's own,
// which a caller never writes, since a plugin aliases what it declares in its
// internal packages at its root: plugins/render/internal/handle.Texture reads
// render.Texture, the name of the alias a caller writes and greps for. A type
// the root does not alias is named the same way.
//
// The rule holds inside pointers, slices, arrays, maps, channels, functions
// and generic type arguments. reflect spells a type argument by its full
// import path, and TypeName shortens that to the package part too. Every other
// type, predeclared, an unnamed struct or interface, or named outside an
// internal package, is named as reflect names it. A nil type is named <nil>,
// as fmt prints it.
func TypeName(t reflect.Type) string {
	if t == nil {
		return "<nil>"
	}
	if name := t.Name(); name != "" {
		path := t.PkgPath()
		if path == "" {
			return t.String()
		}
		packageName := strings.TrimSuffix(t.String(), "."+name)
		if enclosing, ok := findEnclosingPackage(path); ok {
			packageName = enclosing
		}
		return packageName + "." + shortenQualified(name)
	}
	switch t.Kind() {
	case reflect.Pointer:
		return "*" + TypeName(t.Elem())
	case reflect.Slice:
		return "[]" + TypeName(t.Elem())
	case reflect.Array:
		return fmt.Sprintf("[%d]%s", t.Len(), TypeName(t.Elem()))
	case reflect.Map:
		return "map[" + TypeName(t.Key()) + "]" + TypeName(t.Elem())
	case reflect.Chan:
		return makeChanName(t)
	case reflect.Func:
		return makeFuncName(t)
	}
	return t.String()
}

// makeChanName names channel type t, its element by TypeName.
func makeChanName(t reflect.Type) string {
	element := TypeName(t.Elem())
	switch t.ChanDir() {
	case reflect.RecvDir:
		return "<-chan " + element
	case reflect.SendDir:
		return "chan<- " + element
	}
	// chan <-chan T would parse as a send channel of chan T.
	if t.Elem().Kind() == reflect.Chan && t.Elem().Name() == "" && t.Elem().ChanDir() == reflect.RecvDir {
		return "chan (" + element + ")"
	}
	return "chan " + element
}

// makeFuncName names function type t, its parameters and results by TypeName.
func makeFuncName(t reflect.Type) string {
	var typeName strings.Builder
	typeName.WriteString("func(")
	for i := range t.NumIn() {
		if i > 0 {
			typeName.WriteString(", ")
		}
		if t.IsVariadic() && i == t.NumIn()-1 {
			typeName.WriteString("..." + TypeName(t.In(i).Elem()))
			continue
		}
		typeName.WriteString(TypeName(t.In(i)))
	}
	typeName.WriteString(")")
	switch t.NumOut() {
	case 0:
	case 1:
		typeName.WriteString(" " + TypeName(t.Out(0)))
	default:
		typeName.WriteString(" (")
		for i := range t.NumOut() {
			if i > 0 {
				typeName.WriteString(", ")
			}
			typeName.WriteString(TypeName(t.Out(i)))
		}
		typeName.WriteString(")")
	}
	return typeName.String()
}

// findEnclosingPackage answers the path segment before the last internal
// segment of an import path, and false when the path has none, or none with a
// segment before it. An internal package's external test, whose path ends in
// internal_test, is internal too.
func findEnclosingPackage(path string) (string, bool) {
	segments := strings.Split(path, "/")
	for i := len(segments) - 1; i > 0; i-- {
		if segments[i] == "internal" || segments[i] == "internal_test" {
			return segments[i-1], true
		}
	}
	return "", false
}

// shortenQualified rewrites every import-path-qualified name in a type's
// name, which reflect writes only inside an instantiated generic's brackets:
// Box[*github.com/dvoyni/cog/plugins/render/internal/handle.Texture] becomes
// Box[*render.Texture]. A quoted struct tag is copied untouched.
func shortenQualified(name string) string {
	if !strings.Contains(name, "[") {
		return name
	}
	var shortened strings.Builder
	for i := 0; i < len(name); {
		if name[i] == '"' {
			end := i + 1
			for end < len(name) && name[end] != '"' {
				if name[end] == '\\' {
					end++
				}
				end++
			}
			end = min(end+1, len(name))
			shortened.WriteString(name[i:end])
			i = end
			continue
		}
		// A run of the bytes an import path or an identifier holds.
		end := i
		for end < len(name) {
			c := name[end]
			if !('a' <= c && c <= 'z' || 'A' <= c && c <= 'Z' || '0' <= c && c <= '9' ||
				c == '_' || c == '.' || c == '/' || c == '-' || c == '~') {
				break
			}
			end++
		}
		if end == i {
			shortened.WriteByte(name[i])
			i++
			continue
		}
		shortened.WriteString(shortenToken(name[i:end]))
		i = end
	}
	return shortened.String()
}

// shortenToken shortens one run of path bytes. A run is a qualified name when
// it has a dot with an identifier after it; the variadic ... before a
// parameter is kept as it is.
func shortenToken(token string) string {
	rest := strings.TrimLeft(token, ".")
	prefix := token[:len(token)-len(rest)]
	dot := strings.LastIndexByte(rest, '.')
	if dot <= 0 || dot == len(rest)-1 {
		return token
	}
	// reflect spells the package by its import path: it is named by its
	// enclosing package when internal, and otherwise by its last segment.
	packagePath := rest[:dot]
	packageName, ok := findEnclosingPackage(packagePath)
	if !ok {
		packageName = packagePath[strings.LastIndex(packagePath, "/")+1:]
	}
	return prefix + packageName + rest[dot:]
}
